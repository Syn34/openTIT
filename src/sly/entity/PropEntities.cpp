// openTIT - Entity classes built from a definition's collision object (see PropEntities.h).
#include "sly/entity/PropEntities.h"

#include "sly/entity/AlterEgoBentley.h"

#include "ape/world/ApeDef.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/spline/ApeSpline.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/xml/ApeXml.h"
#include "sly/entity/EntityDef.h"
#include <cstdio>
#include <algorithm>
#include "sly/entity/Character.h"
#include "sly/game/SlyGame.h"
#include <cmath>
#include "sly/entity/PhysicsHooks.h"
#include "ape/math/ApeMath.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/camera/CameraHooks.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityHooks.h"
#include "sly/objects/EntityPlacements.h"
#include "sly/objects/ChainTuning.h"
#include "sly/game/SplineKinds.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeBase.h"
#include "ape/core/ApeString.h"

namespace sly {
namespace entity {

void ReleaseCollisionShape(void* shape)
{
    camera::HavokRemoveReference(shape);
}

// @func 0x001667DC RigidPropDef::~RigidPropDef
// @func 0x0016683C RigidPropDef::~RigidPropDef (deleting)
RigidPropDef::~RigidPropDef()
{
    if (collisionShape)
        ReleaseCollisionShape(collisionShape);
}

// @func 0x0016819C RigidProp::~RigidProp
// @func 0x001681E4 RigidProp::~RigidProp (deleting)
// @func 0x00168258 RigidProp::~RigidProp (deleting thunk, +0x180)
// @func 0x001682D0 RigidProp::~RigidProp (deleting thunk, +0x17C)
// @func 0x00168350 RigidProp::~RigidProp (thunk, +0x180)
// @func 0x001683A0 RigidProp::~RigidProp (thunk, +0x17C)
RigidProp::~RigidProp() = default;

// @func 0x00169260 RigidProp::InteractionOffer
uint32_t RigidProp::InteractionOffer(int kind, Entity* /*other*/)
{
    return Def()->targetingFlags[kind];
}

// @func 0x00169248 RigidProp::InteractionNeeds
uint32_t RigidProp::InteractionNeeds(int kind, Entity* /*other*/)
{
    return Def()->targetingFlags[kind];
}

// @func 0x001762F8 AlterEgoDef::~AlterEgoDef
// @func 0x00176358 AlterEgoDef::~AlterEgoDef (deleting)
AlterEgoDef::~AlterEgoDef()
{
    if (collisionShape)
        ReleaseCollisionShape(collisionShape);
}

// @func 0x00178060 AlterEgoEntity::~AlterEgoEntity
// @func 0x001780E4 AlterEgoEntity::~AlterEgoEntity (deleting)
// @func 0x00178184 AlterEgoEntity::~AlterEgoEntity (deleting thunk, +0x180)
// @func 0x00178228 AlterEgoEntity::~AlterEgoEntity (deleting thunk, +0x17C)
// @func 0x001782D0 AlterEgoEntity::~AlterEgoEntity (thunk, +0x180)
// @func 0x00178358 AlterEgoEntity::~AlterEgoEntity (thunk, +0x17C)
AlterEgoEntity::~AlterEgoEntity()
{
    UnregisterEntity(kList_B, this);
}

// @func 0x00179FE8 AlterEgoEntity::InteractionNeeds
uint32_t AlterEgoEntity::InteractionNeeds(int kind, Entity* /*other*/)
{
    return Def()->targetingFlags[kind];
}

// @func 0x0016A740 AlterEgoBentleyDef::~AlterEgoBentleyDef
// @func 0x0016A7A0 AlterEgoBentleyDef::~AlterEgoBentleyDef (deleting)
AlterEgoBentleyDef::~AlterEgoBentleyDef()
{
    if (collisionShape)
        ReleaseCollisionShape(collisionShape);
}

// @func 0x0017CC7C TargetableDefA::~TargetableDefA
// @func 0x0017CCDC TargetableDefA::~TargetableDefA (deleting)
TargetableDefA::~TargetableDefA()
{
    if (collisionShape)
        ReleaseCollisionShape(collisionShape);
}

// @func 0x0018EDB4 TargetableDefB::~TargetableDefB
// @func 0x0018EEA0 TargetableDefB::~TargetableDefB (deleting)
TargetableDefB::~TargetableDefB()
{
    while (entries.Count() != 0) {
        delete entries[entries.Count() - 1];
        entries.RemoveAtSwap(entries.Count() - 1);
    }
    if (collisionShape)
        ReleaseCollisionShape(collisionShape);
}

// @func 0x001F8F8C TargetableDefC::~TargetableDefC
// @func 0x001F8FEC TargetableDefC::~TargetableDefC (deleting)
TargetableDefC::~TargetableDefC()
{
    if (collisionShape)
        ReleaseCollisionShape(collisionShape);
}

// @func 0x001FC6CC TargetableCBase::InteractionNeeds
uint32_t TargetableCBase::InteractionNeeds(int kind, Entity* /*other*/)
{
    return Def()->targetingFlags[kind];
}

// @func 0x001B3AAC PushBlockDef::~PushBlockDef
// @func 0x001B3B34 PushBlockDef::~PushBlockDef (deleting)
PushBlockDef::~PushBlockDef()
{
    if (collisionShape)
        ReleaseCollisionShape(collisionShape);
}

// @func 0x001A7878 ChainDefDesc::Parse
void ChainDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                         const EntityDef* parent)
{
    (void)root;   // only used for the warning about a parent of another class (stripped)
    InheritDefDesc(loader, *this);
    flags[1] = true;
    ChainDefDesc defaults;
    if (parent && (parent->typeBits & 0x800)) {
        const auto* chain = static_cast<const ChainDef*>(parent);
        defaults.field_4C = chain->field_8C;
        defaults.linkCount = chain->linkCount;
        defaults.field_54 = chain->field_94;
        defaults.field_58 = chain->field_98;
        defaults.field_5C = chain->field_9C;
        defaults.field_60 = chain->field_A0;
        defaults.field_64 = chain->field_A4;
        defaults.field_68 = chain->field_A8;
    }
    elem->GetHash(0x3559A5ABu, &field_4C, defaults.field_4C);
    elem->GetInt(0xBEC3D7F3u, &linkCount, defaults.linkCount);
    elem->GetFloat(0x75DF19EEu, &field_54, defaults.field_54);
    elem->GetFloat(0x807548E2u, &field_58, defaults.field_58);
    elem->GetFloat(0x9E18283Eu, &field_5C, defaults.field_5C);
    elem->GetFloat(0x9E2E88C2u, &field_60, defaults.field_60);
    elem->GetFloat(0x05F9141Fu, &field_64, defaults.field_64);
    elem->GetHash(0x10E70B4Du, &field_68, defaults.field_68);
}

// The chain's five sounds (0x00AD1410; the third is unused).
// NOTE: the sound names behind the hashes are not known.
ChainDef::ChainDef(const ChainDefDesc& desc)
    : EntityDef(desc), field_8C(desc.field_4C), linkCount(desc.linkCount), field_94(desc.field_54),
      field_98(desc.field_58), field_9C(desc.field_5C), field_A0(desc.field_60), field_A4(desc.field_64),
      field_A8(desc.field_68)
{
    static const uint32_t kSounds[5] = {0x63D977D8u, 0x63D977D8u, 0x00000000u, 0x170F1CD3u, 0xEB5155EFu};
    for (int i = 0; i < 5; ++i)
        sounds[i] = audio::CreateSoundName(kSounds[i], 0);
}

// @func 0x001A7AB0 CreateChainDef
// The ChainDef constructor is inlined here.
EntityDef* CreateChainDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                          const EntityDef* parent)
{
    ChainDefDesc desc;
    desc.typeBits = 0x800;
    desc.name = loader.name;
    desc.geomName = loader.geomName;
    desc.templateName = loader.templateName;
    desc.flags[1] = true;
    desc.Parse(root, elem, loader, parent);
    return new ChainDef(desc);
}

// @func 0x001A7058 ChainDef::~ChainDef
// @func 0x001A70D4 ChainDef::~ChainDef (deleting)
ChainDef::~ChainDef()
{
    for (audio::SoundName* sound : sounds)
        audio::SoundNameRelease(sound);
}

// @func 0x001A7D8C ChainEntity::~ChainEntity
// @func 0x001A7EA8 ChainEntity::~ChainEntity (deleting)
ChainEntity::~ChainEntity()
{
    if (!spline)
        return;
    field_76C->Release();
    field_76C = nullptr;
    spline->Release();
    spline = nullptr;
    for (uint32_t i = 0; i < linkCount; ++i) {
        links[i].object->Release();
        links[i].object = nullptr;
    }
}

// @func 0x001A7180 ChainEntity::ChainEntity
ChainEntity::ChainEntity(const objects::ChainInstanceDesc& desc) : Entity(desc)
{
    const auto* chainDef = static_cast<const ChainDef*>(def);
    const int32_t count = int32_t(desc.field_90) > 0 ? int32_t(desc.field_90) : chainDef->linkCount;
    linkCount = uint16_t(count);
    pushLinkCount = uint16_t(count);

    ape::world::ApeDef* const* found = ape::world::ApeTDefList<ape::world::ApeGeomDef>::Map().Find(chainDef->field_8C);
    ape::world::ApeDef* linkGeom = found ? *found : nullptr;
    if (!linkGeom) {
        // NOTE: the console formats the missing name for a debug message here.
        (void)ape::TempHexString(chainDef->field_8C);
        return;
    }
    linkLength = -linkGeom->GetBounds().min.y;

    spline = ape::world::ApeTDefList<ape::world::ApeSplineDef>::Create();
    ape::world::ApeSplineDefHeader header{};
    ape::StrNCopy(header.name, ape::TempFormat("Spline_Chain_%s", desc.name), 0x1F);
    header.flags |= 2;
    header.numPoints = uint16_t(linkCount + 1);
    spline->InitFromHeader(header);

    // Straight down from the placement: link i starts linkLength * i below
    // it; the spline handles are a tuned share of a link.
    const float handle = objects::g_chainSplineHandleLen.Get() * linkLength;
    ape::Matrix34 frame = ape::world::kWorldIdentity;
    frame.translation = desc.transform.translation;
    ape::SplinePoint* points = spline->m_spline.GetPoints();
    points[0].position = frame.translation;
    points[0].outTangent = {-0.0f, -handle, -0.0f, 0.0f};
    for (uint32_t i = 0; i < linkCount; ++i) {
        Link& link = links[i];
        link.frame = frame;
        link.object = ape::world::CreateGeomInstance(linkGeom, false);
        link.object->SetName(ape::TempFormat("%s_L%02d", desc.name, i), true);
        link.object->SetLocalTransform(frame);

        frame.translation.y -= linkLength;
        ape::SplinePoint& point = points[i + 1];
        point.position = frame.translation;
        point.inTangent = {0.0f, handle, 0.0f, 0.0f};
        if (i + 1 < linkCount)
            point.outTangent = {-0.0f, -handle, -0.0f, 0.0f};
        else
            point.outTangent = {0.0f, 0.0f, 0.0f, 0.0f};
    }
    spline->UpdateBounds(false);
    ape::world::ApeSplineInstance* instance = CreateTaggedSplineInstance(spline, nullptr);
    field_76C = instance;
    constexpr uint32_t kObjectTag_Entity = 0x02235C33u;   // HashNameNoCase("pEntity")
    instance->field_118 = this;
    instance->field_114 = reinterpret_cast<void*>(uintptr_t(kObjectTag_Entity));
}

// @func 0x001A76B0 ChainDef::Spawn
Entity* ChainDef::Spawn(EntityPlacement* placement)
{
    constexpr uint32_t kDefClass_Chain = 0x800;
    objects::ChainInstanceDesc desc(-1.0f, -1.0f, 0, 0, InstanceName(placement), this, nullptr, nullptr,
                                    ape::world::kWorldIdentity, ape::world::kWorldUnitScale, false, false, false,
                                    true, false, false, false, false, 0, 0xFF, 0);
    desc.typeBits[1] |= kDefClass_Chain;
    desc.field_90 = uint32_t(-1);
    placement->FillInstanceDesc(desc);
    auto* chain = new ChainEntity(desc);
    chain->OnSpawn();
    return chain;
}

// @func 0x001A97D0 ChainEntity::PostUpdate
bool ChainEntity::PostUpdate(float /*dt*/)
{
    // The links are placed by the physics step; nothing to do here.
    return true;
}

// @func 0x001A97D8 ChainEntity::PushLink
void ChainEntity::PushLink(Entity* source, const ape::Vec3& impulse, float along)
{
    const uint32_t count = pushLinkCount;
    const uint32_t index = std::min(static_cast<uint32_t>(along * static_cast<float>(count)), count - 1u);
    Link& link = links[index];
    link.push.x += impulse.x;
    link.push.y += impulse.y;
    link.push.z += impulse.z;
    source->PlaySound(static_cast<const ChainDef*>(def)->sounds[0], nullptr, 0, 0, false, false, 0);
}

// @func 0x001A98B4 ChainEntity::PlayTouchSound
void ChainEntity::PlayTouchSound(Entity* source)
{
    source->PlaySound(static_cast<const ChainDef*>(def)->sounds[1], nullptr, 0, 0, false, false, 0);
}

// @func 0x001A8010 ChainEntity::PlaceLinksOnSpline
void ChainEntity::PlaceLinksOnSpline()
{
    const ape::SplinePoint* points = spline->m_spline.GetPoints();
    ape::Vec3 start = points[0].position;
    for (uint32_t i = 0; i < pushLinkCount; ++i) {
        const ape::Vec3 end = points[i + 1].position;
        ape::Matrix34& f = links[i].frame;
        f.translation = {start.x, start.y, start.z, f.translation.pad};
        // y runs back along the link; x and z are rebuilt around it from
        // the previous z so the link keeps its roll.
        const ape::Vec3 y = {start.x - end.x, start.y - end.y, start.z - end.z, f.yAxis.pad};
        f.yAxis = y;
        const ape::Vec3 z = f.zAxis;
        const ape::Vec3 x = {y.y * z.z - y.z * z.y, y.z * z.x - y.x * z.z, y.x * z.y - y.y * z.x, f.xAxis.pad};
        f.xAxis = x;
        f.zAxis = {x.y * y.z - x.z * y.y, x.z * y.x - x.x * y.z, x.x * y.y - x.y * y.x, f.zAxis.pad};
        ape::Matrix34NormalizeAxes(f);
        links[i].object->SetLocalTransform(f);
        start = end;
    }
}

// @func 0x001A8268 ChainEntity::SetLinkCount
void ChainEntity::SetLinkCount(uint32_t oldCount, uint32_t newCount)
{
    const float oldLinks = float(oldCount);
    const float newLinks = float(newCount);
    for (uint32_t i = 0; i < g_game->localPlayerCount; ++i) {
        Entity* entity = g_game->Player(int(i)).character;
        if (!entity || !entity->HasTypeBit(3))
            continue;
        auto* character = static_cast<Character*>(entity);
        float t = 0.0f;
        if (character->AttachedSpline(&t, nullptr, nullptr) != field_76C)
            continue;

        float newT = 0.0f;
        if (newCount != 0) {
            if (newCount < oldCount) {
                newT = t * oldLinks / newLinks;
            } else {
                // Same link, shifted by the links added at the start.
                const uint32_t link = std::min(uint32_t(t * oldLinks), oldCount - 1);
                const float within = t * oldLinks - float(link);
                newT = (float(link + newCount - oldCount) + within) / newLinks;
            }
        }
        newT = std::max(0.0f, std::min(newT, 1.0f));
        character->RetargetSplineT(newT, newCount < oldCount);
    }

    spline->m_spline.SetNumPoints(newCount + 1);
    spline->UpdateBounds(false);
    field_76C->SetVisible(newCount != 0, false);
    if (newCount != 0)
        field_76C->MarkDirty();
}

// @func 0x001A7FE8 ChainEntity::Release
bool ChainEntity::Release(bool kill)
{
    return Entity::Release(kill);
}

// @func 0x00191E54 TargetableB::~TargetableB
// @func 0x00191FEC TargetableB::~TargetableB (deleting)
// @func 0x00192034 TargetableB::~TargetableB (deleting thunk, +0x180)
// @func 0x00192080 TargetableB::~TargetableB (deleting thunk, +0x17C)
// @func 0x001920CC TargetableB::~TargetableB (thunk, +0x180)
// @func 0x001920F4 TargetableB::~TargetableB (thunk, +0x17C)
TargetableB::~TargetableB()
{
    UnregisterEntity(kList_B, this);
    if (MinigameFlag30()) {
        if (parent && parent->IsAlive()) {
            TargetableB* oldParent = parent;
            parent = nullptr;
            oldParent->DetachChild(this);
        }
        for (TargetableB* child : children) {
            if (!child->IsAlive())
                continue;
            child->holder = nullptr;
            child->parent = nullptr;
            child->stackObject = nullptr;
            if (child->freezeWhenOrphaned)
                child->flags2 |= kEnt2_NoUpdate;
        }
    }
    if (holder) {
        holder->held = nullptr;
        holder = nullptr;
    }
}

ape::world::ApeObj* TargetableA::s_sharedObjects[TargetableA::kSharedObjects] = {};
int32_t TargetableA::s_trailWord = 0;

namespace {
// Script message sent when a held entity is let go. NOTE: names unknown.
constexpr uint32_t kMsgKey_Dropped = 0x0C8B8AB8u;
constexpr uint32_t kMsg_Dropped = 0x00531BA0u;
} // namespace

// @func 0x00184280 TargetableA::~TargetableA
// @func 0x00184700 TargetableA::~TargetableA (deleting)
// @func 0x00184748 TargetableA::~TargetableA (deleting thunk, +0x180)
// @func 0x00184794 TargetableA::~TargetableA (deleting thunk, +0x17C)
// @func 0x001847E0 TargetableA::~TargetableA (thunk, +0x180)
// @func 0x00184808 TargetableA::~TargetableA (thunk, +0x17C)
TargetableA::~TargetableA()
{
    const bool minigame = MinigameFlag30();
    if (health > 0.0f && minigame && object && object->GetDef())
        MinigameFigureRemoved(object->GetDef()->GetAnimHash(), health);
    UnregisterEntity(kList_B, this);
    field_68C.size = 0;

    // A held entity is put down where the figure stands, keeping its rotation.
    if (minigame && held && held->IsAlive()) {
        ape::Matrix34 placed = held->transform;
        placed.translation = { Position().x, Position().y, Position().z, placed.translation.pad };
        EntitySetWorldTransform(held, placed);
        held->holder = nullptr;
        held->stackObject = nullptr;
        EntityPostScriptMessage(this, kMsgKey_Dropped, kMsg_Dropped, 0);
    }
    if (held) {
        held->holder = nullptr;
        held = nullptr;
    }

    // The shared objects are dropped by every instance; the last one (the
    // first object still had a single reference) forgets them.
    bool last = false;
    if (s_sharedObjects[0]) {
        last = s_sharedObjects[0]->GetRefCount() == 1;
        s_sharedObjects[0]->Release();
    }
    for (int i = 1; i < kSharedObjects; ++i) {
        if (s_sharedObjects[i])
            s_sharedObjects[i]->Release();
    }
    if (last) {
        for (ape::world::ApeObj*& shared : s_sharedObjects)
            shared = nullptr;
    }

    if (object_530)
        object_530->Release();
    if (animScript524)
        AttachAnimScript(static_cast<ape::ApeAnimScriptInstance*>(animScript524));
}

// @func 0x0019324C TargetableB::InteractionOffer
uint32_t TargetableB::InteractionOffer(int kind, Entity* /*other*/)
{
    return Def()->targetingFlags[kind];
}

// @func 0x00193234 TargetableB::InteractionNeeds
uint32_t TargetableB::InteractionNeeds(int kind, Entity* /*other*/)
{
    return Def()->targetingFlags[kind];
}

// @func 0x00196768 TargetableB::Interface17CSlot5
// @func 0x0019676C TargetableB::Interface17CSlot5 (thunk, +0x17C)
void TargetableB::Interface17CSlot5(const void* event) { (void)event; }

// @func 0x001962F0 TargetableB::OnSpawn
void TargetableB::OnSpawn()
{
    Entity::OnSpawn();
    SpawnStackLevel(0);
}

void TargetableB::SpawnStackLevel(int32_t level)
{
    for (TargetStackInfo* info : Def()->entries) {
        if (info->field_38 != level)
            continue;
        EntityPlacement placement;
        placement.bits84 = (placement.bits84 & ~0x60000000u) | 0x80000000u | (0xFFu << 21);
        ape::world::ApeObj* holderObject = FindObjectByModel(object, info->field_24);
        if (!holderObject)
            holderObject = object;
        object->UpdateWorld(false, true);
        placement.transform = holderObject->GetWorld();
        std::snprintf(placement.name, sizeof(placement.name), "%s", info->name);
        auto* child = static_cast<TargetableB*>(SpawnEntity(info->field_28, placement));
        if (!child)
            continue;   // NOTE: the console does not check
        child->stackInfo = info;
        child->object->UpdateWorld(false, false);
        child->SetVisible(false, true, true, true);
        children.PushBack(child);
        if (ape::world::ApeObj* holderParent = holderObject->GetParent()) {
            child->stackOffset = holderObject->GetLocal().translation;
            child->stackObject = holderParent;
        } else {
            child->stackOffset = { 0.0f, 0.0f, 0.0f, 0.0f };
            child->stackObject = holderObject;
        }
        child->growDuration = 2.0f;
        child->freezeWhenOrphaned = info->field_36;
        child->parent = this;
        child->field_294 = info->spinRate;
        child->PlaceOnStack();
    }
}

// @func 0x00191128 TargetableB::PlaceOnStack
void TargetableB::PlaceOnStack()
{
    // Held by a figure: the world object simply follows the entity.
    if (holder) {
        object->SetLocal(transform);
        object->MarkDirty();
        return;
    }

    const ape::Vec3 up = { 0.0f, 1.0f, 0.0f, 0.0f };   // console global 0x01164B60

    // Heading frame: forward is the z axis turned by field_1E8 about up.
    ape::Vec3 forward = { std::sin(field_1E8), 0.0f, std::cos(field_1E8), 0.0f };
    ape::Vec3Normalize(forward);
    ape::Matrix34 frame;
    frame.xAxis = { forward.z, 0.0f, -forward.x, 0.0f };
    frame.yAxis = up;
    frame.zAxis = forward;
    frame.translation = { 0.0f, 0.0f, 0.0f, 0.0f };

    ape::Vec3 position = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (rigidBody)
        position = RigidBodyPosition(rigidBody);

    if (parent) {
        // Sit on the stack object, the holder offset spun about the stack's
        // up axis by the current spin angle (+0x290).
        stackObject->m_root->UpdateWorld(false, true);
        frame = stackObject->GetWorld();
        ape::Quat spin;
        ape::QuatFromAxisAngle(spin, up, turretHeadingOffset);
        ape::Quat offset = { stackOffset.x, stackOffset.y, stackOffset.z, 0.0f };
        ape::Quat inverse = { -spin.x, -spin.y, -spin.z, spin.w };
        ape::Quat tmp, rotated;
        ape::QuatMul(tmp, spin, offset);
        ape::QuatMul(rotated, tmp, inverse);
        position = { frame.translation.x + rotated.x, frame.translation.y + rotated.y,
                     frame.translation.z + rotated.z, 0.0f };
    }
    frame.translation = position;

    ape::Quat rotation;
    ape::QuatFromMatrix34(rotation, frame);
    if (!stackObject) {
        // Free-standing: the up vector eases back to the world up (4% per
        // call) and tilts the heading frame.
        field_1D0 = { field_1D0.x + (up.x - field_1D0.x) * 0.04f,
                      field_1D0.y + (up.y - field_1D0.y) * 0.04f,
                      field_1D0.z + (up.z - field_1D0.z) * 0.04f, 0.0f };
        ape::Vec3Normalize(field_1D0);
        ape::Quat tilt;
        ape::QuatRotationArc(tilt, up, field_1D0);
        ape::Quat tilted;
        ape::QuatMul(tilted, tilt, rotation);
        rotation = tilted;
    }
    ape::QuatNormalizeInPlace(rotation);

    ape::Matrix34 placed;
    ape::Matrix34FromQuat(placed, rotation, position);
    SetTransform(placed);
}

// @func 0x00191944 TargetableB::DetachChild
void TargetableB::DetachChild(TargetableB* child)
{
    bool removed = false;
    for (uint32_t i = 0; i < children.Count(); ++i) {
        if (children[i] == child) {
            children.RemoveAtSwap(i);
            removed = true;
            break;
        }
    }
    if (removed && children.Count() == 0)
        SpawnStackLevel(++stackLevel);
}

// @func 0x0016EC4C CompoundEntity::~CompoundEntity
// @func 0x0016EE20 CompoundEntity::~CompoundEntity (deleting)
// @func 0x0016EE68 CompoundEntity::~CompoundEntity (deleting thunk, +0x180)
// @func 0x0016EEB4 CompoundEntity::~CompoundEntity (deleting thunk, +0x17C)
// @func 0x0016EF00 CompoundEntity::~CompoundEntity (thunk, +0x180)
// @func 0x0016EF28 CompoundEntity::~CompoundEntity (thunk, +0x17C)
CompoundEntity::~CompoundEntity()
{
    DequeueEntityTransformCallback(this);
    UnregisterEntity(kList_B, this);
    for (Part* part : parts)
        delete part;
}

// @func 0x001728E8 CompoundEntity::Interface17CSlot5
// @func 0x001728EC CompoundEntity::Interface17CSlot5 (thunk, +0x17C)
void CompoundEntity::Interface17CSlot5(const void* event) { (void)event; }

// @func 0x00172B70 CompoundEntity::Interface17CSlot6
// @func 0x00172B74 CompoundEntity::Interface17CSlot6 (thunk, +0x17C)
void CompoundEntity::Interface17CSlot6(const void*) {}

} // namespace entity
} // namespace sly
