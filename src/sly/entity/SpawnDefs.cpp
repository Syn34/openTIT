// openTIT - Spawn settings of entity files: the "Spawn" section loader and the
// lookups the item/entity spawn helpers make before placing entities.
#include "sly/entity/SpawnDefs.h"

#include "sly/entity/EntityHooks.h"
#include "sly/entity/EntityTuning.h"

#include "ape/core/ApeString.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/memory/ApeMem.h"
#include "ape/xml/ApeXml.h"

#include <algorithm>
#include <new>

namespace sly {
namespace entity {

namespace {

constexpr float kDegToRad = 0.017453292f;

// Child elements of "Spawn" (HashNameNoCase; the names are not in the binary).
constexpr uint32_t kElem_ThrownVolume = 0x17260CB7u;
constexpr uint32_t kElem_KeyPair      = 0x09CFA52Du;
constexpr uint32_t kElem_PlacedVolume = 0xDA39BEC8u;
constexpr uint32_t kElem_Group        = 0xCA01DA04u;

constexpr uint32_t kAttr_Name = 0x0024728Bu;   // "name"

// Volume attributes.
constexpr uint32_t kAttr_Rotation      = 0x9F79F1B1u;
constexpr uint32_t kAttr_RotationRange = 0x88FDF556u;
constexpr uint32_t kAttr_30            = 0x9F79EA2Eu;
constexpr uint32_t kAttr_40            = 0x1F236753u;
constexpr uint32_t kAttr_50            = 0x52AFCD49u;
constexpr uint32_t kAttr_60            = 0xB02C44EEu;
constexpr uint32_t kAttr_Shape         = 0xFBA47770u;
constexpr uint32_t kAttr_SphereSize    = 0xDCF7B269u;
constexpr uint32_t kAttr_RingRadius    = 0x8FA06092u;
constexpr uint32_t kAttr_Flag7C        = 0x7B9BA162u;
constexpr uint32_t kAttr_A80           = 0x048ED2F9u;
constexpr uint32_t kAttr_A90           = 0xAAAFF29Eu;
constexpr uint32_t kAttr_B80           = 0x7834C22Au;
constexpr uint32_t kAttr_B90           = 0xEE79E14Fu;
constexpr uint32_t kAttr_BRangeMin     = 0x156EFE9Au;
constexpr uint32_t kAttr_BRangeMax     = 0x156EFDACu;
// Group attributes.
constexpr uint32_t kAttr_GroupDef = 0x700F12ADu;
constexpr uint32_t kAttr_GroupMin = 0x187976E3u;
constexpr uint32_t kAttr_GroupMax = 0x187975F5u;
// Key pair attributes.
constexpr uint32_t kAttr_PairFirst  = 0x4F479F4Eu;
constexpr uint32_t kAttr_PairSecond = 0xBBEEE7FCu;

// Shape names (0x00AC69F0); the fourth entry is the empty name, so a volume
// without a shape attribute is an axis ring.
constexpr uint32_t kShapeNames[4] = {
    0x000101ABu,   // "box"
    0x922B5BCDu,   // "sphere"
    0x00266230u,   // "ring"
    0x00000000u,
};

const ape::Vec3 kZero = { 0.0f, 0.0f, 0.0f, 0.0f };          // console global 0x01164B40
const ape::Vec4 kIdentityQuat = { 0.0f, 0.0f, 0.0f, 1.0f };  // console global 0x01164C90
const ape::Vec3 kForward = { 0.0f, 0.0f, 1.0f, 0.0f };       // console global 0x01164B70 (assumed +Z)

ape::Vec3 TransformPoint(const ape::Matrix34& m, const ape::Vec3& p)
{
    ape::Vec3 out;
    out.x = p.x * m.xAxis.x + p.y * m.yAxis.x + p.z * m.zAxis.x + m.translation.x;
    out.y = p.x * m.xAxis.y + p.y * m.yAxis.y + p.z * m.zAxis.y + m.translation.y;
    out.z = p.x * m.xAxis.z + p.y * m.yAxis.z + p.z * m.zAxis.z + m.translation.z;
    out.pad = 0.0f;
    return out;
}

void ScaleVec3(ape::Vec3& v, float s)
{
    v.x *= s;
    v.y *= s;
    v.z *= s;
}

// Orientation from Euler angles in radians (x, y and z rotations combined in
// the game's order).
ape::Vec4 QuatFromEuler(const ape::Vec3& angles)
{
    const float cx = ape::FastCos(angles.x * 0.5f), sx = ape::FastSin(angles.x * 0.5f);
    const float cy = ape::FastCos(angles.y * 0.5f), sy = ape::FastSin(angles.y * 0.5f);
    const float cz = ape::FastCos(angles.z * 0.5f), sz = ape::FastSin(angles.z * 0.5f);
    ape::Vec4 q;
    q.x = sy * sz * cx + cy * cz * sx;
    q.y = cz * sy * cx + cy * sz * sx;
    q.z = cy * sz * cx - cz * sy * sx;
    q.w = cy * cz * cx - sy * sz * sx;
    return q;
}

// The loaders report a name that is already registered and keep the first
// entry; the release build's report prints nothing.
void ReportDuplicate(ape::xml::XmlElement* root, uint32_t name)
{
    (void)root->GetDocumentPath();
    (void)ape::TempHexString(name);
}

template <class T>
T* NewInMemClass()
{
    void* memory = ape::MemAlloc(sizeof(T), ape::kMemClass_Default, 16);
    return memory ? new (memory) T() : nullptr;
}

// @func 0x000D54B0 LoadThrownSpawnVolume
void LoadThrownVolume(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    uint32_t name = 0;
    elem->GetHash(kAttr_Name, &name, 0);
    if (name == 0)
        return;
    if (*g_spawnVolumes.Find(name)) {
        ReportDuplicate(root, name);
        return;
    }
    SpawnVolumeDefB* volume = NewInMemClass<SpawnVolumeDefB>();
    volume->Parse(elem);
    g_spawnVolumes.Add(name, volume);
}

// @func 0x000D5748 LoadPlacedSpawnVolume
void LoadPlacedVolume(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    uint32_t name = 0;
    elem->GetHash(kAttr_Name, &name, 0);
    if (name == 0)
        return;
    if (*g_spawnVolumes.Find(name)) {
        ReportDuplicate(root, name);
        return;
    }
    SpawnVolumeDefA* volume = NewInMemClass<SpawnVolumeDefA>();
    volume->Parse(elem);
    g_spawnVolumes.Add(name, volume);
}

// @func 0x000D5A18 LoadSpawnGroup
void LoadSpawnGroup(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    uint32_t name = 0;
    elem->GetHash(kAttr_Name, &name, 0);
    if (name == 0)
        return;
    if (*g_spawnGroups.Find(name)) {
        ReportDuplicate(root, name);
        return;
    }
    SpawnGroup* group = NewInMemClass<SpawnGroup>();
    elem->GetHash(kAttr_GroupDef, &group->defName, group->defName);
    int32_t value = 0;
    elem->GetInt(kAttr_GroupMin, &value, group->minCount);
    if (value >= 0)
        group->minCount = value;
    elem->GetInt(kAttr_GroupMax, &value, group->maxCount);
    if (value >= group->minCount)
        group->maxCount = value;
    g_spawnGroups.Add(name, group);
}

void LoadKeyPair(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    uint32_t name = 0;
    elem->GetHash(kAttr_Name, &name, 0);
    if (name == 0)
        return;
    if (*g_entityKeyPairs.Find(name)) {
        ReportDuplicate(root, name);
        return;
    }
    EntityKeyPair* pair = NewInMemClass<EntityKeyPair>();
    int32_t first = 0, second = 0;
    elem->GetInt(kAttr_PairFirst, &first, 0);
    elem->GetInt(kAttr_PairSecond, &second, 0);
    pair->first = uint32_t(std::min(first, second));
    pair->second = uint32_t(second);
    g_entityKeyPairs.Add(name, pair);
}

} // namespace

SpawnVolumeDef::SpawnVolumeDef()
    : rotation(kIdentityQuat), rotationRange(kZero), field_30(kZero), field_40(kZero), field_50(kZero),
      field_60(kZero), size(kZero)
{
}

// @func 0x000D4E28 SpawnVolumeDef::ParseBase
void SpawnVolumeDef::ParseBase(ape::xml::XmlElement* elem)
{
    ape::Vec3 euler = kZero;
    elem->GetVec3(kAttr_Rotation, &euler.x, &kZero.x);
    ScaleVec3(euler, kDegToRad);
    rotation = QuatFromEuler(euler);

    elem->GetVec3(kAttr_RotationRange, &rotationRange.x, &kZero.x);
    ScaleVec3(rotationRange, kDegToRad);
    elem->GetVec3(kAttr_30, &field_30.x, &field_30.x);
    elem->GetVec3(kAttr_40, &field_40.x, &field_40.x);
    elem->GetVec3(kAttr_50, &field_50.x, &field_50.x);
    ScaleVec3(field_50, kDegToRad);
    elem->GetVec3(kAttr_60, &field_60.x, &field_60.x);
    ScaleVec3(field_60, kDegToRad);

    uint32_t shapeName = 0;
    elem->GetHash(kAttr_Shape, &shapeName, 0);
    const uint32_t* found = std::find(std::begin(kShapeNames), std::end(kShapeNames), shapeName);
    if (found == std::end(kShapeNames)) {
        (void)ape::TempHexString(shapeName);   // unknown shape: the report prints nothing
        return;
    }
    shape = uint8_t(found - kShapeNames);

    switch (shape) {
    case kSpawnShape_Sphere:
        elem->GetVec3(kAttr_SphereSize, &size.x, &kZero.x);
        break;
    case kSpawnShape_Ring:
        elem->GetFloat(kAttr_RingRadius, &size.x, 0.0f);
        break;
    case kSpawnShape_AxisRing:
        elem->GetFloat(kAttr_RingRadius, &size.x, 0.0f);
        ringAxis = 1;
        if (const char* axis = elem->GetString("axis")) {
            char c = axis[0];
            if (c >= 'A' && c <= 'Z')
                c = char(c + ('a' - 'A'));
            if (c >= 'x' && c <= 'z')
                ringAxis = uint8_t(c - 'x');
        }
        break;
    default:
        break;
    }

    bool flag = flag_7C;
    elem->GetBool(kAttr_Flag7C, &flag, flag_7C);
    flag_7C = flag;
}

ape::Vec3 SpawnVolumeDef::RandomVelocity(const ape::Vec3& direction) const
{
    (void)direction;
    return kZero;
}

// @func 0x000F64C8 SpawnVolumeDefA::RandomVelocity
ape::Vec3 SpawnVolumeDefA::RandomVelocity(const ape::Vec3& direction) const
{
    (void)direction;
    ape::Vec3 out;
    out.x = field_80.x + ape::RandomRange(-field_90.x, field_90.x, ape::g_gameRandom);
    out.y = field_80.y + ape::RandomRange(-field_90.y, field_90.y, ape::g_gameRandom);
    out.z = field_80.z + ape::RandomRange(-field_90.z, field_90.z, ape::g_gameRandom);
    out.pad = 0.0f;
    return out;
}

SpawnVolumeDefA::SpawnVolumeDefA() : field_80(kZero), field_90(kZero)
{
    kind = kSpawnVolume_Placed;
}

// Inline in 0x000D5748.
void SpawnVolumeDefA::Parse(ape::xml::XmlElement* elem)
{
    ParseBase(elem);
    elem->GetVec3(kAttr_A80, &field_80.x, &field_80.x);
    elem->GetVec3(kAttr_A90, &field_90.x, &field_90.x);
}

SpawnVolumeDefB::SpawnVolumeDefB() : angleRangeA(kZero), angleRangeB(kZero)
{
    kind = kSpawnVolume_Thrown;
}

// @func 0x000D5330 SpawnVolumeDefB::Parse
void SpawnVolumeDefB::Parse(ape::xml::XmlElement* elem)
{
    ParseBase(elem);
    elem->GetVec3(kAttr_B80, &angleRangeA.x, &angleRangeA.x);
    ScaleVec3(angleRangeA, kDegToRad);
    elem->GetVec3(kAttr_B90, &angleRangeB.x, &angleRangeB.x);
    ScaleVec3(angleRangeB, kDegToRad);
    float value = 0.0f;
    elem->GetFloat(kAttr_BRangeMin, &value, 1.0f);
    if (value >= 0.0f)
        rangeMin = value;
    elem->GetFloat(kAttr_BRangeMax, &value, rangeMin);
    if (value >= rangeMin)
        rangeMax = value;
}

// @func 0x000F6630 SpawnVolumeDefB::RandomVelocity
ape::Vec3 SpawnVolumeDefB::RandomVelocity(const ape::Vec3& direction) const
{
    const ape::Vec3 across = { -direction.z, 0.0f, direction.x, 0.0f };
    const ape::Vec3 up = { 0.0f, 1.0f, 0.0f, 0.0f };   // console global 0x01164B60
    ape::Matrix34 pitch, yaw, roll;
    const float angleX = angleRangeA.x + ape::RandomRange(-angleRangeB.x, angleRangeB.x, ape::g_gameRandom);
    ape::MatrixAxisAngle(angleX, pitch, across);
    const float angleY = angleRangeA.y + ape::RandomRange(-angleRangeB.y, angleRangeB.y, ape::g_gameRandom);
    ape::MatrixAxisAngle(angleY, yaw, up);
    const float angleZ = angleRangeA.z + ape::RandomRange(-angleRangeB.z, angleRangeB.z, ape::g_gameRandom);
    ape::MatrixAxisAngle(angleZ, roll, direction);
    pitch.translation = yaw.translation = roll.translation = kZero;

    ape::Vec3 out = TransformPoint(pitch, direction);
    out = TransformPoint(yaw, out);
    out = TransformPoint(roll, out);
    const float speed = ape::RandomRange(rangeMin, rangeMax, ape::g_gameRandom);
    out.x *= speed;
    out.y *= speed;
    out.z *= speed;
    return out;
}

// @func 0x000D5C00 LoadSpawnDefs
void LoadSpawnDefs(ape::xml::XmlElement* root, ape::xml::XmlElement* section)
{
    for (ape::xml::XmlElement* elem = section->FirstChildElement(); elem; elem = elem->NextSiblingElement()) {
        switch (elem->GetNameHash()) {
        case kElem_ThrownVolume:
            LoadThrownVolume(root, elem);
            break;
        case kElem_KeyPair:
            LoadKeyPair(root, elem);
            break;
        case kElem_PlacedVolume:
            LoadPlacedVolume(root, elem);
            break;
        case kElem_Group:
            LoadSpawnGroup(root, elem);
            break;
        default:
            break;
        }
    }
    g_spawnGroups.Sort();
    g_spawnVolumes.Sort();
    g_entityKeyPairs.Sort();
}

// Volume `name` if it exists and is of `kind`.
static const SpawnVolumeDef* FindSpawnVolume(uint32_t name, uint8_t kind)
{
    if (name == 0)
        return nullptr;
    const SpawnVolumeDef* volume = *g_spawnVolumes.Find(name);
    if (!volume || volume->kind != kind)
        return nullptr;
    return volume;
}

// @func 0x000F7C4C SpawnGroupInVolume
void SpawnGroupInVolume(const ape::Matrix34& origin, uint32_t groupName, uint32_t volumeName, SpawnedEntities* spawned)
{
    if (groupName == 0)
        return;
    const SpawnGroup* group = *g_spawnGroups.Find(groupName);
    if (!group)
        return;
    SpawnRequest request;
    request.group = *group;
    if (const SpawnVolumeDef* volume = FindSpawnVolume(volumeName, kSpawnVolume_Placed)) {
        SpawnEntitiesInVolume(origin, *volume, request, kForward, 0, spawned);
        return;
    }
    const SpawnVolumeDef fallback;
    SpawnEntitiesInVolume(origin, fallback, request, kForward, 0, spawned);
}

// @func 0x000F7E74 SpawnRequestAt
void SpawnRequestAt(const ape::Matrix34& origin, const SpawnRequest& request, uint32_t volumeName, SpawnedEntities* spawned)
{
    if (const SpawnVolumeDef* volume = FindSpawnVolume(volumeName, kSpawnVolume_Placed)) {
        SpawnEntitiesInVolume(origin, *volume, request, origin.zAxis, 0, spawned);
        return;
    }
    const SpawnVolumeDef fallback;
    SpawnEntitiesInVolume(origin, fallback, request, origin.zAxis, 0, spawned);
}

// @func 0x000F8058 SpawnRequestThrown
void SpawnRequestThrown(const ape::Matrix34& origin, const SpawnRequest& request, uint32_t volumeName,
                        const ape::Vec3& forward, uint32_t flags, SpawnedEntities* spawned)
{
    if (const SpawnVolumeDef* volume = FindSpawnVolume(volumeName, kSpawnVolume_Thrown))
        SpawnEntitiesInVolume(origin, *volume, request, forward, flags, spawned);
}

// TODO(0x000F6A68 SpawnEntitiesInVolume): random placement inside the volume
// (AltiVec code the reference cannot decode).
void SpawnEntitiesInVolume(const ape::Matrix34& origin, const SpawnVolumeDef& volume, const SpawnRequest& request,
                           const ape::Vec3& forward, uint32_t flags, SpawnedEntities* spawned)
{
    (void)origin; (void)volume; (void)request; (void)forward; (void)flags; (void)spawned;
}

} // namespace entity
} // namespace sly
