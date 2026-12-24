// openTIT - The West boss's attacks: throwing, the arm and the mines
// (0x000B2C00-0x000B7574; see WestBoss.h).
#include "sly/entity/WestBoss.h"

#include "sly/entity/LaserFieldEntity.h"
#include "sly/entity/EntityHooks.h"
#include "sly/gameplay/Lasers.h"
#include "sly/levels/ai/AIHooks.h"
#include "sly/physics/PhysicsQuery.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/spline/ApeSpline.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kVar_Arm = 0xB0F92970u;          // boss script variable bound to the arm entity
constexpr uint32_t kState_Discard = ape::NameHash("Despawn");  // state thrown entities are sent to when dropped
constexpr float kPi = 3.1415927f;

ape::Vec3 Sub(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }

bool SameXYZ(const ape::Vec3& a, const ape::Vec3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

// Inverse of a rigid transform.
ape::Matrix34 InverseRigid(const ape::Matrix34& m)
{
    ape::Matrix34 inv{};
    inv.xAxis = {m.xAxis.x, m.yAxis.x, m.zAxis.x, 0.0f};
    inv.yAxis = {m.xAxis.y, m.yAxis.y, m.zAxis.y, 0.0f};
    inv.zAxis = {m.xAxis.z, m.yAxis.z, m.zAxis.z, 0.0f};
    const ape::Vec3& t = m.translation;
    inv.translation = {-(t.x * inv.xAxis.x + t.y * inv.yAxis.x + t.z * inv.zAxis.x),
                       -(t.x * inv.xAxis.y + t.y * inv.yAxis.y + t.z * inv.zAxis.y),
                       -(t.x * inv.xAxis.z + t.y * inv.yAxis.z + t.z * inv.zAxis.z), 0.0f};
    return inv;
}

ape::Matrix34 Mul(const ape::Matrix34& a, const ape::Matrix34& b)
{
    ape::Matrix34 out;
    ape::world::Matrix34Mul(out, a, b);
    return out;
}

ape::Vec3 PlayerPosition()
{
    if (Entity* player = PlayerEntity(0))
        return player->Position();
    return {0.0f, 0.0f, 0.0f, 0.0f};
}

// The part things are thrown from: a locator of the owner's geometry, else
// a bone, else a sub-object (inline in the attack constructors).
void ResolvePart(Entity* owner, uint32_t part, const ape::world::ApeLocator*& locator, int32_t& bone,
                 ape::world::ApeObj*& object)
{
    if (part == 0)
        return;
    if (owner->object) {
        if (ape::world::ApeDef* def = owner->object->GetDef()) {
            if (def->m_locators) {
                locator = def->m_locators->Find(part);
                if (locator)
                    return;
            }
        }
    }
    bone = owner->FindBone(part);
    if (bone == -1)
        object = EntityFindObject(owner, part);
}

// Frame of the part with `offset` applied. NOTE: stands for the attach
// frame helper 0x0049FFE0 (outside this module): a locator hangs from its
// bone (or the entity), a bone or sub-object gives its world frame.
ape::Matrix34 PartFrame(const Entity* owner, const ape::world::ApeLocator* locator, int32_t bone,
                        const ape::world::ApeObj* object, const ape::Vec3& offset)
{
    const ape::Vec4 noRotation{0.0f, 0.0f, 0.0f, 1.0f};
    if (locator) {
        ape::Matrix34 local = locator->transform;
        local.translation = {local.translation.x + offset.x, local.translation.y + offset.y,
                             local.translation.z + offset.z, 0.0f};
        return Mul(local, owner->BoneTransform(locator->bone, true, true));
    }
    return owner->AttachTransform(bone, object, noRotation, offset);
}

// A thrown entity: a laser field of `def` flying from `frame` to `target`
// in `flightTime` seconds (inline in 0x000B3A60 and 0x000B6208).
Entity* ThrowEntity(LaserFieldDef* def, const char* name, const ape::Matrix34& frame, const ape::Vec3& target,
                    float flightTime)
{
    EntityPlacement placement(nullptr, def, nullptr, frame, ape::world::kWorldUnitScale, true, false, 0);
    LaserFieldInstanceDesc desc(name, def);
    placement.FillInstanceDesc(desc);
    desc.start = frame.translation;
    desc.target = target;
    desc.flightTime = flightTime;
    auto* thrown = new LaserFieldEntity(desc);
    thrown->OnSpawn();
    return thrown;
}

// Binds (or with null, clears) an object variable of the boss's script to
// an entity's world object.
void BindScriptVar(Entity* owner, uint32_t var, Entity* entity)
{
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(owner->GetAnimScript());
    if (!script)
        return;
    ape::ApeAnimScriptVar* found = script->FindVar(var);
    if (!found || found->GetType() != ape::AnimScriptVarType::Object)
        return;
    auto* objectVar = static_cast<ape::ApeAnimScriptObjectVar*>(found);
    objectVar->SetSceneObject(entity ? entity->object : nullptr);
    objectVar->SetAnimController(entity ? entity->animController : nullptr);
}

LaserFieldDef* FindThrowableDef(uint32_t name)
{
    EntityDef* def = FindEntityDef(name);
    return (def && (def->classBits & kDefClass_LaserField)) ? static_cast<LaserFieldDef*>(def) : nullptr;
}
} // namespace

// Keeps a point inside the arena: x and z are limited to the bounds in the
// arena's frame, the height stays.
// @func 0x000B37F0 WestBossClampToArena
void WestBossClampToArena(ape::Vec3& point, const WestBossArena& arena)
{
    ape::Vec3 local;
    ape::Matrix34InvTransformPoint(local, point, arena.frame);
    local.x = std::min(std::max(local.x, arena.bounds.min.x), arena.bounds.max.x);
    local.z = std::min(std::max(local.z, arena.bounds.min.z), arena.bounds.max.z);
    const ape::Matrix34& m = arena.frame;
    point = {m.xAxis.x * local.x + m.yAxis.x * local.y + m.zAxis.x * local.z + m.translation.x,
             m.xAxis.y * local.x + m.yAxis.y * local.y + m.zAxis.y * local.z + m.translation.y,
             m.xAxis.z * local.x + m.yAxis.z * local.y + m.zAxis.z * local.z + m.translation.z, 0.0f};
}

// Puts a point on the ground: a ray from one unit above it down 20 units;
// without a hit the point stays. NOTE: the console takes the first hit that
// is not a phantom; the port's ray cast keeps to static geometry.
// @func 0x000B33D8 WestBossSnapToGround
void WestBossSnapToGround(const ape::Vec3& in, ape::Vec3& out)
{
    const ape::Vec3 from{in.x, in.y + 1.0f, in.z, 0.0f};
    const ape::Vec3 to{from.x, from.y - 20.0f, from.z, 0.0f};
    // Filter 4; the first hit that is not a character (layer 8).
    physics::RayHit hits[8];
    const int count = physics::CastRayAll(from, to, hits, 8, 4);
    for (int i = 0; i < count; ++i) {
        if (hits[i].collisionLayer == 8)
            continue;
        out = {from.x, from.y + (to.y - from.y) * hits[i].fraction, from.z, 0.0f};
        return;
    }
    out = in;
}

// ===========================================================================
// Throwing

// @func 0x000B2C00 WestBossThrowAttack::WestBossThrowAttack
WestBossThrowAttack::WestBossThrowAttack(WestBossEntity* owner, const WestBossThrowDesc* throwDesc,
                                         const WestBossArena* where)
    : WestBossAttack(owner), desc(throwDesc), arena(where)
{
    entityDef = FindThrowableDef(desc->entityDef);
    ResolvePart(owner, desc->spawnPart, locator, bone, object);
}

// @func 0x000B4414 WestBossThrowAttack::Stop
void WestBossThrowAttack::Stop()
{
    running = false;
    for (Entity* entity : thrown) {
        if (entity && entity->IsAlive()) {
            entity->SetTimeScale(kState_Discard, true);
            entity->Release(true);
        }
    }
    thrown.Clear();
}

// @func 0x000B4524 WestBossThrowAttack::OnEntityReleased
void WestBossThrowAttack::OnEntityReleased(uint32_t name)
{
    for (size_t i = 0; i < thrown.Count();) {
        Entity* e = thrown[i];
        if (e && (!e->IsAlive() || e->nameHash == name))
            thrown.RemoveAtSwap(i);   // re-examine the entry moved into slot i
        else
            ++i;
    }
    running = thrown.Count() != 0;
}

// @func 0x000B3A60 WestBossThrowAttack::Throw
void WestBossThrowAttack::Throw(int minCount, int maxCount)
{
    running = true;
    if (!entityDef)
        return;
    const int count = ape::RandomInt(ape::g_gameRandom, minCount, maxCount);
    if (count <= 0)
        return;
    const auto* bossDef = static_cast<const WestBossDef*>(boss->def);
    const ape::Matrix34 frame = PartFrame(boss, locator, bone, object, desc->offset);
    const float minDistance = bossDef->minThrowDistance + desc->radius;
    const float spacing = desc->radius * 2.0f;

    // Aim where the player will be when the throw lands.
    ape::Vec3 center = PlayerPosition();
    if (desc->flightTime > 0.0f) {
        center.x += boss->playerVelocity.x * desc->flightTime;
        center.y += boss->playerVelocity.y * desc->flightTime;
        center.z += boss->playerVelocity.z * desc->flightTime;
    }

    for (int n = 0; n < count; ++n) {
        float dx = ape::RandomUnit(ape::g_gameRandom) * 2.0f - 1.0f;
        float dz = ape::RandomUnit(ape::g_gameRandom) * 2.0f - 1.0f;
        const float inv = 1.0f / std::sqrt(dx * dx + dz * dz);
        dx *= inv;
        dz *= inv;
        const float distance = desc->spread * ape::RandomUnit(ape::g_gameRandom) + minDistance;
        ape::Vec3 spot{center.x + dx * distance, center.y, center.z + dz * distance, 0.0f};

        // Keep clear of the spots already taken, inside the arena; repeat
        // while that still moves the spot (five tries).
        for (int attempt = 0; attempt < 5; ++attempt) {
            const ape::Vec3 before = spot;
            for (Entity* other : thrown) {
                const ape::Vec3& taken = static_cast<LaserFieldEntity*>(other)->target;
                ape::Vec3 away = Sub(spot, taken);
                const float distSq = away.x * away.x + away.y * away.y + away.z * away.z;
                float dist = distSq;
                if (distSq >= 1.0e-5f) {
                    dist = std::sqrt(distSq);
                    away = {away.x / dist, away.y / dist, away.z / dist, 0.0f};
                }
                const float push = dist < spacing ? spacing - dist : 0.0f;
                if (push > 0.0f)
                    spot = {spot.x + away.x * push, spot.y + away.y * push, spot.z + away.z * push, 0.0f};
            }
            WestBossClampToArena(spot, *arena);
            if (SameXYZ(spot, before))
                break;
        }
        WestBossSnapToGround(spot, spot);
        thrown.PushBack(ThrowEntity(entityDef, entityDef->MakeInstanceName(), frame, spot, desc->flightTime));
    }
}

// ===========================================================================
// The arm

// @func 0x000B45CC WestBossGrabAttack::WestBossGrabAttack
WestBossGrabAttack::WestBossGrabAttack(WestBossEntity* owner, const WestBossGrabDesc* grabDesc)
    : WestBossAttack(owner), desc(grabDesc)
{
    restPose = ape::world::kWorldIdentity;
    returnFrom = ape::world::kWorldIdentity;
    pose = ape::world::kWorldIdentity;
    if (desc->entity == 0)
        return;
    entity = FindEntity(desc->entity);
    if (!entity)
        return;
    entity->AddRef();
    BindScriptVar(boss, kVar_Arm, entity);
    if (desc->part == 0)
        return;
    bone = entity->GetBoneByName(desc->part);
    if (bone)
        boneParent = entity->GetBone(bone->def->parent);
    else
        object = EntityFindObject(entity, desc->part);
}

// @func 0x000B48FC WestBossGrabAttack::~WestBossGrabAttack
// @func 0x000B4A34 WestBossGrabAttack::~WestBossGrabAttack (deleting)
WestBossGrabAttack::~WestBossGrabAttack()
{
    BindScriptVar(boss, kVar_Arm, nullptr);
    if (entity)
        entity->Release(false);
}

// @func 0x000B566C WestBossGrabAttack::Stop
void WestBossGrabAttack::Stop()
{
    phase = kIdle;
    running = false;
}

// @func 0x000B4B90 WestBossGrabAttack::Start
void WestBossGrabAttack::Start(float rate)
{
    running = true;
    if (bone) {
        // The bone's model frame carried into the world by the entity's object.
        restPose = *bone->model;
        if (entity->object)
            restPose = Mul(restPose, entity->object->GetWorld());
    } else if (object) {
        restPose = object->GetWorld();
    } else if (entity && entity->object) {
        restPose = entity->object->GetWorld();
    }
    phase = kTracking;
    pose = restPose;
    turnRate = rate;
}

void WestBossGrabAttack::Return()
{
    phase = kReturning;
    timer = desc->returnTime;
    returnFrom = pose;
}

// @func 0x000B4E88 WestBossGrabAttack::Update
void WestBossGrabAttack::Update(float dt)
{
    if (phase != kTracking && phase != kReturning)
        return;
    if (phase == kTracking) {
        // Turn the forward (z) axis towards the player by at most turnRate*dt.
        const ape::Vec3 forward = pose.zAxis;
        ape::Vec3 wanted = Sub(PlayerPosition(), pose.translation);
        const float lengthSq = wanted.x * wanted.x + wanted.y * wanted.y + wanted.z * wanted.z;
        if (lengthSq >= 1.0e-5f) {
            const float inv = 1.0f / std::sqrt(lengthSq);
            wanted = {wanted.x * inv, wanted.y * inv, wanted.z * inv, 0.0f};
        } else {
            wanted = forward;
        }
        const float cosine = std::max(-1.0f, std::min(1.0f, forward.x * wanted.x + forward.y * wanted.y +
                                                                 forward.z * wanted.z));
        const float between = std::acos(cosine);
        const float step = turnRate * dt;
        ape::Vec3 turned = wanted;
        if (between > step && between > 1.0e-5f) {
            // Rotate about forward x wanted (or a fixed axis when they line up).
            ape::Vec3 axis{forward.y * wanted.z - forward.z * wanted.y, forward.z * wanted.x - forward.x * wanted.z,
                           forward.x * wanted.y - forward.y * wanted.x, 0.0f};
            float axisLen = std::sqrt(axis.x * axis.x + axis.y * axis.y + axis.z * axis.z);
            if (axisLen < 1.0e-5f) {
                axis = std::fabs(std::fabs(forward.y) - 1.0f) < 1.0e-5f ? ape::Vec3{0.0f, 0.0f, 1.0f, 0.0f}
                                                                        : ape::Vec3{0.0f, 1.0f, 0.0f, 0.0f};
                axisLen = 1.0f;
            }
            axis = {axis.x / axisLen, axis.y / axisLen, axis.z / axisLen, 0.0f};
            const float c = std::cos(step);
            const float s = std::sin(step);
            const float d = axis.x * forward.x + axis.y * forward.y + axis.z * forward.z;
            const ape::Vec3 cross{axis.y * forward.z - axis.z * forward.y, axis.z * forward.x - axis.x * forward.z,
                                  axis.x * forward.y - axis.y * forward.x, 0.0f};
            turned = {forward.x * c + cross.x * s + axis.x * d * (1.0f - c),
                      forward.y * c + cross.y * s + axis.y * d * (1.0f - c),
                      forward.z * c + cross.z * s + axis.z * d * (1.0f - c), 0.0f};
        }
        OrientAlong(turned, pose);
    } else {
        timer = std::max(timer - dt, 0.0f);
        if (timer <= 0.0f)
            phase = kDone;
        float t = desc->returnTime != 0.0f ? 1.0f - timer / desc->returnTime : 1.0f;
        t = std::min(std::max(t, 0.0f), 1.0f);
        const float blend = (1.0f - std::cos(t * kPi)) * 0.5f;
        // Spherical blend from the pose the swing started at to the rest pose.
        ape::Quat from, to;
        ape::QuatFromMatrix34(from, returnFrom);
        ape::QuatFromMatrix34(to, restPose);
        float dot = from.x * to.x + from.y * to.y + from.z * to.z + from.w * to.w;
        float sign = 1.0f;
        if (dot < 0.0f) {
            dot = -dot;
            sign = -1.0f;
        }
        float wFrom = 1.0f - blend;
        float wTo = blend;
        if (dot <= 0.99f) {
            const float angle = std::acos(std::min(dot, 1.0f));
            const float sinAngle = std::sin(angle);
            wFrom = std::sin((1.0f - blend) * angle) / sinAngle;
            wTo = std::sin(blend * angle) / sinAngle;
        }
        wTo *= sign;
        ape::Quat q{from.x * wFrom + to.x * wTo, from.y * wFrom + to.y * wTo, from.z * wFrom + to.z * wTo,
                    from.w * wFrom + to.w * wTo};
        const float qLen = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        if (qLen > 0.0f)
            q = {q.x / qLen, q.y / qLen, q.z / qLen, q.w / qLen};
        const ape::Vec3 position = pose.translation;
        ape::Matrix34FromQuat(pose, q, position);
    }
    ape::Matrix34NormalizeAxes(pose);
    // NOTE: the console queues the callback on the world's phase 1 list
    // (0x0046B5F8); the port runs it at once.
    ApplyPoseCallback(nullptr, this);
}

// @func 0x000B5CF0 WestBossGrabAttack::ApplyPoseCallback
void WestBossGrabAttack::ApplyPoseCallback(void* unused, void* attack)
{
    (void)unused;
    static_cast<WestBossGrabAttack*>(attack)->ApplyPose();
}

// @func 0x000B56B0 WestBossGrabAttack::ApplyPose
void WestBossGrabAttack::ApplyPose()
{
    if (bone) {
        // Back into the skeleton's model space, then relative to the parent bone.
        ape::Matrix34 model = pose;
        if (entity->object)
            model = Mul(pose, InverseRigid(entity->object->GetWorld()));
        *bone->model = model;
        *bone->local = boneParent ? Mul(model, InverseRigid(*boneParent->model)) : model;
    } else if (object) {
        ape::world::ApeObj* parent = object->GetParent();
        object->SetLocalTransform(parent ? Mul(pose, InverseRigid(parent->GetWorld())) : pose);
    } else if (entity && entity->object) {
        entity->object->SetLocalTransform(pose);
    }
}

// ===========================================================================
// Mines

// @func 0x000B5D14 WestBossMinesAttack::WestBossMinesAttack
WestBossMinesAttack::WestBossMinesAttack(WestBossEntity* owner, const WestBossMinesDesc* minesDesc)
    : WestBossAttack(owner), points(minesDesc->points.Count()), freePoints(minesDesc->points.Count()),
      desc(minesDesc)
{
    entityDef = FindThrowableDef(desc->entityDef);
    ResolvePart(owner, desc->spawnPart, locator, bone, object);
    if (desc->laserField != 0) {
        if (LaserManager* lasers = GetLaserManager())
            field = lasers->FindField(desc->laserField);
    }
    if (field) {
        field->SetOutline(nullptr);
        field->SetEnabled(false, true, false);
    }
    center = ape::world::FindObject(desc->center, ape::world::kObjType_PointInstance);
    for (uint32_t name : desc->points) {
        if (name == 0)
            continue;
        if (ape::world::ApeObj* point = ape::world::FindObject(name, ape::world::kObjType_PointInstance)) {
            freePoints.PushBack(points.Count());
            points.PushBack(point);
        }
    }
}

// @func 0x000B6208 WestBossMinesAttack::Throw
void WestBossMinesAttack::Throw(int minCount, int maxCount)
{
    running = true;
    if (!entityDef)
        return;
    int count = 1;
    if (!tutorial) {
        count = ape::RandomInt(ape::g_gameRandom, minCount, maxCount);
        if (count < 1)
            return;
        if (freePoints.Count() == 0)
            return;
    }
    const ape::Matrix34 frame = PartFrame(boss, locator, bone, object, desc->offset);
    const ape::Vec3 player = PlayerPosition();
    for (int n = 0; n < count; ++n) {
        uint32_t pointIndex = 0;
        ape::world::ApeObj* point = nullptr;
        if (!tutorial && freePoints.Count() != 0) {
            // The free point farthest from the player (on the ground plane).
            int best = -1;
            float bestDistSq = -3.4028235e38f;
            for (uint32_t i = 0; i < freePoints.Count(); ++i) {
                const ape::Vec3& p = points[freePoints[i]]->GetWorld().translation;
                const float dx = player.x - p.x;
                const float dz = player.z - p.z;
                const float distSq = dz * dz + dx * dx;
                if (distSq > bestDistSq) {
                    bestDistSq = distSq;
                    best = int(i);
                }
            }
            if (best == -1)
                best = ape::RandomInt(ape::g_gameRandom, 0, int(freePoints.Count()) - 1);
            pointIndex = freePoints[size_t(best)];
            freePoints.RemoveAtSwap(size_t(best));
            point = points[pointIndex];
        }
        const ape::Vec3 target = point ? point->GetWorld().translation : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
        const char* name = tutorial ? "MineLaserField_Tutorial" : entityDef->MakeInstanceName();
        mines.PushBack({ThrowEntity(entityDef, name, frame, target, desc->flightTime), pointIndex});
    }
    phase = kFlying;
    timer = desc->flightTime;
}

// @func 0x000B6C50 WestBossMinesAttack::Update
void WestBossMinesAttack::Update(float dt)
{
    if (phase == kCleared || phase == kIdle)
        return;
    if (mines.Count() == 0) {
        // Every mine is gone: the field goes and the boss moves on.
        phase = kCleared;
        running = false;
        if (field) {
            outlineFrom.Clear();
            outlineTo.Clear();
            field->SetScriptState(ape::NameHash("TurnOff"));
            field->SetOutline(nullptr);
            field->SetEnabled(false, true, false);
        }
        if (boss) {
            if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(boss->GetAnimScript()))
                script->SetStateAndUpdate(0xF181D334u);
            boss->NextAction();
        }
    }

    switch (phase) {
    case kFlying:
        timer -= dt;
        if (timer <= 0.0f) {
            timer = 0.0f;
            phase = kLanded;
            if (boss) {
                if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(boss->GetAnimScript()))
                    script->SetStateAndUpdate(ape::HashNameNoCase(ape::TempFormat("Phase1MineLand_Round%i",
                                                                                  int(boss->round) + 1)));
            }
        }
        break;
    case kSpanning:
        if (field) {
            outlineFrom.Clear();
            outlineTo.Clear();
            if (auto* spline = static_cast<ape::world::ApeSplineInstance*>(field->outlineSpline)) {
                // The field's outline in the world, and a ring of startRadius
                // around the first mine pointing at each outline point.
                const ape::Vec3& hub = static_cast<LaserFieldEntity*>(mines[0].entity)->target;
                const ape::ApeSpline& path =
                    static_cast<const ape::world::ApeSplineDef*>(spline->GetDef())->m_spline;
                const ape::Matrix34& m = spline->GetWorld();
                for (uint32_t i = 0; i < path.GetNumPoints(); ++i) {
                    const ape::Vec3& p = path.GetPoint(i).position;
                    const ape::Vec3 world{m.xAxis.x * p.x + m.yAxis.x * p.y + m.zAxis.x * p.z + m.translation.x,
                                          m.xAxis.y * p.x + m.yAxis.y * p.y + m.zAxis.y * p.z + m.translation.y,
                                          m.xAxis.z * p.x + m.yAxis.z * p.y + m.zAxis.z * p.z + m.translation.z,
                                          0.0f};
                    float dx = world.x - hub.x;
                    float dz = world.z - hub.z;
                    const float lengthSq = dx * dx + 0.0f + dz * dz;
                    if (lengthSq >= 1.0e-5f) {
                        const float inv = 1.0f / std::sqrt(lengthSq);
                        dx *= inv;
                        dz *= inv;
                    }
                    outlineFrom.PushBack({hub.x + dx * desc->startRadius, world.y, hub.z + dz * desc->startRadius,
                                          0.0f});
                    outlineTo.PushBack(world);
                }
                field->SetOutline(&outlineFrom);
            }
            field->SetScriptState(ape::NameHash("TurnOn"));
            field->SetShown(true);
        }
        phase = kGrowing;
        timer = desc->growTime;
        break;
    case kGrowing: {
        const float left = timer - dt;
        if (left > 0.0f) {
            timer = left;
            float t = desc->growTime > 0.0f ? 1.0f - left / desc->growTime : 1.0f;
            t = std::min(std::max(t, 0.0f), 1.0f);
            const float blend = (std::cos(kPi - t * kPi) + 1.0f) * 0.5f;
            ape::ApeTArray<ape::Vec3> outline;
            for (uint32_t i = 0; i < outlineFrom.Count(); ++i) {
                const ape::Vec3& a = outlineFrom[i];
                const ape::Vec3& b = outlineTo[i];
                outline.PushBack({(b.x - a.x) * blend + a.x, (b.y - a.y) * blend + a.y, (b.z - a.z) * blend + a.z,
                                  0.0f});
            }
            if (field)
                field->SetOutline(&outline);
        } else {
            outlineFrom.Clear();
            outlineTo.Clear();
            timer = 0.0f;
            phase = kArmed;
            if (field) {
                field->SetOutline(nullptr);
                field->SetEnabled(true, true, false);
            }
        }
        break;
    }
    default:
        break;
    }
}

// @func 0x000B7384 WestBossMinesAttack::Stop
void WestBossMinesAttack::Stop()
{
    running = false;
    for (const Mine& mine : mines) {
        if (mine.entity && mine.entity->IsAlive()) {
            mine.entity->SetTimeScale(kState_Discard, true);
            mine.entity->Release(true);
        }
    }
    mines.Clear();
    outlineFrom.Clear();
    outlineTo.Clear();
    freePoints.Clear();
    for (uint32_t i = 0; i < points.Count(); ++i)
        freePoints.PushBack(i);
    if (field) {
        field->SetScriptState(ape::NameHash("InstantTurnOff"));
        field->SetOutline(nullptr);
        field->SetEnabled(false, true, false);
    }
    phase = kIdle;
    timer = 0.0f;
    tutorial = false;
}

// @func 0x000B7574 WestBossMinesAttack::OnEntityReleased
void WestBossMinesAttack::OnEntityReleased(uint32_t name)
{
    for (size_t i = 0; i < mines.Count();) {
        const Mine& mine = mines[i];
        if (mine.entity && (!mine.entity->IsAlive() || mine.entity->nameHash == name)) {
            if (!tutorial)
                freePoints.PushBack(mine.point);
            mines.RemoveAtSwap(i);
        } else {
            ++i;
        }
    }
}

} // namespace entity
} // namespace sly
