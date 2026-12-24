// openTIT - Racer behaviour (vtable 0x00B0E428) and the spawner race tracker.
#include "sly/levels/ai/AIBehaviours.h"
#include "ape/core/ApeString.h"

#include <cmath>

#include "ape/math/ApeMath.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeInstances.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/PropEntities.h"
#include "sly/game/hud/HudManager.h"
#include "sly/levels/ai/AIHooks.h"

namespace sly {
namespace levels {
namespace ai {

namespace {

constexpr uint32_t kMsg_Kill = ape::NameHash("Death");
constexpr uint32_t kBone_Effect = 0x001F0BAFu;   // NOTE: bone name unknown
constexpr uint32_t kRacerTypeBit = 0x200u;       // entity type bit 9 (+0xC0): racer

RacerAI* RacerOf(Entity* entity)
{
    if (!entity || !(entity->typeBits[0] & kRacerTypeBit))
        return nullptr;
    return dynamic_cast<RacerAI*>(entity->listener);
}

bool IsRacingEntity(const Entity* entity)
{
    return entity && (entity->typeBits[0] & kRacerTypeBit) && CharacterHealth(entity) > 0.0f;
}

constexpr float kTwoPi = 6.283f;
constexpr float kPi = 3.1415f;
constexpr uint32_t kHud_Race = ape::NameHash("ScoreMenu");  // NOTE: element name unknown

// The racer's vehicle body: racers drive SystemCrackerDrone entities (type bit 9).
entity::SystemCrackerDrone* Vehicle(Entity* entity)
{
    return entity && (entity->typeBits[0] & kRacerTypeBit) ? static_cast<entity::SystemCrackerDrone*>(entity) : nullptr;
}

float WrapAngle(float angle)
{
    if (angle < 0.0f)
        angle += kTwoPi;
    if (angle > kTwoPi)
        angle -= kTwoPi;
    return angle;
}

// Heading (about the up axis) of a direction on the ground plane.
float HeadingOf(float x, float z)
{
    return std::atan2(x, z);
}

float Random() { return ape::RandomUnit(ape::g_gameRandom); }

// The player closest to `entity` (the first one wins ties).
Entity* NearestPlayer(const Entity* entity)
{
    Entity* nearest = nullptr;
    float nearestDist = 0.0f;
    for (int i = 0; i < entity::PlayerCount(); ++i) {
        Entity* player = entity::PlayerEntity(i);
        if (!player)
            continue;
        const ape::Vec3& a = entity->transform.translation;
        const ape::Vec3& b = player->transform.translation;
        const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
        const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (!nearest || dist < nearestDist) {
            nearest = player;
            nearestDist = dist;
        }
    }
    return nearest;
}

void SetSteering(Entity* entity, float heading)
{
    if (entity::SystemCrackerDrone* vehicle = Vehicle(entity)) {
        vehicle->wantedHeading = heading;
        vehicle->throttle = 1.0f;
    }
}

// The racer's race state lives on its spawner.
RaceTracker* TrackerOf(Entity* entity, SpawnerRef** spawnerOut = nullptr)
{
    SpawnerRef* spawner = entity ? EntitySpawner(entity) : nullptr;
    if (spawnerOut)
        *spawnerOut = spawner;
    return spawner ? SpawnerRaceTracker(spawner) : nullptr;
}

} // namespace

// @func 0x0002B870 RaceTracker::RaceTracker
RaceTracker::RaceTracker(SpawnerRef* spawner)
{
    ape::Vec3 centre;
    float radius = 0.0f;
    if (!SpawnerArea(spawner, centre, radius))
        return;
    for (ape::world::ApeSplineInstance* candidate = NextLevelSplineInstance(nullptr); candidate;
         candidate = NextLevelSplineInstance(candidate)) {
        const ape::Vec3& origin = candidate->GetLocal().translation;
        const float dx = origin.x - centre.x, dy = origin.y - centre.y, dz = origin.z - centre.z;
        if (std::sqrt(dx * dx + dy * dy + dz * dz) < radius) {
            spline = candidate;
            return;
        }
    }
}

// @func 0x0002B618 RaceTracker::UpdateRanking
void RaceTracker::UpdateRanking(SpawnerRef* spawner)
{
    const int count = SpawnerLiveCount(spawner);
    // One bubble pass per call: racers drift into order over a few frames.
    for (int i = 0; i < count; ++i) {
        Entity* current = SpawnerLive(spawner, i);
        Entity* previous = i > 0 ? SpawnerLive(spawner, i - 1) : nullptr;
        if (!IsRacingEntity(current))
            continue;
        RacerAI* racer = dynamic_cast<RacerAI*>(current->listener);
        if (!racer)
            continue;
        if (spline)
            racer->progress = spline->FindClosestParam(current->Position(), nullptr, nullptr);
        RacerAI* ahead = (previous && (previous->typeBits[0] & kRacerTypeBit))
                             ? dynamic_cast<RacerAI*>(previous->listener)
                             : nullptr;
        if (ahead && racer->progress < ahead->progress)
            SpawnerSwapLive(spawner, i - 1, i);
    }
    int place = 0;
    for (int i = 0; i < count; ++i) {
        Entity* racerEntity = SpawnerLive(spawner, i);
        if (!IsRacingEntity(racerEntity))
            continue;
        if (RacerAI* racer = RacerOf(racerEntity))
            racer->SetRacePosition(static_cast<float>(place));
        ++place;
    }
}

// @func 0x0002BA28 RacerAI::~RacerAI
// @func 0x0002BAA4 RacerAI::~RacerAI (deleting)
RacerAI::~RacerAI()
{
    // Leave the ranking with a final update.
    SpawnerRef* spawner = entity ? EntitySpawner(entity) : nullptr;
    if (RaceTracker* race = spawner ? SpawnerRaceTracker(spawner) : nullptr)
        race->UpdateRanking(spawner);
}

// @func 0x0002BB38 RacerAI::Attach
void RacerAI::Attach(Entity* newEntity)
{
    constexpr uint32_t kHud_Race = ape::NameHash("ScoreMenu");  // NOTE: element name unknown
    constexpr int kState_Start = static_cast<int>(ape::NameHash("Spawned"));  // NOTE: a hash used as state id
    AIController::Attach(newEntity);
    hud = hud::Find(kHud_Race);
    EntitySetEngaged(entity, true);
    AnimControllerSetEngaged(entity, true);
    leashRadius = 3.0f;
    state = kState_Start;
    field_1C = kState_Start;
    settings = nullptr;
    flags1 |= kF1_Hit;
    fleeTime = 0.0f;
    chaseTime = 0.0f;
    racerFlags &= ~kRacer_Bounce;
    bounceNormal = ape::Vec3{};
    const bool racer = (entity->typeBits[0] & kRacerTypeBit) != 0;
    if (racer && RacerHasVehicle(entity))
        racerFlags |= kRacer_Racing;
    else
        racerFlags &= ~kRacer_Racing;
    racerFlags &= ~kRacer_Bit30;
    EnterState();
}

// @func 0x0002BCB4 RacerAI::Update
void RacerAI::Update(float dt)
{
    if (hud && HudObjectPausesAI(hud))
        return;
    if (entity->flags & (0x40u | 0x20u))
        return;
    AIController::Update(dt);
    PreUpdate(dt);
}

// @func 0x0002BD64 RacerAI::PreUpdate
void RacerAI::PreUpdate(float dt)
{
    (void)dt;
    // NOTE: the console looks the bone up but does nothing with it.
    const int bone = entity->FindBone(kBone_Effect);
    if (bone >= 0)
        (void)entity->GetBone(bone);
}

// @func 0x0002BDB8 RacerAI::OnMessage
void RacerAI::OnMessage(const entity::EntityMessage& msg)
{
    if (msg.id == kMsg_Kill) {
        SpawnerRef* spawner = EntitySpawner(entity);
        if (RaceTracker* race = spawner ? SpawnerRaceTracker(spawner) : nullptr)
            race->UpdateRanking(spawner);
    }
    AIController::OnMessage(msg);
}

// @func 0x0002BE48 RacerAI::OnDamaged
void RacerAI::OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info)
{
    (void)kind;
    if (amount > 0.0f && entity && (entity->typeBits[0] & 0x2u))
        EntityDamage(entity, amount, info->source, 0);
}

// @func 0x0002BED0 RacerAI::IsCharacterDead
bool RacerAI::IsCharacterDead()
{
    return false;
}

// @func 0x0002BF14 RacerAI::ChooseState
void RacerAI::ChooseState() {}

// @func 0x0002BED8 RacerAI::OnScriptCommand
void RacerAI::OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value)
{
    (void)arg1; (void)arg2; (void)value;
    // Script commands are racer states.
    SetState(static_cast<int>(command));
}

// @func 0x0002BF1C RacerAI::Think
bool RacerAI::Think(float dt)
{
    (void)dt;
    return false;
}

// @func 0x0002E4F8 RacerAI::ExitState
void RacerAI::ExitState() {}

// @func 0x0002BF50 RacerAI::EnterState
void RacerAI::EnterState()
{
    AIController::EnterState();
    entity::SystemCrackerDrone* vehicle = Vehicle(entity);
    switch (static_cast<uint32_t>(state)) {
    case kRacerState_Mounted:
        racerFlags &= ~kRacer_Bit30;
        if (vehicle)
            vehicle->turretFiring = false;
        break;
    case kRacerState_Wander:
        orbitAngle = Random() * kTwoPi;
        orbitRadius = Random() * 10.0f + 5.0f;
        if (vehicle && vehicle->fireRate > 0.0f)
            actionTime = (1.0f / vehicle->fireRate) * Random();   // stagger the first shot
        chaseTime = Random() * 3.0f + 5.0f;
        break;
    case kRacerState_Rank: {
        SpawnerRef* spawner = nullptr;
        if (RaceTracker* race = TrackerOf(entity, &spawner))
            race->UpdateRanking(spawner);
        break;
    }
    case kRacerState_Stack:
        if (vehicle)
            vehicle->stacking = true;
        entity->classBits |= 0x20000;   // NOTE: class bit 17, meaning unknown
        break;
    case kRacerState_Strafe:
        orbitAngle = Random() * (kPi * 0.5f) - kPi * 0.25f;
        actionTime = 0.0f;
        orbitRadius = Random() * 3.0f + 2.0f;
        break;
    case kRacerState_Flee:
        fleeTime = 0.0f;
        break;
    case kRacerState_Race: {
        SpawnerRef* spawner = EntitySpawner(entity);
        if (!spawner) {
            SetState(static_cast<int>(kRacerState_Chase));
            break;
        }
        RaceTracker* race = SpawnerRaceTracker(spawner);
        if (!race) {
            race = new RaceTracker(spawner);
            SpawnerSetRaceTracker(spawner, race);
        }
        race->UpdateRanking(spawner);
        // Racers pass through one another.
        entity->SetRenderId(RacerCollisionGroup());
        break;
    }
    case kRacerState_241C53:
        if (vehicle) {
            vehicle->field_29D = false;
            vehicle->field_29E = true;
        }
        break;
    case kRacerState_Chase:
        chaseTime = 0.0f;
        break;
    case kRacerState_Orbit:
        orbitAngle = Random() * (kPi * 0.5f) - kPi * 0.25f;
        actionTime = 0.0f;
        orbitRadius = -(Random() * 10.0f + 5.0f);
        break;
    default:
        break;
    }
}

// @func 0x0002E130 RacerAI::UpdateState
void RacerAI::UpdateState(float dt)
{
    AIController::UpdateState(dt);
    if (hud::HudObject* raceHud = hud::Find(kHud_Race))
        if (HudObjectPausesAI(raceHud))
            return;

    switch (static_cast<uint32_t>(state)) {
    case kRacerState_Wander:
        UpdateWander(dt);
        break;
    case kRacerState_Meander:
        UpdateMeander();
        break;
    case kRacerState_Strafe:
        UpdateStrafe(dt);
        break;
    case kRacerState_WaitPlayer:
        // Start racing once the player is roughly level with the racer.
        if (Entity* player = entity::PlayerEntity(0)) {
            const float dy = player->transform.translation.y - entity->transform.translation.y;
            if (dy > -4.0f && dy < 4.0f)
                SetState(static_cast<int>(kRacerState_Race));
        }
        break;
    case kRacerState_Mounted:
        racerFlags &= ~kRacer_Bit30;
        if (entity::EntityComponent* skin = entity::EntitySkin(entity)) {
            entity::SkinSetFlag30(skin, true);
            entity::SystemCrackerDrone* vehicle = Vehicle(entity);
            if (vehicle && vehicle->parent) {
                // The turret faces the way the body faces.
                const ape::Vec3& forward = entity->transform.zAxis;
                const float inv = 1.0f / std::sqrt(forward.z * forward.z + forward.x * forward.x + forward.y * forward.y);
                vehicle->turretHeading = HeadingOf(forward.x * inv, forward.z * inv) + vehicle->turretHeadingOffset;
            }
        }
        break;
    case kRacerState_Flee:
        racerFlags &= ~kRacer_Bit30;
        if (entity::SystemCrackerDrone* vehicle = Vehicle(entity))
            vehicle->turretFiring = false;
        UpdateFlee(dt);
        break;
    case kRacerState_Race:
        UpdateRace();
        break;
    case kRacerState_AlignMove:
        AlignMoveHeading();
        break;
    case kRacerState_Chase:
        UpdateChase(dt);
        UpdateTurretAim();
        break;
    case kRacerState_Orbit:
        UpdateOrbit(dt);
        break;
    default:
        break;
    }
}

namespace {

// A pending bounce turns the racer away from the contact: the stored normal
// is normalised and nudged by a small random direction, and the heading
// follows the result. Returns false when no bounce was pending.
bool TakeBounceDirection(RacerAI& racer, ape::Vec3& normal)
{
    if (!(racer.racerFlags & RacerAI::kRacer_Bounce))
        return false;
    racer.racerFlags &= ~RacerAI::kRacer_Bounce;
    ape::Vec3& n = racer.bounceNormal;
    const float len = std::sqrt(n.z * n.z + n.x * n.x + n.y * n.y);
    if (!(len > 0.001f))
        return false;
    const float inv = 1.0f / len;
    n = { n.x * inv, n.y * inv, n.z * inv, n.pad };
    normal = n;
    return true;
}

void BounceRandomly(RacerAI& racer, entity::SystemCrackerDrone* vehicle)
{
    ape::Vec3 n;
    if (!TakeBounceDirection(racer, n) || !vehicle)
        return;
    float rx = Random() * 2.0f - 1.0f;
    float ry = Random() * 2.0f - 1.0f;
    float rz = Random() * 2.0f - 1.0f;
    const float rinv = 1.0f / std::sqrt(rz * rz + rx * rx + ry * ry);
    const float x = rx * rinv * 0.1f + n.x;
    const float z = rz * rinv * 0.1f + n.z;
    vehicle->wantedHeading = HeadingOf(x, z);
}

} // namespace

// @func 0x0002C518 RacerAI::UpdateOrbit
void RacerAI::UpdateOrbit(float dt)
{
    if (Entity* player = NearestPlayer(entity)) {
        // A point on a circle around the player, swaying sideways over time.
        const ape::Matrix34& frame = player->transform;
        const float c = ape::FastCos(orbitAngle), s = ape::FastSin(orbitAngle);
        const float sway = ape::FastSin(actionTime) * 5.0f;
        const float px = (frame.zAxis.x * c + frame.xAxis.x * s) * orbitRadius + frame.translation.x + frame.xAxis.x * sway;
        const float pz = (frame.zAxis.z * c + frame.xAxis.z * s) * orbitRadius + frame.translation.z + frame.xAxis.z * sway;
        const float dx = px - entity->transform.translation.x;
        const float dz = pz - entity->transform.translation.z;
        if (std::sqrt(dz * dz + dx * dx) > 0.001f) {
            SetSteering(entity, HeadingOf(dx, dz));
            BounceRandomly(*this, Vehicle(entity));
        }
    }
    actionTime += dt;
}

// @func 0x0002C9A8 RacerAI::UpdateMeander
void RacerAI::UpdateMeander()
{
    entity::SystemCrackerDrone* vehicle = Vehicle(entity);
    if (vehicle)
        vehicle->wantedHeading = WrapAngle(vehicle->wantedHeading + Random() * 0.6283f - 0.31415f);
    BounceRandomly(*this, vehicle);
}

// @func 0x0002CC64 RacerAI::Shoot
void RacerAI::Shoot()
{
    entity::SystemCrackerDrone* vehicle = Vehicle(entity);
    if (!vehicle)
        return;
    // The shot is spawned where the racer is, without a name or player slot.
    entity::EntityPlacement placement;
    placement.bits84 = 0x80000000u | (0xFFu << 21);
    placement.transform = entity->transform;
    entity::SpawnEntity(vehicle->shotDefName, placement);
    actionTime = 0.0f;
}

// @func 0x0002CEB0 RacerAI::UpdateWander
void RacerAI::UpdateWander(float dt)
{
    entity::SystemCrackerDrone* vehicle = Vehicle(entity);
    if (vehicle) {
        vehicle->throttle = Random() * 0.4f + 0.8f;
        if (vehicle->fireRate > 0.0f && 1.0f / vehicle->fireRate < actionTime)
            Shoot();
        actionTime += dt;
    }
    // Bounces reflect the current heading off the contact.
    ape::Vec3 n;
    if (!TakeBounceDirection(*this, n) || !vehicle)
        return;
    const float s = ape::FastSin(vehicle->wantedHeading), c = ape::FastCos(vehicle->wantedHeading);
    const float along = c * n.z + s * n.x + n.y * 0.0f;
    if (along < 0.0f) {
        const float x = s - n.x * along * 2.0f;
        const float y = 0.0f - n.y * along * 2.0f;
        const float z = c - n.z * along * 2.0f;
        if (std::sqrt(z * z + x * x + y * y) > 0.01f)
            vehicle->wantedHeading = HeadingOf(x, z);
    }
}

// @func 0x0002D130 RacerAI::UpdateStrafe
void RacerAI::UpdateStrafe(float dt)
{
    if (Entity* player = NearestPlayer(entity)) {
        const ape::Vec3& self = entity->transform.translation;
        const ape::Vec3& other = player->transform.translation;
        float ax = self.x - other.x, ay = self.y - other.y, az = self.z - other.z;
        const float len = std::sqrt(az * az + ax * ax + ay * ay);
        if (len > 0.001f) {
            const float inv = 1.0f / len;
            ax *= inv;
            az *= inv;
            ay *= inv;
            // Sideways (on the ground plane), to the side `orbitAngle` picks.
            float sx = orbitAngle * az, sz = -(orbitAngle * ax);
            const float sinv = 1.0f / std::sqrt(sz * sz + sx * sx + 0.0f);
            sx *= sinv;
            sz *= sinv;
            // Drift towards the spot at `orbitRadius` from the player, mostly
            // keeping the current course.
            const float x = ((ax * orbitRadius + other.x) - self.x) * 0.1f + entity->transform.zAxis.x * 0.7f + sx * 0.2f;
            const float z = ((az * orbitRadius + other.z) - self.z) * 0.1f + entity->transform.zAxis.z * 0.7f + sz * 0.2f;
            if (entity::SystemCrackerDrone* vehicle = Vehicle(entity)) {
                vehicle->wantedHeading = HeadingOf(x, z);
                vehicle->throttle = 1.0f;
                if (vehicle->fireRate > 0.0f && 1.0f / vehicle->fireRate < actionTime)
                    Shoot();
                BounceRandomly(*this, vehicle);
            }
        }
    }
    actionTime += dt;
}

// @func 0x0002D618 RacerAI::UpdateFlee
void RacerAI::UpdateFlee(float dt)
{
    if (Entity* player = NearestPlayer(entity)) {
        const float dx = player->transform.translation.x - entity->transform.translation.x;
        const float dz = player->transform.translation.z - entity->transform.translation.z;
        const float len = std::sqrt(dz * dz + dx * dx + 0.0f);
        if (len > 0.001f) {
            // Away from the player, weaving a quarter turn either way every two seconds.
            const float away = HeadingOf(-dx, -dz);
            const float weave = ape::FastSin(fleeTime * kTwoPi * 0.5f) * kPi * 0.25f;
            SetSteering(entity, WrapAngle(weave + away));
        }
    }
    fleeTime += dt;
    if (fleeTime > 4.0f)
        fleeTime -= 4.0f;
}

// @func 0x0002D9B8 RacerAI::UpdateRace
void RacerAI::UpdateRace()
{
    SpawnerRef* spawner = EntitySpawner(entity);
    if (!spawner) {
        SetState(static_cast<int>(kRacerState_Chase));
        return;
    }
    RaceTracker* race = SpawnerRaceTracker(spawner);
    if (!race || !race->spline)
        return;
    // Head for the point of the track that matches the racer's place:
    // spread evenly, or squeezed into a band whose width grows with the
    // number of racers.
    const int racers = SpawnerLiveCount(spawner);
    float t = (racePosition + 1.0f) / (static_cast<float>(racers) + 2.0f);
    const float centre = std::min(std::max(race->playerParam, 0.151f), 0.849f);
    float width = 0.3f;
    if (racers < 8)
        width = 0.2f;
    if (racers < 5)
        width = 0.1f;
    if (racers < 2)
        width = 0.0f;
    if (race->playerNear)
        t = width * (t - 0.5f) + centre;
    ape::Vec3 goal;
    race->spline->EvaluatePosition(t, goal, false);
    const float dx = goal.x - entity->transform.translation.x;
    const float dz = goal.z - entity->transform.translation.z;
    const float dist = std::sqrt(dz * dz + dx * dx + 0.0f);
    if (!(dist > 0.001f))
        return;
    if (entity::SystemCrackerDrone* vehicle = Vehicle(entity)) {
        vehicle->wantedHeading = HeadingOf(dx, dz);
        vehicle->throttle = 1.0f;
        if (dist < 1.0f)
            vehicle->throttle = dist;   // ease in on the goal
        if (dist > 10.0f)
            vehicle->throttle = 0.3f;
    }
}

// @func 0x0002DC20 RacerAI::UpdateTurretAim
void RacerAI::UpdateTurretAim()
{
    entity::SystemCrackerDrone* vehicle = Vehicle(entity);
    if (!vehicle || !vehicle->turretModel)
        return;
    bool firing = false;
    Entity* player = NearestPlayer(entity);
    if (player && vehicle->health >= 0.0f) {
        const float dx = player->transform.translation.x - vehicle->transform.translation.x;
        const float dy = player->transform.translation.y - vehicle->transform.translation.y;
        const float dz = player->transform.translation.z - vehicle->transform.translation.z;
        const float dist = std::sqrt(dz * dz + dx * dx + dy * dy);
        // Armed racers whose own model is not the turret aim at players in range.
        const ape::world::ApeObj* object = vehicle->object;
        if (dist > 0.001f && dist < vehicle->aimRange && (racerFlags & kRacer_Racing) && object &&
            vehicle->turretModel != object->GetDef()->GetAnimHash()) {
            vehicle->turretHeading = HeadingOf(dx * (1.0f / dist), dz * (1.0f / dist));
            firing = true;
        }
    }
    vehicle->turretFiring = firing;
}

// @func 0x0002DE70 RacerAI::UpdateChase
void RacerAI::UpdateChase(float dt)
{
    if (Entity* player = NearestPlayer(entity)) {
        const float dx = player->transform.translation.x - entity->transform.translation.x;
        const float dz = player->transform.translation.z - entity->transform.translation.z;
        const float dist = std::sqrt(dz * dz + dx * dx + 0.0f);
        if (dist > 0.001f) {
            float heading = HeadingOf(dx, dz);
            if (dist < 5.0f)
                heading = WrapAngle(ape::FastSin(chaseTime * kTwoPi) * kPi * 0.25f + heading);   // weave up close
            else
                chaseTime = 0.0f;
            SetSteering(entity, heading);
        }
    }
    chaseTime += dt;
    if (chaseTime > 4.0f)
        chaseTime -= 4.0f;
}

// @func 0x0002D8C8 RacerAI::AlignMoveHeading
void RacerAI::AlignMoveHeading()
{
    const ape::Vec3& forward = entity->transform.zAxis;
    const float len = std::sqrt(forward.z * forward.z + forward.x * forward.x + 0.0f);
    if (!(len > 0.001f))
        return;
    const float inv = 1.0f / len;
    const float heading = std::atan2(forward.x * inv, forward.z * inv);
    if (entity && entity->HasTypeBit(9))
        EntitySetMoveHeading(entity, heading, 1.0f);
}

} // namespace ai
} // namespace levels
} // namespace sly
