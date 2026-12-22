// openTIT - "WheeledVehicle" (0x00229CC4-0x0023E0F0), see WheeledVehicle.h.
#include "sly/objects/WheeledVehicle.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/components/CombatComponent.h"
#include "sly/components/ControlComponents.h"
#include "ape/memory/ApeMem.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/AudioSystem.h"
#include "sly/objects/VehicleHooks.h"
#include "sly/objects/VehicleKit.h"
#include "sly/objects/VehiclePhysics.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/game/SlyGame.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/world/ApeBase.h"
#include "sly/entity/Character.h"
#include "sly/entity/EntityDef.h"
#include "ape/math/ApeMatrixOps.h"

#include "agl/AglResources.h"
#include "agl/AglTexture.h"
#include "ape/core/ApeString.h"
#include "ape/world/ApeDef.h"
#include "agl/AglParticleProps.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/xml/ApeXml.h"

#include "sly/objects/VehicleTargetMarker.h"
#include <cstdio>
#include "sly/game/GamePlayer.h"
#include "sly/game/hud/HudManager.h"
#include "sly/anim/AnimController.h"
#include "sly/components/WeaponComponent.h"
#include "sly/components/AnimComponent.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sly {
namespace entity {
// Defined in entity/EntityAnim.cpp (0x000DCA00); no header declares it.
void ReportEntityValueOnce(float value, int kind);
} // namespace entity
namespace objects {

using entity::Entity;

namespace {

const ape::Vec3 kZero{0.0f, 0.0f, 0.0f, 0.0f};

// A vehicle destroyed by water freezes where it sank.
constexpr uint32_t kDamage_Water = 0x04E8CCF7u;
// Script state of a hit that did not destroy the vehicle.
constexpr uint32_t kScript_Hit = 0x707A34ABu;
// Game event sent to a character the vehicle runs into.
constexpr uint32_t kEvent_RunOver = 0xCABD90E7u;   // NOTE: name unknown
// Collision layers the contact code tells apart. NOTE: names from use.
constexpr uint32_t kLayer_Static = 1;
constexpr uint32_t kLayer_3 = 3;
constexpr uint32_t kCharacterTypeBit = 3;

bool IsZero(const ape::Vec3& v)
{
    return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f;
}

ape::Vec3 Negated(const ape::Vec3& v)
{
    return {-v.x, -v.y, -v.z, 0.0f};
}

} // namespace

// ===========================================================================
// The vehicle kit

namespace {

// Collision layer of the wheel raycasts.
constexpr uint32_t kLayer_WheelRaycast = 0xD;

// Index of a wheel in the per-wheel component arrays. NOTE: the console
// steps by the axle count per axle, which is the running wheel index for
// the two two-wheeled axles every definition has.
size_t WheelSlot(size_t axle, size_t wheel, size_t axleCount)
{
    return axle * axleCount + wheel;
}

} // namespace

// @func 0x00232B60 WheeledVehicle::SetUpVehicleData
void WheeledVehicle::SetUpVehicleData(const ape::Vec3& gravity, VehicleKitData& data) const
{
    const WheeledVehicleChassisDesc& chassis = wheeledDef->chassis;
    data.gravity = gravity;
    // The kit's frame is up, forward, right: the chassis y, z and -x axes.
    data.up = {chassis.axisY.x, chassis.axisY.y, chassis.axisY.z, 0.0f};
    data.forward = {chassis.axisZ.x, chassis.axisZ.y, chassis.axisZ.z, 0.0f};
    data.right = {-chassis.axisX.x, -chassis.axisX.y, -chassis.axisX.z, 0.0f};
    data.frictionEqualizer = chassis.frictionEqualizer;
    data.torqueRollFactor = chassis.torqueRollFactor;
    data.torquePitchFactor = chassis.torquePitchFactor;
    data.torqueYawFactor = chassis.torqueYawFactor;
    data.chassisUnitInertiaYaw = chassis.chassisUnitInertiaYaw;
    data.chassisUnitInertiaRoll = chassis.chassisUnitInertiaRoll;
    data.chassisUnitInertiaPitch = chassis.chassisUnitInertiaPitch;
    data.extraTorqueFactor = chassis.extraTorqueFactor;
    data.maxVelocityForPositionalFriction = chassis.maxVelocityForPositionalFriction;
    data.maxFrictionSolverMassRatio = chassis.maxFrictionSolverMassRatio;
    data.normalClippingAngleCos = chassis.normalClippingAngleCos;

    data.numWheels = int8_t(chassis.wheelCount);
    data.wheels.resize(size_t(data.numWheels));
    const size_t axleCount = chassis.axles.size();
    data.numWheelsPerAxle.assign(axleCount, 0);
    for (size_t a = 0; a < axleCount; ++a) {
        const WheeledVehicleAxleDesc& axle = chassis.axles[a];
        for (size_t w = 0; w < axle.wheels.size(); ++w) {
            const WheeledVehicleWheelDesc& desc = axle.wheels[w];
            VehicleKitData::Wheel& wheel = data.wheels[WheelSlot(a, w, axleCount)];
            wheel.axle = int8_t(a);
            wheel.friction = desc.friction;
            wheel.slipAngle = desc.slipAngle;
            wheel.radius = desc.radius;
            wheel.width = desc.width;
            wheel.mass = desc.mass;
            wheel.viscosityFriction = desc.viscosityFriction;
            wheel.maxFriction = desc.maxFriction;
            wheel.forceFeedbackMultiplier = desc.forceFeedbackMultiplier;
            wheel.maxContactBodyAcceleration = desc.maxContactBodyAcceleration;
        }
        data.numWheelsPerAxle[a] = int8_t(axle.wheels.size());
    }
}

// @func 0x002329DC WheeledVehicle::SetUpSteering
void WheeledVehicle::SetUpSteering(const VehicleKitData& data, VehicleSteering& steering) const
{
    const WheeledVehicleChassisDesc& chassis = wheeledDef->chassis;
    steering.doesWheelSteer.resize(size_t(data.numWheels));
    steering.maxSteeringAngle = wheeledDef->settings.maxSteeringAngle;
    steering.maxSpeedFullSteeringAngle = wheeledDef->settings.maxSpeedFullSteeringAngle;
    const size_t axleCount = chassis.axles.size();
    for (size_t a = 0; a < axleCount; ++a) {
        const WheeledVehicleAxleDesc& axle = chassis.axles[a];
        for (size_t w = 0; w < axle.wheels.size(); ++w)
            steering.doesWheelSteer[WheelSlot(a, w, axleCount)] = axle.wheels[w].steers ? 1 : 0;
    }
}

// @func 0x002327A8 WheeledVehicle::SetUpTransmission
void WheeledVehicle::SetUpTransmission(const VehicleKitData& data, VehicleTransmission& transmission) const
{
    const WheeledVehicleTransmissionDesc& desc = wheeledDef->transmission;
    const WheeledVehicleChassisDesc& chassis = wheeledDef->chassis;
    const WheeledVehicleEngineDesc& engine = wheeledDef->settings.engine;
    transmission.downshiftRPM = desc.downshiftRPM;
    transmission.upshiftRPM = desc.upshiftRPM;
    transmission.clutchDelayTime = desc.clutchDelayTime;
    transmission.reverseGearRatio = desc.reverseGearRatio;

    const uint32_t gears = desc.gearRatios.Count();
    transmission.gearsRatio.resize(gears);
    transmission.wheelsTorqueRatio.resize(size_t(data.numWheels));
    for (uint32_t i = 0; i < gears; ++i)
        transmission.gearsRatio[i] = desc.gearRatios[i];
    // NOTE: the console reads the last gear even when there is none.
    const float topGear = gears ? transmission.gearsRatio[gears - 1] : 1.0f;
    // The engine's first unnamed value is the top speed (mph).
    transmission.primaryTransmissionRatio =
        PrimaryTransmissionRatio(engine.field_34[0], chassis.averageRadius, engine.maxRPM, topGear);

    const size_t axleCount = chassis.axles.size();
    for (size_t a = 0; a < axleCount; ++a) {
        const WheeledVehicleAxleDesc& axle = chassis.axles[a];
        for (size_t w = 0; w < axle.wheels.size(); ++w)
            transmission.wheelsTorqueRatio[WheelSlot(a, w, axleCount)] = axle.wheels[w].torqueRatio;
    }
}

// @func 0x00232650 WheeledVehicle::SetUpBrakes
void WheeledVehicle::SetUpBrakes(const VehicleKitData& data, VehicleBrake& brake) const
{
    const WheeledVehicleChassisDesc& chassis = wheeledDef->chassis;
    brake.wheelsMinTimeToBlock = wheeledDef->settings.wheelsMinTimeToBlock;
    brake.wheels.resize(size_t(data.numWheels));
    const size_t axleCount = chassis.axles.size();
    for (size_t a = 0; a < axleCount; ++a) {
        const WheeledVehicleAxleDesc& axle = chassis.axles[a];
        for (size_t w = 0; w < axle.wheels.size(); ++w) {
            const WheeledVehicleWheelDesc& desc = axle.wheels[w];
            VehicleBrake::Wheel& wheel = brake.wheels[WheelSlot(a, w, axleCount)];
            wheel.maxBreakingTorque = desc.maxBreakingTorque;
            wheel.isConnectedToHandbrake = desc.isConnectedToHandbrake;
            wheel.minPedalInputToBlock = desc.minPedalInputToBlock;
        }
    }
}

// @func 0x00232360 WheeledVehicle::SetUpSuspension
void WheeledVehicle::SetUpSuspension(const VehicleKitData& data, VehicleSuspension& suspension) const
{
    const WheeledVehicleChassisDesc& chassis = wheeledDef->chassis;
    suspension.wheels.resize(size_t(data.numWheels));
    suspension.springs.resize(size_t(data.numWheels));
    const size_t axleCount = chassis.axles.size();
    for (size_t a = 0; a < axleCount; ++a) {
        const WheeledVehicleAxleDesc& axle = chassis.axles[a];
        for (size_t w = 0; w < axle.wheels.size(); ++w) {
            const WheeledVehicleWheelDesc& desc = axle.wheels[w];
            const size_t slot = WheelSlot(a, w, axleCount);
            VehicleSuspension::Wheel& wheel = suspension.wheels[slot];
            wheel.length = desc.springLength;
            wheel.hardpointChassisSpace = {desc.hardpointChassisSpace.x, desc.hardpointChassisSpace.y,
                                           desc.hardpointChassisSpace.z, 0.0f};
            wheel.directionChassisSpace = {desc.directionChassisSpace.x, desc.directionChassisSpace.y,
                                           desc.directionChassisSpace.z, 0.0f};
            VehicleSuspension::Spring& spring = suspension.springs[slot];
            spring.strength = desc.springStrength;
            spring.dampingCompression = desc.dampingCompression;
            spring.dampingRelaxation = desc.dampingRelaxation;
        }
    }
}

// @func 0x00232F00 WheeledVehicle::SetUpVehicleComponents
void WheeledVehicle::SetUpVehicleComponents(RaycastVehicle& instance)
{
    const WheeledVehicleSettings& s = wheeledDef->settings;
    VehicleKitData& data = *instance.data;
    SetUpVehicleData(WorldGravityVector(), data);

    VehicleDriverInput& input = *instance.driverInput;
    input.slopeChangePointX = s.slopeChangePointX;
    input.initialSlope = s.initialSlope;
    input.deadZone = s.deadzone;
    input.autoReverse = s.autoReverse;

    SetUpSteering(data, *instance.steering);

    VehicleEngine& engine = *instance.engine;
    engine.minRPM = s.engine.minRPM;
    engine.optRPM = s.engine.optimalRPM;
    engine.maxRPM = s.engine.maxRPM;
    engine.maxTorque = s.engine.maxTorque;
    engine.torqueFactorAtMinRPM = s.engine.torqueFactorAtMinRPM;
    engine.torqueFactorAtMaxRPM = s.engine.torqueFactorAtMaxRPM;
    engine.resistanceFactorAtMinRPM = s.engine.resistanceFactorAtMinRPM;
    engine.resistanceFactorAtOptRPM = s.engine.resistanceFactorAtOptimalRPM;
    engine.resistanceFactorAtMaxRPM = s.engine.resistanceFactorAtMaxRPM;
    engine.clutchSlipRPM = s.engine.clutchSlipRPM;

    SetUpTransmission(data, *instance.transmission);
    SetUpBrakes(data, *instance.brake);
    SetUpSuspension(data, *instance.suspension);

    VehicleAerodynamics& aero = *instance.aerodynamics;
    aero.airDensity = s.airDensity;
    aero.frontalArea = s.frontalArea;
    aero.dragCoefficient = s.dragCoefficient;
    aero.liftCoefficient = s.liftCoefficient;
    aero.extraGravity = {s.extraGravity.x, s.extraGravity.y, s.extraGravity.z, 0.0f};

    // The wheel raycasts share the vehicle's collision group.
    instance.wheelCollide->filterInfo = (collisionGroup << 16) | kLayer_WheelRaycast;

    VehicleVelocityDamper& damper = *instance.velocityDamper;
    damper.normalSpinDamping = s.normalSpinDamping;
    damper.collisionSpinDamping = s.collisionSpinDamping;
    damper.collisionThreshold = s.collisionThreshold;

    instance.tyremarks = std::make_unique<VehicleTyremarks>(data, s.tyremarkPoints);
    instance.tyremarks->minTyremarkEnergy = s.minTyremarkEnergy;
    instance.tyremarks->maxTyremarkEnergy = s.maxTyremarkEnergy;
}

// @func 0x002331C0 WheeledVehicle::CreateVehicleComponents
// NOTE: the console then initialises the vehicle instance (its virtual slot
// 9, hkpVehicleInstance::init), which the port's kit has no counterpart for.
void WheeledVehicle::CreateVehicleComponents(RaycastVehicle& instance)
{
    instance.data = std::make_unique<VehicleKitData>();
    instance.driverInput = std::make_unique<VehicleDriverInput>();
    instance.driverInput->owner = this;
    instance.steering = std::make_unique<VehicleSteering>();
    instance.engine = std::make_unique<VehicleEngine>();
    instance.transmission = std::make_unique<VehicleTransmission>();
    instance.brake = std::make_unique<VehicleBrake>();
    instance.suspension = std::make_unique<VehicleSuspension>();
    instance.aerodynamics = std::make_unique<VehicleAerodynamics>();
    instance.velocityDamper = std::make_unique<VehicleVelocityDamper>();
    instance.wheelCollide = std::make_unique<VehicleWheelCollide>();
    instance.driverStatus = std::make_unique<VehicleDriverStatus>();
    SetUpVehicleComponents(instance);

    if (PhysicsBody* chassis = instance.chassis) {
        BodySetOwner(chassis, static_cast<Entity*>(this));
        BodyAddContactListener(chassis, static_cast<entity::EntityInterface17C*>(this));
        BodyAddEntityListener(chassis, static_cast<entity::EntityInterface180*>(this));
    }
}

// @func 0x0023099C WheeledVehicle::CreateControllers
void WheeledVehicle::CreateControllers()
{
    constexpr uint32_t kControlType_VehiclePad = 0x09;
    constexpr uint32_t kControlType_External = 0x0A;
    if (classBits & 1) {
        components::ControlComponentDesc desc;
        desc.name = ape::HashNameNoCase("TmpControl");
        desc.type = kControlType_VehiclePad;
        desc.value = PlayerPadIndex(PlayerSlot());
        entity::RegisterComponentTemplate(desc.name, &desc);
        padController = AddComponent(&desc, false);
        padController->OnOwnerSpawned(this);
    }
    controller = padController;

    components::CodeComponentDesc ext;
    ext.name = ape::HashNameNoCase("TmpExtControl");
    ext.type = kControlType_External;
    entity::RegisterComponentTemplate(ext.name, &ext);
    extController = AddComponent(&ext, false);
    if (!controller)
        controller = extController;
}

PhysicsBody* WheeledVehicle::Chassis() const
{
    return vehicle ? VehicleChassis(vehicle) : nullptr;
}

// @func 0x00235D48 WheeledVehicle::IsAirborne
bool WheeledVehicle::IsAirborne() const
{
    const int wheels = vehicle ? VehicleWheelCount(vehicle) : -1;
    if (wheels < 0)
        return false;
    for (int i = 0; i < wheels; ++i) {
        if (VehicleWheelInContact(vehicle, i))
            return false;
    }
    return true;
}

// @func 0x002346A4 WheeledVehicle::~WheeledVehicle
// @func 0x002348B0 WheeledVehicle::~WheeledVehicle (deleting)
// @func 0x002348F8 WheeledVehicle::~WheeledVehicle (entity listener thunk, deleting)
// @func 0x00234944 WheeledVehicle::~WheeledVehicle (contact listener thunk, deleting)
// @func 0x00234990 WheeledVehicle::~WheeledVehicle (entity listener thunk)
// @func 0x002349B8 WheeledVehicle::~WheeledVehicle (contact listener thunk)
WheeledVehicle::~WheeledVehicle()
{
    for (audio::VoiceId voice : voices)
        audio::StopVoice(voice, true);
    audio::SoundNameRelease(engineSound);
    audio::SoundNameRelease(sound394);
    audio::SoundNameRelease(impactSound);
    for (audio::SoundName* sound : sounds39C)
        audio::SoundNameRelease(sound);
    for (audio::SoundName* sound : sounds384)
        audio::SoundNameRelease(sound);
}

void WheeledVehicle::StopSounds()
{
    for (audio::VoiceId& voice : voices) {
        audio::StopVoice(voice, true);
        voice = 0;
    }
    engineBand = 0;
    engineStartTimer = 0.0f;
    impactSoundTimer = 0.0f;
    squealTimer = 0.0f;
    squealed = false;
}

void WheeledVehicle::StopDriving()
{
    if (vehicle)
        VehicleClearDriverInput(vehicle);
    if (skin)
        SkinSetFiring(skin, false);
    throttle = 0.0f;
    steering = 0.0f;
    SetVelocity(kZero);
    SetAngularVelocity(kZero);
}

// @func 0x00231208 WheeledVehicle::CreateEffectInstances
void WheeledVehicle::CreateEffectInstances(ape::ApeTArray<PartEffect>& out,
                                           const ape::ApeTArray<WheeledVehicleEffectDesc>& descs)
{
    for (const WheeledVehicleEffectDesc& desc : descs) {
        PartEffect effect;
        effect.desc = &desc;
        ape::world::ApeDef* source = *ape::world::GetDefMap(ape::world::kObjType_EmitterDef).Find(desc.field_20);
        if (source) {
            ape::world::ApeEmitterInstance* emitter = ape::world::CreateEmitterInstance(source, true);
            ape::world::ApeDef* own = emitter->GetDef();
            own->SetName(ape::TempFormat("%s_clone", own->GetName()), true);
            emitter->SetVisible(true, true);
            effect.object = emitter;
            effect.emitterDef = own;
            if (agl::AglEmitProperties* props = static_cast<ape::world::ApeEmitterDef*>(own)->m_particleDef) {
                // The effect starts silent; a negative value in the
                // description keeps the emitter's own.
                effect.emitRate = desc.field_38 >= 0.0f ? desc.field_38 : props->emitRate;
                props->emitRate = 0.0f;
                effect.speed = desc.field_3C >= 0.0f ? desc.field_3C
                                                     : (props->velocity ? props->velocity->speed : 0.0f);
                if (props->velocity)
                    props->velocity->speed = 0.0f;
            }
        }
        out.PushBack(effect);
    }
}

// @func 0x00230CA0 WheeledVehicle::CreateTriggerProxy
// NOTE: the console also clears the body's halfword +0x1FE (a Havok field
// not identified).
void WheeledVehicle::CreateTriggerProxy()
{
    const WheeledVehicleSettings& s = wheeledDef->settings;
    if (!(s.triggerProxyRadius > 0.0f))
        return;
    PhysicsBody* chassis = Chassis();
    triggerProxy = CloneBodyAsSphere(chassis, s.triggerProxyRadius, "vehicle trigger proxy");
    if (!triggerProxy)
        return;
    ape::Matrix34 at = BodyTransform(chassis);
    at.translation.x += s.triggerProxyOffset.x;
    at.translation.y += s.triggerProxyOffset.y;
    at.translation.z += s.triggerProxyOffset.z;
    BodySetTransform(triggerProxy, at);
    BodySetLinearVelocity(triggerProxy, kZero);
    BodySetAngularVelocity(triggerProxy, kZero);
    BodySetOwner(triggerProxy, static_cast<Entity*>(this));
    BodyAddContactListener(triggerProxy, static_cast<entity::EntityInterface17C*>(this));
    BodyAddEntityListener(triggerProxy, static_cast<entity::EntityInterface180*>(this));
}

// @func 0x00231470 WheeledVehicle::CreateWheels
void WheeledVehicle::CreateWheels()
{
    constexpr float kMphToMetresPerSecond = 0.44704f;
    constexpr float kTwoPi = 6.2831855f;
    const WheeledVehicleChassisDesc& chassis = wheeledDef->chassis;
    if (!chassis.axles.empty())
        ownedObjects.SetCapacity(uint32_t(chassis.axles.size()));

    // The engine's first unnamed value is the top speed (mph).
    const float topSpeed = wheeledDef->settings.engine.field_34[0] * kMphToMetresPerSecond;
    for (const WheeledVehicleAxleDesc& axle : chassis.axles) {
        for (const WheeledVehicleWheelDesc& desc : axle.wheels) {
            Part& wheel = parts.emplace_back();
            if (desc.geomDef)
                wheel.geometry = ape::world::CreateGeomInstance(desc.geomDef, false);
            wheel.bone = GetBoneByName(desc.field_20);
            wheel.bone2 = GetBoneByName(desc.field_24);
            if (wheel.bone || wheel.bone2)
                wheel.buffer = ape::MemAlloc(0x40, 0, 16);
            for (int i = 0; i < 5; ++i)
                CreateEffectInstances(wheel.effects[i], desc.effects[i]);
            // Revolutions per second at the top speed, in radians.
            wheel.maxSpinSpeed = topSpeed * (1.0f / (desc.radius * kTwoPi)) * kTwoPi;
        }
        ownedObjects.PushBack(axle.geomDef ? ape::world::CreateGeomInstance(axle.geomDef, false) : nullptr);
    }
}

namespace {

constexpr uint32_t kScriptVar_This = 0x0027469Eu;   // "this"
constexpr uint32_t kGunState_On = 0x000009DFu;      // "On"
constexpr uint32_t kGunState_End = 0x00010CBBu;     // "End"

// A new instance of the library's script `name` with its "this" variable
// bound to `entity`; null when the library has no such script.
ape::ApeAnimScriptInstance* NewBoundScript(Entity* entity, ape::ApeAnimScriptLibrary* library, uint32_t name)
{
    ape::ApeAnimScript* script = library->FindScript(name);
    if (!script)
        return nullptr;
    auto* instance = new ape::ApeAnimScriptInstance(script);
    ape::ApeAnimScriptVar* self = instance->FindVar(kScriptVar_This);
    if (self && self->GetType() == ape::AnimScriptVarType::Object)
        static_cast<ape::ApeAnimScriptObjectVar*>(self)->SetSceneObject(entity->object);
    return instance;
}

// Registers a script instance that stays when finished and runs it for a
// frame.
void RunScript(ape::ApeAnimScriptInstance* instance, bool update)
{
    instance->SetRemoveWhenFinished(false);
    ape::ApeAnimScriptInstance::Register(instance);
    if (update)
        instance->Update(1.0f / 60.0f);
}

} // namespace

// @func 0x00231928 WheeledVehicle::StartScripts
void WheeledVehicle::StartScripts()
{
    const WheeledVehicleSettings& s = wheeledDef->settings;
    if (ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0)) {
        const uint32_t* hashes = wheeledDef->effects.hashes;
        gunScript = NewBoundScript(this, library, hashes[2]);
        if (gunScript) {
            ape::ApeAnimScript* script = gunScript->GetScript();
            gunOnState = script ? script->FindState(kGunState_On) : nullptr;
            gunEndState = script ? script->FindState(kGunState_End) : nullptr;
            RunScript(gunScript, false);
        }
        turboScript = NewBoundScript(this, library, hashes[3]);
        if (turboScript)
            RunScript(turboScript, true);
        hornScript = NewBoundScript(this, library, hashes[4]);
        if (hornScript)
            RunScript(hornScript, true);
        collisionScript = library->FindScript(s.collisionScript);
        script2FC = library->FindScript(s.script5F0);
    }
    timer3E0 = s.field_5F4;
    contactEffectTimer = s.contactEffectInterval;
}

// @func 0x002349E0 WheeledVehicle::ReleaseParts
void WheeledVehicle::ReleaseParts()
{
    for (Part& part : parts) {
        if (part.geometry) {
            part.geometry->Release();
            part.geometry = nullptr;
        }
        for (ape::ApeTArray<PartEffect>& list : part.effects) {
            for (PartEffect& effect : list) {
                if (effect.object) {
                    effect.object->Release();
                    effect.object = nullptr;
                }
            }
            list.Clear();
        }
        if (part.constraint)
            ReleaseConstraint(part.constraint);
        part.constraint = nullptr;
        if (part.body)
            ReleaseBody(part.body);
        part.body = nullptr;
        ape::MemFree(part.buffer, 0);
        part.buffer = nullptr;
    }
    parts.clear();
    for (ape::world::ApeObj*& object : ownedObjects) {
        if (object) {
            object->Release();
            object = nullptr;
        }
    }
    ownedObjects.Clear();
}

// @func 0x00234DD8 WheeledVehicle::Release
bool WheeledVehicle::Release(bool kill)
{
    if (kill) {
        PlayerResetPower(PlayerSlot());
        StopSounds();
        if (rider) {
            rider->Release(false);
            rider = nullptr;
        }
        // The pad controller is the vehicle's own unless it is driving.
        if (padController && padController != controller)
            delete padController;
        padController = nullptr;
        if (triggerProxy) {
            ReleaseBody(triggerProxy);
            triggerProxy = nullptr;
        }
        if (vehicle) {
            ReleasePhysicsAction(field_26C);
            field_26C = nullptr;
            ReleasePhysicsAction(field_270);
            field_270 = nullptr;
            ReleaseVehicle(vehicle);
            vehicle = nullptr;
        }
        for (PartEffect& effect : effects) {
            if (effect.object) {
                effect.object->Release();
                effect.object = nullptr;
            }
        }
        effects.Clear();
        // The scripts finish on their own once the vehicle is gone.
        if (gunScript) {
            gunScript->SetRemoveWhenFinished(true);
            gunScript = nullptr;
            gunOnState = nullptr;
            gunEndState = nullptr;
        }
        if (turboScript) {
            turboScript->SetRemoveWhenFinished(true);
            turboScript = nullptr;
        }
        if (hornScript) {
            hornScript->SetRemoveWhenFinished(true);
            hornScript = nullptr;
        }
        ReleaseParts();
        gunObject = nullptr;
        skin = nullptr;
    }
    return VehicleEntity::Release(kill);
}

// @func 0x002300D0 WheeledVehicle::ResetTransforms
// NOTE: the lift is turned into world space by the chassis rotation and
// then applied in the entity's local frame (translation matrix times the
// entity transform), i.e. rotated twice; kept as the console does it.
void WheeledVehicle::ResetTransforms()
{
    if (!wheeledDef || !vehicle)
        return;
    PhysicsBody* chassisBody = VehicleChassis(vehicle);
    if (!chassisBody)
        return;
    const ape::Matrix34 chassisFrame = BodyTransform(chassisBody);
    const uint32_t filterInfo = vehicle->wheelCollide ? vehicle->wheelCollide->filterInfo : 0;

    const auto rotate = [&chassisFrame](const ape::Vec3& v) {
        return ape::Vec3{v.x * chassisFrame.xAxis.x + v.y * chassisFrame.yAxis.x + v.z * chassisFrame.zAxis.x,
                         v.x * chassisFrame.xAxis.y + v.y * chassisFrame.yAxis.y + v.z * chassisFrame.zAxis.y,
                         v.x * chassisFrame.xAxis.z + v.y * chassisFrame.yAxis.z + v.z * chassisFrame.zAxis.z, 0.0f};
    };
    const auto toWorld = [&](const ape::Vec3& p) {
        const ape::Vec3 r = rotate(p);
        return ape::Vec3{r.x + chassisFrame.translation.x, r.y + chassisFrame.translation.y,
                         r.z + chassisFrame.translation.z, 0.0f};
    };

    float deepest = -3.40282e+38f;
    bool anyHit = false;
    ape::Vec3 lift = {0.0f, 0.0f, 0.0f, 0.0f};
    for (const WheeledVehicleAxleDesc& axle : wheeledDef->chassis.axles) {
        for (const WheeledVehicleWheelDesc& wheel : axle.wheels) {
            const ape::Vec3& hp = wheel.hardpointChassisSpace;
            const ape::Vec3& dir = wheel.directionChassisSpace;
            const ape::Vec3 from = toWorld({hp.x - dir.x, hp.y - dir.y, hp.z - dir.z, 0.0f});
            const ape::Vec3 to = toWorld({hp.x + dir.x, hp.y + dir.y, hp.z + dir.z, 0.0f});
            physics::RayHit hit;
            if (!physics::CastRayClosest(from, to, filterInfo, hit))
                continue;
            // The ray spans -1..+1 suspension directions around the hardpoint.
            const float depth = (wheel.springLength + wheel.radius) - (hit.fraction * 2.0f - 1.0f);
            if (!(depth > deepest))
                continue;
            deepest = depth;
            anyHit = true;
            lift = rotate({-depth * dir.x, -depth * dir.y, -depth * dir.z, 0.0f});
        }
    }
    if (!anyHit)
        return;

    ape::Matrix34 moved = transform;
    moved.translation.x += lift.x * transform.xAxis.x + lift.y * transform.yAxis.x + lift.z * transform.zAxis.x;
    moved.translation.y += lift.x * transform.xAxis.y + lift.y * transform.yAxis.y + lift.z * transform.zAxis.y;
    moved.translation.z += lift.x * transform.xAxis.z + lift.y * transform.yAxis.z + lift.z * transform.zAxis.z;
    SetTransform(moved);
}

// @func 0x002307C8 WheeledVehicle::ResetState
void WheeledVehicle::ResetState()
{
    StopSounds();
    if (vehicle)
        VehicleClearDriverInput(vehicle);
    if (skin)
        SkinSetFiring(skin, false);
    throttle = 0.0f;
    steering = 0.0f;
    field_3C4 = 0;
    engineStartTimer = 0.0f;
    voices[0] = entity::PlayEntitySound(engineSound, nullptr, nullptr);
    ResetTransforms();
    SetVelocity(kZero);
    SetAngularVelocity(kZero);
}

// @func 0x0023C440 WheeledVehicle::SetTransform
void WheeledVehicle::SetTransform(const ape::Matrix34& m)
{
    transform = m;
    if (PhysicsBody* chassis = Chassis())
        BodySetTransform(chassis, m);
}

// @func 0x0023C614 WheeledVehicle::GetAimPoint
ape::Vec3 WheeledVehicle::GetAimPoint()
{
    const ape::Vec3& offset = wheeledDef->settings.aimOffset;
    return {transform.translation.x + offset.x, transform.translation.y + offset.y,
            transform.translation.z + offset.z, 0.0f};
}

// @func 0x0075D72C WheeledVehicle::GetUpVector
ape::Vec3 WheeledVehicle::GetUpVector() { return upVector; }

// @func 0x0023C65C WheeledVehicle::GetCenterOfMass
ape::Vec3 WheeledVehicle::GetCenterOfMass()
{
    PhysicsBody* chassis = Chassis();
    return chassis ? BodyCenterOfMass(chassis) : kZero;
}

// @func 0x0023C710 WheeledVehicle::SetVelocity
void WheeledVehicle::SetVelocity(const ape::Vec3& v)
{
    if (PhysicsBody* chassis = Chassis())
        BodySetLinearVelocity(chassis, {v.x, v.y, v.z, 0.0f});
}

// @func 0x0023C7E8 WheeledVehicle::GetVelocity
ape::Vec3 WheeledVehicle::GetVelocity() { return velocity; }

// @func 0x0023C804 WheeledVehicle::GetAngularVelocity
ape::Vec3 WheeledVehicle::GetAngularVelocity() { return angularVelocity; }

// @func 0x0023C850 WheeledVehicle::SetAngularVelocity
void WheeledVehicle::SetAngularVelocity(const ape::Vec3& v)
{
    if (PhysicsBody* chassis = Chassis())
        BodySetAngularVelocity(chassis, {v.x, v.y, v.z, 0.0f});
}

// @func 0x0023C960 WheeledVehicle::ApplyPointImpulse
void WheeledVehicle::ApplyPointImpulse(const ape::Vec3& impulse, const ape::Vec3& point)
{
    PhysicsBody* chassis = Chassis();
    if (chassis && BodyIsDynamic(chassis) && BodyInWorld(chassis))
        BodyApplyPointImpulse(chassis, {impulse.x, impulse.y, impulse.z, 0.0f}, {point.x, point.y, point.z, 0.0f});
}

// @func 0x0023CAA8 WheeledVehicle::GetMass
float WheeledVehicle::GetMass()
{
    PhysicsBody* chassis = Chassis();
    return (chassis && BodyInWorld(chassis)) ? BodyMass(chassis) : 0.0f;
}

// @func 0x0023CB04 WheeledVehicle::SetEnabled
void WheeledVehicle::SetEnabled(bool on)
{
    if (on != ((vehicleFlags & kVehicle_Enabled) != 0))
        StopDriving();
    VehicleEntity::SetEnabled(on);
}

// @func 0x0023CC10 WheeledVehicle::GetRigidBody
void* WheeledVehicle::GetRigidBody()
{
    return reinterpret_cast<ape::world::ApeObj*>(Chassis());
}

// @func 0x0023CC2C WheeledVehicle::OnDestroyed
void WheeledVehicle::OnDestroyed()
{
    StopDriving();
    // The destroyed state records the damage type that caused it.
    const uint8_t* data = entity::EntityStateData(this, 0);
    if (data && *reinterpret_cast<const uint32_t*>(data) == kDamage_Water) {
        PhysicsBody* body = reinterpret_cast<PhysicsBody*>(GetRigidBody());
        if (body && BodyInWorld(body))
            BodySetFixed(body);
    }
    StopSounds();
    VehicleEntity::OnDestroyed();
}

// @func 0x0023CE5C WheeledVehicle::OnHitReaction
void WheeledVehicle::OnHitReaction()
{
    StopDriving();
    // The hit pushes the vehicle along the definition's direction (in the
    // vehicle's frame), scaled by its mass.
    const ape::Vec3& push = wheeledDef->settings.hitImpulse;
    if (!IsZero(push)) {
        const ape::Matrix34& m = transform;
        const ape::Vec3 dir{m.xAxis.x * push.x + m.yAxis.x * push.y + m.zAxis.x * push.z,
                            m.xAxis.y * push.x + m.yAxis.y * push.y + m.zAxis.y * push.z,
                            m.xAxis.z * push.x + m.yAxis.z * push.y + m.zAxis.z * push.z, 0.0f};
        const float mass = GetMass();
        const ape::Vec3 impulse{dir.x * mass, dir.y * mass, dir.z * mass, 0.0f};
        const ape::Vec3 point = GetCenterOfMass();
        ApplyPointImpulse(impulse, point);
    }
    if (animScript)
        animScript->SetStateAndUpdate(kScript_Hit);
}

// @func 0x0023D0C0 WheeledVehicle::OnContact
// @func 0x0023D668 WheeledVehicle::OnContact (contact listener thunk)
void WheeledVehicle::OnContact(const void* event)
{
    if (!vehicle) {
        AddedContactReject(event);
        return;
    }
    // Which side is the chassis; the normal is turned to point away from it.
    PhysicsBody* chassis = Chassis();
    const int self = AddedContactBody(event, 0) == chassis ? 0 : 1;
    const int other = 1 - self;
    ape::Vec3 normal = AddedContactNormal(event);
    if (self != 0)
        normal = Negated(normal);
    const float speed = -AddedContactProjectedVelocity(event);
    const uint32_t layer = AddedContactLayer(event, other);
    PhysicsBody* otherBody = AddedContactBody(event, other);
    Entity* otherEntity = BodyOwnerEntity(otherBody);

    // Hitting the static world: the impact sound and the contact effect,
    // each limited by its own interval.
    if (layer == kLayer_Static && !otherEntity) {
        if (impactSoundTimer >= wheeledDef->settings.sounds.impactSoundInterval && speed > wheeledDef->settings.sounds.impactSoundSpeed) {
            impactSoundTimer = 0.0f;
            entity::PlayEntitySound(impactSound, nullptr, nullptr);
        }
        if (contactEffectTimer >= wheeledDef->settings.contactEffectInterval && speed >= wheeledDef->settings.contactEffectSpeed) {
            contactEffectPoint = AddedContactPosition(event);
            contactEffectNormal = AddedContactNormal(event);
            wheeledFlags |= kWheeled_ContactEffect;
            contactEffectTimer = 0.0f;
        }
    }
    // Characters run into are told.
    if (otherEntity && otherEntity->HasTypeBit(kCharacterTypeBit))
        entity::EntitySendGameEvent(this, otherEntity, kEvent_RunOver, 0, true);

    // Driving fast, contacts with anything but the static layers can be
    // dropped so the vehicle ploughs through.
    if (wheeledDef->settings.limitContacts) {
        const float dropSpeedSq = wheeledDef->settings.contactDropSpeedSq;
        const ape::Vec3 v = GetVelocity();
        if (dropSpeedSq >= 0.0f && v.z * v.z + v.x * v.x + v.y * v.y > dropSpeedSq &&
            turbo >= wheeledDef->settings.contactDropInterval &&
            (wheeledDef->settings.contactDropAlways || !VehicleFlagB0(vehicle)) && layer != kLayer_Static &&
            layer != kLayer_3) {
            AddedContactReject(event);
            return;
        }
    }
    // Counted until OnContactRemoved. (The console leaves out the contacts of
    // times of impact, event word +0x08, which have no removal; every contact
    // the PC world reports has one.)
    ++contactCount;
    contactNormalSum.x += normal.x;
    contactNormalSum.y += normal.y;
    contactNormalSum.z += normal.z;
}

// @func 0x0023D690 WheeledVehicle::OnContactRemoved
// @func 0x0023D7B0 WheeledVehicle::OnContactRemoved (contact listener thunk)
void WheeledVehicle::OnContactRemoved(const void* event)
{
    ape::Vec3 normal;
    if (!ContactRemovedNormal(event, Chassis(), normal))
        return;
    --contactCount;
    contactNormalSum.x -= normal.x;
    contactNormalSum.y -= normal.y;
    contactNormalSum.z -= normal.z;
    if (contactCount == 0)
        contactNormalSum = kZero;
}

// @func 0x0075D754 WheeledVehicle::StopContactListening
// @func 0x0075D784 WheeledVehicle::StopContactListening (entity listener thunk)
void WheeledVehicle::StopContactListening(PhysicsBody* other)
{
    BodyRemoveContactListener(other, static_cast<entity::EntityInterface17C*>(this));
}

namespace {

// Driving states of the vehicle's and the rider's scripts: three on the
// ground, three in the air, the rider's "out" state, and the exit states some
// of them pass through when left. NOTE: only "Idle" is a known name.
constexpr uint32_t kDrive_Ground = ape::AnimHash("Idle");
constexpr uint32_t kDrive_Ground3D4 = 0x594B024Bu;
constexpr uint32_t kDrive_Ground3CC = 0xCE2E6B3Du;
constexpr uint32_t kDrive_Air = 0x0D94B291u;
constexpr uint32_t kDrive_Air3D4 = 0xAB6ADA7Au;
constexpr uint32_t kDrive_Air3CC = 0xE15D38C8u;
constexpr uint32_t kDrive_RiderOut = 0x7D22E5CDu;

struct DriveExit {
    uint32_t state;
    uint32_t exit;
};
constexpr DriveExit kDriveExits[5] = {
    {kDrive_Ground3CC, 0x9B04BE36u}, {kDrive_Ground3D4, 0x273F0E72u}, {kDrive_Air3CC, 0x4090D96Fu},
    {kDrive_Air3D4, 0x32AB4EB3u},    {kDrive_RiderOut, 0x7A29A6B4u},
};

uint32_t DriveState(bool airborne, float field3CC, float field3D4)
{
    if (field3CC != 0.0f)
        return airborne ? kDrive_Air3CC : kDrive_Ground3CC;
    if (field3D4 != 0.0f)
        return airborne ? kDrive_Air3D4 : kDrive_Ground3D4;
    return airborne ? kDrive_Air : kDrive_Ground;
}

// Moves `state` to `target`, through the exit state of the state left (the
// first `exits` entries of kDriveExits apply); `apply` sets each new state.
template <class Apply>
void ChangeDriveState(uint32_t& state, uint32_t target, int exits, Apply apply)
{
    if (target != state) {
        for (int i = 0; i < exits; ++i) {
            if (state == kDriveExits[i].state) {
                state = kDriveExits[i].exit;
                apply(state);
                break;
            }
        }
    }
    if (state != target) {
        state = target;
        apply(state);
    }
}

} // namespace

namespace {

// Component types that come with the definition and are swapped with it.
bool IsVehicleDefComponent(uint32_t type)
{
    switch (type) {
    case 0x01: case 0x02: case 0x03: case 0x0F: case 0x13: case 0x18:
        return true;
    default:
        return false;
    }
}

constexpr uint32_t kObjectTag_Entity = 0x02235C33u;   // HashNameNoCase("pEntity")
constexpr uint32_t kScriptState_Spawned = 0x3F2950FFu;

} // namespace

// @func 0x00238270 WheeledVehicle::ChangeDefinition
void WheeledVehicle::ChangeDefinition(WheeledVehicleDef* newDef)
{
    // The own script leaves a driving state through its exit state.
    for (int i = 0; i < 4; ++i) {
        if (scriptState == kDriveExits[i].state) {
            if (scriptState != kDriveExits[i].exit) {
                scriptState = kDriveExits[i].exit;
                SetTimeScale(scriptState, true);
            }
            break;
        }
    }
    g_game->ForgetEntity(this);
    if (auto* anim = static_cast<components::AnimComponent*>(GetCharacterComponent())) {
        anim->StopLayer(0);
        anim->SetController(nullptr);
    }

    // The old body goes.
    if (animController) {
        delete static_cast<anim::AnimController*>(animController);
        animController = nullptr;
    }
    ReleaseParts();
    if (object) {
        object->SetVisible(false, true);
        object->field_114 = reinterpret_cast<void*>(uintptr_t(kObjectTag_Entity));
        object->field_118 = nullptr;
        object->Release();
        object = nullptr;
    }
    gunObject = nullptr;
    skin = nullptr;
    for (audio::VoiceId voice : voices)
        audio::StopVoice(voice, true);
    audio::SoundNameRelease(engineSound);
    audio::SoundNameRelease(sound394);
    audio::SoundNameRelease(impactSound);
    for (audio::SoundName* sound : sounds39C)
        audio::SoundNameRelease(sound);
    for (audio::SoundName* sound : sounds384)
        audio::SoundNameRelease(sound);
    for (ape::ApeAnimScriptInstance** instance : {&gunScript, &turboScript, &hornScript}) {
        if (*instance) {
            (*instance)->SetRemoveWhenFinished(true);
            *instance = nullptr;
        }
    }
    gunOnState = nullptr;
    gunEndState = nullptr;
    if (triggerProxy) {
        ReleaseBody(triggerProxy);
        triggerProxy = nullptr;
    }
    if (animScript) {
        animScript->SetRemoveWhenFinished(true);
        animScript = nullptr;
    }
    if (components) {
        for (size_t i = 0; i < components->Count();) {
            entity::EntityComponent* component = (*components)[i];
            if (component && IsVehicleDefComponent(component->type)) {
                delete component;
                components->RemoveAt(i);
            } else {
                ++i;
            }
        }
    }

    // The new body.
    wheeledDef = newDef;
    def = newDef;
    const uint32_t player = uint32_t(int8_t(flags >> 24));
    GamePlayer& gamePlayer = g_game->Player(int(player));
    char name[0x40];
    std::snprintf(name, sizeof(name), "Player%02d_Controllable", gamePlayer.padIndex + 1);
    {
        entity::EntityInstanceDesc desc(-1.0f, -1.0f, 4, 0x80, name, newDef, nullptr, "",
                                        ape::world::kWorldIdentity, ape::world::kWorldUnitScale, true, false,
                                        false, true, false, false, false, false, 0, 0xFF, 0);
        entity::EntitySetUpObject(this, desc);
    }
    if (newDef->componentDescs) {
        for (entity::ComponentDesc* componentDesc : *newDef->componentDescs) {
            if (!componentDesc || !IsVehicleDefComponent(componentDesc->type))
                continue;
            componentDesc->owner = this;
            AddComponent(componentDesc, true);
            componentDesc->owner = nullptr;
        }
    }
    CreateWheels();
    // The gun: its object and the skin shooting for the vehicle's group.
    const WheeledVehicleSettings& s = newDef->settings;
    gunObject = entity::EntityFindObject(this, newDef->effects.hashes[1]);
    skin = entity::EntitySkin(this);
    if (skin) {
        if (gunObject)
            static_cast<components::WeaponComponent*>(skin)->ownerObject = gunObject;
        SkinSetValue4D8(skin, collisionGroup);
    }
    const WheeledVehicleSoundsDesc& sounds = s.sounds;
    engineSound = audio::CreateSoundName(sounds.hashes24[0], sounds.field_00);
    sound394 = audio::CreateSoundName(sounds.hashes24[1], sounds.field_00);
    impactSound = audio::CreateSoundName(sounds.hashes24[2], sounds.field_00);
    sounds39C[0] = audio::CreateSoundName(sounds.hashes24[3], sounds.field_00);
    sounds39C[1] = audio::CreateSoundName(sounds.hashes24[4], sounds.field_00);
    const uint32_t bandSounds[4] = {sounds.field_04, sounds.field_0C, sounds.field_14, sounds.field_1C};
    for (int i = 0; i < 4; ++i)
        sounds384[i] = audio::CreateSoundName(bandSounds[i], sounds.field_00);
    StartScripts();
    CreateTriggerProxy();
    if (vehicle)
        SetUpVehicleComponents(*vehicle);
    StartLifetimeScript(0);
    // NOTE: the power meter recharges at the engine block's fifth float.
    gamePlayer.meterRate = s.engine.field_34[4];
    UpdateWheelVisuals(0.0f);
    if (!IsAirborne())
        HopUpright(0.0f, s.jumpHeight);

    if (scriptState != kScriptState_Spawned) {
        scriptState = kScriptState_Spawned;
        SetTimeScale(scriptState, true);
    }
    flags = (flags & ~0x00C00000u) | ((newDef->team & 3u) << 22);
    SetClassBit(0x20, (newDef->defFlags & 0x80000000u) != 0);
    // The definition's HUD element replaces the old one.
    hud::HudObject* element = hud::Find(newDef->effects.hashes[5]);
    if (element != hudElement && hudElement)
        hudElement->Show(false, true, false);
    hudElement = element;
    g_game->ShowPlayerHudScreen(player, newDef->GetDisplayName(), true);
}

// @func 0x002360A8 WheeledVehicle::UpdateScriptState
void WheeledVehicle::UpdateScriptState()
{
    const uint32_t target = DriveState(IsAirborne(), field_3CC, field_3D4);
    ChangeDriveState(scriptState, target, 4, [this](uint32_t state) { SetTimeScale(state, true); });
}

// @func 0x00235DC0 WheeledVehicle::UpdateTurboScriptState
void WheeledVehicle::UpdateTurboScriptState()
{
    const uint32_t target =
        turbo == 0.0f ? kDrive_RiderOut : DriveState(IsAirborne(), field_3CC, field_3D4);
    ChangeDriveState(turboScriptState, target, 5, [this](uint32_t state) {
        if (turboScript)
            turboScript->SetStateAndUpdate(state);
    });
}

// @func 0x0022D3B4 ResolveWheeledVehicleDefLinks
void ResolveWheeledVehicleDefLinks(WheeledVehicleDefLink* link)
{
    while (link && !link->def && link->name) {
        entity::EntityDef* def = entity::FindEntityDef(link->name);
        auto* vehicleDef = (def && (def->registryFlags & WheeledVehicleDef::kTypeBit))
                               ? static_cast<WheeledVehicleDef*>(def)
                               : nullptr;
        link->def = vehicleDef;
        if (!vehicleDef)
            return;   // (the console warns with the name)
        link = &vehicleDef->settings.linkedDef;
    }
}

// ===========================================================================
// Definition

namespace {

// Child elements of a wheeled vehicle definition.
constexpr uint32_t kElem_Sounds = 0x92234D44u;
constexpr uint32_t kElem_Controls = 0x0CDB36B6u;
constexpr uint32_t kElem_Effects = 0xBD7C04E2u;
constexpr uint32_t kElem_Chassis = 0x56D96206u;          // "Chassis"
constexpr uint32_t kElem_Engine = 0x7A2AEE42u;
constexpr uint32_t kElem_Transmission = 0x8396A9E4u;
constexpr uint32_t kElem_Body = 0xC539E29Cu;             // NOTE: name unknown (chassisColDefName, hit reactions)
constexpr uint32_t kElem_DriverInput = 0xCB932C82u;      // "driverInput"
constexpr uint32_t kElem_Steering = 0x833E1871u;         // "Steering"
constexpr uint32_t kElem_Brake = 0x03C8530Bu;            // "brake"
constexpr uint32_t kElem_Aerodynamics = 0x9B104075u;     // "Aerodynamics"
constexpr uint32_t kElem_VelocityDamper = 0x8D8E0AAAu;   // "VelocityDamper"
constexpr uint32_t kElem_TyreMarks = 0x2F963EAEu;        // "TyreMarks"
constexpr uint32_t kElem_Disguise = 0x3F2950FFu;         // "Disguise"
constexpr uint32_t kElem_Collision = 0x169B5712u;        // "Collision"
constexpr uint32_t kElem_5F0 = 0x27AFC5F7u;              // NOTE: name unknown
constexpr uint32_t kElem_Reorient = 0x13A2F438u;         // "Reorient"
constexpr uint32_t kElem_Combat = 0x76D1F2F4u;           // "Combat"
constexpr uint32_t kAttr_Script = 0x9178C4CBu;           // "script"

constexpr float kDegToRad = 0.0174532925f;
constexpr float kMphToMetresPerSecond = 0.44704f;

void ReadFloat(ape::xml::XmlElement* elem, uint32_t attr, float& value)
{
    elem->GetFloat(attr, &value, value);
}

void ReadVec3(ape::xml::XmlElement* elem, uint32_t attr, ape::Vec3& value)
{
    float v[3] = {value.x, value.y, value.z};
    elem->GetVec3(attr, v, v);
    value = {v[0], v[1], v[2], value.pad};
}

// The effects of `from` added to `to` with its hashes and value.
void CopyEffects(WheeledVehicleEffectsDesc& to, const WheeledVehicleEffectsDesc& from)
{
    if (&to == &from)
        return;
    std::memcpy(to.hashes, from.hashes, sizeof(to.hashes));
    to.field_2C = from.field_2C;
    WheeledVehicleEffectsDesc::AppendEffects(to.effects, from.effects, false);
}

// The shift points of `from` with its gears appended to those of `to`.
void CopyTransmission(WheeledVehicleTransmissionDesc& to, const WheeledVehicleTransmissionDesc& from)
{
    if (&to == &from)
        return;
    to.downshiftRPM = from.downshiftRPM;
    to.upshiftRPM = from.upshiftRPM;
    to.clutchDelayTime = from.clutchDelayTime;
    to.reverseGearRatio = from.reverseGearRatio;
    for (float ratio : from.gearRatios)
        to.gearRatios.PushBack(ratio);
}

} // namespace

// @func 0x0075CBEC WheeledVehicleDefDesc::WheeledVehicleDefDesc
WheeledVehicleDefDesc::WheeledVehicleDefDesc(const entity::EntityDefDesc& loader, const char* geom,
                                             const char* tmpl, const VehicleCameraBlock& cameraDefaults)
    : VehicleDefDesc(loader, geom, tmpl, cameraDefaults)
{
    registryFlags |= WheeledVehicleDef::kTypeBit;
}

void WheeledVehicleDefDesc::InheritFrom(const WheeledVehicleDef& parent)
{
    settings = parent.settings;
    CopyEffects(effects, parent.effects);
    chassis.CopyFrom(parent.chassis);
    CopyTransmission(transmission, parent.transmission);
}

// @func 0x0022DFD8 WheeledVehicleDefDesc::Parse
void WheeledVehicleDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                  const entity::EntityDefDesc& loader, const entity::EntityDef* parent)
{
    VehicleDefDesc::Parse(root, elem, loader, parent);

    // What the element leaves out: a wheeled parent's settings, else the
    // defaults. A parent of another class only earns a warning.
    WheeledVehicleDefDesc defaults(loader, loader.geomName, loader.templateName, VehicleCameraBlock());
    if (parent && (parent->registryFlags & WheeledVehicleDef::kTypeBit))
        defaults.InheritFrom(static_cast<const WheeledVehicleDef&>(*parent));
    settings = defaults.settings;
    CopyEffects(effects, defaults.effects);
    chassis.CopyFrom(defaults.chassis);
    CopyTransmission(transmission, defaults.transmission);

    WheeledVehicleSettings& s = settings;
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid())
            continue;
        switch (child->GetNameHash()) {
        case kElem_Sounds:
            s.sounds.Parse(root, child);
            break;
        case kElem_Controls:
            s.controls.Parse(root, child);
            break;
        case kElem_Effects:
            effects.Parse(root, child);
            break;
        case kElem_Chassis:
            chassis.Parse(root, child);
            break;
        case kElem_Engine:
            s.engine.Parse(root, child);
            break;
        case kElem_Transmission:
            transmission.Parse(root, child);
            break;
        case kElem_Body:
            if (const char* name = child->GetString("chassisColDefName"))
                ape::StrNCopy(s.chassisColDefName, name, 0x20);
            ReadVec3(child, 0x9D34EB3Bu, s.field_3A0);
            child->GetHash(0x60A7CE08u, &s.field_3B0, s.field_3B0);
            ReadFloat(child, 0x88D30792u, s.field_3B4);
            ReadVec3(child, 0xCC0D6864u, s.aimOffset);
            ReadVec3(child, 0x118A5989u, s.hitImpulse);
            child->GetBool(0x87D992E4u, &s.limitContacts, s.limitContacts);
            break;
        case kElem_DriverInput:
            ReadFloat(child, 0x6D8739A3u, s.slopeChangePointX);
            ReadFloat(child, 0x72CCD0E7u, s.initialSlope);
            ReadFloat(child, 0x4CB13E10u, s.deadzone);
            child->GetBool(0x0BBF1633u, &s.autoReverse, s.autoReverse);
            break;
        case kElem_Steering:
            ReadFloat(child, 0x8A11092Eu, s.maxSpeedFullSteeringAngle);
            if (child->GetFloat(0xDA300C1Eu, &s.maxSteeringAngle, s.maxSteeringAngle) == ape::xml::kQuery_Ok)
                s.maxSteeringAngle *= kDegToRad;
            break;
        case kElem_Brake:
            ReadFloat(child, 0xB00CD06Bu, s.wheelsMinTimeToBlock);
            break;
        case kElem_Aerodynamics:
            ReadFloat(child, 0x1BA1E05Eu, s.airDensity);
            ReadFloat(child, 0x2C8D3E81u, s.frontalArea);
            ReadFloat(child, 0x98BD8F61u, s.dragCoefficient);
            ReadFloat(child, 0x8361512Au, s.liftCoefficient);
            ReadVec3(child, 0x54BE2A18u, s.extraGravity);
            ReadVec3(child, 0x5196205Bu, s.field_570);
            ReadFloat(child, 0x90C9F34Eu, s.field_580);
            if (s.field_580 > 0.0f)
                s.field_584 = ape::FastCos(s.field_580 * kDegToRad);
            break;
        case kElem_VelocityDamper:
            ReadFloat(child, 0xCB727319u, s.normalSpinDamping);
            ReadFloat(child, 0x3FE3D40Eu, s.collisionSpinDamping);
            ReadFloat(child, 0x945A7179u, s.collisionThreshold);
            break;
        case kElem_TyreMarks:
            ReadFloat(child, 0xF69E13BFu, s.minTyremarkEnergy);
            ReadFloat(child, 0x6CA14B51u, s.maxTyremarkEnergy);
            child->GetInt(0x9318184Eu, &s.tyremarkPoints, s.tyremarkPoints);
            ReadFloat(child, 0xE65EDF26u, s.field_5AC);
            ReadFloat(child, 0xE8727A38u, s.field_5B0);
            child->GetHash(0xA3E926E0u, &s.tyremarkTexture, s.tyremarkTexture);
            break;
        case kElem_Disguise:
            child->GetHash(0x000107E5u, &s.linkedDef.name, s.linkedDef.name);   // "def"
            ReadFloat(child, 0x00573D73u, s.field_5BC);
            ReadFloat(child, 0x5EEC96C0u, s.field_5C0);
            ReadFloat(child, 0x1D6C16D5u, s.jumpHeight);
            child->GetBool(0x6AC01BD5u, &s.field_5C8, s.field_5C8);
            break;
        case kElem_Collision:
            child->GetHash(kAttr_Script, &s.collisionScript, s.collisionScript);
            ReadFloat(child, 0xD7D971C4u, s.contactEffectInterval);
            ReadFloat(child, 0x5C5F952Fu, s.contactEffectSpeed);
            ReadFloat(child, 0x2AA46FC8u, s.triggerProxyRadius);
            ReadVec3(child, 0x25CD67C9u, s.triggerProxyOffset);
            break;
        case kElem_5F0:
            child->GetHash(kAttr_Script, &s.script5F0, s.script5F0);
            ReadFloat(child, 0xD7D971C4u, s.field_5F4);
            break;
        case kElem_Reorient:
            child->GetBool(0x8DC875B2u, &s.reorient, s.reorient);
            break;
        case kElem_Combat:
            ReadFloat(child, 0xDE42FB0Cu, s.contactDropInterval);
            ReadFloat(child, 0xDE326D35u, s.contactDropSpeedSq);   // "MinSpeed"
            if (s.contactDropSpeedSq >= 0.0f) {
                const float speed = s.contactDropSpeedSq * kMphToMetresPerSecond;
                s.contactDropSpeedSq = speed * speed;
            }
            child->GetBool(0x28CC0379u, &s.contactDropAlways, s.contactDropAlways);
            break;
        default:
            break;
        }
    }
}

// @func 0x0022D44C WheeledVehicleDef::WheeledVehicleDef
WheeledVehicleDef::WheeledVehicleDef(const WheeledVehicleDefDesc& desc)
    : VehicleDef(desc)
{
    settings = desc.settings;
    CopyEffects(effects, desc.effects);
    chassis.CopyFrom(desc.chassis);
    CopyTransmission(transmission, desc.transmission);

    // The geometry of each axle and wheel.
    auto findGeom = [](uint32_t name) -> ape::world::ApeDef* {
        return name ? *ape::world::GetDefMap(ape::world::kObjType_GeomDef).Find(name) : nullptr;
    };
    for (WheeledVehicleAxleDesc& axle : chassis.axles) {
        axle.geomDef = findGeom(axle.geomName);
        for (WheeledVehicleWheelDesc& wheel : axle.wheels) {
            wheel.geomDef = findGeom(wheel.geomName);
            wheel.physicsObject = nullptr;
        }
    }

    // Tyre marks: an alpha blended, double sided sprite material of the
    // texture (the default texture when it is missing, with a warning).
    agl::AglTexture* texture = settings.tyremarkTexture ? agl::FindTexture(settings.tyremarkTexture) : nullptr;
    if (!texture)
        texture = agl::GetDefaultTexture(0);
    tyremarkMaterial = agl::CreateSpriteMaterial(texture);
    if (!tyremarkMaterial)
        return;
    tyremarkMaterial->blendEnable = true;
    tyremarkMaterial->blendSrc = agl::gpu::BlendFactor::SrcAlpha;
    tyremarkMaterial->blendEquation = agl::gpu::BlendEquation::Add;
    tyremarkMaterial->blendDst = agl::gpu::BlendFactor::OneMinusSrcAlpha;
    tyremarkMaterial->depthTest = true;
    tyremarkMaterial->cullFrontFace = 0;
    tyremarkMaterial->depthFunc = agl::gpu::CompareFunc::LEqual;
}

// @func 0x0022DD9C WheeledVehicleDef::~WheeledVehicleDef
// @func 0x0022DF78 WheeledVehicleDef::~WheeledVehicleDef (deleting)
WheeledVehicleDef::~WheeledVehicleDef()
{
    BodyRemoveReference(settings.bodyTemplate);
    settings.bodyTemplate = nullptr;
    for (WheeledVehicleAxleDesc& axle : chassis.axles) {
        for (WheeledVehicleWheelDesc& wheel : axle.wheels) {
            if (wheel.physicsObject) {
                PhysicsRemoveReference(wheel.physicsObject);
                wheel.physicsObject = nullptr;
            }
        }
    }
    if (tyremarkMaterial) {
        tyremarkMaterial->Release();
        tyremarkMaterial = nullptr;
    }
}

// @func 0x0022F860 WheeledVehicleDef::GetBounds
void WheeledVehicleDef::GetBounds(ape::Aabb& out) const
{
    if (!settings.bodyTemplate) {
        EntityDef::GetBounds(out);
        return;
    }
    out = BodyShapeLocalBounds(settings.bodyTemplate);
}

// @func 0x0022FAA0 WheeledVehicleDef::ResolvePhysicsTemplates
void WheeledVehicleDef::ResolvePhysicsTemplates(uint32_t collisionGroup)
{
    // Collision layers of the chassis and of the wheels.
    constexpr uint32_t kLayer_Chassis = 0xC;
    constexpr uint32_t kLayer_Wheel = 0xE;

    if (!settings.bodyTemplate) {
        if (PhysicsBody* source = FindWorldBody(settings.chassisColDefName)) {
            RemoveBodyFromWorld(source);
            ChassisBodyInfo info;
            info.filterInfo = (collisionGroup << 16) | kLayer_Chassis;
            info.mass = chassis.chassisMass;
            info.friction = chassis.field_68;
            info.restitution = chassis.field_80;
            info.centerOfMass = chassis.field_70;
            settings.bodyTemplate = CreateChassisBody(source, info);
        }
    }

    for (WheeledVehicleAxleDesc& axle : chassis.axles) {
        for (WheeledVehicleWheelDesc& wheel : axle.wheels) {
            if (wheel.physicsObject)
                continue;
            PhysicsBody* source = FindWorldBody(wheel.rbDefName);
            if (!source)
                continue;
            RemoveBodyFromWorld(source);
            wheel.physicsObject = CloneBodyFiltered(source, (collisionGroup << 16) | kLayer_Wheel);
        }
    }
}

// @func 0x00234324 WheeledVehicleDef::Spawn
// NOTE: as for the other vehicle kinds, the console builds the scripted
// spawn description first (0x000DFDF8, flags 0xC00 added) and lets the
// placement complete it; the port passes the placement to the constructor.
// Every spawn takes a new collision group, though only the first one builds
// the templates.
Entity* WheeledVehicleDef::Spawn(entity::EntityPlacement* placement)
{
    ResolvePhysicsTemplates(NewCollisionGroup());
    auto* vehicle = new WheeledVehicle(this, *placement);
    vehicle->OnSpawn();
    return vehicle;
}

// @func 0x0022F630 CreateWheeledVehicleDef
entity::EntityDef* CreateWheeledVehicleDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                           const entity::EntityDefDesc& loader, const entity::EntityDef* parent)
{
    WheeledVehicleDefDesc desc(loader, loader.geomName, loader.templateName, VehicleCameraBlock());
    desc.Parse(root, elem, loader, parent);
    return new WheeledVehicleDef(desc);
}


// -- pieces of the update -------------------------------------------------------------

// @func 0x00239C50 PushAndAverage (float history)
float PushAndAverage(FloatHistory& history, float sample)
{
    auto advance = [&history](float* p) { return p + 1 < history.end ? p + 1 : history.begin; };
    if (history.capacity == 0)
        return sample;   // NOTE: the console's histories are always sized
    if (history.count == history.capacity) {
        --history.count;
        history.oldest = advance(history.oldest);
    }
    ++history.count;
    float* slot = history.write;
    history.write = advance(slot);
    *slot = sample;

    float sum = 0.0f;
    float samples = 0.0f;
    float* p = history.oldest;
    do {
        sum += *p;
        samples += 1.0f;
        p = advance(p);
    } while (p != history.write);
    return samples > 1.0f ? sum / samples : sum;
}

namespace {

void SmoothVec3(ape::Vec3& average, Vec3History& history, const ape::Vec3& sample)
{
    if (history.capacity == 0)
        average = sample;   // NOTE: unsized history (see the header)
    else
        PushAndAverage(average, history, sample);
}

float LengthSq(const ape::Vec3& v) { return v.x * v.x + v.y * v.y + v.z * v.z; }

// Unit vector of v when it is long enough to have a direction.
void NormalizeIfLong(ape::Vec3& v)
{
    constexpr float kMinLengthSq = 1e-5f;
    const float lengthSq = LengthSq(v);
    if (lengthSq > kMinLengthSq) {
        const float inv = 1.0f / std::sqrt(lengthSq);
        v.x *= inv;
        v.y *= inv;
        v.z *= inv;
    }
}

} // namespace

// @func 0x00233728 WheeledVehicle::WheeledVehicle
// NOTE: the console also adds the vehicle instance to the world as an action
// (hkpWorld::addAction): the Havok vehicle kit steps it there; the PC
// steps it with StepVehicle (VehicleSim.cpp). The wheel record array also gets its capacity from
// the chassis wheel count (a deque here). The spawn description's
// collision group (+0xC8) is not carried by the port's placement; a new
// group is taken instead.
WheeledVehicle::WheeledVehicle(WheeledVehicleDef* def, const entity::EntityPlacement& placement)
    : VehicleEntity(def), wheeledDef(def)
{
    (void)placement;
    SizeHistories();
    collisionGroup = NewCollisionGroup();
    if (!def)
        return;

    // The chassis and the vehicle instance around it.
    if (PhysicsBody* chassisTemplate = def->settings.bodyTemplate) {
        char name[0x80];
        std::snprintf(name, sizeof(name), "%s_chassis", object ? object->GetName() : "<unknown>");
        PhysicsBody* chassisBody = CloneBody(chassisTemplate, name);
        if (chassisBody) {
            BodySetCollisionFilterInfo(chassisBody,
                                       (BodyCollisionLayer(chassisBody) & 0x1Fu) | (collisionGroup << 16));
            vehicle = new RaycastVehicle(chassisBody);
            // Engine field_58 caps the chassis at the top speed (mph).
            const WheeledVehicleEngineDesc& engine = def->settings.engine;
            if (engine.field_58)
                BodySetMaxLinearSpeed(chassisBody, engine.field_34[0] * 0.44704f);
            CreateVehicleComponents(*vehicle);
            BodySetTransform(chassisBody, transform);
            AddBodyToWorld(chassisBody);
            AddVehicleToWorld(vehicle);

            const ape::Aabb box = BodyShapeLocalBounds(chassisBody);
            upVector = {(box.max.x - box.min.x) * 0.5f, (box.max.y - box.min.y) * 0.5f,
                        (box.max.z - box.min.z) * 0.5f, 0.0f};
            lastPosition = {transform.translation.x, transform.translation.y, transform.translation.z, 0.0f};

            const ape::Vec3 xAxis = {1.0f, 0.0f, 0.0f, 0.0f};   // 0x01164B50
            const ape::Vec3 yAxis = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x01164B60
            const ape::Vec3 zAxis = {0.0f, 0.0f, 1.0f, 0.0f};   // 0x01164B70
            field_26C = CreateReorientAction(chassisBody, zAxis, yAxis, 0.5f, 0.01f);
            field_270 = CreateReorientAction(chassisBody, xAxis, yAxis, 0.5f, 0.01f);
        }
    }

    CreateEffectInstances(effects, def->effects.effects);
    StartScripts();
    CreateWheels();
    hiddenObject = entity::EntityFindObject(this, def->effects.hashes[0]);
    if (hiddenObject)
        hiddenObject->SetVisible(false, true);
    gunObject = entity::EntityFindObject(this, def->effects.hashes[1]);
    skin = entity::EntitySkin(this);
    if (skin) {
        if (gunObject)
            static_cast<components::WeaponComponent*>(skin)->ownerObject = gunObject;
        SkinSetValue4D8(skin, collisionGroup);
    }

    const WheeledVehicleSoundsDesc& sounds = def->settings.sounds;
    engineSound = audio::CreateSoundName(sounds.hashes24[0], sounds.field_00);
    sound394 = audio::CreateSoundName(sounds.hashes24[1], sounds.field_00);
    impactSound = audio::CreateSoundName(sounds.hashes24[2], sounds.field_00);
    sounds39C[0] = audio::CreateSoundName(sounds.hashes24[3], sounds.field_00);
    sounds39C[1] = audio::CreateSoundName(sounds.hashes24[4], sounds.field_00);
    const uint32_t bandSounds[4] = {sounds.field_04, sounds.field_0C, sounds.field_14, sounds.field_1C};
    for (int i = 0; i < 4; ++i)
        sounds384[i] = audio::CreateSoundName(bandSounds[i], sounds.field_00);

    CreateTriggerProxy();
    // NOTE: the power meter recharges at the engine block's fifth float.
    g_game->Player(int(int8_t(flags >> 24))).meterRate = def->settings.engine.field_34[4];
    CreateControllers();
    ResolveWheeledVehicleDefLinks(&def->settings.linkedDef);
    ResetState();

    if (animScript) {
        ape::ApeAnimScriptState* state = animScript->GetState();
        scriptState = state ? state->GetNameHash() : 0;
    }
    hudElement = hud::Find(def->effects.hashes[5]);
}

void WheeledVehicle::SizeHistories()
{
    auto size = [](auto& history, auto* storage) {
        history.begin = history.write = history.oldest = storage;
        history.end = storage + kHistoryLength;
        history.capacity = kHistoryLength;
        history.count = 0;
    };
    size(velocityHistory, velocitySamples);
    size(angularHistory, angularSamples);
    size(field_240History, field_240Samples);
    size(speedHistory, speedSamples);
}

// @func 0x00239DA4 WheeledVehicle::UpdateMotionHistory
void WheeledVehicle::UpdateMotionHistory()
{
    PhysicsBody* chassis = vehicle ? VehicleChassis(vehicle) : nullptr;
    if (!chassis)
        return;
    SmoothVec3(velocity, velocityHistory, BodyLinearVelocity(chassis));
    SmoothVec3(angularVelocity, angularHistory, BodyAngularVelocity(chassis));
    SmoothVec3(field_250, field_240History, field_240);
    averageSpeed = PushAndAverage(speedHistory, std::sqrt(LengthSq(field_240)));
}

// @func 0x00239AA0 WheeledVehicle::UpdateGroundNormal
// The chassis contacts give one direction, the wheels touching the ground
// the other (their contact normals point into the ground, so they are
// summed negated); each is made a unit vector and the two are added up.
void WheeledVehicle::UpdateGroundNormal()
{
    ape::Vec3 wheels = kZero;
    const int wheelCount = VehicleWheelCount(vehicle);
    for (int i = 0; i < wheelCount; ++i) {
        if (!VehicleWheelInContact(vehicle, i))
            continue;
        const ape::Vec3 n = VehicleWheelContactNormal(vehicle, i);
        wheels.x -= n.x;
        wheels.y -= n.y;
        wheels.z -= n.z;
    }

    constexpr float kMinLengthSq = 1e-5f;
    groundNormal = {contactNormalSum.x, contactNormalSum.y, contactNormalSum.z, groundNormal.pad};
    NormalizeIfLong(groundNormal);
    if (LengthSq(wheels) > kMinLengthSq) {
        NormalizeIfLong(wheels);
        groundNormal.x += wheels.x;
        groundNormal.y += wheels.y;
        groundNormal.z += wheels.z;
        NormalizeIfLong(groundNormal);
    }
}

// @func 0x0023A6F0 WheeledVehicle::ExtraGravity
ape::Vec3 WheeledVehicle::ExtraGravity() const
{
    const WheeledVehicleSettings& s = wheeledDef->settings;
    const int wheelCount = VehicleWheelCount(vehicle);
    int touching = 0;
    for (int i = 0; i < wheelCount; ++i) {
        if (VehicleWheelInContact(vehicle, i))
            ++touching;
    }
    const float grounded = wheelCount > 0 ? float(touching) / float(wheelCount) : 0.0f;
    const float airborne = 1.0f - grounded;

    const ape::Vec3 gravity = WorldGravityVector();
    ape::Vec3 g{gravity.x + airborne * s.field_570.x + grounded * s.extraGravity.x,
                gravity.y + airborne * s.field_570.y + grounded * s.extraGravity.y,
                gravity.z + airborne * s.field_570.z + grounded * s.extraGravity.z, 0.0f};

    // On the ground and not too steep: pull along the vehicle's own up axis
    // (with the strength of the vertical part) so that it holds to slopes.
    const ape::Vec3& up = transform.yAxis;
    if (grounded != 0.0f && s.field_580 >= 0.0f && s.field_584 < std::fabs(up.y)) {
        const float strength = g.y;
        g = {strength * up.x, strength * up.y, strength * up.z, 0.0f};
    }
    return {g.x - gravity.x, g.y - gravity.y, g.z - gravity.z, 0.0f};
}

// @func 0x00238DC8 WheeledVehicle::UpdateRamAttack
void WheeledVehicle::UpdateRamAttack()
{
    auto* combat = static_cast<components::CombatComponent*>(entity::EntityComponent03(this));
    if (!combat)
        return;
    const WheeledVehicleSettings& s = wheeledDef->settings;
    bool ramming = false;
    if (s.contactDropSpeedSq >= 0.0f) {
        const ape::Vec3 v = GetVelocity();
        ramming = s.contactDropSpeedSq < LengthSq(v) && s.contactDropInterval <= turbo &&
                  (s.contactDropAlways || !VehicleFlagB0(vehicle));
    }
    if (ramming) {
        // Combat state mode (top three bits) 1.
        uint32_t& state = *static_cast<uint32_t*>(combat->DataBlockA());
        state = (state & 0x1FFFFFFFu) | (1u << 29);
        return;
    }
    combat->field_88[0] = nullptr;   // no attack being performed
    combat->field_28 &= ~(0x80000000u | 0x01FE0000u);
    combat->RemoveAllHitVolumes();
}

// @func 0x00238CA0 WheeledVehicle::UpdateTimer3E8
// field_3E8 is negative while the timer is idle. With settings.field_5C8
// it starts when field_3CC or field_3D4 is non-zero and the speed
// (field_240) is above field_5BC; without it the call reports at once when
// field_3DC has reached field_5C0 and the speed is at most field_5BC.
bool WheeledVehicle::UpdateTimer3E8(float dt)
{
    const WheeledVehicleSettings& s = wheeledDef->settings;
    const float threshold = s.field_5BC;
    if (threshold < 0.0f)
        return false;
    const float speedSq = LengthSq(field_240);
    if (field_3E8 < 0.0f) {
        if (s.field_5C8) {
            if ((field_3CC != 0.0f || field_3D4 != 0.0f) && threshold * threshold < speedSq)
                field_3E8 = 0.0f;
        } else if (s.field_5C0 <= field_3DC && threshold * threshold >= speedSq) {
            return true;
        }
    } else {
        field_3E8 += dt;
    }
    return s.field_5C0 <= field_3E8;
}

namespace {

// Boost action bit of the controller's input record (word +0x24).
constexpr uint32_t kAction_Boost = 0x00010000u;

uint32_t InputActions(entity::EntityComponent* controller)
{
    if (!controller)
        return 0;
    const auto* input = static_cast<const components::ControlComponent::Input*>(controller->DataBlockB());
    return input ? input->actions[0] : 0;
}

} // namespace

// @func 0x0023B628 WheeledVehicle::UpdateTurbo
void WheeledVehicle::UpdateTurbo(float dt)
{
    if (!(vehicleFlags & kVehicle_Enabled) || !wheeledDef->settings.controls.flag44)
        return;
    const WheeledVehicleEngineDesc& engine = wheeledDef->settings.engine;
    const float startCost = engine.field_34[2];
    const float costPerSecond = engine.field_34[3];
    const float minTime = engine.field_34[6];
    const float maxTime = engine.field_34[7];
    const float readyPower = engine.field_34[8];

    const uint32_t player = PlayerSlot();
    const bool boost = (InputActions(controller) & kAction_Boost) != 0;
    const float power = PlayerPower(player);

    if (wheeledFlags & kWheeled_TurboReady) {
        if (power <= 0.0f)
            wheeledFlags &= ~kWheeled_TurboReady;
    } else if (!boost && readyPower <= power) {
        wheeledFlags |= kWheeled_TurboReady;
    }

    const bool wasOn = turbo != 0.0f;
    bool on = false;
    if (wheeledFlags & kWheeled_TurboReady) {
        if (wasOn && maxTime > 0.0f && maxTime < turboTime)
            wheeledFlags &= ~kWheeled_TurboReady;   // ran too long
        else if (wasOn && minTime > turboTime)
            on = true;                              // held on for the minimum time
        else
            on = boost;
    }

    turbo = on ? 1.0f : 0.0f;
    if (!on) {
        turboTime = 0.0f;
        return;
    }
    const float cost = (wasOn ? 0.0f : startCost) + costPerSecond * dt;
    PlayerSetPower(player, std::max(power - cost, 0.0f));
    PlayerMarkPowerUsed(player);
    turboTime += dt;
}

// @func 0x0023B9D8 WheeledVehicle::UpdateRiderLean
void WheeledVehicle::UpdateRiderLean()
{
    enum Lean : int { kLean_Straight = 0, kLean_Left = 1, kLean_Right = 2, kLean_Special = 3 };
    constexpr int kRider_Riding = 4;
    if (!rider || rider->GetState(0) != kRider_Riding)
        return;
    const bool special = (wheeledFlags & kWheeled_80000000) != 0;
    switch (rider->GetState(1)) {
    case kLean_Straight:
        if (special)
            rider->SetState(1, kLean_Special);
        else if (throttle > 0.0f)
            rider->SetState(1, kLean_Right);
        else if (throttle < 0.0f)
            rider->SetState(1, kLean_Left);
        break;
    case kLean_Left:
        if (special)
            rider->SetState(1, kLean_Special);
        else if (throttle > 0.0f)
            rider->SetState(1, kLean_Right);
        break;
    case kLean_Right:
        if (special)
            rider->SetState(1, kLean_Special);
        else if (throttle < 0.0f)
            rider->SetState(1, kLean_Left);
        break;
    case kLean_Special:
        if (field_3C4 == 1)
            rider->SetState(1, kLean_Straight);
        break;
    default:
        break;
    }
}

// @func 0x0023B870 WheeledVehicle::UpdateGun
void WheeledVehicle::UpdateGun()
{
    constexpr uint32_t kAction_Shoot = 0x00001000u;
    target = nullptr;
    if (!(vehicleFlags & kVehicle_Enabled))
        return;
    const bool firing = (InputActions(controller) & kAction_Shoot) != 0;
    if (skin) {
        if (entity::EntityComponent* list = entity::EntityComponent01(this)) {
            for (Entity* e = Component01Next(list, nullptr); e; e = Component01Next(list, e)) {
                if (e != this) {
                    target = e;
                    break;
                }
            }
        }
        SkinSetFiring(skin, firing);
        SkinSetTarget(skin, target);
    }
    if (gunScript) {
        ape::ApeAnimScriptState* state = firing ? gunOnState : gunEndState;
        if (state != gunScript->GetState())
            gunScript->SetState(state);
    }
}


namespace {

float ClampUnit(float v) { return std::min(std::max(v, -1.0f), 1.0f); }
float Saturate(float v) { return std::min(std::max(v, 0.0f), 1.0f); }

// Keeps a timer counting up to `limit` (never below zero).
float AdvanceCapped(float timer, float dt, float limit)
{
    return std::max(std::min(timer + dt, limit), 0.0f);
}

// A new instance of `script` with its "this" variable bound to `entity`'s
// world object.
ape::ApeAnimScriptInstance* NewBoundInstance(Entity* entity, ape::ApeAnimScript* script)
{
    auto* instance = new ape::ApeAnimScriptInstance(script);
    ape::ApeAnimScriptVar* self = instance->FindVar(kScriptVar_This);
    if (self && self->GetType() == ape::AnimScriptVarType::Object)
        static_cast<ape::ApeAnimScriptObjectVar*>(self)->SetSceneObject(entity->object);
    return instance;
}

// Registers a one-shot instance (dropped once finished).
void RunOneShot(ape::ApeAnimScriptInstance* instance)
{
    instance->SetRemoveWhenFinished(true);
    ape::ApeAnimScriptInstance::Register(instance);
}

// The top speed (mph) with the turbo's extra while the vehicle may use it.
float TopSpeed(const WheeledVehicleEngineDesc& engine, const RaycastVehicle* vehicle, float turbo)
{
    const float extra = VehicleFlagB0(vehicle) ? 0.0f : engine.field_34[1] * turbo;
    return engine.field_34[0] + extra;
}

} // namespace

// @func 0x0023AD48 WheeledVehicle::UpdateChassisTuning
void WheeledVehicle::UpdateChassisTuning(VehicleKitData& data) const
{
    const WheeledVehicleChassisDesc& chassis = wheeledDef->chassis;
    data.torqueRollFactor = contactCount ? chassis.field_3C : chassis.torqueRollFactor;
    data.torquePitchFactor = contactCount ? chassis.field_40 : chassis.torquePitchFactor;
    data.torqueYawFactor = chassis.torqueYawFactor;

    // Tilt: the angle between the vehicle's up axis and the vertical.
    const float tilt = std::acos(ClampUnit(transform.yAxis.y));
    const size_t axleCount = chassis.axles.size();
    for (size_t a = 0; a < axleCount; ++a) {
        const WheeledVehicleAxleDesc& axle = chassis.axles[a];
        for (size_t w = 0; w < axle.wheels.size(); ++w) {
            const WheeledVehicleWheelDesc& desc = axle.wheels[w];
            if (desc.lowAngle < 0.0f || desc.highAngle < 0.0f)
                continue;   // no friction curve
            const size_t slot = WheelSlot(a, w, axleCount);
            if (slot >= data.wheels.size())
                continue;
            const float t = Saturate((tilt - desc.lowAngle) / (desc.highAngle - desc.lowAngle));
            VehicleKitData::Wheel& wheel = data.wheels[slot];
            wheel.friction = (1.0f - t) * desc.lowFriction + t * desc.highFriction;
            wheel.maxFriction = (1.0f - t) * desc.lowMaxFriction + t * desc.highMaxFriction;
        }
    }
}

// @func 0x0023BCA0 WheeledVehicle::SpawnScript2FC
void WheeledVehicle::SpawnScript2FC()
{
    if (timer3E0 < wheeledDef->settings.field_5F4)
        return;
    if (script2FC)
        RunOneShot(NewBoundInstance(this, script2FC));
    timer3E0 = 0.0f;
}

// @func 0x0023BE10 WheeledVehicle::UpdateAirTime
void WheeledVehicle::UpdateAirTime(float dt)
{
    if (!vehicle || !vehicle->suspension || !wheeledDef)
        return;
    if (!IsAirborne()) {
        if (wheeledFlags & kWheeled_80000000) {
            entity::PlayEntitySound(sounds39C[0], nullptr, nullptr);
            SpawnScript2FC();
        }
        field_3C4 = 1;
        airTime = 0.0f;
        wheeledFlags &= ~kWheeled_80000000;
        return;
    }
    const float bigJump = wheeledDef->settings.field_3B4;
    field_3C4 = 2;
    airTime = std::min(airTime + dt, bigJump);
    if (airTime >= bigJump)
        wheeledFlags |= kWheeled_80000000;
    else
        wheeledFlags &= ~kWheeled_80000000;
}

// @func 0x0023BFB8 WheeledVehicle::UpdateEngineStart
void WheeledVehicle::UpdateEngineStart(float dt)
{
    const float startLength = wheeledDef->settings.sounds.field_38;
    engineStartTimer = std::max(std::min(engineStartTimer + dt, startLength), 0.0f);
    if (engineStartTimer < startLength && audio::IsVoicePlaying(voices[0]))
        return;
    voices[0] = 0;
    engineStartTimer = 0.0f;
    audio::StopVoice(voices[1], true);
    voices[1] = entity::PlayEntitySound(sounds384[1], nullptr, nullptr);
    field_3C4 = IsAirborne() ? 2 : 1;
}

// @func 0x0023A4B8 WheeledVehicle::UpdateTransmission
void WheeledVehicle::UpdateTransmission(const VehicleKitData& data, VehicleTransmission& transmission) const
{
    const WheeledVehicleTransmissionDesc& desc = wheeledDef->transmission;
    const WheeledVehicleEngineDesc& engine = wheeledDef->settings.engine;
    transmission.downshiftRPM = desc.downshiftRPM;
    transmission.upshiftRPM = desc.upshiftRPM;
    transmission.clutchDelayTime = desc.clutchDelayTime;
    transmission.reverseGearRatio = desc.reverseGearRatio;

    const uint32_t gears = desc.gearRatios.Count();
    transmission.gearsRatio.resize(gears);
    transmission.wheelsTorqueRatio.resize(size_t(data.numWheels));
    for (uint32_t i = 0; i < gears; ++i)
        transmission.gearsRatio[i] = desc.gearRatios[i];
    const float topGear = gears ? transmission.gearsRatio[gears - 1] : 1.0f;
    transmission.primaryTransmissionRatio = PrimaryTransmissionRatio(
        TopSpeed(engine, vehicle, turbo), wheeledDef->chassis.averageRadius, engine.maxRPM, topGear);
}

// @func 0x0023A918 WheeledVehicle::UpdateEngine
void WheeledVehicle::UpdateEngine(VehicleEngine& engine, float dt) const
{
    const WheeledVehicleEngineDesc& desc = wheeledDef->settings.engine;
    PhysicsBody* chassis = VehicleChassis(vehicle);
    const float topSpeed = TopSpeed(desc, vehicle, turbo) * kMphToMetresPerSecond;

    // field_58: the speed limit eases down to the top speed at a rate
    // given by a quadratic of the current limit (it may rise at once).
    if (desc.field_58 && chassis) {
        const float limit = BodyMaxLinearSpeed(chassis);
        const float rate = desc.field_5C + limit * (desc.field_60 + limit * desc.field_64);
        BodySetMaxLinearSpeed(chassis, limit + std::max(topSpeed - limit, -rate * dt));
    }
    // Then the plain limit: the top speed on the ground (or the present
    // speed, if faster), the physics default in the air.
    if (chassis) {
        float limit = 200.0f;
        if (!IsAirborne()) {
            const ape::Vec3 v = BodyLinearVelocity(chassis);
            limit = std::max(topSpeed, std::sqrt(LengthSq(v)));
        }
        BodySetMaxLinearSpeed(chassis, limit);
    }

    const float boost = VehicleFlagB0(vehicle) ? 0.0f : (desc.field_34[5] - 1.0f) * turbo;
    engine.maxTorque = desc.maxTorque * (1.0f + boost);
    // Extra torque while steering (field_10 at full lock).
    const float maxSteer = wheeledDef->settings.maxSteeringAngle;
    if (maxSteer > 0.0f)
        engine.maxTorque += desc.field_10 * std::fabs(Saturate(VehicleSteeringAngle(vehicle) / maxSteer));
    // Extra torque uphill (field_18 at a pitch of field_14 degrees).
    if (desc.field_14 > 0.0f) {
        constexpr float kRadToDeg = 57.29578f;
        float pitch = std::asin(ClampUnit(transform.zAxis.y)) * kRadToDeg;
        if (field_3D4 != 0.0f)
            pitch = -pitch;
        engine.maxTorque += desc.field_18 * Saturate(pitch / desc.field_14);
    }
}

// @func 0x0023AF58 WheeledVehicle::UpdateEngineSounds
void WheeledVehicle::UpdateEngineSounds(float dt)
{
    if (!vehicle)
        return;
    const WheeledVehicleSettings& s = wheeledDef->settings;
    const float speed = VehicleSpeedMph(vehicle);

    // Engine pitch: the speed as a percentage of the top speed.
    constexpr int kRegister_EngineSpeed = 1;
    if (audio::IsVoiceValid(voices[1])) {
        const float top = s.engine.field_34[0];
        const int8_t percent = top != 0.0f ? int8_t(int(speed / top * 100.0f)) : 0;
        audio::SetGlobalRegister(kRegister_EngineSpeed, percent);
    }

    impactSoundTimer = AdvanceCapped(impactSoundTimer, dt, s.sounds.impactSoundInterval);
    squealTimer = AdvanceCapped(squealTimer, dt, s.sounds.field_48);

    // A squeal when the pedal is floored (full throttle or brake) fast
    // enough, once per press.
    const bool fullLock = std::fabs(throttle) == 1.0f;
    if (!fullLock)
        squealed = false;
    if (fullLock && !squealed && squealTimer >= s.sounds.field_48 && speed >= s.sounds.field_44) {
        squealTimer = 0.0f;
        entity::PlayEntitySound(sound394, nullptr, nullptr);
        squealed = true;
    }

    // The skid loop while some wheel on the ground slides.
    bool skidding = false;
    const int wheels = VehicleWheelCount(vehicle);
    for (int i = 0; i < wheels && !skidding; ++i)
        skidding = VehicleWheelInContact(vehicle, i) && std::fabs(VehicleWheelSkidEnergy(vehicle, i)) > s.field_5AC;
    if (!skidding && audio::IsVoiceValid(voices[2])) {
        audio::StopVoice(voices[2], true);
        voices[2] = 0;
    } else if (skidding && !audio::IsVoiceValid(voices[2])) {
        voices[2] = entity::PlayEntitySound(sounds39C[1], nullptr, nullptr);
    }

    // The engine loop of the highest band whose speed has been reached.
    const float bandSpeeds[4] = {s.sounds.field_08, s.sounds.field_10, s.sounds.field_18, s.sounds.field_20};
    uint32_t band = 0;
    for (uint32_t i = 0; i < 4; ++i) {
        if (speed >= bandSpeeds[i])
            band = i;
    }
    if (band != engineBand) {
        engineBand = band;
        audio::StopVoice(voices[1], true);
        voices[1] = entity::PlayEntitySound(sounds384[band], nullptr, nullptr);
    }
}

// @func 0x00239F20 WheeledVehicle::PlayContactEffect
void WheeledVehicle::PlayContactEffect()
{
    if (!(wheeledFlags & kWheeled_ContactEffect))
        return;
    wheeledFlags &= ~kWheeled_ContactEffect;
    if (!collisionScript)
        return;

    // Script states by the side of the vehicle that was hit.
    constexpr uint32_t kState_Front = 0x51F1D7C3u;
    constexpr uint32_t kState_Back = 0xA7CBEBEDu;
    constexpr uint32_t kState_Top = 0xBB175D6Fu;
    constexpr uint32_t kState_Side = 0x988CA478u;   // also the underside
    constexpr uint32_t kVar_Frame = 0x001E8ECCu;
    constexpr uint32_t kVar_112CB2A1 = 0x112CB2A1u;

    // A frame with the normal as its y axis, x across a reference axis.
    const ape::Vec3& n = contactEffectNormal;
    const float ax = std::fabs(n.x), ay = std::fabs(n.y), az = std::fabs(n.z);
    ape::Vec3 reference{0.0f, 0.0f, 1.0f, 0.0f};
    if (ax <= ay && ax <= az)
        reference = {1.0f, 0.0f, 0.0f, 0.0f};
    else if (ay >= az)   // NOTE: as on the console (not the least aligned axis)
        reference = {0.0f, 1.0f, 0.0f, 0.0f};
    ape::Vec3 side{reference.y * n.z - reference.z * n.y, reference.z * n.x - reference.x * n.z,
                   reference.x * n.y - reference.y * n.x, 0.0f};
    const float inv = 1.0f / std::sqrt(LengthSq(side));
    side = {side.x * inv, side.y * inv, side.z * inv, 0.0f};
    const ape::Vec3 third{side.y * n.z - side.z * n.y, side.z * n.x - side.x * n.z, side.x * n.y - side.y * n.x, 0.0f};

    // The normal in the vehicle's axes picks the state.
    auto dot = [](const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    const float lx = dot(n, transform.xAxis), ly = dot(n, transform.yAxis), lz = dot(n, transform.zAxis);
    uint32_t state = kState_Side;
    if (std::fabs(lz) >= std::fabs(ly) && std::fabs(lz) >= std::fabs(lx))
        state = lz >= 0.0f ? kState_Front : kState_Back;
    else if (std::fabs(ly) >= std::fabs(lx))
        state = ly >= 0.0f ? kState_Top : kState_Side;

    ape::ApeAnimScriptInstance* instance = NewBoundInstance(this, collisionScript);
    ape::ApeAnimScriptVar* var = instance->FindVar(kVar_Frame);
    if (var && var->GetType() == ape::AnimScriptVarType::Matrix) {
        ape::Matrix34 frame;
        frame.xAxis = side;
        frame.yAxis = {n.x, n.y, n.z, 0.0f};
        frame.zAxis = third;
        frame.translation = contactEffectPoint;
        static_cast<ape::ApeAnimScriptMatrixVar*>(var)->SetMatrix(frame);
    }
    var = instance->FindVar(kVar_112CB2A1);
    if (var && var->GetType() == ape::AnimScriptVarType::Float)
        static_cast<ape::ApeAnimScriptFloatVar*>(var)->SetFloat(field_430);
    instance->SetState(state);
    RunOneShot(instance);
}

// @func 0x00236868 WheeledVehicle::HopUpright
void WheeledVehicle::HopUpright(float lift, float hopHeight)
{
    PhysicsBody* chassis = VehicleChassis(vehicle);
    if (!chassis)
        return;
    constexpr float kMinLengthSq = 1e-5f;
    const ape::Vec3 up = LengthSq(groundNormal) > kMinLengthSq ? groundNormal : ape::Vec3{0.0f, 1.0f, 0.0f, 0.0f};
    const float rise = lift / std::max(up.y, 0.5f);

    ape::Vec3 forward{transform.zAxis.x, 0.0f, transform.zAxis.z, 0.0f};
    if (std::fabs(forward.x) < kMinLengthSq && std::fabs(forward.z) < kMinLengthSq)
        forward = {0.0f, 0.0f, 1.0f, 0.0f};
    NormalizeIfLong(forward);

    ape::Matrix34 frame;
    frame.yAxis = {0.0f, 1.0f, 0.0f, 0.0f};
    frame.zAxis = forward;
    frame.xAxis = {forward.z, 0.0f, -forward.x, 0.0f};   // up x forward
    const ape::Vec3& p = transform.translation;
    frame.translation = {p.x + up.x * rise, p.y + up.y * rise, p.z + up.z * rise, 0.0f};
    BodySetTransform(chassis, frame);

    // The airborne gravity: the world's plus the definition's extra.
    const ape::Vec3 world = WorldGravityVector();
    const ape::Vec3& extra = wheeledDef->settings.field_570;
    const ape::Vec3 g{world.x + extra.x, world.y + extra.y, world.z + extra.z, 0.0f};
    const float speed = std::sqrt(2.0f * hopHeight * std::sqrt(LengthSq(g)));
    const float impulse = speed * BodyMass(chassis);
    BodyApplyPointImpulse(chassis, {0.0f, impulse, 0.0f, 0.0f}, BodyCenterOfMass(chassis));
}

// @func 0x0023B3E8 WheeledVehicle::UpdateReorient
void WheeledVehicle::UpdateReorient()
{
    if (!wheeledDef->settings.reorient)
        return;
    const bool slow = averageSpeed < 1.0f;
    if (!(slow && (field_3D0 > 1.0f || field_3D8 > 1.0f)))
        return;
    constexpr float kLift = 1.0f;
    constexpr float kHopHeight = 6.0f;
    const float kMinUp = 0.5f;   // sin of 30 degrees: tilted beyond 60
    if (transform.yAxis.y < kMinUp) {
        HopUpright(kLift, kHopHeight);
        ResetState();
    }
    if (!vehicle)
        return;
    const int wheels = VehicleWheelCount(vehicle);
    int touching = 0;
    for (int i = 0; i < wheels; ++i) {
        if (VehicleWheelInContact(vehicle, i))
            ++touching;
    }
    // NOTE: the console divides by the wheel count even when it is zero.
    if (wheels <= 0 || touching != wheels) {
        HopUpright(kLift, kHopHeight);
        ResetState();
    }
}

// @func 0x0023C168 WheeledVehicle::PostUpdate
bool WheeledVehicle::PostUpdate(float dt)
{
    if (!VehicleEntity::PostUpdate(dt))
        return false;
    timer3E0 += dt;
    contactEffectTimer += dt;

    constexpr int kState_Destroyed = 1;
    if (entity::EntityGetState(this, 0) != kState_Destroyed) {
        if (field_3C4 == 0) {
            UpdateEngineStart(dt);
        } else {
            UpdateAirTime(dt);
            UpdateRiderLean();
            UpdateGun();
            UpdateTurbo(dt);

            // The horn plays its "On" state while the horn action is held.
            constexpr uint32_t kAction_Horn = 0x00080000u;
            constexpr uint32_t kHornState_On = 0x000009DFu;
            if ((vehicleFlags & kVehicle_Enabled) && hornScript && (InputActions(controller) & kAction_Horn)) {
                const ape::ApeAnimScriptState* state = hornScript->GetState();
                if (!state || state->GetNameHash() != kHornState_On)
                    hornScript->SetStateAndUpdate(kHornState_On);
            }

            UpdateReorient();
            UpdateEngineSounds(dt);
            if (vehicle) {
                VehicleUpdateTyremarks(vehicle, dt);
                if (vehicle->data)
                    UpdateChassisTuning(*vehicle->data);
                if (vehicle->engine)
                    UpdateEngine(*vehicle->engine, dt);
                if (vehicle->aerodynamics)
                    vehicle->aerodynamics->extraGravity = ExtraGravity();
                if (vehicle->data && vehicle->transmission)
                    UpdateTransmission(*vehicle->data, *vehicle->transmission);
            }
            PlayContactEffect();
        }
    }

    UpdateWheelVisuals(dt);
    // field_240: the velocity from the chassis's change of position.
    PhysicsBody* chassis = VehicleChassis(vehicle);
    const ape::Vec3 position = chassis ? BodyTransform(chassis).translation : transform.translation;
    const float inv = 1.0f / dt;
    field_240 = {(position.x - lastPosition.x) * inv, (position.y - lastPosition.y) * inv,
                 (position.z - lastPosition.z) * inv, 0.0f};
    lastPosition = {position.x, position.y, position.z, 0.0f};
    UpdateMotionHistory();
    UpdateGroundNormal();
    return true;
}

// @func 0x00236348 WheeledVehicle::UpdateDriverInput
void WheeledVehicle::UpdateDriverInput(float dt)
{
    if (!vehicle || !wheeledDef || !controller)
        return;
    const auto* input = static_cast<const components::ControlComponent::Input*>(controller->DataBlockB());
    const WheeledVehicleControlsDesc& c = wheeledDef->settings.controls;
    const bool enabled = (vehicleFlags & kVehicle_Enabled) != 0;
    // Controller actions (held bits of the first action word).
    constexpr uint32_t kAction_Accelerate = 0x00000004u;
    constexpr uint32_t kAction_Brake = 0x00000010u;
    constexpr uint32_t kAction_Reverse = 0x00000040u;
    constexpr uint32_t kAction_Cancel = 0x00004000u;   // NOTE: drops both pedals unless <Controls> flags[2]
    const uint32_t actions = input ? input->actions[0] : 0;
    auto sign = [](float v) { return v > 1e-5f ? 1.0f : (v < -1e-5f ? -1.0f : 0.0f); };
    auto clampUnit = [](float v) { return std::min(std::max(v, -1.0f), 1.0f); };

    // Steering: the stick past the dead zone (values[2]); values[1] is the
    // rate towards a stronger lock, values[0] the rate back.
    const float stickX = enabled && input ? input->stick.x : 0.0f;
    const float deadzone = c.values[2];
    const float target = sign(stickX) * std::max((std::fabs(stickX) - deadzone) / (1.0f - deadzone), 0.0f);
    const float steerRate = std::fabs(target) > std::fabs(steering) ? c.values[1] : c.values[0];
    const float steerStep = (target - steering) * steerRate * dt;
    stickFilterX = clampUnit(stickFilterX * c.values[0] * dt + stickX);
    const float stickY = enabled && input ? -input->stick.z : 0.0f;
    stickFilterY = clampUnit(stickFilterY * c.values[0] * dt + stickY);

    // Pedals.
    float accelerate = 0.0f;
    float brake = 0.0f;
    if (enabled) {
        accelerate = (actions & kAction_Accelerate) ? 1.0f : 0.0f;
        if (accelerate < 0.01f)
            brake = (actions & kAction_Brake) ? 1.0f : 0.0f;
        if (!c.flags[1]) {
            accelerate = sign(accelerate);
            brake = sign(brake);
        }
    }
    if (!c.flags[2] && (actions & kAction_Cancel)) {
        accelerate = 0.0f;
        brake = 0.0f;
    }

    // Throttle eases towards brake - accelerate (negative accelerates):
    // values[3] when idle, [4] accelerating, [5] braking.
    const float throttleRate = (accelerate == 0.0f && brake == 0.0f) ? c.values[3]
                             : accelerate > 0.0f                   ? c.values[4]
                                                                   : c.values[5];
    steering = clampUnit(steering + steerStep);
    throttle = clampUnit(throttle + ((brake - accelerate) - throttle) * throttleRate * dt);

    const bool reverse = enabled && c.flags[0] && (actions & kAction_Reverse) != 0;
    if (VehicleDriverStatus* status = vehicle->driverStatus.get()) {
        status->positionX = steering;
        status->positionY = throttle;
        status->handbrakeButtonPressed = brake != 0.0f;
        status->reverseButtonPressed = reverse;
    }

    field_3CC = accelerate;
    field_3D4 = brake;
    field_3D0 = accelerate != 0.0f ? field_3D0 + dt : 0.0f;
    field_3D8 = brake != 0.0f ? field_3D8 + dt : 0.0f;
    field_3DC = (accelerate == 0.0f && brake == 0.0f) ? field_3DC + dt : 0.0f;
}

namespace {

ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}

float Length(const ape::Vec3& v)
{
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

ape::Vec3 Scaled(const ape::Vec3& v, float s)
{
    return {v.x * s, v.y * s, v.z * s, 0.0f};
}

// `v` rotated by the rotation part of `m` (row vectors).
ape::Vec3 Rotate(const ape::Vec3& v, const ape::Matrix34& m)
{
    return {v.x * m.xAxis.x + v.y * m.yAxis.x + v.z * m.zAxis.x,
            v.x * m.xAxis.y + v.y * m.yAxis.y + v.z * m.zAxis.y,
            v.x * m.xAxis.z + v.y * m.yAxis.z + v.z * m.zAxis.z, 0.0f};
}

// m = m * (rotation of q).
void PostRotate(ape::Matrix34& m, const ape::Quat& q)
{
    ape::Matrix34 rotation;
    ape::Matrix34FromQuat(rotation, q, {0.0f, 0.0f, 0.0f, 0.0f});
    ape::Matrix34PostMultiply(m, rotation);
}

constexpr ape::Vec3 kUp = {0.0f, 1.0f, 0.0f, 0.0f};     // 0x01164B60
constexpr float kHalfTurn = 3.1415927f;                 // the flips: half angle 1.5708
// Entity flags that select the smoothed chassis placement. NOTE: names unknown.
constexpr uint32_t kEnt_SmoothChassis = 0x20;
constexpr uint32_t kEnt_NoSmoothChassis = 0x40;

} // namespace

// @func 0x00236DB8 WheeledVehicle::UpdateEffectList
void WheeledVehicle::UpdateEffectList(ape::ApeTArray<PartEffect>& effects, const ape::Matrix34& frame,
                                      float value, bool enabled)
{
    for (PartEffect& effect : effects) {
        if (!effect.emitterDef || !effect.object)
            continue;
        const WheeledVehicleEffectDesc& desc = *effect.desc;
        const bool inRange = desc.field_2C <= value && value <= desc.field_30;
        const float t = (enabled && inRange) ? (value - desc.field_2C) / (desc.field_30 - desc.field_2C) : 0.0f;

        if (agl::AglEmitProperties* props = static_cast<ape::world::ApeEmitterDef*>(effect.emitterDef)->m_particleDef) {
            // field_34 / field_35: the emit rate / speed follow the value;
            // otherwise they are simply on (or, for the rate, off).
            if (desc.field_34)
                props->emitRate = desc.field_24 + (effect.emitRate - desc.field_24) * t;
            else
                props->emitRate = enabled ? effect.emitRate : 0.0f;
            if (props->velocity) {
                if (desc.field_35)
                    props->velocity->speed = desc.field_28 + (effect.speed - desc.field_28) * t;
                else if (enabled)
                    props->velocity->speed = effect.speed;
            }
        }

        ape::Matrix34 local;
        ape::Matrix34FromQuat(local, desc.rotation, desc.offset);
        ape::Matrix34PostMultiply(local, frame);
        effect.object->SetLocal(local);
        effect.object->MarkDirty();
        effect.object->UpdateWorld(false, false);
    }
}

// @func 0x0023D800 WheeledVehicle::ApplyWheelBones
void WheeledVehicle::ApplyWheelBones()
{
    // World frame of a bone's parent: its model matrix in the entity frame.
    auto parentWorldInverse = [this](const ape::world::ApeSkeletonBone* bone, ape::Matrix34& out) {
        const ape::world::ApeSkeletonBone* parent = GetBone(bone->def->parent);
        if (!parent)
            return false;
        ape::Matrix34 world = *parent->model;
        ape::Matrix34PostMultiply(world, transform);
        ape::Matrix34InverseRigid(out, world);
        return true;
    };

    bool applied = false;
    const WheeledVehicleChassisDesc& chassisDesc = wheeledDef->chassis;
    const size_t axleCount = chassisDesc.axles.size();
    for (size_t a = 0; a < axleCount; ++a) {
        const size_t wheelCount = chassisDesc.axles[a].wheels.size();
        for (size_t w = 0; w < wheelCount; ++w) {
            // NOTE: the console indexes the parts like the kit's wheel slots.
            const size_t index = WheelSlot(a, w, axleCount);
            if (index >= parts.size())
                continue;
            Part& part = parts[index];
            if (!part.buffer)
                continue;
            const auto& placed = *static_cast<const ape::Matrix34*>(part.buffer);
            ape::Matrix34 toParent;
            if (part.bone && parentWorldInverse(part.bone, toParent)) {
                ape::Matrix34 local = placed;
                ape::Matrix34PostMultiply(local, toParent);
                *part.bone->local = local;
                applied = true;
            }
            if (part.bone2 && parentWorldInverse(part.bone2, toParent)) {
                ape::Matrix34 local = placed;
                ape::Matrix34PostMultiply(local, toParent);
                part.bone2->local->translation.x = local.translation.x;
                part.bone2->local->translation.y = local.translation.y;
                part.bone2->local->translation.z = local.translation.z;
                applied = true;
            }
        }
    }

    if (!applied || !object)
        return;
    object->UpdateWorld(false, false);
    object->MarkDirty();
    if (ape::world::ApeSkeleton* skeleton = object->GetSkeleton())
        skeleton->flags |= ape::world::kSkelFlag_Dirty;
}

// @func 0x0023DF48 WheeledVehicle::QueuedApplyWheelBones
void WheeledVehicle::QueuedApplyWheelBones(void* unused, void* context)
{
    (void)unused;
    if (auto* self = static_cast<WheeledVehicle*>(context))
        self->ApplyWheelBones();
}

// @func 0x002371F8 WheeledVehicle::UpdateWheelVisuals
void WheeledVehicle::UpdateWheelVisuals(float dt)
{
    if (!vehicle)
        return;
    constexpr float kMinDt = 1.0e-5f;
    ape::Vec3 smoothing = {0.0f, 0.0f, 0.0f, 0.0f};   // added to every wheel position
    bool bonesWritten = false;

    // The entity follows the chassis body. With smoothing, the position is
    // where the chassis would be now moving at its velocity extrapolated
    // half a step (from the last call's velocity), measured from the
    // position of the last PostUpdate.
    if (PhysicsBody* chassis = VehicleChassis(vehicle)) {
        const ape::Matrix34 body = BodyTransform(chassis);
        transform = body;
        const ape::Vec3 v = BodyLinearVelocity(chassis);
        if (dt > kMinDt && !(flags & kEnt_NoSmoothChassis) && (flags & kEnt_SmoothChassis)) {
            const ape::Vec3 predicted = {v.x + 0.5f * (v.x - lastChassisVelocity.x),
                                         v.y + 0.5f * (v.y - lastChassisVelocity.y),
                                         v.z + 0.5f * (v.z - lastChassisVelocity.z), 0.0f};
            smoothing = {predicted.x * dt + lastPosition.x - body.translation.x,
                         predicted.y * dt + lastPosition.y - body.translation.y,
                         predicted.z * dt + lastPosition.z - body.translation.z, 0.0f};
            transform.translation.x += smoothing.x;
            transform.translation.y += smoothing.y;
            transform.translation.z += smoothing.z;
        }
        lastChassisVelocity = {v.x, v.y, v.z, 0.0f};
        if (object)
            object->UpdateWorld(false, false);
    }

    // The rider sits at the seat offset (settings field_3A0, vehicle axes).
    if (rider) {
        ape::Matrix34 seat = transform;
        const ape::Vec3 offset = Rotate(wheeledDef->settings.field_3A0, transform);
        seat.translation = {transform.translation.x + offset.x, transform.translation.y + offset.y,
                            transform.translation.z + offset.z, 0.0f};
        rider->SetLocalTransform(seat);
    }
    const float topSpeed = wheeledDef->settings.engine.field_34[0];
    UpdateEffectList(effects, transform, VehicleSpeedMph(vehicle) / topSpeed, true);

    // NOTE: the console also skips the wheels while the driver status flags
    // +0x10 / +0x11 are set, and tells the object at +0x2E4 (virtual slot
    // 10) whether bones were written; that object is not identified.
    const VehicleDriverStatus* status = vehicle->driverStatus.get();
    const bool frozen = status && (status->field_10 || status->field_11);
    constexpr int kState_Destroyed = 1;
    if (!frozen) {
        if (entity::EntityGetState(this, 0) == kState_Destroyed)
            return;

        const WheeledVehicleChassisDesc& chassisDesc = wheeledDef->chassis;
        const size_t axleCount = chassisDesc.axles.size();
        size_t partIndex = 0;
        for (size_t a = 0; a < axleCount; ++a) {
            const WheeledVehicleAxleDesc& axle = chassisDesc.axles[a];
            const size_t wheelCount = axle.wheels.size();
            ape::Vec3 firstWheel = {0.0f, 0.0f, 0.0f, 0.0f};   // 0x01164B40
            ape::Vec3 lastWheel = {1.0f, 0.0f, 0.0f, 0.0f};    // 0x01164B30
            for (size_t w = 0; w < wheelCount; ++w, ++partIndex) {
                if (partIndex >= parts.size())
                    break;
                const WheeledVehicleWheelDesc& desc = axle.wheels[w];
                Part& part = parts[partIndex];
                if (!part.geometry && !part.buffer)
                    continue;   // nothing to place (no effects either)
                const int slot = int(WheelSlot(a, w, axleCount));
                const ape::Matrix34 wheel = VehicleWheelTransform(vehicle, slot);
                if (w == 0)
                    firstWheel = wheel.translation;
                if (w + 1 == wheelCount)
                    lastWheel = wheel.translation;

                ape::Matrix34 frame;
                {
                    // An upright frame about the wheel's axle: its axes are
                    // the turn axes of the description's Euler angles (and of
                    // the optional half-turn flip about the second one).
                    ape::Vec3 forward = Cross(wheel.xAxis, kUp);
                    const float len = Length(forward);
                    if (len > 0.0f)
                        forward = Scaled(forward, 1.0f / len);
                    frame.xAxis = wheel.xAxis;
                    frame.zAxis = forward;
                    frame.yAxis = Cross(forward, wheel.xAxis);
                    frame.translation = wheel.translation;
                    if (desc.field_28) {
                        ape::Quat flip;
                        ape::QuatFromAxisAngle(flip, frame.yAxis, kHalfTurn);
                        PostRotate(frame, flip);
                    }
                    ape::Quat qx, qy, qz, qxy, q;
                    ape::QuatFromAxisAngle(qx, frame.xAxis, desc.rotation.x);
                    ape::QuatFromAxisAngle(qy, frame.yAxis, desc.rotation.y);
                    ape::QuatFromAxisAngle(qz, frame.zAxis, desc.rotation.z);
                    ape::QuatMul(qxy, qx, qy);
                    ape::QuatMul(q, qxy, qz);

                    // The wheel's own rotation turned by those angles, at
                    // the wheel position plus the description's offset
                    // (vehicle axes) and the chassis smoothing.
                    const ape::Vec3 offset = Rotate(desc.field_10, transform);
                    ape::Matrix34 placed;
                    ape::Matrix34FromRotationTranslation(placed, wheel, offset);
                    PostRotate(placed, q);
                    placed.translation = {wheel.translation.x + offset.x + smoothing.x,
                                          wheel.translation.y + offset.y + smoothing.y,
                                          wheel.translation.z + offset.z + smoothing.z, 0.0f};
                    if (part.geometry) {
                        part.geometry->SetLocal(placed);
                        part.geometry->MarkDirty();
                    } else {
                        // Bone-driven wheel: ApplyWheelBones copies it later.
                        std::memcpy(part.buffer, &placed, sizeof(placed));
                        bonesWritten = true;
                    }
                }

                // Effect lists: 0 any spin, 1 forward / 2 backward spin, 3 / 4
                // slip either way; all only while the wheel touches
                // something. Spin scales by the part's top spin speed, slip
                // by the settings' field_5B0.
                const float spin = VehicleWheelSpinVelocity(vehicle, slot);
                const float slip = VehicleWheelSkidEnergy(vehicle, slot);
                const bool contact = VehicleWheelInContact(vehicle, slot);
                const float maxSpin = part.maxSpinSpeed;
                const float maxSlip = wheeledDef->settings.field_5B0;
                const float spinAmount = std::min(std::fabs(spin), maxSpin);
                const float slipAmount = std::min(std::fabs(slip), maxSlip);
                const float spinRatio = (spinAmount > 0.0f ? spinAmount : 0.0f) / maxSpin;
                const float slipRatio = (slipAmount > 0.0f ? slipAmount : 0.0f) / maxSlip;
                // (placed in the upright wheel frame)
                UpdateEffectList(part.effects[0], frame, spinRatio, contact);
                UpdateEffectList(part.effects[1], frame, spinRatio, contact && !(spin < 0.0f));
                UpdateEffectList(part.effects[2], frame, spinRatio, contact && spin < 0.0f);
                UpdateEffectList(part.effects[3], frame, slipRatio, contact && slip < 0.0f);
                UpdateEffectList(part.effects[4], frame, slipRatio, contact && !(slip < 0.0f));
            }

            // The axle geometry spans the outer wheels, its x axis along the
            // axle, z the vehicle's (flipped half a turn about y on request).
            ape::world::ApeObj* axleObject = a < ownedObjects.Count() ? ownedObjects[a] : nullptr;
            if (!axleObject || wheelCount < 2)
                continue;
            ape::Vec3 along = {firstWheel.x - lastWheel.x, firstWheel.y - lastWheel.y,
                               firstWheel.z - lastWheel.z, 0.0f};
            const ape::Vec3 centre = {lastWheel.x + 0.5f * along.x, lastWheel.y + 0.5f * along.y,
                                      lastWheel.z + 0.5f * along.z, 0.0f};
            along = Scaled(along, 1.0f / Length(along));
            ape::Matrix34 m;
            m.xAxis = along;
            m.yAxis = Cross(transform.zAxis, along);
            m.zAxis = transform.zAxis;
            m.translation = centre;
            if (axle.field_1C) {
                ape::Vec3 axis = m.yAxis;
                axis = Scaled(axis, 1.0f / Length(axis));
                ape::Quat flip;
                ape::QuatFromAxisAngle(flip, axis, kHalfTurn);
                PostRotate(m, flip);
                m.translation = centre;
            }
            axleObject->SetLocal(m);
            axleObject->MarkDirty();
        }
    }

    if (bonesWritten && g_game)
        g_game->AddCallback(1, reinterpret_cast<void*>(&WheeledVehicle::QueuedApplyWheelBones), this, this);
}


namespace {
// Vehicle state of layer 0 in which the update stops after the ram attack.
// NOTE: name guessed (the destroyed / inactive state of the kinds).
constexpr uint8_t kVehicleState_Inactive = 1;
// Disguise action bit of the controller's input record (word +0x24).
constexpr uint32_t kAction_Disguise = 0x00008000u;
// Flag word bit: the rider has been looked for.
constexpr uint32_t kWheeled_RiderSpawned = 0x40000000u;
} // namespace

// @func 0x00238F78 WheeledVehicle::Update
bool WheeledVehicle::Update(float dt)
{
    if (!VehicleEntity::Update(dt))
        return false;

    // The rider is looked for once.
    if (!(wheeledFlags & kWheeled_RiderSpawned)) {
        wheeledFlags |= kWheeled_RiderSpawned;
        if (const uint32_t riderName = wheeledDef->settings.field_3B0) {
            if (entity::EntityDef* riderDef = entity::FindEntityDef(riderName))
                SpawnRider(riderDef);
        }
    }

    PhysicsBody* chassis = vehicle ? VehicleChassis(vehicle) : nullptr;
    if (chassis)
        BodyActivate(chassis);
    if (triggerProxy && !BodyInWorld(triggerProxy)) {
        // Collision layer 8 in the vehicle's own group.
        BodySetCollisionFilterInfo(triggerProxy, (collisionGroup << 16) | 8u);
        AddBodyToWorld(triggerProxy);
    }

    UpdateRamAttack();
    if (GetState(0) == kVehicleState_Inactive || field_3C4 == 0)
        return true;

    if (chassis && triggerProxy && BodyInWorld(triggerProxy)) {
        ape::Matrix34 frame = BodyTransform(chassis);
        const ape::Vec3& offset = wheeledDef->settings.triggerProxyOffset;
        frame.translation.x += offset.x;
        frame.translation.y += offset.y;
        frame.translation.z += offset.z;
        BodySetTransform(triggerProxy, frame);
    }

    if (controller)
        controller->Update(dt);
    const bool disguiseHeld = (vehicleFlags & kVehicle_Enabled) && (InputActions(controller) & kAction_Disguise);
    if (disguiseHeld || UpdateTimer3E8(dt)) {
        // Swap to the <Disguise> definition (when it names another one).
        WheeledVehicleDef* disguise = wheeledDef ? wheeledDef->settings.linkedDef.def : nullptr;
        if (disguise && disguise != wheeledDef)
            ChangeDefinition(disguise);
        return true;
    }

    UpdateDriverInput(dt);
    if (rider)
        entity::ReportEntityValueOnce((steering + 1.0f) * 0.5f, 0);
    DebugDisplay();
    UpdateLevellingActions();
    UpdateScriptState();
    UpdateTurboScriptState();
    UpdateTargetMarker();
    return true;
}

void WheeledVehicle::SpawnRider(entity::EntityDef* riderDef)
{
    const ape::Vec3 seat = Rotate(wheeledDef->settings.field_3A0, transform);
    ape::Matrix34 frame = transform;
    frame.translation = {transform.translation.x + seat.x, transform.translation.y + seat.y,
                         transform.translation.z + seat.z, 0.0f};
    entity::EntityPlacement placement(riderDef->name, riderDef, nullptr, frame, ape::world::kWorldUnitScale,
                                      true, false, 0);
    // The rider plays for the vehicle's player (bits 21-28).
    placement.bits84 = (placement.bits84 & ~(0xFFu << 21)) | (((flags >> 24) & 0xFFu) << 21);
    rider = riderDef->Spawn(&placement);
    if (!rider)
        return;
    constexpr int kRider_Riding = 4;
    rider->SetState(0, kRider_Riding);
    rider->SetState(1, 0);
    static_cast<entity::Character*>(rider)->SetComponent0EMode();
}

void WheeledVehicle::UpdateLevellingActions()
{
    PhysicsBody* chassis = vehicle ? VehicleChassis(vehicle) : nullptr;
    if (!chassis || !BodyInWorld(chassis))
        return;
    const bool bigJump = (wheeledFlags & kWheeled_80000000) != 0;
    const ape::Matrix34 frame = BodyTransform(chassis);
    const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x01164B60
    auto drive = [&](void* action, const ape::Vec3& axis, float scale) {
        if (!action)
            return;
        const bool inWorld = PhysicsActionInWorld(action);
        if (bigJump && !inWorld)
            AddPhysicsAction(action);
        else if (!bigJump && inWorld)
            RemovePhysicsAction(action);
        // Strongest while the axis lies flat.
        const float d = axis.x * up.x + axis.y * up.y + axis.z * up.z;
        PhysicsActionSetStrength(action, std::sqrt(1.0f - d * d) * scale);
    };
    drive(field_26C, frame.zAxis, 0.5f);
    drive(field_270, frame.xAxis, 0.1f);
}

} // namespace objects
} // namespace sly

namespace sly {
namespace objects {

// The marker depth is the <Effects> float 0xC4EC7385.
void WheeledVehicle::UpdateTargetMarker()
{
    if (!wheeledDef)
        return;
    objects::UpdateTargetMarker(hudElement, this, target, skin, wheeledDef->effects.field_2C,
                                TargetMarkerLock{lockedTarget, lockedFrame});
}

namespace {
float ChassisSpeed(const PhysicsBody* chassis)
{
    const ape::Vec3 v = BodyLinearVelocity(chassis);
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}
} // namespace

// The game subclass destructors: the steering frees its last wheel angles
// and the Havok part its per-wheel steer flags; the driver input holds no
// arrays. Each comes as a plain and a deleting destructor (vtables
// 0x00B1B940 / 0x00B1B960 slots 0 and 1).
// @func 0x0075D220 VehicleSteering::~VehicleSteering
// @func 0x0075D7B4 VehicleSteering::~VehicleSteering (deleting)
VehicleSteering::~VehicleSteering() = default;

// @func 0x0075D338 VehicleDriverInput::~VehicleDriverInput
// @func 0x0075D908 VehicleDriverInput::~VehicleDriverInput (deleting)
VehicleDriverInput::~VehicleDriverInput() = default;

// @func 0x0023DF90 VehicleSteering::CalcSteering
// NOTE: the default part (hkpVehicleDefaultSteering::calcSteering,
// 0x009FD904) is written from the Havok behaviour, not decoded here.
void VehicleSteering::CalcSteering(float forwardSpeed, const VehicleFilteredInput& input, VehicleSteeringOutput& out)
{
    out.mainAngleNoReduction = input.steering * maxSteeringAngle;
    out.mainAngle = out.mainAngleNoReduction;
    const float speed = std::fabs(forwardSpeed);
    if (speed > maxSpeedFullSteeringAngle && speed > 0.0f) {
        const float factor = maxSpeedFullSteeringAngle / speed;
        out.mainAngle *= factor * factor;
    }
    out.wheelAngles.resize(doesWheelSteer.size());
    for (size_t i = 0; i < doesWheelSteer.size(); ++i)
        out.wheelAngles[i] = doesWheelSteer[i] ? out.mainAngle : 0.0f;

    // The game subclass's part: keep the output.
    lastMainAngle = out.mainAngle;
    lastMainAngleNoReduction = out.mainAngleNoReduction;
    lastWheelAngles = out.wheelAngles;
}

// @func 0x0023E0F0 VehicleDriverInput::CalcDriverInput
// NOTE: the default part (hkpVehicleDefaultAnalogDriverInput::calcDriverInput,
// 0x009F9ADC) is written from the Havok behaviour: a dead zone and a two-slope
// response on the stick, negative Y accelerates, positive brakes.
void VehicleDriverInput::CalcDriverInput(float dt, const RaycastVehicle& vehicle, const VehicleDriverStatus& status,
                                         VehicleFilteredInput& out)
{
    float x = status.positionX;
    const float magnitude = std::fabs(x);
    float steer = 0.0f;
    if (magnitude > deadZone) {
        if (magnitude < slopeChangePointX)
            steer = magnitude * initialSlope;
        else {
            const float atChange = slopeChangePointX * initialSlope;
            const float rest = 1.0f - slopeChangePointX;
            steer = rest > 0.0f ? atChange + (magnitude - slopeChangePointX) * (1.0f - atChange) / rest : 1.0f;
        }
    }
    out.steering = x < 0.0f ? -std::min(steer, 1.0f) : std::min(steer, 1.0f);
    out.accelerator = std::max(-status.positionY, 0.0f);
    out.brake = std::max(status.positionY, 0.0f);
    out.handbrake = status.handbrakeButtonPressed;
    out.reverse = status.reverseButtonPressed;
    if (autoReverse && out.brake > 0.0f && out.accelerator == 0.0f && vehicle.chassis &&
        ChassisSpeed(vehicle.chassis) < 0.5f) {
        out.reverse = true;
        out.accelerator = out.brake;
        out.brake = 0.0f;
    }

    // The game's idle brake.
    const auto* wheeled = static_cast<const WheeledVehicle*>(owner);
    if (!wheeled || !wheeled->wheeledDef)
        return;
    const WheeledVehicleControlsDesc& controls = wheeled->wheeledDef->settings.controls;
    if (!controls.flags[3])
        return;
    const RaycastVehicle* raycast = wheeled->vehicle;
    const int wheelCount = raycast && raycast->data ? raycast->data->numWheels : 0;
    int grounded = 0;
    for (int i = 0; i < wheelCount; ++i)
        grounded += VehicleWheelInContact(raycast, i) ? 1 : 0;
    if (grounded == 0 || float(grounded) / float(wheelCount) < 1.0f || std::fabs(status.positionY) >= 0.05f) {
        field_1C = 0.0f;
        return;
    }
    float idleBrake = 1.0f;
    const float rampTime = controls.values38[2];
    if (rampTime > 0.0f) {
        const float t = std::clamp(field_1C / rampTime, 0.0f, 1.0f);
        const float t4 = (t * t) * (t * t);
        idleBrake = std::clamp(controls.values38[0] + (controls.values38[1] - controls.values38[0]) * t4, 0.0f, 1.0f);
    }
    out.brake = std::max(out.brake, idleBrake);
    if (vehicle.chassis && ChassisSpeed(vehicle.chassis) < 0.5f)
        out.handbrake = true;
    field_1C += dt;
}

} // namespace objects
} // namespace sly
