// openTIT - Spawn settings of entity files: the "Spawn" section loader and the
// lookups the item/entity spawn helpers make before placing entities.
#include "sly/entity/SpawnDefs.h"

#include "sly/entity/ActorEntities.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/PropEntities.h"
#include "sly/objects/EntityPlacements.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeBase.h"
#include "sly/entity/EntityTuning.h"
#include "sly/game/ObjectHelpers.h"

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
constexpr uint32_t kElem_PlacedVolume = 0xDA3ABEC8u;
constexpr uint32_t kElem_Group        = 0xCA01DA04u;

constexpr uint32_t kAttr_Name = ape::NameHash("name");

// Volume attributes.
constexpr uint32_t kAttr_Rotation      = ape::NameHash("InstRot");
constexpr uint32_t kAttr_RotationRange = 0x88FDF556u;
constexpr uint32_t kAttr_InstPos            = ape::NameHash("InstPos");
constexpr uint32_t kAttr_40            = 0x1F236753u;
constexpr uint32_t kAttr_50            = 0x52AFCD49u;
constexpr uint32_t kAttr_60            = 0xB02C44EEu;
constexpr uint32_t kAttr_Shape         = ape::NameHash("Pattern");
constexpr uint32_t kAttr_SphereSize    = ape::NameHash("extents");
constexpr uint32_t kAttr_RingRadius    = ape::NameHash("Radius");
constexpr uint32_t kAttr_Flag7C        = ape::NameHash("Filled");
constexpr uint32_t kAttr_PtVel           = ape::NameHash("PtVel");
constexpr uint32_t kAttr_A90           = 0xAAB0F29Eu;
constexpr uint32_t kAttr_DirRot           = ape::NameHash("DirRot");
constexpr uint32_t kAttr_B90           = 0xEE79E14Fu;
constexpr uint32_t kAttr_BRangeMin     = 0x156EFE9Au;
constexpr uint32_t kAttr_BRangeMax     = 0x156EFDACu;
// Group attributes.
constexpr uint32_t kAttr_GroupDef = ape::NameHash("EntityDefName");
constexpr uint32_t kAttr_GroupMin = ape::NameHash("CountMin");
constexpr uint32_t kAttr_GroupMax = ape::NameHash("CountMax");
// Key pair attributes.
constexpr uint32_t kAttr_PairFirst  = 0x4F479F4Eu;
constexpr uint32_t kAttr_PairSecond = 0xBBEFE7FCu;

// Shape names (0x00AC69F0); the fourth has none, so no file can ask for an
// axis ring (a volume without the attribute stays a box).
constexpr uint32_t kShapeNames[4] = {
    ape::NameHash("box"),
    ape::NameHash("sphere"),
    ape::NameHash("ring"),
    0x00000000u,
};

const ape::Vec3 kZero = { 0.0f, 0.0f, 0.0f, 0.0f };          // console global 0x01164B40
const ape::Vec4 kIdentityQuat = { 0.0f, 0.0f, 0.0f, 1.0f };  // console global 0x01164C90
const ape::Vec3 kForward = { 0.0f, 0.0f, 1.0f, 0.0f };       // console global 0x01164B70 (assumed +Z)

constexpr uint32_t kDefClass_TargetableC = 0x20;   // definition class / placement flag of TargetableC
constexpr uint32_t kTypeBit_Actor = 2;
constexpr uint32_t kTypeBit_TargetableC = 5;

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
    elem->GetVec3(kAttr_InstPos, &field_30.x, &field_30.x);
    elem->GetVec3(kAttr_40, &field_40.x, &field_40.x);
    elem->GetVec3(kAttr_50, &field_50.x, &field_50.x);
    ScaleVec3(field_50, kDegToRad);
    elem->GetVec3(kAttr_60, &field_60.x, &field_60.x);
    ScaleVec3(field_60, kDegToRad);

    uint32_t shapeName = 0;
    elem->GetHash(kAttr_Shape, &shapeName, 0);
    if (shapeName == 0)
        return;   // no "pattern" given: a box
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

// @func 0x007484D4 SpawnVolumeDef::~SpawnVolumeDef
// @func 0x007484E4 SpawnVolumeDef::~SpawnVolumeDef (deleting)
SpawnVolumeDef::~SpawnVolumeDef() = default;

// @func 0x0074854C SpawnVolumeDefA::~SpawnVolumeDefA
// @func 0x0074855C SpawnVolumeDefA::~SpawnVolumeDefA (deleting)
SpawnVolumeDefA::~SpawnVolumeDefA() = default;

// @func 0x007485A0 SpawnVolumeDefB::~SpawnVolumeDefB
// @func 0x007485B0 SpawnVolumeDefB::~SpawnVolumeDefB (deleting)
SpawnVolumeDefB::~SpawnVolumeDefB() = default;

// @func 0x00748528 SpawnVolumeDef::RandomVelocity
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
    elem->GetVec3(kAttr_PtVel, &field_80.x, &field_80.x);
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
    elem->GetVec3(kAttr_DirRot, &angleRangeA.x, &angleRangeA.x);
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

// Random orientation within +-`range` (Euler angles in radians, X Y Z),
// three generator draws.
static ape::Vec4 RandomOrientation(const ape::Vec3& range)
{
    const float x = ape::RandomRange(-range.x, range.x, ape::g_gameRandom) * 0.5f;
    const float y = ape::RandomRange(-range.y, range.y, ape::g_gameRandom) * 0.5f;
    const float z = ape::RandomRange(-range.z, range.z, ape::g_gameRandom) * 0.5f;
    const float cx = ape::FastCos(x), cy = ape::FastCos(y), cz = ape::FastCos(z);
    const float sx = ape::FastSin(x), sy = ape::FastSin(y), sz = ape::FastSin(z);
    return {sy * sz * cx + cy * cz * sx, cz * sy * cx + cy * sz * sx, cy * sz * cx - cz * sy * sx,
            cy * cz * cx - sy * sz * sx};
}

// `base` + a random amount within +-`range` per axis (three draws).
static ape::Vec3 RandomAround(const ape::Vec3& base, const ape::Vec3& range)
{
    const float x = ape::RandomRange(-range.x, range.x, ape::g_gameRandom);
    const float y = ape::RandomRange(-range.y, range.y, ape::g_gameRandom);
    const float z = ape::RandomRange(-range.z, range.z, ape::g_gameRandom);
    return {base.x + x, base.y + y, base.z + z, 0.0f};
}

// Rows of `m` (and its translation as a point) carried through `space`.
static ape::Matrix34 Compose(const ape::Matrix34& m, const ape::Matrix34& space)
{
    auto rotate = [&space](const ape::Vec3& v) {
        return ape::Vec3{v.x * space.xAxis.x + v.y * space.yAxis.x + v.z * space.zAxis.x,
                         v.x * space.xAxis.y + v.y * space.yAxis.y + v.z * space.zAxis.y,
                         v.x * space.xAxis.z + v.y * space.yAxis.z + v.z * space.zAxis.z, 0.0f};
    };
    ape::Matrix34 out;
    out.xAxis = rotate(m.xAxis);
    out.yAxis = rotate(m.yAxis);
    out.zAxis = rotate(m.zAxis);
    const ape::Vec3 t = rotate(m.translation);
    out.translation = {t.x + space.translation.x, t.y + space.translation.y, t.z + space.translation.z, 1.0f};
    return out;
}

// Orientation `rotation` turned by a random orientation within `angleRange`,
// placed at `position`.
static ape::Matrix34 RandomLocalTransform(const ape::Vec4& rotation, const ape::Vec3& angleRange)
{
    ape::Matrix34 base;
    ape::Matrix34FromQuat(base, rotation, kZero);
    ape::Matrix34 turn;
    ape::Matrix34FromQuat(turn, RandomOrientation(angleRange), kZero);
    return Compose(base, turn);
}

// @func 0x000F6A68 SpawnEntitiesInVolume
// NOTE: the volume's shape and size are not used here; every instance is
// placed in the box +-field_40 around field_30.
void SpawnEntitiesInVolume(const SpawnFrame& frame, const SpawnVolumeDef& volume, const SpawnRequest& request,
                           const ape::Vec3& forward, Entity* owner, SpawnedEntities* spawned)
{
    EntityDef* def = request.def;
    if (!def && request.group.defName != 0)
        def = FindEntityDef(request.group.defName);
    if (!def) {
        if (request.group.defName != 0)
            LogMissing("entity definition", nullptr, request.group.defName, request.name ? request.name : "a spawn");
        return;
    }

    // The spawn's own frame: the frame's orientation turned at random,
    // moved by its offset plus a random amount, inside the frame transform.
    ape::Matrix34 local = RandomLocalTransform(frame.rotation, frame.angleRange);
    local.translation = RandomAround(frame.offset, frame.offsetRange);
    const ape::Matrix34 spawnFrame = Compose(local, frame.transform);

    const int count = ape::RandomInt(ape::g_gameRandom, request.group.minCount, request.group.maxCount);
    const char* name = request.name ? request.name : "";
    for (int i = 0; i < count; ++i) {
        // Each instance: the volume's orientation turned at random, at a
        // random point of the volume's box.
        ape::Matrix34 placed = RandomLocalTransform(volume.rotation, volume.rotationRange);
        ape::Matrix34NormalizeAxes(placed);
        placed.translation = RandomAround(volume.field_30, volume.field_40);
        const ape::Matrix34 transform = Compose(placed, spawnFrame);

        Entity* entity = nullptr;
        if (def->classBits & kDefClass_TargetableC) {
            // Launched targets: the volume's velocity along `forward` and a
            // random spin.
            objects::TargetableCPlacement placement(100.0f, name, def, nullptr, transform,
                                                    ape::world::kWorldUnitScale, true, false, 0);
            const auto* targetDef = static_cast<const TargetableDefC*>(def);
            placement.bits84 = (placement.bits84 & ~0x40000000u) | ((targetDef->hitFlags >> 31) << 30);
            placement.flags |= kDefClass_TargetableC;
            const ape::Vec3 spin = RandomAround(volume.field_50, volume.field_60);
            placement.settings.field_00 = volume.RandomVelocity(forward);
            placement.settings.rotation = spin;
            entity = def->Spawn(&placement);
        } else {
            EntityPlacement placement(name, def, nullptr, transform, ape::world::kWorldUnitScale, true, false, 0);
            entity = def->Spawn(&placement);
        }

        if (owner && entity) {
            if (entity->HasTypeBit(kTypeBit_TargetableC))
                static_cast<TargetableCBase*>(entity)->thrower = owner;
            if (entity->HasTypeBit(kTypeBit_Actor))
                static_cast<ActorEntity*>(entity)->field_190 = owner;
        }
        if (spawned)
            spawned->PushBack(entity);
    }
}

// @func 0x000F7C4C SpawnGroupInVolume
void SpawnGroupInVolume(const SpawnFrame& origin, uint32_t groupName, uint32_t volumeName, SpawnedEntities* spawned)
{
    if (groupName == 0)
        return;
    const SpawnGroup* group = *g_spawnGroups.Find(groupName);
    if (!group)
        return;
    SpawnRequest request;
    request.group = *group;
    if (const SpawnVolumeDef* volume = FindSpawnVolume(volumeName, kSpawnVolume_Placed)) {
        SpawnEntitiesInVolume(origin, *volume, request, kForward, nullptr, spawned);
        return;
    }
    const SpawnVolumeDef fallback;
    SpawnEntitiesInVolume(origin, fallback, request, kForward, nullptr, spawned);
}

// @func 0x000F7E74 SpawnRequestAt
void SpawnRequestAt(const SpawnFrame& origin, const SpawnRequest& request, uint32_t volumeName, SpawnedEntities* spawned)
{
    if (const SpawnVolumeDef* volume = FindSpawnVolume(volumeName, kSpawnVolume_Placed)) {
        SpawnEntitiesInVolume(origin, *volume, request, origin.transform.zAxis, nullptr, spawned);
        return;
    }
    const SpawnVolumeDef fallback;
    SpawnEntitiesInVolume(origin, fallback, request, origin.transform.zAxis, nullptr, spawned);
}

// @func 0x000F8058 SpawnRequestThrown
void SpawnRequestThrown(const SpawnFrame& origin, const SpawnRequest& request, uint32_t volumeName,
                        const ape::Vec3& forward, Entity* owner, SpawnedEntities* spawned)
{
    if (const SpawnVolumeDef* volume = FindSpawnVolume(volumeName, kSpawnVolume_Thrown))
        SpawnEntitiesInVolume(origin, *volume, request, forward, owner, spawned);
}


// Level unload (part of 0x000CE110): the spawn groups, volumes and key pairs
// go back to the memory they were allocated from.
void DestroySpawnDefs()
{
    for (uint16_t i = 0; i < g_spawnGroups.Count(); ++i) {
        if (SpawnGroup* group = g_spawnGroups.Data()[i].value) {
            group->~SpawnGroup();
            ape::MemFree(group);
        }
    }
    g_spawnGroups.Clear();
    for (uint16_t i = 0; i < g_spawnVolumes.Count(); ++i) {
        if (SpawnVolumeDef* volume = g_spawnVolumes.Data()[i].value) {
            volume->~SpawnVolumeDef();
            ape::MemFree(volume);
        }
    }
    g_spawnVolumes.Clear();
    for (uint16_t i = 0; i < g_entityKeyPairs.Count(); ++i) {
        if (EntityKeyPair* pair = g_entityKeyPairs.Data()[i].value)
            ape::MemFree(pair);
    }
    g_entityKeyPairs.Clear();
}

} // namespace entity
} // namespace sly
