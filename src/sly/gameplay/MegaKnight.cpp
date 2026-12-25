// openTIT - Mega knight boss entity (0x0030C018-0x0031158C).
#include "sly/gameplay/MegaKnight.h"
#include "ape/sys/ApeFrameClock.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/game/GameMessages.h"
#include "sly/tuning/TargetRangeTuning.h"
#include "sly/objects/EntityPlacements.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/math/ApeBounds.h"
#include "ape/world/ApeObj.h"
#include "ape/core/ApeString.h"
#include "sly/entity/EntityDef.h"
#include "ape/world/ApeRegions.h"
#include "ape/world/ApeSkeleton.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/camera/CameraModes.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/GameEvent.h"
#include "sly/game/GameScripts.h"
#include "sly/game/hud/HudManager.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/game/SpawnManager.h"
#include "sly/levels/LevelServices.h"
#include "sly/gameplay/GameplayWorld.h"
#include "sly/gameplay/MegaKnightHooks.h"
#include "sly/components/RadarComponent.h"
#include "sly/entity/PhysicalEntity.h"
#include "ape/world/ApeBase.h"
#include "sly/tuning/MegaKnightDragonTuning.h"

#include "sly/entity/EntityHooks.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/Character.h"
#include "sly/components/AnimComponent.h"
#include "sly/game/goals/JobManager.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sly::levels::ai {
// Signed angle about the up axis (0x00016680, sly/levels/ai/AIController.h).
float SignedAngle(const ape::Vec3& from, const ape::Vec3& to);
// Physics body helpers of sly/levels/ai/AIHooks.h.
ape::Vec3 BodyVelocity(sly::entity::EntityComponent* body);
void BodySetVelocity(sly::entity::EntityComponent* body, const ape::Vec3& velocity, float dt);
void BodySetRequestFlags(sly::entity::EntityComponent* body, uint32_t bits);
void CharacterMarkAIJump(sly::entity::Entity* character);
}

namespace sly {
namespace gameplay {

namespace {
const ape::Vec3 kMKUp = {0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60
} // namespace

// ===========================================================================
// Object pairs

void MegaKnightObjectPair::Apply(int index, bool on)
{
    if (on == shown[index])
        return;
    shown[index] = on;
    if (entity::Entity* object = objects[index]) {
        object->SetVisible(on, true, true, true);
        object->SetFlag80(!on, -1);
    }
}

// @func 0x0030C018 MegaKnightObjectPair::SetShown
void MegaKnightObjectPair::SetShown(bool on)
{
    Apply(1, on);
    Apply(0, on);
}

// @func 0x0030C14C MegaKnightObjectPair::Show
void MegaKnightObjectPair::Show(bool on, bool first)
{
    if (!on) {
        SetShown(false);
        return;
    }
    Apply(first ? 0 : 1, true);
}


// ===========================================================================
// Floor ripple

// @func 0x0030419C MegaKnightFloorRipple::Init
void MegaKnightFloorRipple::Init(MegaKnight* owner, uint32_t entityName)
{
    boss = owner;
    if (entity::Entity* found = entity::FindEntity(entityName))
        entity = (found->typeBits[0] & 0x4u) ? found : nullptr;
    if (!entity || !entity->object)
        return;
    for (ape::world::ApeObj* ring = entity->object->GetFirstChild(); ring; ring = ring->GetNextSibling())
        rings.PushBack(ring);
}

// @func 0x0030C5C8 MegaKnightFloorRipple::HeightAt
// The rings are sorted outwards: the first one within 1.5 units of the
// target's distance from the centre decides.
float MegaKnightFloorRipple::HeightAt(const entity::Entity* target) const
{
    if (!target)
        return 0.0f;
    const ape::Vec3& p = target->transform.translation;
    if (p.x == 0.0f && p.y == 0.0f && p.z == 0.0f)
        return 0.0f;
    const float radius = std::sqrt(p.x * p.x + p.z * p.z);
    for (uint32_t i = 0; i < rings.Count(); ++i) {
        const ape::Vec3& r = rings[i]->GetWorld().translation;
        const float ringRadius = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z);
        if (std::fabs(ringRadius - radius) <= 1.5f)
            return r.y < p.y ? 0.0f : r.y;
        if (radius < ringRadius)
            return 0.0f;
    }
    return 0.0f;
}

// @func 0x0030C6F8 MegaKnightFloorRipple::Update
void MegaKnightFloorRipple::Update(float dt)
{
    static const ape::Vec3 kUp = {0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60
    if (!boss || !entity)
        return;
    cooldown -= dt;
    if (cooldown < 0.0f)
        cooldown = 0.0f;

    ape::ApeTArray<entity::Entity*>& spawned = boss->spawned;
    for (int i = 0; i < int(spawned.Count()); ++i) {
        entity::Entity* e = spawned[uint32_t(i)];
        if (HeightAt(e) <= 0.0f)
            continue;
        e->Release(false);
        const float push = g_megaKnightFloorRippleImpulseStr.Get();
        if (e && (e->typeBits[0] & 0x20u))
            MKRippleKnock(e, {kUp.x * push, kUp.y * push, kUp.z * push, 0.0f});
        auto* scripted = (e->typeBits[0] & 0x2u) ? static_cast<entity::ScriptedEntity*>(e) : nullptr;
        scripted->Damage(scripted->maxHealth, nullptr, 0);
        spawned.RemoveAtSwap(uint32_t(i));
        --i;
    }

    entity::Entity* player = MKPlayerCharacter();
    const float height = HeightAt(player);
    if (height <= 0.0f || cooldown != 0.0f)
        return;
    float t = height / g_megaKnightFloorRippleMaxHeight.Get();
    if (1.0f - t < 0.0f)
        t = 1.0f;
    if (t < 0.0f)
        t = 0.0f;
    const float impulse = g_megaKnightFloorRippleImpulseStr.Get() * t;
    if (player && player->IsAlive() && !static_cast<entity::ScriptedEntity*>(player)->IsDead() &&
        g_megaKnightFloorRippleDamageEnabled.Get()) {
        boss->HurtPlayer(boss, 0, g_megaKnightFloorRippleDamage.Get(), dt, kUp, impulse);
        cooldown = g_megaKnightFloorRippleHitCooldown.Get();
    }
}

// ===========================================================================
// Camera controller

// @func 0x00305828 MegaKnightCamera::MegaKnightCamera
MegaKnightCamera::MegaKnightCamera(MegaKnight* owner, entity::GameCamera* camera,
                                   const MegaKnightCameraDef* defaultDef)
    : boss(owner), gameCamera(camera), defaultCamera(defaultDef)
{
    hitFraction.Set(1.0f, 1.0f, g_megaKnightCameraHitFractionSpeed.Get());
    SetCamera(0.0f, nullptr, true);
    auto* fixed = new camera::FixedCameraMode(camera);
    fixed->transform = camera->transform;
    fixed->fov = camera->fov;
    fixed->dofEnabled = false;
    fixed->dofIterations = 1;
    mode = fixed;
}

MegaKnightCamera::~MegaKnightCamera()
{
    if (mode) {
        MKCameraRemoveMode(gameCamera, mode);
        delete mode;
        mode = nullptr;
    }
}

// @func 0x003055E8 MegaKnightCamera::SetCamera
void MegaKnightCamera::SetCamera(float ease, const MegaKnightCameraDef* def, bool immediate)
{
    if (!def)
        def = defaultCamera;
    if (ease < 0.0f)
        ease = 0.0f;
    if (def) {
        std::strncpy(cameraName, def->nameText, sizeof(cameraName) - 1);
        cameraName[sizeof(cameraName) - 1] = '\0';
        const float targets[4] = {def->values[0], def->values[1], def->values[2], 0.0f};
        for (int i = 0; i < 4; ++i) {
            FloatTween& t = blends[i];
            if (!immediate && ease != 0.0f) {
                t.from = t.value;
                t.to = targets[i];
                t.elapsed = 0.0f;
                t.SetDuration(ease);
            } else {
                // Value 3 starts at the camera's fourth value and decays.
                t.from = i == 3 ? def->values[3] : targets[i];
                t.to = targets[i];
                t.elapsed = 0.0f;
                t.SetDuration(0.0f);
            }
            t.easing = kEase_Cosine;
        }
    } else {
        cameraName[0] = '\0';
    }
    Update(0.0f);
}

// @func 0x00304FD0 MegaKnightCamera::Update
// Advances the four framing blends and places the fixed camera: it sits
// blends[0] back from the tracking anchor (raised by blends[1]) on the line
// to the point blends[3] ahead of the boss (raised by blends[2]), pulled in
// to the first level geometry of collision layer 1 in between, never lower
// than Camera.MinHeight, and looks at that point.
void MegaKnightCamera::Update(float dt)
{
    constexpr uint32_t kCameraRayFilter = 0x10;
    constexpr uint32_t kCameraBlockLayer = 1;
    if (!mode)
        return;
    for (FloatTween& t : blends)
        t.Update(dt);

    const MegaKnightTracking& tracking = boss->tracking;
    const ape::Vec3& forward = boss->transform.zAxis;
    const float inv = 1.0f / std::sqrt(forward.x * forward.x + forward.y * forward.y + forward.z * forward.z);
    const float ahead = blends[3].value;
    const ape::Vec3& bossPos = boss->transform.translation;
    const ape::Vec3 lookAt{bossPos.x + forward.x * inv * ahead, bossPos.y + forward.y * inv * ahead + blends[2].value,
                           bossPos.z + forward.z * inv * ahead, 0.0f};
    const ape::Vec3 anchor{tracking.anchor.x, tracking.anchor.y + blends[1].value, tracking.anchor.z, 0.0f};

    ape::Vec3 toLook{lookAt.x - anchor.x, lookAt.y - anchor.y, lookAt.z - anchor.z, 0.0f};
    float len = std::sqrt(toLook.x * toLook.x + toLook.y * toLook.y + toLook.z * toLook.z);
    const float back = blends[0].value;
    ape::Vec3 eye{anchor.x - toLook.x / len * back, anchor.y - toLook.y / len * back,
                  anchor.z - toLook.z / len * back, 0.0f};

    // Pulled in to the first level geometry (no owning entity) on layer 1.
    physics::RayHit hits[8];
    const int count = physics::CastRayAll(anchor, eye, hits, 8, kCameraRayFilter);
    float fraction = 1.0f;
    for (int i = 0; i < count; ++i) {
        if (hits[i].entity)
            continue;
        if (hits[i].collisionLayer == kCameraBlockLayer)
            fraction = hits[i].fraction;
        break;
    }
    if (fraction != 1.0f)
        eye = {anchor.x + (eye.x - anchor.x) * fraction, anchor.y + (eye.y - anchor.y) * fraction,
               anchor.z + (eye.z - anchor.z) * fraction, 0.0f};
    eye.y = std::max(eye.y, g_megaKnightCameraMinHeight.Get());

    // Looking from the eye at the point ahead of the boss.
    ape::Vec3 z{lookAt.x - eye.x, lookAt.y - eye.y, lookAt.z - eye.z, 0.0f};
    len = std::sqrt(z.x * z.x + z.y * z.y + z.z * z.z);
    z = {z.x / len, z.y / len, z.z / len, 0.0f};
    ape::Matrix34 frame = ape::world::kWorldIdentity;
    frame.zAxis = z;
    frame.xAxis = {kMKUp.y * z.z - kMKUp.z * z.y, kMKUp.z * z.x - kMKUp.x * z.z, kMKUp.x * z.y - kMKUp.y * z.x, 0.0f};
    frame.yAxis = {z.y * frame.xAxis.z - z.z * frame.xAxis.y, z.z * frame.xAxis.x - z.x * frame.xAxis.z,
                   z.x * frame.xAxis.y - z.y * frame.xAxis.x, 0.0f};
    ape::Matrix34NormalizeAxes(frame);
    frame.translation = {eye.x, eye.y, eye.z, 1.0f};
    mode->transform = frame;
}

// ===========================================================================
// Stamp manager

// @func 0x00304D94 MegaKnightStampManager::MegaKnightStampManager
MegaKnightStampManager::MegaKnightStampManager(MegaKnight* owner)
    : boss(owner), landed(0x200), pending(0)
{
    volleyParams.leadDist = g_megaKnightMissileLeadDist.Get();
    entity::EntityDef* def = entity::FindEntityDef(0xD4A3F67Au);
    if (def && (def->classBits & 0x2000))
        stampDef = def;
    def = entity::FindEntityDef(0xB267EAFBu);
    if (def && (def->classBits & 0x2000))
        stampDefB = def;
    effectDef = entity::FindEntityDef(0x8F7C1D39u);
}

MegaKnightStampManager::~MegaKnightStampManager() = default;

// @func 0x0030B4AC MegaKnightStampManager::Clear
void MegaKnightStampManager::Clear()
{
    for (uint32_t i = 0; i < landed.Count(); ++i) {
        MegaKnightStampRecord* stamp = landed[i];
        if (!stamp)
            continue;
        if (entity::Entity* e = stamp->entity) {
            e->Release(false);
            if (e->IsAlive())
                e->Release(true);
            stamp->entity = nullptr;
        }
        if (entity::Entity* e = stamp->effect) {
            e->Release(false);
            e->Release(true);
            stamp->effect = nullptr;
        }
        delete stamp;
    }
    ClearPending();
    landed.Clear();
}

void MegaKnightStampManager::Reset()
{
    volleyTimer = 0.0f;
    volleyShots = 0;
    field_60 = 0;
    Clear();
}


void MegaKnightStampManager::ClearPending()
{
    for (uint32_t i = 0; i < pending.Count(); ++i)
        delete pending[i];
    pending.Clear();
}

bool MegaKnightStampManager::Settled(uint32_t count) const
{
    return volleyShots == 0 && count >= landed.Count() && pending.Count() == 0;
}

// @func 0x0030BE48 MegaKnightStampManager::QueueStamp
void MegaKnightStampManager::QueueStamp(const MegaKnightStampSet* set, float offsetScale, float delayScale,
                                        const MegaKnightMoveParams* params, const ape::Matrix34& transform,
                                        bool scorch)
{
    auto* p = new MegaKnightPendingStamp();
    p->owner = this;
    p->set = set;
    p->transform = transform;
    p->index = 0;
    p->offsetScale = offsetScale <= 0.0f ? 1.0f : offsetScale;
    p->delayScale = delayScale <= 0.0f ? 1.0f : delayScale;
    p->countdown = 0.0f;
    p->params = params;
    p->scorch = scorch;
    pending.PushBack(p);
}

namespace {

constexpr float kMKGroundProbeUp = 25.0f;     // the ground casts start this far above
constexpr float kMKGroundProbeLength = 50.0f;
constexpr uint32_t kMKGroundFilter = 0xD;
constexpr uint32_t kMKScorchDef = ape::NameHash("MechDragonMegaKnight");

uint32_t s_stampSerial = 0;   // console global 0x0106A3FC

// The game's shared random generator (console globals 0x01160008 /
// 0x01164888). NOTE: kept local here; the sequence matches the console's
// step but not its shared state.
uint32_t s_mkRandomSeed = 0x12345678u;
uint32_t MKRandom16()
{
    auto rotl = [](uint32_t v, int n) { return (v << n) | (v >> (32 - n)); };
    const uint32_t step = (rotl(s_mkRandomSeed, 4) + rotl(s_mkRandomSeed, 16)) ^ 0x87654321u;
    s_mkRandomSeed = rotl(step, 16);
    return step & 0xFFFFu;
}
float MKRandomUnit() { return float(MKRandom16()) * (1.0f / 65536.0f); }   // [0, 1)
float MKRandomSigned() { return MKRandomUnit() * 2.0f - 1.0f; }            // [-1, 1)

// Releases a missile or reticle: the record's reference, then (while it is
// still in the world) the entity itself.
void MKReleaseEntity(entity::Entity*& e, bool onlyWhileAlive)
{
    if (!e)
        return;
    e->Release(false);
    if (!onlyWhileAlive || e->IsAlive())
        e->Release(true);
    e = nullptr;
}

} // namespace

// @func 0x0030A900 MegaKnightStampManager::DropStamp
void MegaKnightStampManager::DropStamp(const MegaKnightMoveParams& params, const ape::Vec3& point, bool spreadOut,
                                       bool alternate)
{
    constexpr float kSettled = 1e-5f;
    float x = point.x, z = point.z;

    // Push the point out of the radii of the missiles already on their way,
    // in up to five passes, until a pass moves it no more.
    if (spreadOut) {
        for (int pass = 0; pass < 5; ++pass) {
            const float startX = x, startZ = z;
            for (uint32_t i = 0; i < landed.Count(); ++i) {
                const MegaKnightStampRecord* other = landed[i];
                float dx = x - other->target.x, dz = z - other->target.z;
                float distance;
                if (std::fabs(dx) < kSettled && std::fabs(dz) < kSettled) {
                    // On top of it: leave in a random direction. NOTE: the
                    // console then counts the distance as 1.
                    do {
                        dx = MKRandomSigned();
                        dz = MKRandomSigned();
                    } while (std::fabs(dx) < kSettled && std::fabs(dz) < kSettled);
                    const float inv = 1.0f / std::sqrt(dx * dx + dz * dz);
                    dx *= inv;
                    dz *= inv;
                    distance = 1.0f;
                } else {
                    distance = std::sqrt(dx * dx + dz * dz);
                    dx /= distance;
                    dz /= distance;
                }
                const float minDistance = other->params.field_30 + params.field_30;
                if (distance < minDistance) {
                    x += (minDistance - distance) * dx;
                    z += (minDistance - distance) * dz;
                }
            }
            if (std::fabs(x - startX) < kSettled && std::fabs(z - startZ) < kSettled)
                break;
        }
    }

    // Find the ground under it; it must lie near height 0.
    const float top = playerPosition.y + kMKGroundProbeUp;
    physics::RayHit hit;
    if (!physics::CastRayClosest({x, top, z, 0.0f}, {x, top - kMKGroundProbeLength, z, 0.0f}, kMKGroundFilter, hit))
        return;
    const float groundY = top - hit.fraction * kMKGroundProbeLength;
    if (std::fabs(groundY) > 1.0f)
        return;

    auto* stamp = new MegaKnightStampRecord();
    stamp->boss = boss;
    stamp->launchPoint = {kMKUp.x * 5.0f, kMKUp.y * 5.0f, kMKUp.z * 5.0f, 0.0f};
    // NOTE: the target sits at height 0.5 whatever the ground height.
    stamp->target = {x, 0.5f, z, 0.0f};
    stamp->params = params;
    stamp->missileDef = alternate ? stampDefB : stampDef;
    stamp->reticleDef = effectDef;
    stamp->leaveScorch = alternate;
    stamp->serial = s_stampSerial++;
    stamp->SpawnReticle({x, g_megaKnightMissileReticleHeight.Get(), z, 0.0f});
    stamp->SetState(MegaKnightStampRecord::kFalling);
    stamp->requestedPoint = {point.x, point.y, point.z, 0.0f};
    stamp->field_80 = true;
    entity::Entity* player = MKPlayerCharacter();
    stamp->ownerRenderId = player ? player->GetRenderId() : 0;
    landed.PushBack(stamp);
}

// @func 0x0030B6D8 MegaKnightStampManager::Update
void MegaKnightStampManager::Update(float dt)
{
    constexpr float kFullSpeed = 9.5f;       // average speed that gets the full lead
    constexpr float kVolleyProbeUp = 2.0f;
    constexpr float kVolleyMaxGround = 4.0f;
    MegaKnightTracking& tracking = boss->tracking;

    // The player's velocity on the ground plane, averaged over 16 frames.
    entity::Entity* player = MKPlayerCharacter();
    ape::Vec3 velocity = player ? player->GetVelocity() : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
    velocity.y = 0.0f;
    PushAndAverage(tracking.averageVelocity, tracking.velocities, velocity);
    playerPosition = tracking.field_1C0;

    // Volleys run only while the player is not on an arm.
    if (!tracking.state220.Get() || boss->tracking.onArm[0].Get() || boss->tracking.onArm[1].Get() ||
        boss->tracking.onArm[2].Get())
        volleyShots = 0;

    // Aim ahead of the player along its facing, up to the lead distance at
    // full speed.
    const ape::Vec3& avg = tracking.averageVelocity;
    float speedFraction = 0.0f;
    if (avg.x != 0.0f || avg.y != 0.0f || avg.z != 0.0f)
        speedFraction = std::clamp(std::sqrt(avg.x * avg.x + avg.y * avg.y + avg.z * avg.z) / kFullSpeed, 0.0f, 1.0f);
    ape::Vec3 facing{0.0f, 0.0f, 0.0f, 0.0f};
    if (player) {
        const ape::Vec3& f = player->transform.zAxis;
        const float inv = 1.0f / std::sqrt(f.x * f.x + f.y * f.y + f.z * f.z);
        facing = {f.x * inv, f.y * inv, f.z * inv, 0.0f};
    }
    const float lead = volleyParams.leadDist * speedFraction;
    aimPoint = {playerPosition.x + facing.x * lead, playerPosition.y + facing.y * lead,
                playerPosition.z + facing.z * lead, 0.0f};

    // The volley's next shot, on the ground under the aim point.
    if (volleyShots != 0) {
        volleyTimer += dt;
        if (volleyTimer >= volleyParams.field_40) {
            const float top = aimPoint.y + kVolleyProbeUp;
            physics::RayHit hit;
            if (physics::CastRayClosest({aimPoint.x, top, aimPoint.z, 0.0f},
                                        {aimPoint.x, top - kMKGroundProbeLength, aimPoint.z, 0.0f},
                                        kMKGroundFilter, hit)) {
                const float groundY = top - hit.fraction * kMKGroundProbeLength;
                if (std::fabs(groundY) <= kVolleyMaxGround)
                    DropStamp(volleyParams, {aimPoint.x, 0.5f, aimPoint.z, 0.0f}, true, false);
            }
            volleyTimer = 0.0f;
            --volleyShots;
        }
    }

    // Missiles: a landed one is dropped with its entities.
    for (uint32_t i = 0; i < landed.Count();) {
        MegaKnightStampRecord* stamp = landed[i];
        stamp->Update(dt);
        if (stamp->state != MegaKnightStampRecord::kLanded) {
            ++i;
            continue;
        }
        MKReleaseEntity(stamp->entity, true);
        MKReleaseEntity(stamp->effect, false);
        delete stamp;
        landed.RemoveAt(i);
    }

    // Stamp sets: a played-out one is dropped.
    for (uint32_t i = 0; i < pending.Count();) {
        MegaKnightPendingStamp* set = pending[i];
        if (!set->Update(dt)) {
            ++i;
            continue;
        }
        delete set;
        pending.RemoveAt(i);
    }
}

// @func 0x0030AFF0 MegaKnightPendingStamp::Update
bool MegaKnightPendingStamp::Update(float dt)
{
    constexpr float kDegToRad = 0.0174533f;
    if (!set || set->stamps.Count() == 0)
        return true;
    countdown -= dt;
    if (countdown > 0.0f)
        return false;

    for (;;) {
        const MegaKnightStamp& stamp = set->stamps[index];
        const bool scorchThis = stamp.flag && scorch;
        if (stamp.type == MegaKnightStamp::kOffset) {
            // An offset (a, b) on the frame's x/z plane.
            ape::Vec3 point{offsetScale * stamp.a, 0.0f, offsetScale * stamp.b, 0.0f};
            ape::Matrix34TransformPointInPlace(point, transform);
            owner->DropStamp(*params, point, false, scorchThis);
        } else if (stamp.type == MegaKnightStamp::kAngle) {
            // Distance b along the frame's forward axis turned by a degrees.
            ape::Vec3 offset{0.0f, 0.0f, offsetScale * stamp.b, 0.0f};
            ape::Matrix34 turn = ape::world::kWorldIdentity;
            ape::Matrix34RotationY(stamp.a * kDegToRad, turn);
            ape::Matrix34RotateVectorInPlace(offset, turn);
            ape::Matrix34RotateVectorInPlace(offset, transform);
            const ape::Vec3 point{transform.translation.x + offset.x, transform.translation.y + offset.y,
                                  transform.translation.z + offset.z, 0.0f};
            owner->DropStamp(*params, point, false, scorchThis);
        }
        // Every stamp (pauses too) is followed by its delay.
        countdown = delayScale * stamp.delay;
        if (++index >= set->stamps.Count())
            return true;
        if (countdown != 0.0f)
            return false;
    }
}

// @func 0x003081C8 MegaKnightStampRecord::SetState
void MegaKnightStampRecord::SetState(int32_t newState)
{
    state = newState;
    switch (newState) {
    case kRising: {
        const ape::Vec3 to{launchPoint.x + kMKUp.x, launchPoint.y + kMKUp.y, launchPoint.z + kMKUp.z, 0.0f};
        ReplaceMissile(MKFireProjectile(boss, missileDef, launchPoint, to));
        break;
    }
    case kWaiting:
        MKReleaseEntity(entity, true);
        break;
    case kFalling: {
        const float h = params.fallHeight;
        const ape::Vec3 from{target.x + kMKUp.x * h, target.y + kMKUp.y * h, target.z + kMKUp.z * h, 0.0f};
        ReplaceMissile(MKFireProjectile(boss, missileDef, from, target));
        break;
    }
    case kLanded:
        // A missile that leaves a scorch mark puts entity 0x5F9739CF on the
        // ground below it (one of the boss's spawned entities).
        if (leaveScorch && entity) {
            const ape::Vec3& p = entity->transform.translation;
            physics::RayHit hit;
            if (physics::CastRayClosest({p.x, kMKGroundProbeUp, p.z, 0.0f},
                                        {p.x, kMKGroundProbeUp - kMKGroundProbeLength, p.z, 0.0f}, kMKGroundFilter,
                                        hit) &&
                boss->spawned.Count() < boss->spawned.Capacity()) {
                constexpr float kScorchLift = 0.1f;
                ape::Matrix34 frame = ape::world::kWorldIdentity;
                frame.translation = {p.x, kMKGroundProbeUp - hit.fraction * kMKGroundProbeLength + kScorchLift, p.z,
                                     1.0f};
                if (entity::Entity* scorch = boss->SpawnAt(kMKScorchDef, frame)) {
                    scorch->AddRef();
                    boss->spawned.PushBack(scorch);
                }
            }
        }
        MKReleaseEntity(entity, true);
        break;
    default:
        break;
    }
}

void MegaKnightStampRecord::ReplaceMissile(entity::Entity* missile)
{
    if (missile == entity)
        return;
    MKReleaseEntity(entity, true);
    if (missile) {
        missile->AddRef();
        if (ownerRenderId)
            missile->SetRenderId(ownerRenderId);
    }
    entity = missile;
}

// @func 0x003087C0 MegaKnightStampRecord::SpawnReticle
void MegaKnightStampRecord::SpawnReticle(const ape::Vec3& position)
{
    if (effect)
        return;
    if (!reticleDef)
        return;
    entity::EntityPlacement placement(nullptr, nullptr);
    placement.AdoptDef(reticleDef);
    placement.transform = ape::world::kWorldIdentity;
    placement.transform.translation = {position.x, position.y, position.z, 1.0f};
    effect = entity::SpawnFromDef(reticleDef, placement);
    if (!effect)
        return;
    effect->AddRef();
    const float scale = g_megaKnightMissileReticleScaleMin.Get();
    effect->SetScale({scale, scale, scale, 0.0f}, false);
    if (g_megaKnightMissileReticleRotRandom.Get()) {
        constexpr float kTwoPi = 6.28319f;
        ape::Matrix34 frame = effect->transform;
        ape::Matrix34 turn = ape::world::kWorldIdentity;
        ape::Matrix34RotationY(MKRandomUnit() * kTwoPi, turn);
        ape::Matrix34PreMultiply(frame, turn);
        effect->SetTransform(frame);
    }
}

// @func 0x00308C98 MegaKnightStampRecord::Update
void MegaKnightStampRecord::Update(float dt)
{
    timer += dt;
    switch (state) {
    case kRising:
        if (timer >= params.field_38) {
            timer = 0.0f;
            SetState(kWaiting);
        }
        break;
    case kWaiting:
        if (timer >= params.field_3C) {
            timer = 0.0f;
            SetState(kFalling);
        }
        break;
    case kFalling:
        if (!entity) {
            SetState(kLanded);
            break;
        }
        if (effect) {
            // NOTE: the turn is per frame, not scaled by dt.
            const float t = std::clamp(timer / g_megaKnightMissileReticleScaleTime.Get(), 0.0f, 1.0f);
            ape::Matrix34 frame = effect->transform;
            ape::Matrix34 turn = ape::world::kWorldIdentity;
            ape::Matrix34RotationY(g_megaKnightMissileReticleRotSpeed.Get() * ape::FrameShare(), turn);
            ape::Matrix34PreMultiply(frame, turn);
            effect->SetTransform(frame);
            const float scale = (1.0f - t) * g_megaKnightMissileReticleScaleMin.Get() +
                                t * g_megaKnightMissileReticleScaleMax.Get();
            effect->SetScale({scale, scale, scale, 0.0f}, false);
        }
        if (!entity->IsAlive())
            SetState(kLanded);
        break;
    default:
        break;
    }
}

// ===========================================================================
// Helpers
// ===========================================================================

// @func 0x0030FBC0 MKSetPlayerRadarPathsVisible
void MKSetPlayerRadarPathsVisible(bool visible)
{
    entity::Entity* player = MKPlayerCharacter();
    if (!player || !entity::EntityTargeting(player))
        return;
    static_cast<components::RadarComponent*>(entity::EntityTargeting(player))->SetPathsVisible(visible);
}

// @func 0x00307F70 MKFireProjectile
entity::Entity* MKFireProjectile(entity::Entity* owner, entity::EntityDef* def, const ape::Vec3& from,
                                 const ape::Vec3& to)
{
    ape::Matrix34 launch = ape::world::kWorldIdentity;
    launch.translation = {from.x, from.y, from.z, 1.0f};
    ape::Vec3 direction = {to.x - from.x, to.y - from.y, to.z - from.z, 0.0f};
    const float inv = 1.0f / std::sqrt(direction.x * direction.x + direction.y * direction.y +
                                       direction.z * direction.z);
    direction = {direction.x * inv, direction.y * inv, direction.z * inv, 0.0f};
    const auto* physDef = static_cast<const entity::PhysicalEntityDef*>(def);
    entity::Entity* spawned = entity::SpawnProjectile(physDef->field_DC, def, owner, launch, direction,
                                                      owner->GetRenderId(), nullptr, nullptr, true);
    if (!spawned)
        return nullptr;
    auto* projectile = static_cast<entity::PhysicalEntity*>(spawned);
    ape::Matrix34 aim = ape::world::kWorldIdentity;
    aim.translation = {to.x, to.y, to.z, 1.0f};
    projectile->SetCarriedTransform(aim);
    projectile->launchPoint = from;
    return projectile;
}

// ===========================================================================
// Platform

namespace {
constexpr uint32_t kGeom_Platform = ape::NameHash("STATIC_LaserD");
constexpr uint32_t kScript_PlatformA = 0x454F68A7u;
constexpr uint32_t kScript_PlatformB = 0x048D2280u;
constexpr uint32_t kScriptVar_Object = 0x0027469Eu;
constexpr uint32_t kScriptState_Spawn = ape::NameHash("Spawn");
constexpr uint32_t kScriptState_PlatformOff = ape::NameHash("ForceOff");
// States of the boss's platform script (+0x3AC).
constexpr uint32_t kBossPlatform_LaserOff = ape::NameHash("Laser_Off");
constexpr uint32_t kBossPlatform_LaserOn = ape::NameHash("Laser_On");

// A script instance bound to `object` through the object variable 0x0027469E.
ape::ApeAnimScriptInstance* StartPlatformScript(uint32_t scriptName, ape::world::ApeObj* object)
{
    ape::ApeAnimScript* found = ape::ApeAnimScriptLibrary::FindScriptAnywhere(scriptName, 0, true);
    if (!found)
        return nullptr;
    // NOTE: the console also clears bit 9 of the instance's flag word.
    auto* instance = new ape::ApeAnimScriptInstance(found);
    if (ape::ApeAnimScriptVar* var = instance->FindVar(kScriptVar_Object)) {
        if (var->GetType() == ape::AnimScriptVarType::Object)
            static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetObject(MKObjectScriptRef(object));
    }
    instance->SetStateAndUpdate(kScriptState_Spawn);
    return instance;
}

void SetScriptStateOnce(ape::ApeAnimScriptInstance* instance, uint32_t state)
{
    if (!instance)
        return;
    const uint32_t current = instance->GetState() ? instance->GetState()->GetNameHash() : 0;
    if (current != state)
        instance->SetStateAndUpdate(state);
}
} // namespace

// @func 0x00303D38 MegaKnightPlatform::MegaKnightPlatform
MegaKnightPlatform::MegaKnightPlatform(MegaKnight* owner)
    : boss(owner)
{
    const ape::Vec3 one = {1.0f, 1.0f, 1.0f, 0.0f};   // console global 0x01164B30, NOTE: assumed (1,1,1)
    position = one;
    field_30 = one;
    object = MKGeometryObject(kGeom_Platform);
    if (object) {
        object->SetVisible(true, true);
        ape::Aabb box;
        box.min = {3.4028235e38f, 3.4028235e38f, 3.4028235e38f, 0.0f};
        box.max = {-3.4028235e38f, -3.4028235e38f, -3.4028235e38f, 0.0f};
        ape::world::GetObjectWorldBounds(*object, box);
        height = std::fabs(box.min.y) + std::fabs(box.max.y);
        if (height <= 0.0f)
            height = 1.0f;
    }
    scriptA = StartPlatformScript(kScript_PlatformA, object);
    scriptB = StartPlatformScript(kScript_PlatformB, object);
}

MegaKnightPlatform::~MegaKnightPlatform()
{
    if (object) {
        object->Release();
        object = nullptr;
    }
    delete scriptB;
    scriptB = nullptr;
    delete scriptA;
    scriptA = nullptr;
}

// @func 0x00309AC8 MegaKnightPlatform::UpdateBeam
// The beam runs from field_10 towards `position`, field_40 of the way. A ray
// along it stops at the first thing in the way (skipping collision layers
// 5, 6 and 16 and up, and two entity definitions); field_30 becomes the
// beam's end. The player in the way of a full beam is hurt once (field_68);
// two marked definitions, or entities whose listener asks for it, take a
// hit. The beam's object is laid along it: `frame` gets the y axis along
// the beam and the midpoint, `scale` stretches y to its length.
void MegaKnightPlatform::UpdateBeam(float dt, ape::Matrix34& frame, ape::Vec3& scale)
{
    constexpr float kParallel = 1e-5f;
    constexpr uint32_t kScriptBeamOn = 0x000009DFu;
    constexpr uint32_t kScriptBeamOff = 0x0001314Fu;
    constexpr uint32_t kSkipDefs[2] = {ape::NameHash("ArrowBucketC"), 0x7B8FCB32u};
    constexpr uint32_t kHitDefs[2] = {0xFA7E7B09u, 0xFA7E7B0Au};
    constexpr uint32_t kBeamHitReaction = ape::NameHash("Laser");
    constexpr uint32_t kPlayerHitReaction = ape::NameHash("Electric");
    constexpr float kBeamHitDamage = 100.0f;
    constexpr float kBeamHitKnockback = 10.0f;

    ape::Vec3 dir{position.x - field_10.x, position.y - field_10.y, position.z - field_10.z, 0.0f};
    const float length = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    float reach = field_40 * length;
    dir = {dir.x / length, dir.y / length, dir.z / length, 0.0f};
    field_30 = {field_10.x + dir.x * reach, field_10.y + dir.y * reach, field_10.z + dir.z * reach, 0.0f};

    // The frame: y along the beam, x across it (from the world z axis, or
    // the world up axis when the beam runs along z).
    auto cross = [](const ape::Vec3& a, const ape::Vec3& b) {
        return ape::Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
    };
    const ape::Vec3 worldZ{0.0f, 0.0f, 1.0f, 0.0f};   // console global 0x01164B70
    frame.yAxis = dir;
    const float along = dir.z;
    if (std::fabs(std::fabs(along) - 1.0f) >= kParallel && std::fabs(along + 1.0f) >= kParallel)
        frame.xAxis = cross(dir, worldZ);
    else
        frame.xAxis = cross(kMKUp, dir);
    frame.zAxis = cross(frame.xAxis, frame.yAxis);
    ape::Matrix34NormalizeAxes(frame);

    // What the beam runs into.
    physics::RayHit hits[8];
    const int count = physics::CastRayAll(field_10, field_30, hits, 8);   // nearest first
    for (int i = 0; i < count; ++i) {
        const physics::RayHit& hit = hits[i];
        if (hit.collisionLayer >= 16 || hit.collisionLayer == 5 || hit.collisionLayer == 6)
            continue;
        entity::Entity* target = hit.entity;
        if (target && target->def &&
            (target->def->nameHash == kSkipDefs[0] || target->def->nameHash == kSkipDefs[1]))
            continue;
        reach *= hit.fraction;
        field_30 = {field_10.x + dir.x * reach, field_10.y + dir.y * reach, field_10.z + dir.z * reach, 0.0f};
        if (!target)
            break;
        if (target->classBits & 1) {
            // The player: hurt once, by a full beam only.
            entity::Entity* player = MKPlayerCharacter();
            if (player && player->IsAlive() && !static_cast<entity::ScriptedEntity*>(player)->IsDead() &&
                field_40 >= 1.0f && !field_68) {
                boss->HurtPlayer(boss, field_69 ? kPlayerHitReaction : 0u, field_48, dt, up, field_4C);
                boss->PhaseEventA();
                field_68 = true;
            }
        } else if (target->HasTypeBit(1)) {
            const uint32_t name = target->def ? target->def->nameHash : 0;
            const bool marked = name == kHitDefs[0] || name == kHitDefs[1] || MKListenerTakesBeamHits(target);
            if (marked) {
                entity::EntityHitRecord beamHit;
                beamHit.source = boss;
                beamHit.reaction = kBeamHitReaction;
                beamHit.damageBits = 0x80;
                beamHit.flags = uint16_t(3u << 13);
                if (boss && (boss->classBits & 1))
                    beamHit.flags |= entity::EntityHitRecord::kHit_FromPlayer;
                beamHit.vec10 = field_30;
                beamHit.data.knock.amount = kBeamHitDamage;
                beamHit.data.knock.knockback = kBeamHitKnockback;
                static_cast<entity::ScriptedEntity*>(target)->OnHitCategory3(beamHit);
            }
        }
        break;
    }

    // The beam's scripts: on at full length; growing turns the end on and
    // the start off; gone, the start is off.
    if (field_40 == 1.0f) {
        SetScriptStateOnce(scriptA, kScriptBeamOn);
    } else if (field_40 > 0.0f) {
        SetScriptStateOnce(scriptB, kScriptBeamOn);
        SetScriptStateOnce(scriptA, kScriptBeamOff);
    } else {
        SetScriptStateOnce(scriptB, kScriptBeamOff);
    }

    frame.translation = {field_10.x + dir.x * reach * 0.5f, field_10.y + dir.y * reach * 0.5f,
                         field_10.z + dir.z * reach * 0.5f, 1.0f};
    scale = {1.0f, reach / height, 1.0f, 0.0f};
}

// @func 0x0030A53C MegaKnightPlatform::Update
// Lays the beam, lets it cut the ropes it crosses, places its object and
// hands the start (scriptB) and the end (scriptA) to the scripts' matrix
// variable.
void MegaKnightPlatform::Update(float dt)
{
    constexpr uint32_t kScriptVarFrame = 0x00012B91u;
    field_30 = position;
    ape::Matrix34 frame = ape::world::kWorldIdentity;
    ape::Vec3 scale{1.0f, 1.0f, 1.0f, 0.0f};
    UpdateBeam(dt, frame, scale);
    boss->CheckRopeCut(field_10, field_30);
    if (object) {
        object->SetLocalTransform(frame);
        object->SetScale(scale, false);
    }
    auto runScript = [&](ape::ApeAnimScriptInstance* script, const ape::Vec3& at) {
        if (!script)
            return;
        ape::Matrix34 place = ape::world::kWorldIdentity;
        place.translation = {at.x, at.y, at.z, 1.0f};
        ape::ApeAnimScriptVar* var = script->FindVar(kScriptVarFrame);
        if (var && var->GetType() == ape::AnimScriptVarType::Matrix)
            static_cast<ape::ApeAnimScriptMatrixVar*>(var)->SetMatrix(place);
        script->Update(dt);
    };
    runScript(scriptB, field_10);
    runScript(scriptA, field_30);
}

// @func 0x00308F5C MegaKnightPlatform::Reset

void MegaKnightPlatform::Reset(bool full)
{
    field_40 = 0.0f;
    if (scriptB)
        scriptB->SetStateAndUpdate(kScriptState_PlatformOff);
    if (scriptA)
        scriptA->SetStateAndUpdate(kScriptState_PlatformOff);
    SetScriptStateOnce(boss->script3AC, full ? kBossPlatform_LaserOn : kBossPlatform_LaserOff);
    if (full) {
        field_68 = false;
        up = {0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60
        field_4C = 0.0f;
    }
    if (object) {
        object->SetVisible(full, true);
        if (!full) {
            if (scriptB)
                scriptB->SetStateAndUpdate(kScriptState_PlatformOff);
            if (scriptA)
                scriptA->SetStateAndUpdate(kScriptState_PlatformOff);
        }
    }
    field_69 = false;
}

// ===========================================================================
// The boss

// @func 0x00768298 MegaKnightTracking::MegaKnightTracking
MegaKnightTracking::MegaKnightTracking()
{
    velocities.begin = velocities.write = velocities.oldest = velocityStorage;
    velocities.end = velocityStorage + kHistoryCapacity;
    velocities.capacity = kHistoryCapacity;
    velocities.count = 0;
    state220.Init(0, 0.75f);
    fightActive.Init(0, 0.5f);
    state238.Init(0, 0.5f);
    state244.Init(0, 1.0f);
    state250.Init(0, 0.0f);
    for (DelayedState& arm : onArm)
        arm.Init(0, 0.0f);
    ropesHeld.Init(0, 0.0f);
}

// @func 0x00768478 MegaKnight::ResetStateBlock
void MegaKnight::ResetStateBlock()
{
    field_298 = false;
    secondHalf = false;
    currentAnim = 0;
    currentCamera = 0;
    armIntact[0] = armIntact[1] = armIntact[2] = true;
    resetRequested = false;
    field_2A8 = 0;
    hitCount = 0;
    field_2B0 = false;
    behavior = nullptr;
    behaviorAction = 0;
    skipBlend = false;
    restartBehavior = false;
}

namespace {

constexpr uint32_t kMKDefaultCamera = 0x001EFED1u;
constexpr uint32_t kMKListenKeyA = ape::NameHash("EntityMegaKnightBoss");
constexpr uint32_t kMKListenKeyB = ape::NameHash("EntityBossDragon");
constexpr uint32_t kMKListenTargetRangeActors = ape::NameHash("TgtRange");  // the tween actor definition type (the ropes)
constexpr uint32_t kMKVarThis = ape::NameHash("this");
constexpr uint32_t kMKScriptStart = ape::NameHash("Spawn");
// Arm marker spawners per arm: second half, first half (see armSpawners).
constexpr uint32_t kMKArmSpawners[3][2] = {
    {0x4AC14321u, 0x4AC14322u},
    {0x4AC1420Au, 0x4AC1420Bu},
    {0x4AC143DBu, 0x4AC143DCu},
};
constexpr uint32_t kMKRopes[3] = {ape::NameHash("INST_ArrowBucketB02"), 0x6499934Eu, ape::NameHash("INST_ArrowBucketB01")};
constexpr uint32_t kMKArms[3] = {ape::NameHash("INST_SeigeTower03"), ape::NameHash("INST_SeigeTower02"), ape::NameHash("INST_SeigeTower01")};
constexpr uint32_t kMKArmTarget = 0x6D208C40u;       // descendant of each arm the player aims at
constexpr uint32_t kMKShoulderA[2] = {0x5F7669AFu, 0x94A063DAu};
constexpr uint32_t kMKShoulderB[2] = {0x64590F24u, 0x2C126D05u};
constexpr uint32_t kMKHeart = 0xB40786B3u;
constexpr uint32_t kMKFloorRings = 0x6EDD2164u;
constexpr uint32_t kMKScript3AC = 0x2244FD46u;
constexpr uint32_t kMKScripts3B0[3] = {0xC914BA97u, 0xC7787EE5u, 0x59D8F96Cu};

// A level entity by name, kept only when it has entity type bit `typeBit`.
entity::Entity* FindEntityOfType(uint32_t name, uint32_t typeBit)
{
    entity::Entity* e = entity::FindEntity(name);
    return e && e->HasTypeBit(typeBit) ? e : nullptr;
}

// A boss script bound to the boss's object and started in its first state;
// the boss releases it itself.
ape::ApeAnimScriptInstance* StartBossScript(MegaKnight* boss, uint32_t scriptName)
{
    ape::ApeAnimScript* script = ape::ApeAnimScriptLibrary::FindScriptAnywhere(scriptName, 0, true);
    if (!script)
        return nullptr;
    auto* instance = new ape::ApeAnimScriptInstance(script);
    instance->SetRemoveWhenFinished(false);
    ape::ApeAnimScriptVar* self = instance->FindVar(kMKVarThis);
    if (self && self->GetType() == ape::AnimScriptVarType::Object)
        static_cast<ape::ApeAnimScriptObjectVar*>(self)->SetObject(MKObjectScriptRef(boss->object));
    instance->SetStateAndUpdate(kMKScriptStart);
    return instance;
}

} // namespace

// @func 0x00305A44 MegaKnight::MegaKnight
MegaKnight::MegaKnight(const objects::ActorInstanceDesc& desc)
    : ActorEntity(desc), spawned(0x40), retiredArmObjects(8), markedTargets(3)
{
    ResetStateBlock();
    BindTracking();

    const auto* bossDef = static_cast<const MegaKnightDef*>(def);
    const MegaKnightCameraDef* defaultCamera = nullptr;
    for (uint32_t i = 0; i < bossDef->cameras.Count(); ++i) {
        if (bossDef->cameras[i]->name == kMKDefaultCamera) {
            defaultCamera = bossDef->cameras[i];
            break;
        }
    }
    cameraController = new MegaKnightCamera(this, tracking.camera, defaultCamera);
    stampManager = new MegaKnightStampManager(this);

    phases[kMKPhase_Idle] = new MKPhaseIdle(this);
    phases[kMKPhase_Laser] = new MKPhaseLaser(this);
    phases[kMKPhase_LaserQuick] = new MKPhaseLaserQuick(this);
    phases[kMKPhase_MonitorPlatform] = new MKPhaseMonitorPlatform(this);
    phases[kMKPhase_ShootPlatform] = new MKPhaseShootPlatform(this);
    phases[kMKPhase_BlockShot] = new MKPhaseBlockShot(this);
    phases[kMKPhase_RopeAttached] = new MKPhaseRopeAttached(this);
    phases[kMKPhase_GroundSmash] = new MKPhaseGroundSmash(this);
    phases[kMKPhase_ShoulderHit] = new MKPhaseShoulderHit(this);
    phases[kMKPhase_Struggle] = new MKPhaseStruggle(this);
    phases[kMKPhase_TargetHit] = new MKPhaseTargetHit(this);
    phases[kMKPhase_TowerShake] = new MKPhaseTowerShake(this);
    // NOTE: the console then compares the phase ids pairwise (a debug check
    // whose result is unused).

    for (int arm = 0; arm < 3; ++arm) {
        for (int half = 0; half < 2; ++half)
            armSpawners[half][arm] = g_spawnManager ? g_spawnManager->FindSpawner(kMKArmSpawners[arm][half]) : nullptr;
    }
    ClearArmMarkers();

    // The ropes are tween actors (type bit 67).
    for (int i = 0; i < 3; ++i)
        ropes[i] = FindEntityOfType(kMKRopes[i], 67);

    armTargets[0] = armTargets[1] = field_328 = nullptr;
    for (int arm = 0; arm < 3; ++arm)
        field_314[arm] = entity::FindEntity(kMKArms[arm]);
    if (field_314[2])
        field_328 = field_314[2]->FindDescendant(kMKArmTarget);
    if (field_314[1])
        armTargets[1] = field_314[1]->FindDescendant(kMKArmTarget);
    if (field_314[0])
        armTargets[0] = field_314[0]->FindDescendant(kMKArmTarget);

    // Shoulder targets (scripted entities), shown.
    for (int i = 0; i < 2; ++i) {
        pair32C.objects[i] = FindEntityOfType(kMKShoulderA[i], 1);
        pair32C.shown[i] = true;
        pair338.objects[i] = FindEntityOfType(kMKShoulderB[i], 1);
        pair338.shown[i] = true;
    }
    heartTarget = entity::FindEntity(kMKHeart);
    if (heartTarget)
        heartTarget->SetVisible(false, true, true, true);

    entity::CharacterCompSetPoseHook(GetCharacterComponent(), &MegaKnight::AimPoseHook, this);
    floorRipple.Init(this, kMKFloorRings);
    targetArm = FindBone(ape::NameHash("Helmet"));
    platform = new MegaKnightPlatform(this);

    script3AC = StartBossScript(this, kMKScript3AC);
    for (int i = 0; i < 3; ++i)
        scripts3B0[i] = StartBossScript(this, kMKScripts3B0[i]);

    shoulderLeftBone = FindBone(ape::NameHash("Shoulder_L"));
    shoulderRightBone = FindBone(ape::NameHash("Shoulder_R"));
    field_3C4 = FindBone(0x8C7522BEu);
    field_3CC = FindBone(0x8C7522C4u);
    field_3C8 = -1;
    tooCloseLinePlayed = false;
    fightLinePlayed = false;
    offPlatformTimer = float(g_megaKnightTimeOffPlatformVODelay);

    RegisterListener(this, kMKListenKeyA, true);
    RegisterListener(this, kMKListenKeyB, true);
    RegisterListener(this, kMKListenTargetRangeActors, true);
}

// @func 0x003072A8 MegaKnightDef::Spawn
entity::Entity* MegaKnightDef::Spawn(entity::EntityPlacement* placement)
{
    objects::ActorInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[0] |= 0x40000u;   // type bit 18
    placement->FillInstanceDesc(desc);
    auto* boss = new MegaKnight(desc);
    boss->OnSpawn();
    return boss;
}

// @func 0x003120F8 MegaKnight::AimPoseHook
void MegaKnight::AimPoseHook(void* boss)
{
    static_cast<MegaKnight*>(boss)->UpdateAimIK();
}

// @func 0x00311A60 MegaKnight::UpdateAimIK
// Turns the aim bone (targetArm) towards the smoothed look-at point: a yaw
// about the world up axis and a pitch about the world x axis, each clamped
// to +-0.75 rad, scaled by the IK weight (glow.value) and handed to the
// animation controller as pose overrides in the bone's own space.
void MegaKnight::UpdateAimIK()
{
    constexpr float kMaxTurn = 0.75f;
    ape::world::ApeSkeletonBone* bone = GetBone(targetArm);
    if (!bone)
        return;
    const ape::Matrix34& boneFrame = *bone->model;
    ape::Vec3 toTarget{lookAt.current.x - boneFrame.translation.x, lookAt.current.y - boneFrame.translation.y,
                       lookAt.current.z - boneFrame.translation.z, 0.0f};
    if (toTarget.x == 0.0f && toTarget.y == 0.0f && toTarget.z == 0.0f)
        return;

    // NOTE: the console compares sines here: sin(IKHeightMod) against the
    // sine of the target direction's y (itself the sine of the elevation).
    const float length = std::sqrt(toTarget.x * toTarget.x + toTarget.y * toTarget.y + toTarget.z * toTarget.z);
    const float pitch = std::clamp(ape::FastSin(g_megaKnightIKHeightMod.Get()) - ape::FastSin(toTarget.y / length),
                                   -kMaxTurn, kMaxTurn);

    // Yaw: the flattened direction against the boss's forward axis.
    toTarget.y = 0.0f;
    const float flat = 1.0f / std::sqrt(toTarget.x * toTarget.x + toTarget.z * toTarget.z);
    toTarget.x *= flat;
    toTarget.z *= flat;
    const float yaw = std::clamp(levels::ai::SignedAngle(toTarget, transform.zAxis), -kMaxTurn, kMaxTurn);

    auto addTurn = [&](ape::Vec3 axis, float angle) {
        ape::Matrix34InvRotateVectorInPlace(axis, *GetBone(targetArm)->model);
        const float inv = 1.0f / std::sqrt(axis.x * axis.x + axis.y * axis.y + axis.z * axis.z);
        const float half = angle * glow.value * 0.5f;
        const float s = ape::FastSin(half);
        const ape::Vec4 rotation{axis.x * inv * s, axis.y * inv * s, axis.z * inv * s, ape::FastCos(half)};
        entity::AnimControllerAddBonePose(animController, targetArm, {0.0f, 0.0f, 0.0f, 0.0f}, rotation);
    };
    addTurn({0.0f, 1.0f, 0.0f, 0.0f}, yaw);     // console global 0x01164B60
    addTurn({1.0f, 0.0f, 0.0f, 0.0f}, pitch);   // console global 0x01164B50
}

// @func 0x0030CB10 MegaKnight::~MegaKnight
// @func 0x0030CC8C MegaKnight::~MegaKnight (deleting)
// @func 0x0030CD94 MegaKnight::~MegaKnight (thunk, +0x17C)
// @func 0x0030CD20 MegaKnight::~MegaKnight (deleting thunk, +0x17C)
// @func 0x0030CD6C MegaKnight::~MegaKnight (thunk, +0x180)
// @func 0x0030CCD4 MegaKnight::~MegaKnight (deleting thunk, +0x180)
// The members release their storage; the helper objects went in Release.
MegaKnight::~MegaKnight() = default;

// @func 0x0030CDD0 MegaKnight::Release
bool MegaKnight::Release(bool kill)
{
    if (kill) {
        delete cameraController;
        cameraController = nullptr;
        for (MegaKnightPhase*& phase : phases) {
            delete phase;
            phase = nullptr;
        }
        ClearMarkedTargets();
        if (stampManager) {
            stampManager->Clear();
            delete stampManager;
            stampManager = nullptr;
        }
        delete platform;
        platform = nullptr;
        for (uint32_t i = 0; i < spawned.Count(); ++i) {
            entity::Entity* e = spawned[i];
            e->Release(false);
            if (e->IsAlive())
                e->Release(true);
        }
        spawned.Clear();
        if (entity::Entity* player = MKPlayerCharacter())
            MKClearPlayerTargetingFlag(player);
        delete script3AC;
        script3AC = nullptr;
        for (ape::ApeAnimScriptInstance*& s : scripts3B0) {
            delete s;
            s = nullptr;
        }
        MKClearCharacterHooks(this);
        MKStopListening(this);
    }
    return ActorEntity::Release(kill);
}

// @func 0x00311578 MegaKnight::OnHitCategory0
void MegaKnight::OnHitCategory0(entity::EntityHitRecord& hit) { (void)hit; }
// @func 0x00311580 MegaKnight::OnHitCategory1
void MegaKnight::OnHitCategory1(entity::EntityHitRecord& hit) { (void)hit; }
// @func 0x00311584 MegaKnight::OnHitCategory2
void MegaKnight::OnHitCategory2(entity::EntityHitRecord& hit) { (void)hit; }
// @func 0x00311588 MegaKnight::OnHitCategory3
void MegaKnight::OnHitCategory3(entity::EntityHitRecord& hit) { (void)hit; }
// @func 0x0031157C MegaKnight::OnHitCategory4
void MegaKnight::OnHitCategory4(entity::EntityHitRecord& hit) { (void)hit; }

// @func 0x00311570 MegaKnight::Interface17CSlot5
// @func 0x00311574 MegaKnight::Interface17CSlot5 (thunk, +0x17C)
void MegaKnight::Interface17CSlot5(const void* event) { (void)event; }

int MegaKnight::CurrentPhaseIndex() const
{
    return phaseIndex;
}

MegaKnightPhase* MegaKnight::CurrentPhase() const
{
    const uint32_t index = uint32_t(CurrentPhaseIndex());
    return index < kMKPhase_Count ? phases[index] : nullptr;
}

// @func 0x0030D2B8 MegaKnight::SwitchPhase
void MegaKnight::SwitchPhase(uint32_t phase)
{
    if (phase == kMKPhase_None || g_megaKnightStateLocked.Get() || phase >= kMKPhase_Count || !phases[phase])
        return;
    if (MegaKnightPhase* current = CurrentPhase())
        current->OnExit(phase);
    phaseIndex = int32_t(phase & 0xFF);
    phases[phase]->OnEnter();
}

// @func 0x0030932C MegaKnight::PhaseEventA
void MegaKnight::PhaseEventA()
{
    if (MegaKnightPhase* current = CurrentPhase())
        current->OnEventA();
    sly::StartObjectScript(0xEB4F48A0u, nullptr, 0, true);
}

// @func 0x0030912C MegaKnight::CheckRopeCut
void MegaKnight::CheckRopeCut(const ape::Vec3& from, const ape::Vec3& to)
{
    constexpr uint32_t kRopeCutScript = 0xF7919930u;
    for (entity::Entity* rope : ropes) {
        if (!rope)
            continue;
        auto* tween = static_cast<entity::TargetRangeActor*>(rope);
        if (!tween->CutRopeIfHit(float(g_tgtRangeCutRopeColSizeSqr), from, to))
            continue;
        sly::StartObjectScript(kRopeCutScript, nullptr, 0, true);
        if (MegaKnightPhase* current = CurrentPhase())
            current->OnEventB();
        MKSetInteractionState(rope, 4);
    }
}

// @func 0x0030C3F0 MegaKnight::AddMarkedTarget
void MegaKnight::AddMarkedTarget(entity::Entity* target, const ape::Vec3& offset)
{
    if (!target)
        return;
    for (uint32_t i = 0; i < markedTargets.Count(); ++i)
        if (markedTargets[i] == target)
            return;
    markedTargets.PushBack(target);
    if (entity::Entity* player = MKPlayerCharacter())
        MKAddTargetMarker(player, target, offset);
}

// @func 0x0030C2B4 MegaKnight::RemoveMarkedTarget
void MegaKnight::RemoveMarkedTarget(entity::Entity* target)
{
    if (!target)
        return;
    for (uint32_t i = 0; i < markedTargets.Count(); ++i) {
        if (markedTargets[i] == target) {
            markedTargets.RemoveAtSwap(i);
            break;
        }
    }
    if (entity::Entity* player = MKPlayerCharacter())
        MKRemoveTargetMarker(player, target);
}

void MegaKnight::ClearMarkedTargets()
{
    while (markedTargets.Count() != 0)
        RemoveMarkedTarget(markedTargets[0]);
}

// @func 0x0030DBF0 MegaKnight::SetCamera
void MegaKnight::SetCamera(float ease, uint32_t name, bool force)
{
    if (!tracking.fightActive.Get() && !force)
        return;
    if (name == currentCamera)
        return;
    const MegaKnightCameraDef* camera = nullptr;
    if (name != 0) {
        const MegaKnightDef* knightDef = static_cast<const MegaKnightDef*>(def);
        for (uint32_t i = 0; i < knightDef->cameras.Count(); ++i) {
            if (knightDef->cameras[i]->name == name) {
                camera = knightDef->cameras[i];
                break;
            }
        }
    }
    if (ease < 0.0f && camera)
        ease = camera->easeTime;
    if (cameraController) {
        cameraController->SetCamera(ease, camera, false);
        currentCamera = name;
    }
}

void MegaKnight::PlayAnim(uint32_t clip, float speedScale, bool loop)
{
    if (clip == currentAnim)
        return;
    const float blend = skipBlend ? 0.0f : g_megaKnightAnimBlend.Get();
    MKPlayClip(this, clip, speedScale * g_megaKnightAnimSpeedMultiplier.Get(), blend, loop);
    skipBlend = false;
    currentAnim = clip;
}

void MegaKnight::BlendGlowTo(float target)
{
    glow.to = target;
    glow.from = glow.value;
    glow.elapsed = 0.0f;
    glow.SetDuration(std::fabs(target - glow.value) * 0.5f);
}

void MegaKnight::ResetRopes()
{
    for (entity::Entity* rope : ropes) {
        if (rope) {
            MKRopeReset(rope);
            rope->SetVisible(true, false, false, false);
        }
    }
    tracking.ropesHeld.Force(0);
}

// @func 0x00304298 MegaKnight::ClearArmMarkers
void MegaKnight::ClearArmMarkers()
{
    for (uint32_t arm = 0; arm < 3; ++arm) {
        if (armSpawners[0][arm])
            armSpawners[0][arm]->Deactivate(true);
        if (armSpawners[1][arm])
            armSpawners[1][arm]->Deactivate(true);
    }
    if (armObject)
        retiredArmObjects.PushBack(armObject);
    armObject = nullptr;
    while (retiredArmObjects.Count() != 0) {
        entity::Entity* object = retiredArmObjects[retiredArmObjects.Count() - 1];
        object->Release(false);
        if (object->IsAlive())
            object->Release(true);
        retiredArmObjects.PopBack();
    }
}

// @func 0x0030F798 MegaKnight::Update
bool MegaKnight::Update(float dt)
{
    if (!ActorEntity::Update(dt))
        return false;
    if (!field_298)
        return true;
    if (script3AC)
        script3AC->Update(dt);
    for (ape::ApeAnimScriptInstance* script : scripts3B0)
        if (script)
            script->Update(dt);
    UpdateTracking(dt);
    if (!UpdatePhases(dt))
        return true;
    CheckShoulderReach();

    // Voice lines: off the platform for a while, the fight is on, standing
    // too close to the boss.
    if (!DelayedStateGet(tracking.state220)) {
        offPlatformTimer = g_megaKnightTimeOffPlatformVODelay.Get();
    } else {
        offPlatformTimer -= dt;
        if (offPlatformTimer < 0.0f) {
            sly::StartObjectScript(0x9B7C880Au, nullptr, 0, true);
            offPlatformTimer = g_megaKnightTimeOffPlatformVODelay.Get();
        }
    }
    if (DelayedStateGet(tracking.fightActive) && !fightLinePlayed) {
        sly::StartObjectScript(0x5B7849AFu, nullptr, 0, true);
        fightLinePlayed = true;
    }
    const entity::Entity* player = MKPlayerCharacter();
    const ape::Vec3& p = player->transform.translation;
    if (p.x * p.x + p.z * p.z + 0.0f <= g_megaKnightTooClosetoBossVODistSqr.Get() && !tooCloseLinePlayed) {
        sly::StartObjectScript(0xBE8FED4Cu, nullptr, 0, true);
        tooCloseLinePlayed = true;
    }

    // The shoulder targets of fallen arms go; the heart shows once both
    // outer arms are down. NOTE: while an arm stands the console shows a
    // hidden heart and hides a visible one (as compiled).
    if (!armIntact[0])
        pair32C.Show(false, secondHalf);
    if (!armIntact[2])
        pair338.Show(false, secondHalf);
    const bool heartVisible = (heartTarget->flags & entity::kEnt_Visible) != 0;
    if ((!armIntact[0] && !armIntact[2]) || !heartVisible) {
        if (!heartVisible)
            heartTarget->SetVisible(true, true, true, true);
    } else {
        heartTarget->SetVisible(false, true, true, true);
    }

    platform->Update(dt);
    if (lookAt.rate != g_megaKnightIKBlend.Get())
        lookAt.rate = g_megaKnightIKBlend.Get();
    lookAt.Update(dt);
    glow.Update(dt);
    floorRipple.Update(dt);
    if (stampManager)
        stampManager->Update(dt);
    if (cameraController)
        cameraController->Update(dt);
    return true;
}

// @func 0x0030EEE0 MegaKnight::UpdateTracking
// Follows the player: its position (anchor), the ground under it
// (field_1C0), whether it stands on the arena floor (state220: ground close
// below and lower than StateValues.GroundHeightLimit) or up high
// (fightActive), whether it is near each rope's bucket (onArm, within
// ArrowBucketRadius), whether one of the ropes is in state 9 (ropesHeld),
// and whether the tracking bone sees the ground point (state244, field_1D0
// the point the view reaches).
void MegaKnight::UpdateTracking(float dt)
{
    constexpr float kProbeUp = 2.0f;
    constexpr float kProbeLength = 22.0f;
    constexpr uint32_t kGroundFilter = 0xD;
    constexpr float kOnGround = 0.25f;     // hit fraction: ground close below
    constexpr float kInAir = 0.85f;        // hit fraction: far above the ground
    constexpr float kBucketHalfHeight = 1.5f;
    constexpr float kSeen = 0.95f;
    constexpr int kRopeHeldState = 9;

    entity::Entity* player = MKPlayerCharacter();
    MegaKnightTracking& t = tracking;
    if (!player) {
        t.anchor = {0.0f, 0.0f, 0.0f, 0.0f};
        t.field_1C0 = t.anchor;
        return;
    }
    const ape::Vec3& p = player->transform.translation;
    t.anchor = {p.x, p.y, p.z, 0.0f};
    t.field_1C0 = t.anchor;

    // The ground under the player.
    const float top = p.y + kProbeUp;
    physics::RayHit ground;
    float fraction = 1.0f;
    if (physics::CastRayClosest({p.x, top, p.z, 0.0f}, {p.x, top - kProbeLength, p.z, 0.0f}, kGroundFilter, ground)) {
        fraction = ground.fraction;
        t.field_1C0 = {p.x, top - fraction * kProbeLength, p.z, 0.0f};
    }
    const float limit = g_megaKnightStateValuesGroundHeightLimit.Get();
    t.state220.Request(fraction <= kOnGround && t.anchor.y < limit, dt);
    if (fraction <= kOnGround && t.anchor.y >= limit) {
        // Up high: at once when it was not already.
        if (t.fightActive.Get())
            t.fightActive.Request(1, dt);
        else
            t.fightActive.Force(1);
    } else if (fraction < kInAir) {
        t.fightActive.Request(0, dt);
    }

    // Near the ropes' buckets (only while up high). NOTE: ropes 1 and 2 feed
    // onArm[2] and onArm[1].
    DelayedState* const bucketState[3] = {&t.onArm[0], &t.onArm[2], &t.onArm[1]};
    const float radius = g_megaKnightArrowBucketRadius.Get();
    for (int i = 0; i < 3; ++i) {
        entity::Entity* rope = ropes[i];
        bool near = false;
        if (rope && t.fightActive.Get()) {
            const ape::Vec3& r = rope->transform.translation;
            const float y = std::clamp(t.anchor.y, r.y - kBucketHalfHeight, r.y + kBucketHalfHeight);
            const float dx = t.anchor.x - r.x, dy = y - r.y, dz = t.anchor.z - r.z;
            near = dx * dx + dy * dy + dz * dz <= radius * radius;
        }
        bucketState[i]->Request(near, dt);
    }

    // A rope in use.
    t.ropesHeld.Request(0, 0.0f);
    for (entity::Entity* rope : ropes) {
        if (rope && rope->GetState(0) == kRopeHeldState) {
            t.ropesHeld.Request(1, 0.0f);
            break;
        }
    }

    // Line of sight from the ground point to the tracking bone.
    ape::Matrix34 bone = ape::world::kWorldIdentity;
    BoneWorldTransform(t.bone, bone);
    t.field_1D0 = t.field_1C0;
    const ape::Vec3& eye = bone.translation;
    physics::RayHit hits[8];
    const int count = physics::CastRayAll(t.field_1C0, eye, hits, 8);
    bool seen = true;
    if (count > 0 && hits[0].fraction < kSeen) {
        // NOTE: the console measures the hit fraction from the ground point
        // but lays it off from the bone.
        ape::Vec3 dir{t.field_1C0.x - eye.x, t.field_1C0.y - eye.y, t.field_1C0.z - eye.z, 0.0f};
        float reach = 0.0f;
        if (dir.x != 0.0f || dir.y != 0.0f || dir.z != 0.0f) {
            const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
            dir = {dir.x / len, dir.y / len, dir.z / len, 0.0f};
            reach = len * hits[0].fraction;
        }
        t.field_1D0 = {eye.x + dir.x * reach, eye.y + dir.y * reach, eye.z + dir.z * reach, 0.0f};
        seen = false;
    }
    t.state244.Request(seen, dt);
}

// @func 0x003117E0 MegaKnight::OnArmDestroyed
void MegaKnight::OnArmDestroyed(uint32_t arm)
{
    if (arm < 3)
        armIntact[arm] = false;
    if (arm == 1)
        RemoveMarkedTarget(heartTarget);
    if (arm == 0 || arm == 2) {
        ++hitCount;
        if (!secondHalf) {
            if (hitCount == 1)
                sly::StartObjectScript(0x533075E0u, nullptr, 0, true);
            else if (hitCount == 2)
                sly::StartObjectScript(0x533075E1u, nullptr, 0, true);
        } else {
            if (parts && parts->Count() > 1) {
                void* body = (*parts)[arm == 2 ? 0u : 1u].body;
                if (body && entity::RigidBodyInWorld(body))
                    entity::RigidBodyRemoveFromWorld(body);
            }
            if (hitCount == 1)
                sly::StartObjectScript(0x4B7ED081u, nullptr, 0, true);
            else if (hitCount == 2)
                sly::StartObjectScript(0x4B7ED082u, nullptr, 0, true);
        }
    }
    if (entity::Entity* e = field_314[arm])
        hud::PlayHudClip(static_cast<anim::AnimController*>(e->animController), 0x451F0E5Bu, 1.0f, false);
    if (!armIntact[0] && !armIntact[2] && field_314[1])
        hud::PlayHudClip(static_cast<anim::AnimController*>(field_314[1]->animController), 0x798D3062u, 1.0f, false);
    SelectBehavior();
}

// @func 0x0030D5C0 MegaKnight::CheckShoulderReach
void MegaKnight::CheckShoulderReach()
{
    const float reachSq = g_megaKnightFinishingMoveRadius.Get() * g_megaKnightFinishingMoveRadius.Get();
    auto inReach = [&](int bone) {
        ape::Matrix34 m = ape::world::kWorldIdentity;
        BoneWorldTransform(bone, m);
        const ape::Vec3& a = tracking.anchor;
        const float dx = a.x - m.translation.x, dy = a.y - m.translation.y, dz = a.z - m.translation.z;
        return dx * dx + dy * dy + dz * dz <= reachSq;
    };
    int side = -1;
    bool found = false;
    if (ropes[0] && MKRopeHeld(ropes[0]) && inReach(shoulderLeftBone)) {
        side = 0;
        found = true;
    }
    if (ropes[2] && MKRopeHeld(ropes[2]) && inReach(shoulderRightBone))
        side = 2;
    else if (side == -1 || !found)
        return;

    if (phases[kMKPhase_ShoulderHit])
        static_cast<MKPhaseShoulderHit*>(phases[kMKPhase_ShoulderHit])->side = side;
    const MegaKnightObjectPair& pair = side == 0 ? pair32C : pair338;
    RemoveMarkedTarget(pair.objects[0]);
    RemoveMarkedTarget(pair.objects[1]);
    ResetRopes();
    SwitchPhase(kMKPhase_ShoulderHit);
}

// @func 0x0030FB94 MegaKnight::PostUpdate
bool MegaKnight::PostUpdate(float dt)
{
    return ActorEntity::PostUpdate(dt);
}

// @func 0x0030EBF0 MegaKnight::UpdatePhases
bool MegaKnight::UpdatePhases(float dt)
{
    if (CurrentPhaseIndex() != kMKPhase_None) {
        if (MegaKnightPhase* phase = CurrentPhase()) {
            phase->Update(dt);
            if (phase == CurrentPhase() && phase->IsDone()) {
                skipBlend = true;
                SwitchPhase(ChooseNextPhase());
            }
        }
    }
    // Phases that are not running keep playing their "Done" / "Spawn" states.
    for (uint32_t i = 0; i < kMKPhase_Count; ++i) {
        MegaKnightPhase* phase = phases[i];
        if (!phase || int(i) == CurrentPhaseIndex())
            continue;
        ape::ApeAnimScriptInstance* script = phase->script;
        if (script && script->GetState()) {
            const uint32_t state = script->GetState()->GetNameHash();
            if (state == ape::NameHash("Done") || state == ape::NameHash("Spawn"))
                script->Update(dt);
        }
    }
    if (!resetRequested)
        return true;
    if (!secondHalf)
        ResetFight();
    else
        RestartFight();
    return false;
}

namespace {

// The arena part both resets share (inline twice on the console).
void ResetArena(MegaKnight* boss, uint32_t eventName)
{
    MegaKnightPlatform* platform = boss->platform;
    platform->field_40 = 0.0f;
    platform->Reset(false);
    boss->stampManager->Reset();
    for (uint32_t i = 0; i < boss->spawned.Count(); ++i) {
        entity::Entity* e = boss->spawned[i];
        e->Release(false);
        if (e->IsAlive())
            e->Release(true);
    }
    boss->spawned.Clear();
    boss->ResetRopes();
    for (entity::Entity* rope : boss->ropes)
        if (rope)
            MKRopeRelease(rope);
    boss->ClearArmMarkers();
    if (eventName == ape::NameHash("MegaKnight_Phase1End")) {
        for (entity::Entity* rope : boss->ropes)
            if (rope)
                MKSetInteractionState(rope, 4);
    }
    boss->field_298 = false;
    while (boss->markedTargets.Count() != 0)
        boss->RemoveMarkedTarget(boss->markedTargets[0]);
    boss->heartTarget->SetVisible(false, true, true, true);
    if (MegaKnightCamera* camera = boss->cameraController) {
        camera->SetCamera(0.0f, nullptr, true);
        MKCameraRemoveMode(camera->gameCamera, camera->mode);
    }
    GameEvent event;
    InitEvent1C(event, eventName, 0, 0);
    levels::GameWorldPostEvent(0, event);
}

} // namespace

// @func 0x0030D8E0 MegaKnight::ResetFight
void MegaKnight::ResetFight()
{
    ResetArena(this, 0x58516C64u);
}

// @func 0x0030DD50 MegaKnight::RestartFight
void MegaKnight::RestartFight()
{
    for (uint32_t i = 0; i < 5; ++i) {
        if (entity::Entity* e = entity::FindEntity(0x7001C018u + i)) {
            e->SetVisible(false, true, true, true);
            e->Release(true);
        }
    }
    if (MegaKnightPhase* idle = phases[kMKPhase_Idle]) {
        SwitchPhase(kMKPhase_Idle);
        static_cast<MKPhaseIdle*>(idle)->duration = g_megaKnightStartIdle.Get();
        SetCamera(1.0f, 0, false);
    }
    ResetArena(this, ape::NameHash("MegaKnight_Phase1End"));
}

// @func 0x0030FD68 MegaKnight::StartFight
void MegaKnight::StartFight()
{
    constexpr float kMaxHealth = 100.0f;
    constexpr int kAbilityBlockedInFight = 54;   // NOTE: which ability is not known
    constexpr uint32_t kArmClipIntact = 0x798D3062u;
    constexpr uint32_t kArmClipMiddle = 0x451F0E5Bu;
    constexpr uint32_t kRopeTargets[2] = {0x5F7669AFu, 0x64590F24u};
    constexpr uint32_t kScriptStateFight = ape::NameHash("Phase1");

    hud::SetContextByString(this, "Mega");
    health = std::min(std::max(maxHealth, 0.0f), kMaxHealth);
    hud::SnapMeterA();
    if (auto* player = static_cast<entity::Character*>(MKPlayerCharacter()))
        player->SetAbilityBlocked(kAbilityBlockedInFight, true);

    ResetStateBlock();
    field_298 = true;
    secondHalf = true;
    SelectBehavior();

    auto playArmClip = [](entity::Entity* arm, uint32_t clip) {
        if (arm)
            hud::PlayHudClip(static_cast<anim::AnimController*>(arm->animController), clip, 1.0f, false);
    };
    playArmClip(field_314[0], kArmClipIntact);
    playArmClip(field_314[2], kArmClipIntact);
    playArmClip(field_314[1], kArmClipMiddle);

    // The ropes are put away and shown (twice over on the console, around
    // clearing the arm markers).
    for (int pass = 0; pass < 2; ++pass) {
        for (entity::Entity* rope : ropes) {
            if (!rope)
                continue;
            static_cast<entity::TargetRangeActor*>(rope)->PutAwayProps();
            rope->SetVisible(true, false, false, false);
        }
        tracking.ropesHeld.Force(0);
        if (pass == 0)
            ClearArmMarkers();
    }
    if (ropes[0])
        static_cast<entity::TargetRangeActor*>(ropes[0])->SetTargetName(kRopeTargets[0]);
    if (ropes[2])
        static_cast<entity::TargetRangeActor*>(ropes[2])->SetTargetName(kRopeTargets[1]);

    pair32C.Show(false, secondHalf);
    pair338.Show(false, secondHalf);
    pair32C.Show(true, true);
    pair338.Show(true, true);
    heartTarget->SetVisible(false, true, true, true);
    game::SetPlayersTargeting(false);

    tracking.state220.Force(1);
    tracking.fightActive.Force(0);
    tracking.state250.Force(0);
    for (DelayedState& bucket : tracking.onArm)
        bucket.Force(0);
    if (platform)
        platform->Reset(false);
    SetCamera(0.0f, kMKDefaultCamera, true);
    for (MegaKnightPhase* phase : phases)
        if (phase)
            phase->enterCount = 0;

    if (MegaKnightCamera* camera = cameraController) {
        if (!camera->gameCamera->HasMode(reinterpret_cast<const camera::CameraMode*>(camera->mode)))
            camera->gameCamera->PushMode(-1.0f, reinterpret_cast<camera::CameraMode*>(camera->mode), false);
        camera->SetCamera(0.0f, nullptr, true);
    }

    for (uint32_t i = 0; i < spawned.Count(); ++i) {
        entity::Entity* e = spawned[i];
        e->Release(false);
        if (e->IsAlive())
            e->Release(true);
    }
    spawned.Clear();
    field_428 = false;
    MKSetPlayerRadarPathsVisible(true);
    entity::Entity* player = MKPlayerCharacter();
    if (player && entity::EntityTargeting(player))
        MKSetPlayerTargetingFlag(player);
    SetScriptState(kScriptStateFight);

    const ape::Vec3 at = player ? player->transform.translation : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
    lookAt.target = {at.x, at.y, at.z, lookAt.target.pad};
    lookAt.current = {at.x, at.y, at.z, lookAt.current.pad};
    if (auto* idle = static_cast<MKPhaseIdle*>(phases[kMKPhase_Idle])) {
        SwitchPhase(kMKPhase_Idle);
        idle->duration = g_megaKnightStartIdle.Get();
        SetCamera(1.0f, 0, false);
    }
}

// @func 0x003104D0 MegaKnight::StartFinalHalf
void MegaKnight::StartFinalHalf()
{
    constexpr float kHalfHealth = 50.0f;
    constexpr uint32_t kLevelEntities[2] = {0x1055C71Eu, 0x07AAE853u};
    constexpr uint32_t kRopeTargets[2] = {0x94A063DAu, 0x2C126D05u};
    constexpr uint32_t kScriptStateFinal = ape::NameHash("Phase2");
    constexpr uint32_t kAnimLayers[3] = {ape::NameHash("Layer_LeftArm"), ape::NameHash("Layer_RightArm"), 0};

    StartFight();
    for (entity::Entity* rope : ropes)
        if (rope)
            MKSetInteractionState(rope, 0);
    fightLinePlayed = false;
    // The arm bodies leave the world.
    if (parts && parts->Count() >= 2) {
        for (uint32_t i = 0; i < 2; ++i) {
            void* body = (*parts)[i].body;
            if (body && entity::RigidBodyInWorld(body))
                entity::RigidBodyRemoveFromWorld(body);
        }
    }

    hud::SetContextByString(this, "Mega");
    health = std::min(std::max(maxHealth, 0.0f), kHalfHealth);
    hud::SnapMeterA();
    for (uint32_t name : kLevelEntities) {
        entity::Entity* e = entity::FindEntity(name);
        if (e && e->IsAlive())
            e->Release(true);
    }
    pair32C.Show(false, secondHalf);
    pair338.Show(false, secondHalf);
    pair32C.Show(true, false);
    pair338.Show(true, false);
    for (entity::Entity* rope : ropes) {
        if (!rope)
            continue;
        static_cast<entity::TargetRangeActor*>(rope)->PutAwayProps();
        rope->SetVisible(true, false, false, false);
    }
    tracking.ropesHeld.Force(0);
    if (ropes[0])
        static_cast<entity::TargetRangeActor*>(ropes[0])->SetTargetName(kRopeTargets[0]);
    if (ropes[2])
        static_cast<entity::TargetRangeActor*>(ropes[2])->SetTargetName(kRopeTargets[1]);
    while (markedTargets.Count() != 0)
        RemoveMarkedTarget(markedTargets[0]);
    game::SetPlayersTargeting(false);
    secondHalf = false;
    SelectBehavior();
    MKSetPlayerRadarPathsVisible(true);
    SetScriptState(kScriptStateFinal);
    if (auto* anim = static_cast<components::AnimComponent*>(GetCharacterComponent()))
        for (uint32_t layer : kAnimLayers)
            anim->StopLayer(layer);
    currentAnim = 0;
    if (auto* idle = static_cast<MKPhaseIdle*>(phases[kMKPhase_Idle])) {
        SwitchPhase(kMKPhase_Idle);
        idle->duration = g_megaKnightStartIdle.Get();
        SetCamera(1.0f, 0, false);
    }
}

// @func 0x00310980 MegaKnight::HandleMessage
void MegaKnight::HandleMessage(const entity::EntityMessage& msg)
{
    constexpr uint32_t kMsg_Ignored1 = 0x8D3A9BB0u;
    constexpr uint32_t kMsg_Ignored2 = 0x7258FFCDu;
    constexpr uint32_t kMsg_StartFight = ape::NameHash("StartPhase1");
    constexpr uint32_t kMsg_StartFinalHalf = ape::NameHash("StartPhase2");
    constexpr uint32_t kMsg_HidePair32C = 0xED5492E1u;
    constexpr uint32_t kMsg_HidePair338 = 0xBD942A62u;
    constexpr uint32_t kMsg_PhaseEventD = 0xD39C61BEu;
    constexpr uint32_t kMsg_TargetMiss = ape::NameHash("TargetMiss");
    constexpr uint32_t kMsg_RippleClipA = 0x2C2AB0A4u;
    constexpr uint32_t kMsg_RippleClipB = 0x2C249EFFu;
    constexpr uint32_t kMsg_Hit = 0x2CEDC177u;
    constexpr uint32_t kMsg_RopeTaken = ape::NameHash("TargetHit");
    constexpr uint32_t kMsg_InteractBegin = ape::NameHash("InteractBegin");
    constexpr uint32_t kMsg_InteractEnd = ape::NameHash("InteractEnd");
    // Senders: the middle rope's bucket and the outer ones (two names each).
    constexpr uint32_t kSender_Middle = 0x6499934Eu;
    constexpr uint32_t kSender_SideA[2] = {ape::NameHash("INST_ArrowBucketB04"), ape::NameHash("INST_ArrowBucketB02")};
    constexpr uint32_t kSender_SideB[2] = {ape::NameHash("INST_ArrowBucketB03"), ape::NameHash("INST_ArrowBucketB01")};
    constexpr uint32_t kPickupDef = ape::NameHash("HealthDynamic");   // NOTE: cached as the wind module's resource B on the console
    static const char* const kPhaseNames[kMKPhase_Count] = {
        "Idle", "Laser", "LaserQuick", "GroundSmash", "MonitorPlatform", "ShootPlatform",
        "BlockShot", "RopeAttached", "ShoulderHit", "Struggle", "TargetHit", "TowerShake"};

    auto runningPhase = [this]() -> MegaKnightPhase* {
        const uint32_t index = GetState(0);
        return index < kMKPhase_Count ? phases[index] : nullptr;
    };
    auto isSide = [](uint32_t name, const uint32_t (&names)[2]) { return name == names[0] || name == names[1]; };

    switch (msg.id) {
    case kMsg_Ignored1:
    case kMsg_Ignored2:
        return;
    case kMsg_StartFight:
        StartFight();
        return;
    case kMsg_StartFinalHalf:
        StartFinalHalf();
        return;
    case kMsg_HidePair32C:
        pair32C.Show(false, true);
        return;
    case kMsg_HidePair338:
        pair338.Show(false, true);
        return;
    case kMsg_PhaseEventD:
        if (MegaKnightPhase* phase = runningPhase())
            phase->OnEventD();
        return;
    case kMsg_TargetMiss:
        if (MegaKnightPhase* phase = runningPhase())
            phase->OnEventC();
        sly::StartObjectScript(0xBB6BD5ADu, nullptr, 0, true);
        return;
    case kMsg_RippleClipA:
    case kMsg_RippleClipB:
        if (floorRipple.entity && floorRipple.entity->GetCharacterComponent())
            MKPlayClip(floorRipple.entity, msg.id == kMsg_RippleClipA ? 0xEA9170ABu : 0xEFFE78B0u, 1.0f, 0.0f, false);
        return;
    case kMsg_Hit: {
        // A chance (Phase1/2HealthPercent) of a pickup where the boss stands.
        if (!msg.sender)
            return;
        const int32_t percent = std::min(std::max(int32_t(secondHalf ? g_megaKnightPhase1HealthPercent.Get()
                                                                     : g_megaKnightPhase2HealthPercent.Get()),
                                                  0),
                                         100);
        if (percent < int32_t(MKRandom16() % 100))
            return;
        SpawnAt(kPickupDef, transform);
        return;
    }
    case kMsg_RopeTaken: {
        if (!msg.sender)
            return;
        const uint32_t name = msg.sender->nameHash;
        if (name == kSender_Middle) {
            if (!armIntact[0] && !armIntact[2])
                resetRequested = true;
            static_cast<entity::TargetRangeActor*>(ropes[1])->PutAwayProps();
            return;
        }
        if (!isSide(name, kSender_SideA) && !isSide(name, kSender_SideB))
            return;
        // A side rope taken: the boss's line for the first and second time,
        // then the rope phase.
        ++field_2A8;
        if (field_2A8 == 1)
            sly::StartObjectScript(secondHalf ? 0xC1CF6318u : 0xC1CF6319u, nullptr, 0, true);
        else if (field_2A8 == 2)
            sly::StartObjectScript(secondHalf ? 0xC9810877u : 0xC9810878u, nullptr, 0, true);
        SwitchPhase(kMKPhase_RopeAttached);
        return;
    }
    case kMsg_InteractBegin:
    case kMsg_InteractEnd: {
        if (!msg.sender)
            return;
        const bool entering = msg.id == kMsg_InteractBegin;
        const uint32_t name = msg.sender->nameHash;
        int32_t bucket;
        if (name == kSender_Middle)
            bucket = 1;
        else if (isSide(name, kSender_SideA))
            bucket = 0;
        else if (isSide(name, kSender_SideB))
            bucket = 2;
        else
            return;
        tracking.state250.Request(entering, 0.0f);
        if (!entering) {
            tracking.field_1E8 = -1;
            MKSetPlayerRadarPathsVisible(true);
            return;
        }
        if (bucket == 1 && !armIntact[0] && !armIntact[2] && !field_2B0) {
            sly::StartObjectScript(0xB9105A82u, nullptr, 0, true);
            field_2B0 = true;
        }
        tracking.field_1E8 = bucket;
        MKSetPlayerRadarPathsVisible(false);
        return;
    }
    default:
        // Debug: a message named after a phase forces it (StateLocked is
        // lifted for the switch and set again).
        for (int i = 0; i < kMKPhase_Count; ++i) {
            if (!phases[i] || msg.id != ape::HashNameNoCase(kPhaseNames[i]))
                continue;
            g_megaKnightStateLocked.SetBool(false);
            SwitchPhase(uint32_t(i));
            g_megaKnightStateLocked.SetBool(true);
        }
        return;
    }
}

// @func 0x003059EC MegaKnight::BindTracking
void MegaKnight::BindTracking()
{
    tracking.camera = MKGameCamera();
    tracking.bone = FindBone(0x0021C5E0u);
}

// @func 0x0030D434 MegaKnight::BoneWorldTransform
void MegaKnight::BoneWorldTransform(int bone, ape::Matrix34& out) const
{
    const ape::world::ApeSkeletonBone* b = GetBone(bone);
    if (!b)
        return;
    ape::Matrix34 model = *b->model;
    ape::world::Matrix34Mul(out, model, object->GetWorld());
}

// @func 0x0030FC90 MegaKnight::SelectBehavior
void MegaKnight::SelectBehavior()
{
    const uint32_t base = secondHalf ? ape::NameHash("Phase1Arm0")
                                     : ape::NameHash("Phase2Arm0");
    const uint32_t armsDown = (armIntact[0] ? 1u : 0u) + (armIntact[2] ? 1u : 0u);
    behavior = nullptr;
    const ape::ApeTArray<MegaKnightBehavior*>& list = static_cast<const MegaKnightDef*>(def)->behaviors;
    for (uint32_t i = 0; i < list.Count(); ++i) {
        if (list[i]->nameHash == base + armsDown) {
            behavior = list[i];
            break;
        }
    }
    behaviorAction = 0;
}

// @func 0x00309440 MegaKnight::HurtPlayer
// Hits the player with a knockback hit from the boss (reaction `flags`,
// `damage` along `direction`); a player still standing afterwards is then
// thrown: its states reset, its body stopped and launched along `direction`
// (up when zero) with `impulse`. NOTE: `source` is not used, the boss is
// the hit's source; `dt` goes to the body's velocity change.
void MegaKnight::HurtPlayer(entity::Entity* source, uint32_t flags, float damage, float dt,
                            const ape::Vec3& direction, float impulse)
{
    (void)source;
    if (damage == 0.0f)
        return;
    entity::Entity* player = MKPlayerCharacter();
    if (!player || !player->IsAlive() || static_cast<entity::ScriptedEntity*>(player)->IsDead())
        return;

    entity::EntityHitRecord hit;
    hit.source = this;
    hit.reaction = flags;
    hit.damageBits = 0;
    hit.flags = uint16_t(3u << 13);
    if (classBits & 1)
        hit.flags |= entity::EntityHitRecord::kHit_FromPlayer;
    hit.vec10 = direction;
    hit.data.knock.amount = damage;
    hit.data.knock.knockback = impulse;
    static_cast<entity::ScriptedEntity*>(player)->OnHitCategory3(hit);

    if (!player->IsAlive() || static_cast<entity::ScriptedEntity*>(player)->IsDead())
        return;
    entity::EntityComponent* body = player->GetComponent00();
    if (!body || !(impulse > 0.0f))
        return;
    ape::Vec3 push = direction;
    if (push.x == 0.0f && push.y == 0.0f && push.z == 0.0f)
        push = kMKUp;

    player->SetState(0, 0);
    player->SetState(1, 2);
    // Cancel the body's motion, then launch it.
    const ape::Vec3 velocity = levels::ai::BodyVelocity(body);
    static_cast<components::PhysicsComponent*>(body)->StopMotion();
    levels::ai::BodySetVelocity(body, {-velocity.x, -velocity.y, -velocity.z, 0.0f}, dt);
    entity::PhysicsCompSetTarget(body, {push.x * impulse, push.y * impulse, push.z * impulse, 0.0f});
    levels::ai::BodySetRequestFlags(body, 0x40000000u);   // a launch is pending
    player->SetState(0, 1);
    player->SetState(1, 1);
    levels::ai::CharacterMarkAIJump(player);
}

// @func 0x0030E1E0 MegaKnight::ChooseNextPhase
// The player up high gets the monitor-platform phase, and in the second
// half a shown rope the rope phase. Otherwise the running behaviour's
// actions are played from behaviorAction on (wrapping) until one asks for a
// phase: cameras switch at once, stamp moves queue a stamp set around the
// player, moves start a volley, and pauses, counts, lasers and ground smashes
// set up their phase. After ten actions without a phase the boss idles one
// second. With a restart pending the list first skips to its next camera
// action.
uint32_t MegaKnight::ChooseNextPhase()
{
    constexpr int kMaxActions = 10;
    constexpr uint32_t kVolleyScript = 0xE9A7A1FBu;
    constexpr float kDegToRad = 0.0174533f;

    if (tracking.fightActive.Get())
        return kMKPhase_MonitorPlatform;

    int32_t next = -1;
    // NOTE: only the first rope there is is looked at.
    for (entity::Entity* rope : ropes) {
        if (!rope)
            continue;
        if (static_cast<entity::TargetRangeActor*>(rope)->RopeShown() && secondHalf)
            next = kMKPhase_RopeAttached;
        break;
    }

    auto* running = static_cast<MegaKnightBehavior*>(behavior);
    if (running && running->actions.Count() != 0 && next == -1 && !g_megaKnightStateLocked.Get()) {
        const uint32_t count = running->actions.Count();
        uint32_t index = uint32_t(behaviorAction);
        if (restartBehavior) {
            while (index != 0 && running->actions[index]->Kind() != 7) {
                if (++index >= count) {
                    index = 0;
                    break;
                }
            }
            restartBehavior = false;
        }

        auto* idle = static_cast<MKPhaseIdle*>(phases[kMKPhase_Idle]);
        bool chosen = false;
        for (int iteration = 0; !chosen;) {
            MegaKnightAction* action = running->actions[index];
            switch (action->Kind()) {
            case 7: {   // camera
                auto* camera = static_cast<MegaKnightCameraAction*>(action);
                SetCamera(camera->easeIn, camera->name, true);
                break;
            }
            case 5:     // count: wait for the stamps
            case 6: {   // pause
                if (action->Kind() == 5 && stampManager) {
                    const uint32_t stamps = uint32_t(static_cast<MegaKnightCountAction*>(action)->count);
                    if (stampManager->volleyShots != 0 || stampManager->landed.Count() > stamps ||
                        stampManager->pending.Count() != 0) {
                        idle->waitForStamps = true;
                        idle->stampCount = stamps;
                    }
                }
                // NOTE: both read the action's word at +0x04 as the idle time
                // (the count action's count, always 0, as a float).
                if (action->Kind() == 6) {
                    idle->duration = static_cast<MegaKnightPauseAction*>(action)->time;
                } else {
                    const int32_t bits = static_cast<MegaKnightCountAction*>(action)->count;
                    std::memcpy(&idle->duration, &bits, sizeof bits);
                }
                next = kMKPhase_Idle;
                chosen = true;
                break;
            }
            case 3: {   // a stamp set around the player
                if (!stampManager)
                    break;
                auto* move = static_cast<MegaKnightStampMoveAction*>(action);
                const auto* knightDef = static_cast<const MegaKnightDef*>(def);
                const MegaKnightStampSet* set = nullptr;
                for (MegaKnightStampSet* candidate : knightDef->stampSets)
                    if (candidate && candidate->nameHash == move->target) {
                        set = candidate;
                        break;
                    }
                if (!set)
                    break;
                entity::Entity* player = MKPlayerCharacter();
                ape::Matrix34 frame = player ? player->transform : ape::world::kWorldIdentity;
                if (move->stamp.type == MegaKnightStamp::kOffset) {
                    ape::Vec3 offset{move->unitSize * move->stamp.a, 0.0f, move->unitSize * move->stamp.b, 0.0f};
                    ape::Matrix34TransformPointInPlace(offset, frame);
                    frame.translation = {offset.x, offset.y, offset.z, frame.translation.pad};
                } else if (move->stamp.type == MegaKnightStamp::kAngle) {
                    ape::Matrix34 turn = ape::world::kWorldIdentity;
                    ape::Matrix34RotationY(move->stamp.a * kDegToRad, turn);
                    ape::Matrix34 turned = frame;
                    ape::Matrix34MulRotation(turned, turn, frame);
                    ape::Vec3 offset{0.0f, 0.0f, move->unitSize * move->stamp.b, 0.0f};
                    ape::Matrix34RotateVectorInPlace(offset, turned);
                    turned.translation = {frame.translation.x + offset.x, frame.translation.y + offset.y,
                                          frame.translation.z + offset.z, frame.translation.pad};
                    frame = turned;
                }
                stampManager->QueueStamp(set, move->unitSize, move->timeScalar, &move->params, frame, move->field_64);
                break;
            }
            case 2: {   // a volley at the player
                if (!stampManager)
                    break;
                if (stampManager->volleyShots != 0 || stampManager->landed.Count() != 0 ||
                    stampManager->pending.Count() != 0) {
                    // Busy: idle until the missiles are down, then this action again.
                    idle->waitForStamps = true;
                    idle->stampCount = 0;
                    next = kMKPhase_Idle;
                    chosen = true;
                    index = index == 0 ? count - 1 : index - 1;
                    break;
                }
                auto* move = static_cast<MegaKnightMoveAction*>(action);
                if (move->field_04 == 0)
                    break;
                stampManager->volleyShots = int32_t(move->field_04);
                stampManager->field_60 = int32_t(move->field_04);
                stampManager->field_70 = move->positionA;
                stampManager->field_80 = move->positionB;
                stampManager->volleyParams = move->params;
                StartObjectScript(kVolleyScript, nullptr, 0, true);
                break;
            }
            case 1:     // laser
                static_cast<MKPhaseLaser*>(phases[kMKPhase_Laser])->duration =
                    static_cast<MegaKnightLaserAction*>(action)->time;
                next = kMKPhase_Laser;
                chosen = true;
                break;
            case 0:     // ground smash, while an outer arm stands
                if (armIntact[0] || armIntact[2]) {
                    auto* smash = static_cast<MKPhaseGroundSmash*>(phases[kMKPhase_GroundSmash]);
                    const char* sequence = static_cast<MegaKnightGroundSmashAction*>(action)->sequence;
                    smash->pattern.Clear();
                    for (const char* c = sequence; *c; ++c)
                        smash->pattern.PushBack(*c);
                    std::strcpy(smash->patternText, sequence);
                    smash->patternIndex = 0;
                    smash->field_59 = false;
                    next = kMKPhase_GroundSmash;
                    chosen = true;
                }
                break;
            default:
                break;
            }
            if (++index >= count)
                index = 0;
            if (!chosen && ++iteration >= kMaxActions) {
                idle->duration = 1.0f;
                next = kMKPhase_Idle;
                chosen = true;
            }
        }
        behaviorAction = int32_t(index);
    }
    return next == -1 ? uint32_t(kMKPhase_Idle) : uint32_t(next);
}

// @func 0x00307CC8 MegaKnight::SpawnAt
entity::Entity* MegaKnight::SpawnAt(uint32_t defName, const ape::Matrix34& transform)
{
    entity::EntityDef* spawnDef = entity::FindEntityDef(defName);
    if (!spawnDef)
        return nullptr;
    entity::EntityPlacement placement(nullptr, nullptr);
    placement.AdoptDef(spawnDef);
    placement.transform = transform;
    return entity::SpawnFromDef(spawnDef, placement);
}

// Script state the retired arm markers play.
constexpr uint32_t kArmMarker_Retire = ape::NameHash("Despawn");

// @func 0x00311590 MegaKnight::SetArmMarker
void MegaKnight::SetArmMarker(uint32_t arm, bool on)
{
    if (arm >= 3)
        return;
    Spawner* spawner = armSpawners[secondHalf ? 0 : 1][arm];
    auto retireMarker = [this]() {
        if (!armObject)
            return;
        armObject->SetTimeScale(kArmMarker_Retire, true);
        retiredArmObjects.PushBack(armObject);
        armObject = nullptr;
    };
    if (!spawner || !on) {
        if (!on)
            retireMarker();
        return;
    }
    retireMarker();
    const char* defName = spawner->SpawnDefName();
    armObject = SpawnAt(ape::HashNameNoCase(defName ? defName : ""), MKSpawnPointTransform(spawner));
    // NOTE: the console takes the reference without checking for a failed spawn.
    if (armObject)
        armObject->AddRef();
}

} // namespace gameplay
} // namespace sly
