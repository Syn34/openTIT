// openTIT - <Wheelchair> component bookkeeping (0x00254040-0x002549F8,
// 0x002C0D4C).
#include "sly/components/WheelchairComponent.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/core/ApeString.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeInstances.h"
#include "ape/math/ApeMath.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/components/ComponentHooks.h"
#include "sly/game/FxManager.h"
#include "sly/game/FxEffects.h"
#include "sly/game/GameMath.h"
#include "sly/components/CombatComponent.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/objects/VehiclePhysics.h"
#include "sly/components/AnimComponent.h"
#include "sly/entity/Character.h"
#include "sly/entity/EntityDef.h"
#include "sly/components/ComponentTuning.h"
#include "sly/entity/Awards.h"
#include "sly/game/SlyGame.h"
#include "sly/game/goals/JobManager.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace sly {
namespace components {

namespace {

// Entity definitions of the six remote gadgets (0x00AD4828). NOTE: their
// names are not among the executable's strings.
constexpr uint32_t kRemoteDefs[WheelchairComponent::kRemoteTypeCount] = {
    0xEA654390u, 0x2B93D402u, 0x7982FFF2u, 0xA73CD3B1u, 0x46B4461Eu, 0xF3FF712Du,
};

// Animation layer of the arms on the owner's anim component.
constexpr uint32_t kArmLayer = 0xBB5106E1u;

// Abilities the chair blocks while busy (character ability bytes).
constexpr int kAbility_02 = 0x02;
constexpr int kAbility_03 = 0x03;
constexpr int kAbility_0F = 0x0F;
constexpr int kAbility_15 = 0x15;
constexpr int kAbility_2C = 0x2C;
constexpr int kAbility_2E = 0x2E;
constexpr int kAbility_36 = 0x36;

// Script state the chair's animation script ends in.
constexpr uint32_t kScriptState_End = 0x00010CBBu;
// Owner class bit the chair's body sets while it is in the world. NOTE: name unknown.
constexpr uint64_t kClass_ChairBodyInWorld = uint64_t(1) << 17;

// Lets an entity go: its reference is dropped, and a live one is killed.
void LetGo(entity::Entity* e)
{
    e->Release(false);
    if (e->IsAlive())
        e->Release(true);
}

} // namespace

namespace {

// Rim segments of a wheel are the bones right after the hub's first child
// whose parent is the hub, up to the first of these marker bones.
constexpr uint32_t kRimEndMarkerA = 0xCBD46427u;
constexpr uint32_t kRimEndMarkerB = 0xCBD46421u;
// Ability whose availability shows the wheel spinners.
constexpr int kAbility_Spinners = 0x6A;
// Collision filter word of the shield body.
constexpr uint32_t kShieldFilterInfo = 9;

} // namespace

// @func 0x00254CA0 WheelchairComponent::WheelchairComponent
WheelchairComponent::WheelchairComponent(const WheelchairComponentDesc* desc) : EntityComponent(desc)
{
    flags = (desc->chairType & 1 ? kFlag_AltWheels : 0u) | (kNoRemote << 23);
    field_184 &= 0x7FFF;

    auto* character = static_cast<entity::Character*>(owner);
    ape::world::ApeObj* model = owner->object;
    ape::world::ApeSkeleton* skeleton = model ? model->GetSkeleton() : nullptr;

    // Wheels.
    const uint32_t wheelBones[kArmCount] = {desc->wheelBoneL, desc->wheelBoneR};
    for (int i = 0; i < kArmCount; ++i) {
        Attachment& wheel = attachments[i];
        wheel = Attachment{};
        wheel.bone = int16_t(owner->FindBone(wheelBones[i]));
        if (wheel.bone >= 0 && skeleton) {
            const int count = skeleton->numBones;
            int k = 0;
            while (k < count && skeleton->bones[k].def->parent != wheel.bone)
                ++k;
            if (k < count) {
                wheel.firstPart = int16_t(k);
                int last = k + 1;
                while (last < count) {
                    const ape::world::ApeSkeletonDefBone* bone = skeleton->bones[last].def;
                    if (bone->parent != wheel.bone || bone->nameHash == kRimEndMarkerA ||
                        bone->nameHash == kRimEndMarkerB)
                        break;
                    ++last;
                }
                wheel.lastPart = int16_t(last - 1);
            }
        }
        wheel.fxHandle = 0;
    }

    chairBone = int16_t(owner->FindBone(desc->chairBone));

    // Arms: IK chain, root and followers.
    for (int i = 0; i < kArmCount; ++i) {
        Arm& arm = arms[i];
        arm = Arm{};
        arm.rootBone = 0;
        for (int16_t& b : arm.bones)
            b = 0;
        for (Arm::Follower& f : arm.followers)
            f = {0, 0};

        while (arm.boneCount < 16 && desc->armIkBones[i][arm.boneCount] != 0) {
            const uint32_t name = desc->armIkBones[i][arm.boneCount];
            const int bone = owner->FindBone(name);
            arm.bones[arm.boneCount] = int16_t(bone);
            if (bone < 0) {
                ape::TempFormat("EntityCompWheelchair '%s' (owner '%s'): arm %d, bone %d ('%s') not found.",
                                ape::TempHexString(id), character->GetDebugName(), i, arm.boneCount + 1,
                                ape::TempHexString(name));
                break;
            }
            ++arm.boneCount;
        }

        if (desc->armRoot[i] != 0)
            arm.rootBone = int16_t(owner->FindBone(desc->armRoot[i]));
        else if (arm.boneCount != 0 && skeleton)
            arm.rootBone = skeleton->bones[arm.bones[0]].def->parent;
        if (arm.rootBone < 0)
            ape::TempFormat("EntityCompWheelchair '%s' (owner '%s'): arm %d, root bone not found.",
                            ape::TempHexString(id), character->GetDebugName(), i);

        while (arm.slaveCount < 8) {
            const WheelchairSlave& slave = desc->armSlaves[i][arm.slaveCount];
            if (slave.name == 0 || slave.parent == 0)
                break;
            Arm::Follower& f = arm.followers[arm.slaveCount];
            f.bone = int16_t(owner->FindBone(slave.name));
            if (f.bone >= 0)
                f.leader = int16_t(owner->FindBone(slave.parent));
            if (f.bone < 0 || f.leader < 0) {
                ape::TempFormat("EntityCompWheelchair '%s' (owner '%s'): arm %d, slave %d ('%s', parent '%s') not found.",
                                ape::TempHexString(id), character->GetDebugName(), i, arm.slaveCount + 1,
                                ape::TempHexString(slave.name), ape::TempHexString(slave.parent));
                break;
            }
            ++arm.slaveCount;
        }
    }

    if (model)
        model->SetBoundingRadius(g_wheelchairArmBoundRadius);

    // The shield: a keyframed sphere at the shield offset in the owner's frame.
    const float* offset = g_wheelchairShieldOffset.Get();
    const ape::Vec3 local = {offset[0], offset[1], offset[2], 0.0f};
    ape::Vec3 center;
    ape::Matrix34TransformPoint(center, local, owner->transform);
    objects::PrimitiveBodyInfo info;
    ape::Matrix34FromRotationTranslation(info.transform, owner->transform, center);
    info.mass = 1.0f;
    info.filterInfo = kShieldFilterInfo;
    info.motion = objects::BodyMotion::Keyframed;
    info.name = ape::TempFormat("%s_WCShield", character->GetDebugName());
    body = objects::CreateSphereBody(g_wheelchairShieldRadius, info);

    script = owner->StartScript(ape::HashNameNoCase(ape::TempFormat("%s_Wheelchair_Shield_FX", owner->def->name)), 0,
                                false);
    if (script) {
        script->SetRemoveWhenFinished(false);
        ape::ApeAnimScriptInstance::Register(script);
    }

    ResetArms(true);
    SetRemoteType(0);

    // One spinner per wheel.
    ape::world::ApeDef** found = ape::world::GetDefMap(ape::world::kObjType_GeomDef).Find(desc->hash24);
    ape::world::ApeDef* spinnerDef = found ? *found : nullptr;
    if (!spinnerDef) {
        if (desc->hash24 != 0)
            ape::TempFormat("Wheelchair %s: couldn't find spinner def %s.", ape::TempHexString(desc->name),
                            ape::TempHexString(desc->hash24));
        return;
    }
    for (int i = 0; i < kArmCount; ++i) {
        Attachment& wheel = attachments[i];
        if (wheel.bone < 0)
            continue;
        ape::world::ApeObj* spinner = ape::world::CreateGeomInstance(spinnerDef, false);
        wheel.geometry = spinner;
        spinner->SetName(ape::TempFormat("%s_Spnr%d", owner->def->name, i), true);
        spinner->SetVisible(character->abilities.IsUsable(kAbility_Spinners), false);
        if (model && skeleton)
            model->AttachChild(spinner, skeleton->bones[wheel.bone].def->parent);
    }
}

// @func 0x002BC728 WheelchairComponent::~WheelchairComponent
// @func 0x002BCA1C WheelchairComponent::~WheelchairComponent (deleting)
WheelchairComponent::~WheelchairComponent()
{
    for (Attachment& a : attachments) {
        if (ape::world::ApeObj* geometry = a.geometry) {
            if (ape::world::ApeObj* parent = geometry->GetParent())
                parent->DetachChild(geometry);
            geometry->SetVisible(false, false);
            geometry->Release();
            a.geometry = nullptr;
        }
    }

    // The script runs out on its own and is dropped once finished.
    if (script) {
        script->SetState(kScriptState_End);
        script->SetRemoveWhenFinished(true);
    }

    if (body) {
        if (objects::BodyInWorld(body)) {
            objects::RemoveBodyFromWorld(body);
            owner->classBits &= ~kClass_ChairBodyInWorld;
        }
        objects::BodyRemoveReference(body);
        body = nullptr;
    }

    if (game::FxManager* fx = game::GetFxManager())
        for (const Attachment& a : attachments)
            fx->StopEffect(a.fxHandle);

    DequeueWorldCallback(0, reinterpret_cast<void*>(&PoseCallback), this, owner);
    ResetArms(true);
    remoteDef = nullptr;
    flags = (flags & ~(0xFFu << 23)) | (kNoRemote << 23);
    // `launched` and the component registration go with the members and base.
}

// @func 0x002C0D94 WheelchairComponent::PoseCallback
void WheelchairComponent::PoseCallback(void*, WheelchairComponent* component, float dt)
{
    component->UpdatePose(dt);
}

namespace {

constexpr float kDegToRad = 0.017453292f;
constexpr float kPi = 3.1415927f;
constexpr float kTwoPi = 6.2831855f;
constexpr float kMinLength = 1e-05f;

const ape::Matrix34 kIdentity = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};   // console 0x01164BD0

ape::Vec3 Add(const ape::Vec3& a, const ape::Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z, 0.0f}; }
ape::Vec3 Sub(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }
ape::Vec3 Scale(const ape::Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s, 0.0f}; }
float Dot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float Length(const ape::Vec3& v) { return std::sqrt(Dot(v, v)); }

// The model space matrix of `bone`'s parent (identity for a root bone).
const ape::Matrix34& ParentModel(const ape::world::ApeSkeleton& skeleton, int bone)
{
    const int parent = skeleton.bones[bone].def->parent;
    return parent < 0 ? kIdentity : *skeleton.bones[parent].model;
}

// Sets the local matrix of `bone` so that its model matrix becomes `model`
// (against the parent's current model matrix).
void SetBoneModel(ape::world::ApeSkeleton& skeleton, int bone, const ape::Matrix34& model)
{
    ape::Matrix34 inverseParent;
    ape::Matrix34InverseRigid(inverseParent, ParentModel(skeleton, bone));
    ape::world::Matrix34Mul(*skeleton.bones[bone].local, model, inverseParent);
}

// One joint of an arm chain while it is solved (model space).
struct ChainNode {
    ape::Matrix34 model{};      // bone's model matrix before the solve
    ape::Vec3 position{};
    ape::Vec3 axis{};           // direction from the previous joint
    ape::Vec3 velocity{};
    float restLength = 0.0f;    // distance to the previous joint before the solve
    float length = 0.0f;        // current (clamped) distance to the previous joint
};

} // namespace

// @func 0x002BF770 WheelchairComponent::UpdatePose
void WheelchairComponent::UpdatePose(float dt)
{
    ape::world::ApeObj* object = owner->object;
    ape::world::ApeSkeleton* skeleton = object ? object->GetSkeleton() : nullptr;
    if (!skeleton)
        return;

    // -- wheels ----------------------------------------------------------------
    if (flags & kFlag_WheelsActive) {
        const int variant = (flags & kFlag_AltWheels) ? 1 : 0;
        const ape::Vec3 worldUp{0.0f, 1.0f, 0.0f, 0.0f};   // console 0x01164B60
        for (int side = 0; side < kArmCount; ++side) {
            const Attachment& wheel = attachments[side];
            const float mirror = side == 0 ? 1.0f : -1.0f;
            ape::Matrix34& hub = *skeleton->bones[wheel.bone].local;
            const ape::Vec3 pivot = hub.translation;
            if (flags & kFlag_ResetWheels) {
                hub = kIdentity;
                ape::Matrix34 camber;
                ape::Matrix34RotationZ(g_wheelchairWheelCamber.Get()[variant] * kDegToRad, camber);
                ape::Matrix34PreMultiply(hub, camber);
            }
            hub.translation = Add(pivot, Scale(worldUp, wheel.height));
            ape::Matrix34 roll;
            ape::Matrix34RotationX(wheel.rollAngle, roll);
            ape::Matrix34PreMultiply(hub, roll);

            if (wheel.firstPart < 0)
                continue;
            // At speed the rim flattens where it meets the ground (unless
            // the solid wheel geometry is shown).
            const float radius = g_wheelchairWheelRadius.Get()[variant];
            const float speedMin = float(g_wheelchairWheelDeformSpeedMin);
            const float t = (wheel.spinSpeed * radius - speedMin) / (float(g_wheelchairWheelDeformSpeedMax) - speedMin);
            float deform = t > 0.0f ? std::min(t, 1.0f) : 0.0f;
            if (wheel.geometry && wheel.geometry->IsVisible())
                deform = 0.0f;
            if (wheel.firstPart > wheel.lastPart)
                continue;

            const int segments = wheel.lastPart - wheel.firstPart + 1;
            const float step = kTwoPi / float(segments);
            const float squash = (float(g_wheelchairWheelDeformFactor) - 1.0f) * deform + 1.0f;
            const float contact = float(g_wheelchairWheelDeformAngle) * kDegToRad - wheel.rollAngle;
            const float range = float(g_wheelchairWheelDeformRange) * kDegToRad;
            float angle = 0.0f;
            for (int part = wheel.firstPart; part <= wheel.lastPart; ++part, angle += step) {
                // Angle from the ground contact, folded to at most pi.
                float off = (angle - contact) / kTwoPi;
                off = (off - std::trunc(off)) * kTwoPi;
                if (off > kPi)
                    off -= kTwoPi;
                float segmentRadius = radius;
                if (std::fabs(off) <= range) {
                    const float blend = (ape::FastCos(off * kPi / range) + 1.0f) * 0.5f;
                    segmentRadius += blend * (radius * squash - radius);
                }
                // Segment frame: around the hub's x axis, mirrored for the left wheel.
                ape::Matrix34 spin;
                ape::Matrix34RotationX(angle, spin);
                ape::Matrix34& segment = *skeleton->bones[part].local;
                segment.xAxis = Scale(spin.yAxis, mirror);
                segment.yAxis = {spin.xAxis.x, spin.xAxis.y, spin.xAxis.z, 0.0f};
                segment.zAxis = Scale(spin.zAxis, -mirror);
                segment.translation = Scale(spin.yAxis, segmentRadius * mirror);
            }
        }
    }

    // -- arms ------------------------------------------------------------------
    bool solvedAny = false;
    bool anyFollowers = false;
    for (Arm& arm : arms) {
        const int count = arm.boneCount;
        if (count == 0 || !(arm.weight >= kMinLength))
            continue;

        // Joint 0 is the chain's root bone, joints 1..count its bones.
        std::vector<ChainNode> nodes(count + 1);
        nodes[0].model = *skeleton->bones[arm.rootBone].model;
        nodes[0].position = nodes[0].model.translation;
        nodes[0].axis = nodes[0].model.xAxis;
        for (int k = 0; k < count; ++k) {
            ChainNode& node = nodes[k + 1];
            node.model = *skeleton->bones[arm.bones[k]].model;
            node.position = node.model.translation;
            const ape::Vec3 d = Sub(node.position, nodes[k].position);
            node.restLength = Length(d);
            node.axis = node.restLength >= kMinLength ? Scale(d, 1.0f / node.restLength) : node.model.xAxis;
        }

        // The target in the chair's model space, blended with the tip by the weight.
        object->UpdateWorld(false, false);
        const ape::Matrix34 objectWorld = object->GetWorld();
        ape::Matrix34 targetFrame = kIdentity;
        if (arm.targetSpace) {
            ape::Matrix34 local = kIdentity;
            if (arm.targetBone >= 0)
                if (ape::world::ApeSkeleton* other = arm.targetSpace->GetSkeleton())
                    local = other->model[arm.targetBone];
            ape::world::Matrix34Mul(targetFrame, local, arm.targetSpace->GetWorld());
        }
        ape::Vec3 worldTarget, goal;
        ape::Matrix34TransformPoint(worldTarget, ape::Vec3{arm.target[0], arm.target[1], arm.target[2], 0.0f},
                                    targetFrame);
        ape::Matrix34InvTransformPoint(goal, worldTarget, objectWorld);
        ChainNode& tip = nodes[count];
        goal = Add(Scale(goal, arm.weight), Scale(tip.position, 1.0f - arm.weight));

        // Fixed sub-steps: per joint, Arm.SolverFPS per second.
        const int steps = count * int(dt * float(g_wheelchairArmSolverFPS) + 0.5f);
        const float h = steps ? dt / float(steps) : 0.0f;
        const float springL = float(g_wheelchairArmSpringL);
        const float springA = float(g_wheelchairArmSpringA);
        for (int step = 0; step < steps; ++step) {
            // The tip is driven onto the goal within one sub-step.
            tip.velocity = Scale(Sub(goal, tip.position), 1.0f / h);
            for (int j = 0; j < count; ++j) {
                ChainNode& a = nodes[j];
                ChainNode& b = nodes[j + 1];
                // Length spring along the segment.
                const float stretch = Dot(Sub(b.position, a.position), b.axis) - b.restLength;
                const float pull = stretch * springL * arm.weight;
                a.velocity = Add(a.velocity, Scale(b.axis, pull));
                b.velocity = Sub(b.velocity, Scale(b.axis, pull));
                // Angle spring straightening the joint.
                const float bend = ape::AngleFromCosine(Dot(a.axis, b.axis));
                ape::Vec3 hinge;
                ape::Vec3Cross(hinge, a.axis, b.axis);
                const float hingeLength = Length(hinge);
                if (hingeLength >= kMinLength) {
                    hinge = Scale(hinge, 1.0f / hingeLength);
                } else {
                    ape::Vec3Cross(hinge, a.axis, a.model.zAxis);
                    ape::Vec3Normalize(hinge);
                }
                ape::Vec3 push;
                ape::Vec3Cross(push, b.axis, hinge);
                b.velocity = Add(b.velocity, Scale(push, bend * b.length * springA * arm.weight));
            }
            nodes[0].velocity = {0.0f, 0.0f, 0.0f, 0.0f};   // the root stays put

            const float damping = 1.0f - float(g_wheelchairArmDampingW);
            for (ChainNode& node : nodes) {
                node.position = Add(node.position, Scale(node.velocity, damping * h));
                node.velocity = {0.0f, 0.0f, 0.0f, 0.0f};
            }
            // Re-chain the joints, no segment longer than Arm.BoneLengthMax.
            for (int k = 0; k < count; ++k) {
                ChainNode& a = nodes[k];
                ChainNode& b = nodes[k + 1];
                ape::Vec3 d = Sub(b.position, a.position);
                const float length = Length(d);
                if (length >= kMinLength)
                    d = Scale(d, 1.0f / length);
                b.axis = d;
                b.length = std::min(length, float(g_wheelchairArmBoneLengthMax));
                b.position = Add(a.position, Scale(d, b.length));
            }
        }

        // Back to the bones: x along the segment, z from x and the previous
        // joint's y.
        ape::Matrix34 previous = nodes[0].model;
        for (int k = 0; k < count; ++k) {
            const ChainNode& node = nodes[k + 1];
            ape::Matrix34 m = node.model;
            m.translation = node.position;
            m.xAxis = node.axis;
            ape::Vec3Cross(m.zAxis, m.xAxis, previous.yAxis);
            ape::Vec3Normalize(m.zAxis);
            ape::Vec3Cross(m.yAxis, m.zAxis, m.xAxis);
            previous = m;
            SetBoneModel(*skeleton, arm.bones[k], m);
        }
        if (arm.slaveCount > 0)
            anyFollowers = true;
        solvedAny = true;
    }

    if (anyFollowers) {
        // Followers keep their pose relative to their leaders through the
        // new model matrices.
        ape::Matrix34 offsets[kArmCount][8];
        for (int i = 0; i < kArmCount; ++i)
            for (int k = 0; k < arms[i].slaveCount; ++k) {
                const Arm::Follower& f = arms[i].followers[k];
                ape::Matrix34 inverseLeader;
                ape::Matrix34InverseRigid(inverseLeader, *skeleton->bones[f.leader].model);
                ape::world::Matrix34Mul(offsets[i][k], *skeleton->bones[f.bone].model, inverseLeader);
            }
        skeleton->flags |= ape::world::kSkelFlag_Dirty;
        skeleton->UpdateModel();
        for (int i = 0; i < kArmCount; ++i)
            for (int k = 0; k < arms[i].slaveCount; ++k) {
                const Arm::Follower& f = arms[i].followers[k];
                ape::Matrix34 model;
                ape::world::Matrix34Mul(model, offsets[i][k], *skeleton->bones[f.leader].model);
                SetBoneModel(*skeleton, f.bone, model);
            }
    }

    skeleton->flags |= ape::world::kSkelFlag_Dirty;
    object->MarkDirty();
    if (solvedAny) {
        skeleton->UpdateModel();
        object->UpdateWorld(false, false);
        owner->UpdateChildTransforms();
    }
}

namespace {

// Ground surface kinds the wheels leave a trail on (0x00AD551A, one byte per
// kind).
constexpr bool kTrailSurfaces[] = {
    false, false, true, true, true, false, true, false, true, false, false, false,
    false, false, true, false, false, false, false, false, true, false,
};

// Surface kind of the ground under the owner's physics body (console
// PhysicsComponent +0x198). NOTE: the port's PhysicsComponent does not
// record the ground surface yet, so no surface counts as a trail surface.
int GroundSurfaceKind(const PhysicsComponent& physics)
{
    (void)physics;
    return -1;
}

bool LeavesTrail(int surface)
{
    return surface >= 0 && surface < int(sizeof(kTrailSurfaces)) && kTrailSurfaces[surface];
}

// Owner state (layer 0) data the chair reads: the body's sideways roll.
struct OwnerRollData {
    uint8_t unknown[0x50];
    float roll;   // +0x50 NOTE: name inferred from its use (opposite wheel heights)
};

// Character states the chair cares about.
constexpr uint8_t kState1_Grounded = 0x00;     // layer 1. NOTE: names inferred
constexpr uint8_t kState1_Landing = 0x0C;
constexpr uint8_t kState2_Grind = 0x04;        // layer 2: wheels locked, trail always on

} // namespace

// @func 0x002BED28 WheelchairComponent::PostUpdate
void WheelchairComponent::PostUpdate(float dt)
{
    auto* character = static_cast<entity::Character*>(owner);
    flags &= ~kFlag_WheelsActive;
    bool trail = false;

    if (!g_wheelchairDisable.Get() && attachments[0].bone >= 0 && attachments[1].bone >= 0
        && !(owner->flags & entity::kEnt_Active)) {   // NOTE: the console tests flags bit 1 exactly so
        const int variant = (flags & kFlag_AltWheels) ? 1 : 0;
        attachments[0].height = 0.0f;
        attachments[1].height = 0.0f;

        if (owner->GetState(0) != 0) {
            // Not in the base state: the wheels stand still.
            attachments[0].spinSpeed = 0.0f;
            attachments[1].spinSpeed = 0.0f;
            attachments[0].rollAngle = 0.0f;
            attachments[1].rollAngle = 0.0f;
        } else {
            auto* physics = static_cast<PhysicsComponent*>(owner->GetComponent00());
            float forwardSpeed = Dot(physics->field_260, owner->transform.zAxis);

            // The chair bone's animated forward motion turns the wheels too.
            if (chairBone >= 0) {
                if (owner->GetState(1) != 0 || owner->GetState(2) != 0) {
                    chairBoneZ = 0.0f;
                } else {
                    ape::world::ApeSkeleton* skeleton = owner->object->GetSkeleton();
                    const float z = skeleton->bones[chairBone].model->translation.z;
                    float boneSpeed = 0.0f;
                    if (dt >= kMinLength)
                        boneSpeed = (z - chairBoneZ) / dt;
                    forwardSpeed += boneSpeed;
                    chairBoneZ = z;
                }
            }

            // Differential drive: the turn rate splits the wheel speeds.
            const float radius = g_wheelchairWheelRadius.Get()[variant];
            const float track = g_wheelchairWheelTrackWidth.Get()[variant];
            const float roll = forwardSpeed / radius;
            const float turn = physics->field_270.y * track / radius;
            attachments[0].spinSpeed = roll - turn;
            attachments[1].spinSpeed = roll + turn;
            flags |= kFlag_WheelsActive;

            // The body's roll lifts one wheel and lowers the other.
            const auto* stateData = reinterpret_cast<const OwnerRollData*>(owner->StateData(0));
            const float height = -(stateData ? stateData->roll : 0.0f) * track;
            attachments[0].height = height;
            attachments[1].height = height;

            // The wheel hubs start again from the camber pose while the
            // owner is not attacking and layer 1 is in state 0 or 0x0C.
            const auto* combat = static_cast<const CombatComponent*>(entity::EntityComponent03(owner));
            bool reset = false;
            if (!(combat->field_28 & CombatComponent::kWord_Attacking)) {
                const uint8_t state1 = owner->GetState(1);
                reset = state1 == kState1_Grounded || state1 == kState1_Landing;
            }
            flags = reset ? (flags | kFlag_ResetWheels) : (flags & ~kFlag_ResetWheels);

            trail = LeavesTrail(GroundSurfaceKind(*physics));
            if (owner->GetState(1) == 0 && owner->GetState(2) == kState2_Grind) {
                attachments[0].spinSpeed = 0.0f;
                attachments[1].spinSpeed = 0.0f;
                trail = true;
            }
            if (combat->field_28 & CombatComponent::kWord_Attacking)
                trail = false;
        }

        attachments[0].rollAngle += attachments[0].spinSpeed * dt;
        attachments[1].rollAngle += attachments[1].spinSpeed * dt;

        // Spinner geometries: they spin up and down with friction, tilted by
        // the camber and raised with the wheel; the right one is mirrored.
        for (int side = 0; side < kArmCount; ++side) {
            Attachment& wheel = attachments[side];
            if (!wheel.geometry)
                continue;
            wheel.spinnerSpeed = ApproachExp(wheel.spinnerSpeed, wheel.spinSpeed,
                                             float(g_wheelchairWheelSpinnerFriction), dt);
            wheel.spinnerAngle += wheel.spinnerSpeed * dt;

            ape::Matrix34 local;
            ape::Matrix34RotationZ(g_wheelchairWheelCamber.Get()[variant] * kDegToRad, local);
            ape::Matrix34 spin;
            ape::Matrix34RotationX(wheel.spinnerAngle, spin);
            ape::Matrix34PreMultiply(local, spin);
            if (side != 0) {
                local.xAxis = Scale(local.xAxis, -1.0f);
                local.zAxis = Scale(local.zAxis, -1.0f);
            }
            local.translation = {0.0f, wheel.height, 0.0f, 0.0f};   // world up (0x01164B60) times the height
            wheel.geometry->SetLocalTransform(local);
            wheel.geometry->SetVisible(character->abilities.IsUsable(kAbility_Spinners), false);
        }
    }

    // Ground trails: one ribbon per wheel along the ground contact.
    trail = trail && g_wheelchairTrailEnable.Get();
    game::FxManager* fx = game::GetFxManager();
    for (int side = 0; side < kArmCount; ++side) {
        Attachment& wheel = attachments[side];
        game::FxEffect** found = fx->effects.Get(wheel.fxHandle);
        auto* effect = found ? static_cast<game::FxTrailEffect*>(*found) : nullptr;
        if (!trail) {
            if (effect) {
                effect->Detach();
                wheel.fxHandle &= 0xFFFF0000u;   // drop the serial: the handle no longer resolves
            }
            continue;
        }

        const int variant = (flags & kFlag_AltWheels) ? 1 : 0;
        const float side_sign = side * 2.0f - 1.0f;
        const float x = side_sign * g_wheelchairWheelTrackWidth.Get()[variant];
        const float width = float(g_wheelchairTrailWidth);
        const float y = side_sign * wheel.height + float(g_wheelchairTrailYOffset);
        const ape::Vec3 inner{x - width, y, 0.0f, 0.0f};
        const ape::Vec3 outer{x + width, y, 0.0f, 0.0f};
        if (effect) {
            effect->offsets[0] = inner;
            effect->offsets[1] = outer;
            continue;
        }

        game::FxTrailDesc desc;
        desc.kind = game::kFx_Trail;
        desc.timeScale = 1.0f;
        desc.object = owner->object;
        desc.length = float(g_wheelchairTrailLength);
        desc.lifetime = -1.0f;
        desc.texture = 0;
        desc.wrap = 1.0f;
        const auto color = g_wheelchairTrailColor.Get();
        desc.color[0] = color.r;
        desc.color[1] = color.g;
        desc.color[2] = color.b;
        desc.color[3] = color.a;
        desc.blendMode = 4;   // subtractive
        desc.bones[0] = desc.bones[1] = 0;
        desc.offsets[0] = inner;
        desc.offsets[1] = outer;
        desc.alphaSpeed = float(g_wheelchairTrailAlphaSpeed);
        desc.pointAccelMax = -1.0f;
        desc.fadeTime = 0.0f;
        desc.frameRate = float(g_wheelchairTrailFPS);
        desc.objectSpace = false;
        desc.keepWhenHidden = false;
        desc.noDepthTest = false;
        desc.strips = 1;
        fx->Play(desc, &wheel.fxHandle);
    }

    // Pose the skeleton after animation when the wheels roll or an arm pulls.
    bool posing = (flags & kFlag_WheelsActive) != 0;
    for (const Arm& arm : arms)
        posing = posing || arm.weight >= kMinLength;
    if (posing && !g_wheelchairDisable.Get())
        g_game->AddCallback(0, reinterpret_cast<void*>(&WheelchairComponent::PoseCallback), this, owner);
}

// @func 0x002549F8 WheelchairComponent::ResetArms
void WheelchairComponent::ResetArms(bool releaseLaunched)
{
    arms[1].targetWeight = 0.0f;
    arms[1].weight = 0.0f;
    if (entity::EntityComponent* anim = owner->GetCharacterComponent())
        static_cast<AnimComponent*>(anim)->StopLayer(kArmLayer);
    SetMode(0);
    if (releaseLaunched) {
        for (entity::Entity* e : launched)
            LetGo(e);
        launched.Clear();
    }
    if (remote != nullptr) {
        LetGo(remote);
        remote = nullptr;
    }
    field_178 = 0;
    flags &= ~kFlag_UseMask;
    if (flags & kFlag_AbilitiesBlocked) {
        uint8_t* ability = static_cast<entity::Character*>(owner)->abilities.state;
        // Two abilities stay blocked while ability 0x2C is usable.
        const uint8_t gate = ability[kAbility_2C];
        if (!(gate & entity::kAbility_Available) || (gate & entity::kAbility_Blocked)) {
            ability[kAbility_02] &= ~entity::kAbility_Blocked;
            ability[kAbility_15] &= ~entity::kAbility_Blocked;
        }
        ability[kAbility_03] &= ~entity::kAbility_Blocked;
        ability[kAbility_2E] &= ~entity::kAbility_Blocked;
        ability[kAbility_0F] &= ~entity::kAbility_Blocked;
        ability[kAbility_36] &= ~entity::kAbility_Blocked;
        flags &= ~kFlag_AbilitiesBlocked;
    }
}

// @func 0x002C0D4C WheelchairComponent::ResetState
void WheelchairComponent::ResetState()
{
    ResetArms(true);
    remoteDef = nullptr;
    flags = (flags & ~(0xFFu << 23)) | (kNoRemote << 23);
}

// @func 0x00254040 WheelchairComponent::SetRemoteType
void WheelchairComponent::SetRemoteType(uint32_t type)
{
    remoteDef = nullptr;
    flags = (flags & ~(0xFFu << 23)) | ((type & 0xFF) << 23);
    if (type >= kRemoteTypeCount)
        return;
    const uint32_t defName = kRemoteDefs[type];
    entity::EntityDef* def = entity::FindEntityDef(defName);
    if (defName != 0 && def == nullptr)
        ape::TempFormat("Could not find specified entity def for remote type %d.", int(type));
    remoteDef = def;
}

// @func 0x00254168 WheelchairComponent::SetMode
void WheelchairComponent::SetMode(uint32_t mode)
{
    const uint32_t old = Mode();
    if (old >= 1 && old <= 3) {
        --arms[1].users;
        arms[1].targetWeight = 0.0f;
    }
    if (int32_t(mode) > 0 && int32_t(mode) < 4)
        ++arms[1].users;
    flags = (flags & ~(0xFFu << 15)) | ((mode & 0xFF) << 15);
}

// @func 0x00254108 WheelchairComponent::SetArmValue
void WheelchairComponent::SetArmValue(int arm, float value, bool both)
{
    arms[arm].targetWeight = value;
    if (both)
        arms[arm].weight = value;
}

// @func 0x002BCA90 WheelchairComponent::SetArmTarget
void WheelchairComponent::SetArmTarget(int arm, const ape::Vec3& target, ape::world::ApeObj* space, int16_t bone)
{
    Arm& a = arms[arm];
    a.target[0] = target.x;
    a.target[1] = target.y;
    a.target[2] = target.z;
    a.targetSpace = space;
    a.targetBone = bone;
}

// @func 0x002BCADC WheelchairComponent::CountPocketedBomb
void WheelchairComponent::CountPocketedBomb() const
{
    const uint8_t profile = g_game->players[owner->PlayerSlot()].index;
    uint8_t& pocketed = game::ProfileProgress(profile).field_145;
    if (pocketed >= 0xFF)
        return;
    ++pocketed;
    constexpr uint32_t kAward_BombPocket = 0x41F10138u;
    if (pocketed >= g_wheelchairRemoteBombPocketAwardNumBombs.Get())
        AwardTrophyByName(kAward_BombPocket);
}

} // namespace components
} // namespace sly
