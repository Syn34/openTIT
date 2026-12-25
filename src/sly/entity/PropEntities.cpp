// openTIT - Entity classes built from a definition's collision object (see PropEntities.h).
#include "sly/entity/PropEntities.h"
#include "ape/sys/ApeFrameClock.h"
#include "agl/AglResources.h"
#include <cstring>
#include "sly/gameplay/MinigameClasses.h"
#include "agl/gpu/GpuTypes.h"
#include "agl/AglTexture.h"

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
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/AudioVoices.h"
#include "sly/game/GameScripts.h"
#include "sly/components/ComponentHooks.h"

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
    if (templateBody)
        ReleaseCollisionShape(templateBody);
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
    if (templateBody)
        ReleaseCollisionShape(templateBody);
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
    if (templateBody)
        ReleaseCollisionShape(templateBody);
}

// @func 0x0017CC7C SystemCrackerShipDef::~SystemCrackerShipDef
// @func 0x0017CCDC SystemCrackerShipDef::~SystemCrackerShipDef (deleting)
SystemCrackerShipDef::~SystemCrackerShipDef()
{
    if (templateBody)
        ReleaseCollisionShape(templateBody);
}

// @func 0x0018EDB4 SystemCrackerDroneDef::~SystemCrackerDroneDef
// @func 0x0018EEA0 SystemCrackerDroneDef::~SystemCrackerDroneDef (deleting)
SystemCrackerDroneDef::~SystemCrackerDroneDef()
{
    while (entries.Count() != 0) {
        delete entries[entries.Count() - 1];
        entries.RemoveAtSwap(entries.Count() - 1);
    }
    if (templateBody)
        ReleaseCollisionShape(templateBody);
}

// @func 0x001F8F8C ItemDef::~ItemDef
// @func 0x001F8FEC ItemDef::~ItemDef (deleting)
ItemDef::~ItemDef()
{
    if (templateBody)
        ReleaseCollisionShape(templateBody);
}

// @func 0x001FC6CC ItemBase::InteractionNeeds
uint32_t ItemBase::InteractionNeeds(int kind, Entity* /*other*/)
{
    return Def()->targetingFlags[kind];
}

// @func 0x001B3AAC PushBlockDef::~PushBlockDef
// @func 0x001B3B34 PushBlockDef::~PushBlockDef (deleting)
PushBlockDef::~PushBlockDef()
{
    if (templateBody)
        ReleaseCollisionShape(templateBody);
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
    elem->GetHash(ape::NameHash("linkDef"), &field_4C, defaults.field_4C);
    elem->GetInt(ape::NameHash("numLinks"), &linkCount, defaults.linkCount);
    elem->GetFloat(ape::NameHash("LinkMass"), &field_54, defaults.field_54);
    elem->GetFloat(ape::NameHash("damping"), &field_58, defaults.field_58);
    elem->GetFloat(ape::NameHash("TimeoutBreak"), &field_5C, defaults.field_5C);
    elem->GetFloat(ape::NameHash("TimeoutDelay"), &field_60, defaults.field_60);
    elem->GetFloat(ape::NameHash("RespawnSpeed"), &field_64, defaults.field_64);
    elem->GetHash(ape::NameHash("FXBreak"), &field_68, defaults.field_68);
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
    constexpr uint32_t kObjectTag_Entity = ape::NameHash("pEntity");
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

namespace {

// One simulated point of the chain: the end of a link.
struct ChainNode {
    ape::Vec3 prev;        // position before this step's integration
    ape::Vec3 pos;         // end of the link
    ape::Vec3 vel;
    ape::Vec3 dir;         // from the link's start towards its end
    float mass;
};
constexpr uint32_t kChainHeavyRider = 0x80000000u;   // a rider that never breaks the chain
constexpr uint64_t kClass_ChainHeavy = 0x2000;       // NOTE: the rider's class bit read for it
constexpr float kChainRiderMass = 100.0f;
constexpr int kChainRideState = 3;                   // character layer 0: attached to a spline

} // namespace

// @func 0x001A8678 ChainEntity::Update
// The chain is a string of point masses (the link ends) hanging from the
// entity's position, solved by position-based dynamics:
//  * riders: every local player attached to the chain's spline adds 100 to
//    the mass of the link it hangs at (shared with the next link by the
//    fraction); a hanging character starts the break timer of the link two
//    above (definition +0x9C) unless its class bit 0x2000 is set;
//  * breaking: when a break timer runs out (and Entity.Chain.DisableBreak
//    is off) the links from there on run the definition's script and
//    disappear, riders below fall off, the chain shortens and starts its
//    regrow delay (sound 3 at the break). While the timer runs the link
//    above wobbles (WobbleFreq/WobbleMag, growing as the time runs out);
//  * regrowing: after the delay, links slide back out of the anchor one at
//    a time at the definition's speed (the existing ones move down), with
//    sound 4 playing at the chain's end until the chain is whole;
//  * solving: SolverItersOuter sub steps of damped integration under the
//    world gravity (scaled by GravityScalar) followed by SolverItersInner
//    passes of distance constraints between neighbours (weighted by mass;
//    the first point is held at linkLength from the anchor), then the
//    velocities are taken from the moved points.
// The spline gets the new points (handles SplineHandleLen of a link along
// the link directions) and the link objects follow it.
bool ChainEntity::Update(float dt)
{
    constexpr float kEpsilon = 1e-5f;
    if (dt < kEpsilon || !spline)
        return true;
    const auto* chainDef = static_cast<const ChainDef*>(def);
    SlyGame* game = g_game;
    const int players = game->localPlayerCount;

    // -- riders ---------------------------------------------------------------
    uint32_t riders[16] = {};
    float riderAlong[4] = {-1.0f, -1.0f, -1.0f, -1.0f};   // in links, -1: not on this chain
    for (int p = 0; p < players && p < 4; ++p) {
        Entity* entity = game->Player(p).character;
        if (!entity || !entity->HasTypeBit(3) || entity->GetState(0) != kChainRideState)
            continue;
        auto* character = static_cast<Character*>(entity);
        float t = 0.0f;
        if (character->AttachedSpline(&t, nullptr, nullptr) != field_76C)
            continue;
        const float along = t * float(pushLinkCount);
        riderAlong[p] = along;
        // The hands hold the link two above the rider's position.
        const int link = std::clamp(int(along) - 2, 0, int(pushLinkCount) - 1);
        riders[link] |= 1u << p;
        if (character->classBits & kClass_ChainHeavy)
            riders[link] |= kChainHeavyRider;
        else if (links[link].breakTimer == 0.0f)
            links[link].breakTimer = chainDef->field_9C;
    }

    // -- regrowing ------------------------------------------------------------
    retractTimer = std::max(retractTimer - dt, 0.0f);
    if (retractTimer == 0.0f) {
        extension = std::max(extension - chainDef->field_A4 * dt, 0.0f);
        if (extension == 0.0f) {
            if (pushLinkCount < linkCount) {
                // Every link moves down one place; a new one starts inside the anchor.
                for (int i = pushLinkCount; i > 0; --i) {
                    links[i].frame = links[i - 1].frame;
                    links[i].push = links[i - 1].push;
                    links[i].breakTimer = links[i - 1].breakTimer;
                }
                links[pushLinkCount].object->SetVisible(true, false);
                ape::Matrix34 frame;
                const ape::Vec3 top{transform.translation.x, transform.translation.y + linkLength,
                                    transform.translation.z, 0.0f};
                ape::Matrix34FromRotationTranslation(frame, ape::world::kWorldIdentity, top);
                links[0].frame = frame;
                links[0].push = {};
                links[0].breakTimer = 0.0f;
                SetLinkCount(pushLinkCount, pushLinkCount + 1u);
                extension = linkLength;
                ++pushLinkCount;
                if (growVoice == 0)
                    growVoice = PlaySound(chainDef->sounds[4], 0, 0, false, false, 0, 0);
            } else if (growVoice != 0) {
                audio::StopVoice(growVoice, true);
                growVoice = 0;
            }
        }
        if (growVoice != 0) {
            audio::SoundParams params;
            const ape::Vec3& at = links[std::min<int>(pushLinkCount, kMaxLinks - 1)].frame.translation;
            params.position[0] = at.x;
            params.position[1] = at.y;
            params.position[2] = at.z;
            params.flags |= 8;
            audio::UpdateVoiceParams(growVoice, &params);
            audio::SetRequestBusA(params, nullptr);
            audio::SetRequestBusB(params, nullptr);
        }
    }

    // -- breaking -------------------------------------------------------------
    for (uint32_t i = 0; i < pushLinkCount; ++i) {
        Link& link = links[i];
        if (link.breakTimer <= 0.0f || (riders[i] & kChainHeavyRider) || objects::g_chainDisableBreak.Get())
            continue;
        if (link.breakTimer > dt) {
            // Still holding: the link above wobbles more and more.
            link.breakTimer -= dt;
            const float left = 1.0f - link.breakTimer / chainDef->field_9C;
            const float magnitude = left * objects::g_chainWobbleMag.Get() * left;
            constexpr float kTwoPi = 6.2831853f;
            const float x = std::cos(link.breakTimer * objects::g_chainWobbleFreq.At(0) * kTwoPi);
            const float z = std::sin(link.breakTimer * objects::g_chainWobbleFreq.At(1) * kTwoPi);
            ape::Vec3& start = links[i == 0 ? 0 : i - 1].frame.translation;
            start.x += magnitude * x;
            start.z += magnitude * z;
            continue;
        }
        // The chain breaks here.
        for (uint32_t k = i; k < pushLinkCount; ++k) {
            StartObjectScript(chainDef->field_A8, components::WorldObjectScriptRef(links[k].object), 0, true);
            links[k].object->SetVisible(false, false);
            links[k].breakTimer = 0.0f;
        }
        for (int p = 0; p < players && p < 4; ++p) {
            if (riderAlong[p] < float(i))
                continue;
            Entity* entity = game->Player(p).character;
            if (entity && entity->HasTypeBit(3))
                static_cast<Character*>(entity)->FallFromChain();
        }
        SetLinkCount(pushLinkCount, i);
        pushLinkCount = uint16_t(i);
        retractTimer = chainDef->field_A0;
        PlayEntitySound(chainDef->sounds[3], &links[i].frame.translation, nullptr);
        break;
    }

    // -- simulation -----------------------------------------------------------
    const uint32_t count = pushLinkCount;
    ChainNode nodes[kMaxLinks + 1] = {};
    const float linkMass = chainDef->field_94 >= 0.0f ? chainDef->field_94 : objects::g_chainLinkMass.Get();
    for (uint32_t i = 0; i < linkCount; ++i) {
        const ape::Matrix34& f = links[i].frame;
        nodes[i].pos = {f.translation.x - f.yAxis.x * linkLength, f.translation.y - f.yAxis.y * linkLength,
                        f.translation.z - f.yAxis.z * linkLength, 0.0f};
        nodes[i].vel = links[i].push;
        nodes[i].dir = {-f.yAxis.x, -f.yAxis.y, -f.yAxis.z, 0.0f};
        nodes[i].mass = linkMass;
    }
    for (int p = 0; p < players && p < 4; ++p) {
        if (riderAlong[p] < 0.0f)
            continue;
        const int link = int(riderAlong[p]);
        const float share = riderAlong[p] - float(link);
        nodes[link].mass += (1.0f - share) * kChainRiderMass;
        if (uint32_t(link) < uint32_t(linkCount) - 1u)
            nodes[link + 1].mass += share * kChainRiderMass;
    }

    const int outer = objects::g_chainSolverItersOuter.Get();
    const int inner = objects::g_chainSolverItersInner.Get();
    const float h = dt / float(outer);
    const float invH = 1.0f / h;
    const float damping = chainDef->field_98 >= 0.0f ? chainDef->field_98 : objects::g_chainDamping.Get();
    const float keep = 1.0f + std::max(-damping * h, -1.0f);
    ape::Vec3 gravity = components::PhysicsWorldGravity();
    const float gScale = objects::g_chainGravityScalar.Get() * h;
    const ape::Vec3 dv{gravity.x * gScale, gravity.y * gScale, gravity.z * gScale, 0.0f};
    const ape::Vec3 anchor{transform.translation.x, transform.translation.y + extension, transform.translation.z, 0.0f};

    for (int step = 0; step < outer; ++step) {
        for (uint32_t k = 0; k < count; ++k) {
            ChainNode& n = nodes[k];
            n.vel = {n.vel.x * keep + dv.x, n.vel.y * keep + dv.y, n.vel.z * keep + dv.z, 0.0f};
            n.prev = n.pos;
            n.pos = {n.pos.x + n.vel.x * h, n.pos.y + n.vel.y * h, n.pos.z + n.vel.z * h, 0.0f};
        }
        for (int pass = 0; pass < inner; ++pass) {
            ape::Vec3 from = anchor;
            for (uint32_t k = 0; k < count; ++k) {
                ChainNode& n = nodes[k];
                const ape::Vec3 d{n.pos.x - from.x, n.pos.y - from.y, n.pos.z - from.z, 0.0f};
                const float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
                if (len >= kEpsilon) {
                    // NOTE: the console divides by sqrt(len), not len, so the
                    // direction is only a unit vector for links of length 1.
                    const float s = 1.0f / std::sqrt(len);
                    n.dir = {d.x * s, d.y * s, d.z * s, 0.0f};
                }
                const float stretch = linkLength - len;
                const ape::Vec3 c{n.dir.x * stretch, n.dir.y * stretch, n.dir.z * stretch, 0.0f};
                if (k == 0) {
                    n.pos = {n.pos.x + c.x, n.pos.y + c.y, n.pos.z + c.z, 0.0f};
                } else {
                    ChainNode& m = nodes[k - 1];
                    const float w = n.mass / (m.mass + n.mass);
                    m.pos = {m.pos.x - c.x * w, m.pos.y - c.y * w, m.pos.z - c.z * w, 0.0f};
                    const float u = 1.0f - w;
                    n.pos = {n.pos.x + c.x * u, n.pos.y + c.y * u, n.pos.z + c.z * u, 0.0f};
                }
                from = n.pos;
            }
        }
        for (uint32_t k = 0; k < count; ++k) {
            ChainNode& n = nodes[k];
            n.vel = {(n.pos.x - n.prev.x) * invH, (n.pos.y - n.prev.y) * invH, (n.pos.z - n.prev.z) * invH, 0.0f};
        }
    }

    // -- spline and links -----------------------------------------------------
    const float handle = objects::g_chainSplineHandleLen.Get() * linkLength;
    ape::SplinePoint* points = spline->m_spline.GetPoints();
    points[0].position = anchor;
    points[0].outTangent = {nodes[0].dir.x * handle, nodes[0].dir.y * handle, nodes[0].dir.z * handle, 0.0f};
    for (uint32_t k = 0; k < count; ++k) {
        ape::SplinePoint& point = points[k + 1];
        point.position = nodes[k].pos;
        point.inTangent = {-nodes[k].dir.x * handle, -nodes[k].dir.y * handle, -nodes[k].dir.z * handle, 0.0f};
        if (k + 1 < count)
            point.outTangent = {nodes[k + 1].dir.x * handle, nodes[k + 1].dir.y * handle,
                                nodes[k + 1].dir.z * handle, 0.0f};
        else
            point.outTangent = {};
        links[k].push = nodes[k].vel;
    }
    PlaceLinksOnSpline();
    return true;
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

// @func 0x00191E54 SystemCrackerDrone::~SystemCrackerDrone
// @func 0x00191FEC SystemCrackerDrone::~SystemCrackerDrone (deleting)
// @func 0x00192034 SystemCrackerDrone::~SystemCrackerDrone (deleting thunk, +0x180)
// @func 0x00192080 SystemCrackerDrone::~SystemCrackerDrone (deleting thunk, +0x17C)
// @func 0x001920CC SystemCrackerDrone::~SystemCrackerDrone (thunk, +0x180)
// @func 0x001920F4 SystemCrackerDrone::~SystemCrackerDrone (thunk, +0x17C)
SystemCrackerDrone::~SystemCrackerDrone()
{
    UnregisterEntity(kList_B, this);
    if (MinigameFlag30()) {
        if (parent && parent->IsAlive()) {
            SystemCrackerDrone* oldParent = parent;
            parent = nullptr;
            oldParent->DetachChild(this);
        }
        for (SystemCrackerDrone* child : children) {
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

agl::AglMaterial* SystemCrackerShip::s_sharedObjects[SystemCrackerShip::kSharedObjects] = {};
float SystemCrackerShip::s_trailClock = 0.0f;

namespace {
// Script message sent when a held entity is let go. NOTE: names unknown.
constexpr uint32_t kMsgKey_Dropped = ape::NameHash("SystemCracker");
constexpr uint32_t kMsg_Dropped = ape::NameHash("OnKeyDropped");
} // namespace

namespace {
// Listener groups every figure joins. NOTE: names unknown.
constexpr uint32_t kListenerGroup_FigureDropped = ape::NameHash("SystemCracker");
constexpr uint32_t kListenerGroup_Targets = ape::NameHash("SystemCrackerLevelFinish");
constexpr uint32_t kListenerGroup_ABB250AE = 0xABB250AEu;
// Textures of the path ribbon's four pulse frames and of the captured area.
constexpr uint32_t kTex_PathPulse[4] = {ape::NameHash("SpeederTrailAA_C.tga"), ape::NameHash("SpeederTrailAB_C.tga"), ape::NameHash("SpeederTrailAC_C.tga"), ape::NameHash("SpeederTrailAD_C.tga")};
constexpr uint32_t kTex_CapturedArea = ape::NameHash("SC_GridTrap.tga");
constexpr uint32_t kBeamCloneFlags = 5;

// An alpha blended, double sided sprite material drawn with a strict depth test.
agl::AglMaterial* MakeFigureMaterial(agl::AglTexture* texture)
{
    if (!texture)
        return nullptr;
    agl::AglMaterial* material = agl::CreateSpriteMaterial(texture);
    material->SetBlendMode(agl::AglMaterial::kBlend_Alpha);
    material->cullFrontFace = 0;
    material->depthFunc = agl::gpu::CompareFunc::Less;
    material->depthTest = true;
    return material;
}
} // namespace

// @func 0x0017DD90 SystemCrackerShip::SystemCrackerShip
SystemCrackerShip::SystemCrackerShip(const objects::SystemCrackerShipInstanceDesc& desc) : RigidBodyEntity(desc)
{
    collisionGroup = desc.field_120;
    for (FollowPoint* point : {&followPoints[0], &followPoints[1], &followPoints[2], &followPoints[3],
                               &followPoints[4], &followTail}) {
        point->stiffness = 0.0f;
        point->damping = 0.0f;
        point->mass = 0.0f;
    }
    aimFrame = ape::world::kWorldIdentity;
    std::memcpy(flashFade, ape::world::g_defaultObjectColor, sizeof(flashFade));
    gunObj = desc.gunObj;

    // The definition's tuning replaces the description's.
    const SystemCrackerShipDef* figureDef = Def();
    bodyGravityFactor = figureDef->field_EC;
    moveForce = figureDef->field_F0;
    moveDamping = figureDef->field_F4;
    brakeDamping = figureDef->field_F8;
    turnDamping = figureDef->field_FC;
    turnStiffness = figureDef->field_100;
    modelName = figureDef->field_114;
    drawMode = figureDef->field_118;
    beamGeometry = figureDef->field_104;
    beamLength = figureDef->field_108;
    beamOnGround = figureDef->field_10C;
    held = nullptr;

    if (figureDef->templateBody) {
        const char* name = object ? object->GetName() : "<unknown>";
        rigidBody = RigidBodyClone(figureDef->templateBody, name);
        RigidBodySetTransform(rigidBody, desc.transform);
        const uint8_t motion = RigidBodyMotionType(rigidBody);
        if (motion != kMotionType_Fixed && motion != kMotionType_Keyframed) {
            RigidBodySetLinearVelocity(rigidBody, desc.settings.velocity);
            RigidBodySetAngularVelocity(rigidBody, desc.settings.rotation);
        }
        RigidBodySetProperty(rigidBody, kBodyOwnerTypeKey, kBodyOwner_Entity);
        RigidBodySetProperty(rigidBody, kBodyOwnerPtrKey, reinterpret_cast<uintptr_t>(this));
        RigidBodyAddContactListener(rigidBody, static_cast<EntityInterface17C*>(this));
        RigidBodyAddEntityListener(rigidBody, static_cast<EntityInterface180*>(this));
        RigidBodySetMotionType(rigidBody, 1);   // always dynamic
        // Slot 72 hands back half the diagonal of the shape's bounds.
        ape::Aabb bounds;
        HavokShapeLocalAabb(RigidBodyShape(rigidBody), bounds);
        const float dx = bounds.max.x - bounds.min.x, dy = bounds.max.y - bounds.min.y, dz = bounds.max.z - bounds.min.z;
        const float radius = std::sqrt(dx * dx + dy * dy + dz * dz) * 0.5f;
        field_1A0 = {radius, radius, radius, 0.0f};
    }
    // NOTE: the console copies the description word +0xC8 into the pointer.
    refusedPartner = desc.user;
    SetTargetState(0);

    // The model: the child of the object whose model is the definition's.
    if (object) {
        for (ape::world::ApeObj* child = object->GetFirstChild(); child; child = child->GetNextSibling()) {
            if (child->GetDef() && child->GetDef()->GetAnimHash() == figureDef->field_110) {
                model = child;
                break;
            }
        }
    }
    // The aim beam: a hidden copy of the named geometry.
    if (beamGeometry && !object_530) {
        if (ape::world::ApeObj* geometry = ape::world::FindGeomInstance(beamGeometry)) {
            object_530 = geometry->Clone(kBeamCloneFlags);
            if (object_530)
                object_530->SetVisible(false, true);
            beamShowTime = 1.0f;
        }
    }

    // The first figure makes the shared materials; every figure counts them.
    if (!s_sharedObjects[0]) {
        s_sharedObjects[5] = MakeFigureMaterial(agl::GetDefaultTexture(agl::kAglTex_White2));
        for (int i = 0; i < 4; ++i)
            s_sharedObjects[i] = MakeFigureMaterial(agl::FindTexture(kTex_PathPulse[i]));
        s_sharedObjects[4] = MakeFigureMaterial(agl::FindTexture(kTex_CapturedArea));
    } else {
        for (agl::AglMaterial* material : s_sharedObjects) {
            if (material)
                material->AddRef();
        }
    }

    EntityJoinListenerGroup(this, kListenerGroup_FigureDropped, true);
    EntityJoinListenerGroup(this, kListenerGroup_Targets, true);
    EntityJoinListenerGroup(this, kListenerGroup_ABB250AE, true);

    // A figure of a model that left the System Cracker alive comes back
    // with the health it had.
    auto* cracker = dynamic_cast<gameplay::SystemCrackerGame*>(g_game ? g_game->minigame : nullptr);
    if (cracker) {
        comboScore = int32_t(cracker->field_64);
        if (object && object->GetDef()) {
            const float remembered = cracker->RememberedFigure(object->GetDef()->GetAnimHash());
            if (remembered != 0.0f) {
                const float restored = std::min(remembered, maxHealth);
                if (restored > 0.0f)
                    health = restored;
            }
        }
    }
}

// @func 0x0017ED58 SystemCrackerShipDef::Spawn
Entity* SystemCrackerShipDef::Spawn(EntityPlacement* placement)
{
    const ape::Vec3 zero{0.0f, 0.0f, 0.0f, 0.0f};
    objects::SystemCrackerShipInstanceDesc desc(InstanceName(placement), this, nullptr, ape::world::kWorldIdentity,
                                          ape::world::kWorldUnitScale, zero, zero, 1.0f, 0.0f, 0.5f, 0.5f, 0.0f,
                                          0.0f, 0, 0.0f, false, 0, 0, false, 0, 0, true, false, false, 0, 0xFF);
    placement->FillInstanceDesc(desc);
    auto* figure = new SystemCrackerShip(desc);
    figure->OnSpawn();
    return figure;
}

// @func 0x00184280 SystemCrackerShip::~SystemCrackerShip
// @func 0x00184700 SystemCrackerShip::~SystemCrackerShip (deleting)
// @func 0x00184748 SystemCrackerShip::~SystemCrackerShip (deleting thunk, +0x180)
// @func 0x00184794 SystemCrackerShip::~SystemCrackerShip (deleting thunk, +0x17C)
// @func 0x001847E0 SystemCrackerShip::~SystemCrackerShip (thunk, +0x180)
// @func 0x00184808 SystemCrackerShip::~SystemCrackerShip (thunk, +0x17C)
SystemCrackerShip::~SystemCrackerShip()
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
        last = s_sharedObjects[0]->refCount == 1;
        s_sharedObjects[0]->Release();
    }
    for (int i = 1; i < kSharedObjects; ++i) {
        if (s_sharedObjects[i])
            s_sharedObjects[i]->Release();
    }
    if (last) {
        for (agl::AglMaterial*& shared : s_sharedObjects)
            shared = nullptr;
    }

    if (object_530)
        object_530->Release();
    if (animScript524)
        AttachAnimScript(static_cast<ape::ApeAnimScriptInstance*>(animScript524));
}

// @func 0x0019324C SystemCrackerDrone::InteractionOffer
uint32_t SystemCrackerDrone::InteractionOffer(int kind, Entity* /*other*/)
{
    return Def()->targetingFlags[kind];
}

// @func 0x00193234 SystemCrackerDrone::InteractionNeeds
uint32_t SystemCrackerDrone::InteractionNeeds(int kind, Entity* /*other*/)
{
    return Def()->targetingFlags[kind];
}

// @func 0x00196768 SystemCrackerDrone::Interface17CSlot5
// @func 0x0019676C SystemCrackerDrone::Interface17CSlot5 (thunk, +0x17C)
void SystemCrackerDrone::Interface17CSlot5(const void* event) { (void)event; }

// @func 0x001962F0 SystemCrackerDrone::OnSpawn
void SystemCrackerDrone::OnSpawn()
{
    Entity::OnSpawn();
    SpawnStackLevel(0);
}

void SystemCrackerDrone::SpawnStackLevel(int32_t level)
{
    for (TargetStackInfo* info : Def()->entries) {
        if (info->stage != level)
            continue;
        EntityPlacement placement;
        placement.bits84 = (placement.bits84 & ~0x60000000u) | 0x80000000u | (0xFFu << 21);
        ape::world::ApeObj* holderObject = FindObjectByModel(object, info->part);
        if (!holderObject)
            holderObject = object;
        object->UpdateWorld(false, true);
        placement.transform = holderObject->GetWorld();
        std::snprintf(placement.name, sizeof(placement.name), "%s", info->name);
        auto* child = static_cast<SystemCrackerDrone*>(SpawnEntity(info->entity, placement));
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

// @func 0x00191128 SystemCrackerDrone::PlaceOnStack
void SystemCrackerDrone::PlaceOnStack()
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
        const float ease = ape::EasePerFrame(0.04f);
        field_1D0 = { field_1D0.x + (up.x - field_1D0.x) * ease,
                      field_1D0.y + (up.y - field_1D0.y) * ease,
                      field_1D0.z + (up.z - field_1D0.z) * ease, 0.0f };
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

// @func 0x00191944 SystemCrackerDrone::DetachChild
void SystemCrackerDrone::DetachChild(SystemCrackerDrone* child)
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
