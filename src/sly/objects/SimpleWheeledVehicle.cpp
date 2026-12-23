// openTIT - "SimpleWheeledVehicle" (0x00244980-0x0024EEDC), see
// SimpleWheeledVehicle.h.
#include "sly/objects/SimpleWheeledVehicle.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/xml/ApeXml.h"

#include <algorithm>
#include <iterator>
#include "ape/world/ApeObj.h"
#include "sly/components/Components.h"
#include "sly/components/ControlComponents.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/SlyGame.h"
#include "sly/game/goals/JobManager.h"
#include "sly/camera/CameraModes.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/hud/HudManager.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/objects/VehicleHooks.h"
#include "sly/objects/VehiclePhysics.h"
#include "sly/objects/VehicleTuning.h"
#include "sly/objects/VehicleTargetMarker.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/game/AppRuntime.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/components/RadarComponent.h"
#include "sly/components/AnimComponent.h"
#include "sly/anim/AnimController.h"
#include "sly/game/GamePlayer.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeSkeleton.h"
#include "sly/entity/EntityDef.h"
#include <cstdio>
#include "sly/game/GameMath.h"
#include "ape/sys/ApeGeometry.h"

#include <cmath>
#include <cstring>
#include <vector>

namespace sly {
namespace objects {

using entity::Entity;

namespace {

constexpr int kState_Destroyed = 1;

constexpr uint32_t kScriptVar_This = 0x0027469Eu;        // "this"
constexpr uint32_t kGunState_On = 0x000009DFu;           // "On"
constexpr uint32_t kGunState_End = 0x00010CBBu;          // "End"

// Script states that follow the motion (entity script and turbo script).
// NOTE: the two airborne states are only known by hash.
constexpr uint32_t kMotion_Idle = 0x002237D4u;                // "Idle"
constexpr uint32_t kMotion_StartDriveForward = 0xCE2E6B3Du;   // "StartDriveForward"
constexpr uint32_t kMotion_StartDriveBackward = 0x594B024Bu;  // "StartDriveBackward"
constexpr uint32_t kMotion_EndDriveForward = 0x9B04BE36u;     // "EndDriveForward"
constexpr uint32_t kMotion_EndDriveBackward = 0x273F0E72u;    // "EndDriveBackward"
constexpr uint32_t kMotion_Air = 0xE15D38C8u;
constexpr uint32_t kMotion_AirEnd = 0x4090D96Fu;
constexpr uint32_t kMotion_AirBackward = 0xAB6ADA7Au;
constexpr uint32_t kMotion_AirBackwardEnd = 0x32AB4EB3u;
constexpr uint32_t kTurbo_StartOff = 0x7D22E5CDu;             // "StartOff"
constexpr uint32_t kTurbo_EndOff = 0x7A29A6B4u;               // "EndOff"

// The "End" state that leaves a motion state, 0 for states without one.
uint32_t MotionEndState(uint32_t state)
{
    switch (state) {
    case kMotion_StartDriveForward: return kMotion_EndDriveForward;
    case kMotion_StartDriveBackward: return kMotion_EndDriveBackward;
    case kMotion_Air: return kMotion_AirEnd;
    case kMotion_AirBackward: return kMotion_AirBackwardEnd;
    default: return 0;
    }
}

// Script state of a hit that did not destroy the vehicle.
constexpr uint32_t kScript_HitReaction = 0x707A34ABu;

// Controllers built by code.
constexpr uint32_t kControlType_VehiclePad = 0x09;
constexpr uint32_t kControlType_External = 0x0A;

// Action bits of the controller's input record (word +0x24). NOTE: two bits
// per action; the actions are named from the help texts.
constexpr uint32_t kAction_Shoot = 0x00001000u;
constexpr uint32_t kAction_Costume = 0x00008000u;
constexpr uint32_t kAction_Horn = 0x00080000u;

// The gun only fires this long after a reset.
constexpr float kGunDelay = 0.25f;

// Collision layers of the probe phantom (players' vehicles use their own).
constexpr uint32_t kLayer_PlayerProbe = 10;
constexpr uint32_t kLayer_Probe = 11;

// Material technique of the wheel/body materials that take constant 7.
constexpr uint32_t kTechnique_Vehicle = 0xA359CDE9u;

// The three HUD prompt slots the help text writes to.
constexpr uint32_t kPrompt_Left = 0x15817C86u;     // NOTE: names unknown
constexpr uint32_t kPrompt_Middle = 0xF8274AF8u;
constexpr uint32_t kPrompt_Right = 0x9A436A2Eu;

uint32_t ControllerActions(entity::EntityComponent* controller)
{
    const auto* input = static_cast<const components::ControlComponent::Input*>(controller->DataBlockB());
    return input ? input->actions[0] : 0;
}

ape::ApeAnimScriptInstance* StartBoundScript(Entity* entity, ape::ApeAnimScriptLibrary* library, uint32_t scriptHash)
{
    ape::ApeAnimScript* script = library->FindScript(scriptHash);
    if (!script)
        return nullptr;
    auto* instance = new ape::ApeAnimScriptInstance(script);
    ape::ApeAnimScriptVar* self = instance->FindVar(kScriptVar_This);
    if (self && self->GetType() == ape::AnimScriptVarType::Object)
        static_cast<ape::ApeAnimScriptObjectVar*>(self)->SetSceneObject(entity->object);
    return instance;
}

void ShowPrompt(uint32_t prompt, const char* text)
{
    // NOTE: the console passes a colour constant (0x01164CA4) as well.
    hud::ShowTextByName(-1.0f, prompt, text, true);
}

} // namespace

// ===========================================================================
// Definition

// @func 0x00244980 SimpleWheeledVehicleDef::SimpleWheeledVehicleDef
SimpleWheeledVehicleDef::SimpleWheeledVehicleDef(const SimpleWheeledVehicleDefDesc& desc)
    : VehicleDef(desc)
{
    // Everything but the two unused blocks (field_314, field_3D4).
    const float keep314[3] = {settings.field_314[0], settings.field_314[1], settings.field_314[2]};
    const float keep3D4[3] = {settings.field_3D4[0], settings.field_3D4[1], settings.field_3D4[2]};
    settings = desc.settings;
    std::copy(std::begin(keep314), std::end(keep314), settings.field_314);
    std::copy(std::begin(keep3D4), std::end(keep3D4), settings.field_3D4);
    bodyTemplate = nullptr;
    ape::StrNCopy(bodyName, desc.bodyName, sizeof(bodyName));
}

namespace attr {
// Attribute names of the settings (hashes; the quoted names are recovered).
constexpr uint32_t kMass = 0x0023FEF4u;                  // "Mass"
constexpr uint32_t kColSize = 0x63662D61u;               // "ColSize"
constexpr uint32_t kField330 = 0x08DE1355u;
constexpr uint32_t kField334 = 0xFA3B9D65u;
constexpr uint32_t kWheelValues[4] = {0x3FE174A3u, 0xBCA380E0u, 0xF8352638u, 0x0EC601EBu};
constexpr uint32_t kWheelNames[4] = {0x507A8FF1u, 0xBF2DCF52u, 0x1184692Au, 0x1F5F1D39u};
constexpr uint32_t kWheelNames2[4] = {0x4ACDEE8Fu, 0x0F464474u, 0x2A1BBECCu, 0x19B27BD7u};
constexpr uint32_t kTurboScript = 0x21EB6449u;           // "TurboScript"
constexpr uint32_t kHornScript = 0x6B85440Eu;            // "HornScript"
constexpr uint32_t kGunScript = 0xAEFB8B49u;
constexpr uint32_t kGravityScaler = 0xCEDD3816u;         // "GravityScaler"
constexpr uint32_t kMaxSpeed = 0x48110963u;              // "MaxSpeed"
constexpr uint32_t kField37C = 0x34FDB56Bu;
constexpr uint32_t kMaxAcceleration = 0xD7899FC4u;       // "maxAcceleration"
constexpr uint32_t kTurboMaxSpeed = 0x8659C161u;         // "TurboMaxSpeed"
constexpr uint32_t kField388 = 0xB2858F69u;
constexpr uint32_t kTurboMaxAcceleration = 0x80BF8E06u;  // "TurboMaxAcceleration"
constexpr uint32_t kTurboEnabled = 0x48BC6763u;          // "TurboEnabled"
constexpr uint32_t kHandling[10] = {0xF477B0ACu, 0x985F9B85u, 0x985F5D44u, 0x739DB6CFu, 0x7701A7E3u,
                                    0xB4DA8649u, 0x69458C5Cu, 0xBCED0D42u, 0x2D820FE8u, 0xE0C6D2DDu};
constexpr uint32_t kTurboPowerThreshold = 0xF153D684u;   // "TurboPowerThreshold"
constexpr uint32_t kField3C0[5] = {0x834837A3u, 0x281281D6u, 0xC6B383E2u, 0xDF855E88u, 0x0FCF303Du};
constexpr uint32_t kField3E0 = 0x118A5989u;
constexpr uint32_t kProbeMinSpeed = 0xF62C2C29u;
constexpr uint32_t kProbeMinSpeed2 = 0x45E5E8A8u;
constexpr uint32_t kProbeReversing = 0x1F25286Du;
constexpr uint32_t kHudElement = 0x6350BDB4u;
constexpr uint32_t kField400 = 0xC4EC7385u;
constexpr uint32_t kDisguiseDef = 0x2909A286u;           // "DisguiseDef"
constexpr uint32_t kField408 = 0xD5494862u;
constexpr uint32_t kAutoCollect = 0x02C8247Bu;           // "AutoCollect"
} // namespace attr

void SimpleWheeledVehicleSettings::Parse(ape::xml::XmlElement* e)
{
    e->GetFloat(attr::kMass, &mass, mass);
    mass = std::max(mass, 0.0f);
    const ape::Vec3 colSizeDefault = colSize;
    e->GetVec3(attr::kColSize, &colSize.x, &colSizeDefault.x);
    e->GetFloat(attr::kField330, &field_330, field_330);
    e->GetFloat(attr::kField334, &field_334, field_334);
    for (int i = 0; i < 4; ++i)
        e->GetFloat(attr::kWheelValues[i], &wheelValues[i], wheelValues[i]);
    for (int i = 0; i < 4; ++i)
        e->GetHash(attr::kWheelNames[i], &wheelNames[i], wheelNames[i]);
    for (int i = 0; i < 4; ++i)
        e->GetHash(attr::kWheelNames2[i], &wheelNames2[i], wheelNames2[i]);
    e->GetHash(attr::kTurboScript, &turboScript, turboScript);
    e->GetHash(attr::kHornScript, &hornScript, hornScript);
    e->GetHash(attr::kGunScript, &gunScript, gunScript);
    e->GetFloat(attr::kGravityScaler, &gravityScaler, gravityScaler);
    e->GetFloat(attr::kMaxSpeed, &maxSpeed, maxSpeed);
    e->GetFloat(attr::kField37C, &field_37C, field_37C);
    e->GetFloat(attr::kMaxAcceleration, &maxAcceleration, maxAcceleration);
    e->GetFloat(attr::kTurboMaxSpeed, &turboMaxSpeed, turboMaxSpeed);
    e->GetFloat(attr::kField388, &field_388, field_388);
    e->GetFloat(attr::kTurboMaxAcceleration, &turboMaxAcceleration, turboMaxAcceleration);
    e->GetBool(attr::kTurboEnabled, &turboEnabled, turboEnabled);
    for (int i = 0; i < 10; ++i)
        e->GetFloat(attr::kHandling[i], &handling[i], handling[i]);
    e->GetFloat(attr::kTurboPowerThreshold, &turboPowerThreshold, turboPowerThreshold);
    for (int i = 0; i < 5; ++i)
        e->GetFloat(attr::kField3C0[i], &field_3C0[i], field_3C0[i]);
    const ape::Vec3 field3E0Default = field_3E0;
    e->GetVec3(attr::kField3E0, &field_3E0.x, &field3E0Default.x);
    e->GetFloat(attr::kProbeMinSpeed, &probeMinSpeed, probeMinSpeed);
    e->GetFloat(attr::kProbeMinSpeed2, &probeMinSpeed2, probeMinSpeed2);
    e->GetBool(attr::kProbeReversing, &probeReversing, probeReversing);
    e->GetHash(attr::kHudElement, &hudElement, hudElement);
    e->GetFloat(attr::kField400, &field_400, field_400);
    e->GetHash(attr::kDisguiseDef, &disguiseDef, disguiseDef);
    e->GetHash(attr::kField408, &field_408, field_408);
    e->GetBool(attr::kAutoCollect, &autoCollect, autoCollect);
}

// @func 0x00244CF8 SimpleWheeledVehicleDefDesc::Parse
void SimpleWheeledVehicleDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                        const entity::EntityDefDesc& loader, const entity::EntityDef* parent)
{
    VehicleDefDesc::Parse(root, elem, loader, parent);

    // The defaults: those of a simple wheeled parent (all but its two unused
    // blocks), else the description's own.
    SimpleWheeledVehicleDefDesc defaults(loader, "", "", VehicleCameraBlock());
    if (parent && (parent->registryFlags & kTypeBit)) {
        const SimpleWheeledVehicleSettings& from = static_cast<const SimpleWheeledVehicleDef*>(parent)->settings;
        const SimpleWheeledVehicleSettings fresh = defaults.settings;
        defaults.settings = from;
        std::copy(std::begin(fresh.field_314), std::end(fresh.field_314), defaults.settings.field_314);
        std::copy(std::begin(fresh.field_3D4), std::end(fresh.field_3D4), defaults.settings.field_3D4);
    }
    // NOTE: a parent of another kind makes the console look up the
    // document path for a warning that is compiled out.
    settings = defaults.settings;

    if (const char* name = elem->GetString("colDefName"))
        ape::StrNCopy(bodyName, name, sizeof(bodyName));
    settings.Parse(elem);
}

// @func 0x00245A30 CreateSimpleWheeledVehicleDef
entity::EntityDef* CreateSimpleWheeledVehicleDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                 const entity::EntityDefDesc& loader,
                                                 const entity::EntityDef* parent)
{
    SimpleWheeledVehicleDefDesc desc(loader, loader.geomName, loader.templateName, VehicleCameraBlock());
    desc.Parse(root, elem, loader, parent);
    return new SimpleWheeledVehicleDef(desc);
}

// @func 0x00244BEC SimpleWheeledVehicleDef::~SimpleWheeledVehicleDef
// @func 0x00244C54 SimpleWheeledVehicleDef::~SimpleWheeledVehicleDef (deleting)
SimpleWheeledVehicleDef::~SimpleWheeledVehicleDef() = default;

// @func 0x00245DD0 SimpleWheeledVehicleDef::ResolveBodyTemplate
void SimpleWheeledVehicleDef::ResolveBodyTemplate()
{
    if (bodyTemplate)
        return;
    PhysicsBody* source = FindWorldBody(bodyName);
    if (!source)
        return;
    RemoveBodyFromWorld(source);
    bodyTemplate = CloneBody(source, BodyName(source));
}

// @func 0x00247EE4 SimpleWheeledVehicleDef::Spawn
// NOTE: as for the hover vehicle, the console builds the scripted spawn
// description first (0x000DFDF8) and lets the parameters complete it.
Entity* SimpleWheeledVehicleDef::Spawn(entity::EntityPlacement* placement)
{
    ResolveBodyTemplate();
    auto* vehicle = new SimpleWheeledVehicle(this, *placement);
    vehicle->OnSpawn();
    return vehicle;
}

// ===========================================================================
// Help text

void VehicleHelpText::HidePrompts()
{
    hud::ShowByName(kPrompt_Left, false, true, false);
    hud::ShowByName(kPrompt_Middle, false, true, false);
    hud::ShowByName(kPrompt_Right, false, true, false);
}

// @func 0x0024E7E8 VehicleHelpText::OnMessage
bool VehicleHelpText::OnMessage(const Message& message)
{
    if (!owner || !owner->def || message.type != kMsg_Update)
        return true;
    const SimpleWheeledVehicleSettings& s = owner->WheeledDef()->settings;
    const uint32_t needed = VehicleEntity::kVehicle_Enabled | VehicleEntity::kVehicle_ShowHelp;
    const uint8_t state = GetState(0);
    if (state != kHelp_Idle && (owner->vehicleFlags & needed) != needed) {
        SetState(0, kHelp_Idle);
        return false;
    }
    const bool entering = FramesInState(0) == 0;
    const float time = TimeInState(0);

    switch (state) {
    case kHelp_Shoot:
        if (entering) {
            if (shootPagesShown >= g_vehicleSimpleWheeledHelpTextShootMax.Get()) {
                SetState(0, kHelp_Idle);
                return false;
            }
            ++shootPagesShown;
            HidePrompts();
            if (s.disguiseDef)
                ShowPrompt(kPrompt_Right, "$BUTTON_LTRIG2 $STR_COSTUME");
            if (owner->skin)
                ShowPrompt(kPrompt_Middle, "$BUTTON_RTRIG1 $STR_SHOOT");
            if (s.turboEnabled && s.turboMaxSpeed > 0.0f)
                ShowPrompt(kPrompt_Left, "$BUTTON_LTRIG1 $STR_BOOST");
        }
        if (time >= g_vehicleSimpleWheeledHelpTextShootDuration.Get()) {
            SetState(0, kHelp_Idle);
            return false;
        }
        break;
    case kHelp_WaitShoot:
    case kHelp_WaitDrive:
        if (entering)
            HidePrompts();
        if (time > 1.0f) {
            AdvanceState(0);
            return false;
        }
        break;
    case kHelp_Drive:
        if (entering) {
            if (drivePagesShown >= g_vehicleSimpleWheeledHelpTextDriveMax.Get()) {
                SetState(0, kHelp_Shoot);
                return false;
            }
            ++drivePagesShown;
            HidePrompts();
            if (owner->hornScript)
                ShowPrompt(kPrompt_Right, "$BUTTON_CIRCLE $STR_HORN");
            ShowPrompt(kPrompt_Middle, "$BUTTON_FIRE2 $STR_STOPREVERSE");
            ShowPrompt(kPrompt_Left, "$BUTTON_FIRE4 $STR_DRIVE");
        }
        if (time >= g_vehicleSimpleWheeledHelpTextDriveDuration.Get()) {
            AdvanceState(0);
            return false;
        }
        break;
    case kHelp_Idle:
        if (entering)
            HidePrompts();
        break;
    default:
        break;
    }
    return true;
}

// ===========================================================================
// Entity

// @func 0x00247AB8 SimpleWheeledVehicle::SimpleWheeledVehicle
SimpleWheeledVehicle::SimpleWheeledVehicle(SimpleWheeledVehicleDef* wheeledDef, const entity::EntityPlacement& placement)
    : VehicleEntity(wheeledDef)
{
    (void)placement;
    // Every vehicle has a collision group of its own. (On the console Spawn
    // takes it and hands it over in the spawn description, +0xC8.)
    collisionGroup = NewCollisionGroup();
    helpText.owner = nullptr;
    fadeActive = false;
    fadeVisible = true;
    std::memset(fadeColor, 0, sizeof fadeColor);

    CreateBody();
    CreateControllers();
    StartScripts();
    if (def) {
        // The gun shoots for the body's collision group.
        const uint32_t group = (body && BodyInWorld(body)) ? BodyCollisionGroup(body) : 0;
        skin = entity::EntitySkin(this);
        if (skin)
            SkinSetValue4D8(skin, group);
        fireTimer = 0.0f;
    }
    CreateProbePhantom();
    if (def)
        hudElement = hud::Find(WheeledDef()->settings.hudElement);
    ResetState();
    MarkWheelMaterials();
}

// @func 0x00248118 SimpleWheeledVehicle::~SimpleWheeledVehicle
// @func 0x00248210 SimpleWheeledVehicle::~SimpleWheeledVehicle (deleting)
// @func 0x00248258 SimpleWheeledVehicle::~SimpleWheeledVehicle (contact listener thunk, deleting)
// @func 0x002482A4 SimpleWheeledVehicle::~SimpleWheeledVehicle (contact listener thunk)
SimpleWheeledVehicle::~SimpleWheeledVehicle()
{
    entity::EntityShutdown(this);   // virtual slot 3 (StateMachine::Stop)
    if (g_game)
        g_game->RemoveCallback(0, this, this);
    if (body) {
        RemoveBodyFromWorld(body);
        body = nullptr;
    }
    if (shape) {
        PhysicsRemoveReference(shape);
        shape = nullptr;
    }
}

// @func 0x00246D5C SimpleWheeledVehicle::CreateControllers
void SimpleWheeledVehicle::CreateControllers()
{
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

// @func 0x002464F0 SimpleWheeledVehicle::StartScripts
void SimpleWheeledVehicle::StartScripts()
{
    if (!def)
        return;
    const SimpleWheeledVehicleSettings& s = WheeledDef()->settings;
    if (animScript) {
        ape::ApeAnimScriptState* state = animScript->GetState();
        scriptState = state ? state->GetNameHash() : 0;
    }
    ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0);
    if (!library)
        return;

    if (!gunScript) {
        gunScript = StartBoundScript(this, library, s.gunScript);
        if (gunScript) {
            ape::ApeAnimScript* script = gunScript->GetScript();
            gunOnState = script ? script->FindState(kGunState_On) : nullptr;
            gunEndState = script ? script->FindState(kGunState_End) : nullptr;
            gunScript->SetRemoveWhenFinished(false);
            ape::ApeAnimScriptInstance::Register(gunScript);
        }
    }
    if (!turboScript) {
        turboScript = StartBoundScript(this, library, s.turboScript);
        if (turboScript) {
            turboScript->SetRemoveWhenFinished(false);
            ape::ApeAnimScriptInstance::Register(turboScript);
            turboScript->Update(1.0f / 60.0f);
        }
    }
    if (!hornScript) {
        hornScript = StartBoundScript(this, library, s.hornScript);
        if (hornScript) {
            hornScript->SetRemoveWhenFinished(false);
            ape::ApeAnimScriptInstance::Register(hornScript);
            hornScript->Update(1.0f / 60.0f);
        }
    }
}

// @func 0x002462D8 SimpleWheeledVehicle::CreateProbePhantom
// A sphere as wide as the body's box, in the body's collision group, on the
// probe layer (the player's own layer for a player's vehicle).
void SimpleWheeledVehicle::CreateProbePhantom()
{
    if (phantom || !def)
        return;
    const ape::Vec3& size = WheeledDef()->settings.colSize;
    phantomRadius = std::sqrt(size.x * size.x + size.y * size.y + size.z * size.z) * 0.5f;
    const uint32_t groupBits = body ? (BodyCollisionGroup(body) << 16) : 0;
    const uint32_t layer = (classBits & 1) ? kLayer_PlayerProbe : kLayer_Probe;
    phantom = CreateSpherePhantom(phantomRadius, groupBits | layer);
}

// @func 0x00245F70 SimpleWheeledVehicle::MarkWheelMaterials
void SimpleWheeledVehicle::MarkWheelMaterials()
{
    if (object)
        ObjectSetTechniqueConstant(object, kTechnique_Vehicle, 7, 1);
}

// @func 0x00247068 SimpleWheeledVehicle::CreateBody
// The body is a character body cloned from the definition's template: a
// sphere of half the smaller of ColSize's width and depth, dropped by
// attribute 0x08DE1355 below the box bottom, and the ColSize box standing
// on the origin, in the vehicle's collision group (layer 8). It starts at
// the vehicle's transform, belongs to the entity and reports contacts to
// the listener interface. Then the four visual wheels: radius from the
// settings, rest position from the named wheel bones (with the hub 0.1
// above the ground) for both the steering and the spinning bone.
void SimpleWheeledVehicle::CreateBody()
{
    constexpr uint32_t kLayer_Vehicle = 8;
    constexpr float kWheelInset = 0.1f;   // wheels sit this far inside the box corners
    const SimpleWheeledVehicleDef* wheeledDef = WheeledDef();
    if (!wheeledDef)
        return;
    const SimpleWheeledVehicleSettings& s = wheeledDef->settings;
    mass = s.mass;

    VehicleCharacterBodyInfo info;
    info.sphereRadius = std::fmin(s.colSize.x, s.colSize.z) * 0.5f;
    info.sphereLift = info.sphereRadius - s.field_330;
    info.boxHalfExtents = {s.colSize.x * 0.5f, s.colSize.y * 0.5f, s.colSize.z * 0.5f, 0.0f};
    info.boxLift = info.boxHalfExtents.y;
    info.filterInfo = (collisionGroup << 16) | kLayer_Vehicle;
    info.transform = transform;
    info.name = GetDebugName();
    if (wheeledDef->bodyTemplate) {
        body = CreateVehicleCharacterBody(wheeledDef->bodyTemplate, info, &shape);
        if (body) {
            BodySetTransform(body, transform);
            BodySetOwner(body, this);
            AddBodyToWorld(body);
            BodyAddContactListener(body, static_cast<entity::EntityInterface17C*>(this));
        }
    }

    // Wheel rest positions: the box corners at hub height.
    const float x = s.colSize.x * 0.5f - kWheelInset;
    const float z = s.colSize.z * 0.5f - kWheelInset;
    const ape::Vec3 corners[4] = {{x, kWheelInset, z, 0.0f}, {-x, kWheelInset, z, 0.0f},
                                  {x, kWheelInset, -z, 0.0f}, {-x, kWheelInset, -z, 0.0f}};
    for (int i = 0; i < 4; ++i) {
        Wheel& wheel = wheels[i];
        wheel.radius = s.wheelValues[i];
        if (const ape::world::ApeSkeletonBone* bone = GetBoneByName(s.wheelNames[i])) {
            wheel.local = *bone->local;
            wheel.local.translation.y = corners[i].y;
        }
        if (const ape::world::ApeSkeletonBone* bone = GetBoneByName(s.wheelNames2[i])) {
            wheel.world = *bone->local;
            wheel.world.translation.y = corners[i].y;
        }
    }
}

// @func 0x00246080 SimpleWheeledVehicle::ResetState
void SimpleWheeledVehicle::ResetState()
{
    field_1AC = 0.0f;
    field_1B0 = 0.0f;
    chassis = transform;
    spawnDelay = 0.0f;
    speed = steerAngle = wheelSteer = 0.0f;
    lastVelocity = {0.0f, 0.0f, 0.0f, 0.0f};
    lean = 0.0f;
    std::fill(std::begin(field_1D4), std::end(field_1D4), 0.0f);
    groundNormal = {0.0f, 1.0f, 0.0f, 0.0f};
    groundDistance = 0.0f;
    airTime = stepSide = 0.0f;
    field_200 = 90.0f;
    velocity = {0.0f, 0.0f, 0.0f, 0.0f};
    field_4A0 = {0.0f, 0.0f, 0.0f, 0.0f};
    impulse = {0.0f, 0.0f, 0.0f, 0.0f};
    driveMode = kDrive_Idle;
    wallNormal = {0.0f, 0.0f, 0.0f, 0.0f};
    lastWallNormal = {0.0f, 0.0f, 0.0f, 0.0f};
    lockedFrame = kVehicleIdentity;
    grounded[0] = grounded[1] = false;
    turbo = false;
    target = nullptr;
    lockedTarget = nullptr;
    helpText.owner = this;
    helpText.SetState(0, VehicleHelpText::kHelp_WaitDrive);
    for (Wheel& wheel : wheels)
        wheel.spin = 0.0f;
    fireTimer = 0.0f;
    fadeActive = false;
    fadeVisible = true;
    std::memset(fadeColor, 0, sizeof fadeColor);
}

// @func 0x002482D4 SimpleWheeledVehicle::Release
bool SimpleWheeledVehicle::Release(bool kill)
{
    if (kill) {
        PlayerResetPower(PlayerSlot());
        entity::EntityShutdown(this);   // virtual slot 3 (StateMachine::Stop)
        if (phantom) {
            ReleasePhantom(phantom);
            phantom = nullptr;
        }
        skin = nullptr;
        if (gunScript) {
            gunScript->SetRemoveWhenFinished(true);
            gunScript = nullptr;
            gunOnState = nullptr;
            gunEndState = nullptr;
        }
        if (hornScript) {
            hornScript->SetRemoveWhenFinished(true);
            hornScript = nullptr;
        }
        if (turboScript) {
            turboScript->SetRemoveWhenFinished(true);
            turboScript = nullptr;
        }
    }
    return ScriptedEntity::Release(kill);
}

uint32_t SimpleWheeledVehicle::MotionState() const
{
    static constexpr uint32_t kGrounded[3] = {kMotion_Idle, kMotion_StartDriveForward, kMotion_StartDriveBackward};
    static constexpr uint32_t kAirborne[3] = {kMotion_Air, kMotion_Air, kMotion_AirBackward};
    const bool onGround = grounded[0] || grounded[1];
    return (onGround ? kGrounded : kAirborne)[driveMode];
}

// @func 0x00248958 SimpleWheeledVehicle::UpdateTurboScript
void SimpleWheeledVehicle::UpdateTurboScript()
{
    if (!turboScript)
        return;
    const uint32_t wanted = turbo ? MotionState() : kTurbo_StartOff;
    if (wanted != turboScriptState) {
        const uint32_t end = turboScriptState == kTurbo_StartOff ? kTurbo_EndOff : MotionEndState(turboScriptState);
        if (end) {
            turboScriptState = end;
            turboScript->SetStateAndUpdate(end);
        }
    }
    if (turboScriptState != wanted) {
        turboScriptState = wanted;
        turboScript->SetStateAndUpdate(wanted);
    }
}

// @func 0x00248BB0 SimpleWheeledVehicle::UpdateScriptState
void SimpleWheeledVehicle::UpdateScriptState()
{
    const uint32_t wanted = MotionState();
    if (wanted != scriptState) {
        if (const uint32_t end = MotionEndState(scriptState)) {
            scriptState = end;
            ScriptedEntity::SetTimeScale(end, true);
        }
    }
    if (scriptState != wanted) {
        scriptState = wanted;
        ScriptedEntity::SetTimeScale(wanted, true);
    }
}

// @func 0x0024A2E0 SimpleWheeledVehicle::UpdateGun
void SimpleWheeledVehicle::UpdateGun(float dt)
{
    target = nullptr;
    if (!(vehicleFlags & kVehicle_Enabled))
        return;
    fireTimer += dt;
    const bool firing = (ControllerActions(controller) & kAction_Shoot) && fireTimer >= kGunDelay;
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

// @func 0x0024C230 SimpleWheeledVehicle::PostUpdate
bool SimpleWheeledVehicle::PostUpdate(float dt)
{
    // The body may not change speed faster than this (m/s per second).
    constexpr float kMaxAcceleration = 5.0f;
    if (!VehicleEntity::PostUpdate(dt))
        return false;

    if (GamePhysicsWorldExists()) {
        SyncFromBody();
        if (body) {
            velocity = field_4A0;
            const ape::Vec3 now = BodyLinearVelocity(body);
            const ape::Vec3 change = {now.x - field_4A0.x, now.y - field_4A0.y, now.z - field_4A0.z, 0.0f};
            field_4A0 = {now.x, now.y, now.z, 0.0f};
            const float acceleration =
                std::sqrt(change.x * change.x + change.y * change.y + change.z * change.z) / dt;
            if (acceleration > kMaxAcceleration) {
                const float scale = kMaxAcceleration / acceleration;
                field_4A0 = {velocity.x + change.x * scale, velocity.y + change.y * scale,
                             velocity.z + change.z * scale, 0.0f};
                BodySetLinearVelocity(body, field_4A0);
            }
        }
        ProbeGround(dt);
    }

    chassis = transform;
    const float lengthSq = wallNormal.x * wallNormal.x + wallNormal.y * wallNormal.y + wallNormal.z * wallNormal.z;
    if (lengthSq < 1e-5f) {
        lastWallNormal = wallNormal;
    } else {
        const float inv = 1.0f / std::sqrt(lengthSq);
        lastWallNormal = {wallNormal.x * inv, wallNormal.y * inv, wallNormal.z * inv, 0.0f};
    }
    wallNormal = {0.0f, 0.0f, 0.0f, 0.0f};
    return true;
}

// @func 0x0024BD80 SimpleWheeledVehicle::ProbeGround
// Asks the body which contacts support it: supported or sliding, the
// ground's normal and distance come from the blended contacts and the air
// time starts over; unsupported, the air time grows. A contact outside the
// sphere at the bottom of the chassis that faces up (within 15 degrees of
// the vehicle's up axis) and lies above the vehicle's origin is a raised
// step; stepSide records whether it was ahead (-1) or behind (+1).
void SimpleWheeledVehicle::ProbeGround(float dt)
{
    if (!def || !shape)
        return;
    std::vector<SupportPoint> supports;
    SupportState state = BodySupportPoints(body, dt, supports);
    if (state != SupportState::Unsupported) {
        const SimpleWheeledVehicleSettings& s = WheeledDef()->settings;
        const float halfWidth = std::fmin(s.colSize.x, s.colSize.z) * 0.5f;
        const float centreHeight = halfWidth - s.field_330;
        const float radius = halfWidth + 0.05f;
        const ape::Vec3& up = transform.yAxis;
        const ape::Vec3& origin = transform.translation;
        const ape::Vec3 centre = {origin.x + up.x * centreHeight, origin.y + up.y * centreHeight,
                                  origin.z + up.z * centreHeight, 0.0f};
        const float maxTilt = ape::FastCos(0.2617994f);   // 15 degrees
        for (const SupportPoint& p : supports) {
            const ape::Vec3 d = {p.position.x - centre.x, p.position.y - centre.y, p.position.z - centre.z, 0.0f};
            if (d.x * d.x + d.y * d.y + d.z * d.z <= radius * radius)
                continue;
            const float facing = up.x * p.normal.x + up.y * p.normal.y + up.z * p.normal.z;
            if (facing <= maxTilt || p.position.y < origin.y)
                continue;
            const ape::Vec3& forward = transform.zAxis;
            stepSide = (forward.x * d.x + forward.y * d.y + forward.z * d.z) > 0.0f ? -1.0f : 1.0f;
        }
        if (supports.empty())
            state = SupportState::Unsupported;
    }
    if (state != SupportState::Unsupported) {
        const GroundInfo ground = BodyGround(body, supports, state);
        groundNormal = ground.normal;
        groundDistance = ground.distanceExcess;
        state = ground.state;
    }
    switch (state) {
    case SupportState::Supported:
        grounded[0] = true;
        grounded[1] = false;
        airTime = 0.0f;
        break;
    case SupportState::Sliding:
        grounded[0] = false;
        grounded[1] = true;
        airTime = 0.0f;
        break;
    default:
        grounded[0] = grounded[1] = false;
        airTime += dt;
        break;
    }
}

// @func 0x0024B064 SimpleWheeledVehicle::SyncFromBody
void SimpleWheeledVehicle::SyncFromBody()
{
    if (!body)
        return;
    const ape::Matrix34 m = BodyTransform(body);
    transform.xAxis = {m.xAxis.x, m.xAxis.y, m.xAxis.z, transform.xAxis.pad};
    transform.yAxis = {m.yAxis.x, m.yAxis.y, m.yAxis.z, transform.yAxis.pad};
    transform.zAxis = {m.zAxis.x, m.zAxis.y, m.zAxis.z, transform.zAxis.pad};
    transform.translation = {m.translation.x, m.translation.y, m.translation.z, transform.translation.pad};
}

namespace {

// Component types that come with the definition and are swapped with it
// (same set as WheeledVehicle::ChangeDefinition).
bool IsDefinitionComponent(uint32_t type)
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

// @func 0x0024B1E8 SimpleWheeledVehicle::ChangeDefinition
// Tears down everything that came with the old definition (render object,
// animation, body, scripts, definition components) and builds the vehicle
// again from `newDef`, keeping the entity, its state and its controllers.
void SimpleWheeledVehicle::ChangeDefinition(SimpleWheeledVehicleDef* newDef)
{
    const SimpleWheeledVehicleDef* oldDef = WheeledDef();
    if (!oldDef)
        return;
    if (const uint32_t end = MotionEndState(scriptState)) {
        scriptState = end;
        SetTimeScale(end, true);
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
    if (object) {
        object->SetVisible(false, true);
        object->field_114 = reinterpret_cast<void*>(uintptr_t(kObjectTag_Entity));
        object->field_118 = nullptr;
        object->Release();
        object = nullptr;
    }
    if (body) {
        RemoveBodyFromWorld(body);
        body = nullptr;
    }
    if (shape) {
        PhysicsRemoveReference(shape);
        shape = nullptr;
    }
    skin = nullptr;
    if (gunScript) {
        gunScript->SetRemoveWhenFinished(true);
        gunScript = nullptr;
        gunOnState = nullptr;
        gunEndState = nullptr;
    }
    for (ape::ApeAnimScriptInstance** instance : {&hornScript, &turboScript, &animScript}) {
        if (*instance) {
            (*instance)->SetRemoveWhenFinished(true);
            *instance = nullptr;
        }
    }
    if (components) {
        for (size_t i = 0; i < components->Count();) {
            entity::EntityComponent* component = (*components)[i];
            if (component && IsDefinitionComponent(component->type)) {
                delete component;
                components->RemoveAt(i);
            } else {
                ++i;
            }
        }
    }

    // The new body.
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
            if (!componentDesc || !IsDefinitionComponent(componentDesc->type))
                continue;
            componentDesc->owner = this;
            AddComponent(componentDesc, true);
            componentDesc->owner = nullptr;
        }
    }
    if (entity::EntityComponent* targeting = entity::EntityTargeting(this))
        static_cast<components::RadarComponent*>(targeting)->RequestRefresh(false);

    steerAngle = 0.0f;
    // NOTE: the gun takes the body's collision group, but the body has
    // already been released here, so it always gets group 0.
    const uint32_t group = (body && BodyInWorld(body)) ? BodyCollisionGroup(body) : 0;
    skin = entity::EntitySkin(this);
    if (skin)
        SkinSetValue4D8(skin, group);
    fireTimer = 0.0f;
    StartScripts();
    CreateBody();
    StartLifetimeScript(0);
    SyncFromBody();
    if (scriptState != kScriptState_Spawned) {
        scriptState = kScriptState_Spawned;
        SetTimeScale(scriptState, true);
    }
    flags = (flags & ~0x00C00000u) | ((newDef->team & 3u) << 22);
    SetClassBit(0x20, (newDef->defFlags & 0x80000000u) != 0);
    // NOTE: the console looks the HUD element up from the OLD definition.
    hud::HudObject* element = hud::Find(oldDef->settings.hudElement);
    if (element != hudElement) {
        if (hudElement)
            hudElement->Show(false, true, false);
        hudElement = element;
    }
    g_game->ShowPlayerHudScreen(player, newDef->GetDisplayName(), true);
    MarkWheelMaterials();
}

// @func 0x0024BA28 SimpleWheeledVehicle::Update
bool SimpleWheeledVehicle::Update(float dt)
{
    if (!VehicleEntity::Update(dt))
        return false;
    if (fadeActive)
        entity::RegisterEntity(entity::kList_B, this);   // the instance render list (0x000D64F4)
    if (controller)
        controller->Update(dt);

    if (spawnDelay > 0.0f) {
        spawnDelay -= dt;
    } else if (entity::EntityGetState(this, 0) != kState_Destroyed && (vehicleFlags & kVehicle_Enabled)) {
        // The costume button swaps to the definition named by DisguiseDef.
        const SimpleWheeledVehicleSettings& s = WheeledDef()->settings;
        if ((ControllerActions(controller) & kAction_Costume) && s.disguiseDef) {
            entity::EntityDef* other = entity::FindEntityDef(s.disguiseDef);
            auto* otherDef = dynamic_cast<SimpleWheeledVehicleDef*>(other);
            if (otherDef) {
                otherDef->ResolveBodyTemplate();
                ChangeDefinition(otherDef);
                helpText.SetState(0, VehicleHelpText::kHelp_WaitDrive);
            }
        }
        UpdateDriving(dt);
        UpdateGun(dt);
        UpdateTargetMarker();
        if ((vehicleFlags & kVehicle_Enabled) && gunScript && (ControllerActions(controller) & kAction_Horn)) {
            ape::ApeAnimScriptState* state = gunScript->GetState();
            if (!state || state->GetNameHash() != kGunState_On)
                gunScript->SetStateAndUpdate(kGunState_On);
        }
        ProbeAhead(dt);
    }
    UpdateScriptState();
    UpdateTurboScript();
    IntegrateBody(dt);
    helpText.Update(dt);
    if (g_game)
        g_game->AddCallback(0, reinterpret_cast<void*>(&SimpleWheeledVehicle::QueuedUpdateTransform), this, this);
    return true;
}

namespace {

// Piecewise linear lookup of `values` over the speed `keys` (three each,
// clamped at both ends).
float SpeedCurve(float speed, const float keys[3], const float values[3])
{
    if (speed < keys[0])
        return values[0];
    if (speed > keys[2])
        return values[2];
    for (int i = 0; i < 2; ++i) {
        if (speed <= keys[i + 1]) {
            const float t = std::fmax(0.0f, std::fmin(1.0f, (speed - keys[i]) / (keys[i + 1] - keys[i])));
            return values[i] + (values[i + 1] - values[i]) * t;
        }
    }
    return values[2];
}

// `value` moved towards `target` by at most `step`.
float MoveTowards(float value, float target, float step)
{
    if (value > target + step)
        return value - step;
    if (value < target - step)
        return value + step;
    return target;
}

// `value` kept within `step` of `from`.
float LimitChange(float value, float from, float step)
{
    return std::fmax(from - step, std::fmin(from + step, value));
}

} // namespace

// @func 0x0024A4D0 SimpleWheeledVehicle::UpdateDriving
// Arcade driving on the chassis orientation (the body follows it in
// IntegrateBody):
//  * input: the stick steers (field_1AC), accelerate / reverse set the
//    throttle (field_1B0) and drive mode; the turbo starts on a press when
//    enabled and the power meter holds enough (an upfront cost, then a
//    drain per second while held);
//  * the steering angle (steerAngle) turns towards the stick at a
//    speed-dependent rate up to a speed-dependent maximum (handling[4..9]);
//  * a wall ahead (last frame's contact normal) yaws a glancing vehicle
//    along it and bleeds speed in proportion to how head-on it is;
//  * on the ground the forward speed (speed) follows the throttle
//    (coasting, braking, accelerating with exponential approach limited by
//    the acceleration), the velocity points along the chassis and the
//    chassis yaws like a bicycle with a wheelbase of ColSize.z - 0.2;
//    a raised step under the vehicle pushes it off (stepSide as throttle);
//  * sliding only coasts; airborne the horizontal velocity takes drag.
void SimpleWheeledVehicle::UpdateDriving(float dt)
{
    constexpr float kDegToRad = 0.017453292f;
    constexpr uint32_t kAction_Accelerate = 1;
    constexpr uint32_t kAction_Reverse = 2;
    constexpr uint32_t kAction_Turbo = 8;
    constexpr float kThrottleDeadZone = 0.1f;
    constexpr float kWheelbaseInset = 0.2f;
    const SimpleWheeledVehicleDef* wheeledDef = WheeledDef();
    if (!wheeledDef)
        return;
    const SimpleWheeledVehicleSettings& s = wheeledDef->settings;
    GamePlayer& gamePlayer = g_game->Player(int(int8_t(flags >> 24)));
    const auto* input = static_cast<const components::ControlComponent::Input*>(controller->DataBlockB());

    float& steerInput = field_1AC;
    float& throttle = field_1B0;

    steerInput = input->stick.x;
    if (input->IsHeld(kAction_Accelerate)) {
        throttle = 1.0f;
        driveMode = kDrive_Forward;
    } else if (input->IsHeld(kAction_Reverse)) {
        throttle = -1.0f;
        driveMode = kDrive_Backward;
    } else {
        throttle = 0.0f;
        driveMode = kDrive_Idle;
    }

    // Turbo: field_3C0[0] is the cost to start, field_3C0[1] the drain.
    if (turbo) {
        gamePlayer.meter = std::fmax(0.0f, gamePlayer.meter - s.field_3C0[1] * dt);
        gamePlayer.flags |= GamePlayer::kFlag_MeterHold;
        if (gamePlayer.meter <= 0.01f || !input->IsHeld(kAction_Turbo))
            turbo = false;
    } else if (s.turboEnabled && s.turboMaxSpeed > 0.0f && gamePlayer.meter >= s.turboPowerThreshold &&
               gamePlayer.meter >= s.field_3C0[0] && throttle > 0.0f && input->WentDown(kAction_Turbo)) {
        turbo = true;
        gamePlayer.flags |= GamePlayer::kFlag_MeterHold;
        gamePlayer.meter = std::fmax(0.0f, gamePlayer.meter - s.field_3C0[0]);
    }

    // Steering.
    const ape::Vec3& forward = transform.zAxis;
    const float forwardSpeed =
        std::fabs(field_4A0.x * forward.x + field_4A0.y * forward.y + field_4A0.z * forward.z);
    const float speedKeys[3] = {0.0f, s.maxSpeed, s.turboMaxSpeed};
    const float maxAngle = SpeedCurve(forwardSpeed, speedKeys, &s.handling[4]);
    const float targetAngle = -(maxAngle * kDegToRad * steerInput);
    const float steerRate = SpeedCurve(forwardSpeed, speedKeys, &s.handling[7]) * kDegToRad * dt;
    steerAngle = LimitChange(targetAngle, steerAngle, steerRate);

    // A wall ahead.
    const float wallLengthSq = lastWallNormal.x * lastWallNormal.x + lastWallNormal.z * lastWallNormal.z;
    if (std::fabs(speed) > 2.0f && std::fabs(wallLengthSq) >= 1e-5f) {
        const float inv = 1.0f / std::sqrt(wallLengthSq);
        const ape::Vec3 wall{lastWallNormal.x * inv, 0.0f, lastWallNormal.z * inv, 0.0f};
        const float sign = speed < 0.0f ? -1.0f : 1.0f;
        const float into = sign * (forward.x * wall.x + forward.z * wall.z);
        if (into < 0.0f) {
            if (into > ape::FastSin(-1.3089969f)) {
                // Glancing (more than 15 degrees off head-on): turn along it.
                const ape::Vec3& side = transform.xAxis;
                const float across = sign * (side.x * wall.x + side.z * wall.z);
                const float turnKeys[3] = {0.0f, s.maxSpeed, s.turboMaxSpeed};
                float yaw = SpeedCurve(forwardSpeed, turnKeys, &s.field_3C0[2]) * kDegToRad * dt;
                if (across < 0.0f)
                    yaw = -yaw;
                ape::Matrix34 turn;
                ape::Matrix34RotationY(yaw * std::fabs(into), turn);
                ape::Matrix34PreMultiply(chassis, turn);
            }
            const float keep = std::fmax(0.0f, std::fmin(1.0f, into + 1.0f));
            speed = ApproachExp(speed, speed * keep, 0.1f, dt);
        }
    }

    if (grounded[0]) {
        if (std::fabs(stepSide) >= 0.1f) {
            throttle = std::fmax(-1.0f, std::fmin(1.0f, stepSide));
            stepSide = 0.0f;
        }
        if (std::fabs(throttle) < kThrottleDeadZone) {
            speed = MoveTowards(speed, 0.0f, s.handling[0] * dt);       // coasting
        } else {
            const float target = throttle * (turbo ? s.turboMaxSpeed : s.maxSpeed);
            if (speed * target < -0.1f) {
                speed = MoveTowards(speed, 0.0f, s.handling[2] * dt);   // braking
            } else if (turbo) {
                speed = LimitChange(ApproachExp(speed, target, s.field_388, dt), speed, s.turboMaxAcceleration * dt);
            } else if (std::fabs(target) > std::fabs(speed)) {
                speed = LimitChange(ApproachExp(speed, target, s.field_37C, dt), speed, s.maxAcceleration * dt);
            } else {
                speed = MoveTowards(speed, target, s.handling[0] * dt);
            }
        }
        field_4A0 = {forward.x * speed, forward.y * speed, forward.z * speed, 0.0f};
        const float wheelbase = std::fmax(s.colSize.z - kWheelbaseInset, 0.1f);
        const float yaw = std::atan2(ape::FastSin(steerAngle) * speed * dt, wheelbase);
        ape::Matrix34 turn;
        ape::Matrix34RotationY(yaw, turn);
        ape::Matrix34PreMultiply(chassis, turn);
    } else if (grounded[1]) {
        speed = MoveTowards(speed, 0.0f, s.handling[0] * dt);
    } else {
        // Airborne: drag on the horizontal velocity only.
        const float fall = field_4A0.y;
        field_4A0.y = 0.0f;
        const float horizontal = std::sqrt(field_4A0.x * field_4A0.x + field_4A0.z * field_4A0.z);
        float airSpeed = (field_4A0.x * forward.x + field_4A0.z * forward.z) < 0.0f ? -horizontal : horizontal;
        airSpeed = MoveTowards(airSpeed, 0.0f, s.handling[1] * dt);
        speed = airSpeed;
        const float magnitude = std::fabs(airSpeed);
        if (magnitude < 0.01f) {
            field_4A0 = {0.0f, 0.0f, 0.0f, 0.0f};
        } else {
            const float scale = magnitude / horizontal;
            field_4A0 = {field_4A0.x * scale, 0.0f, field_4A0.z * scale, 0.0f};
        }
        field_4A0.y = fall;
    }
}

// The gun's target marker (the shared update, VehicleTargetMarker.cpp; its
// @func tag sits there), at the definition's marker depth (0xC4EC7385).
void SimpleWheeledVehicle::UpdateTargetMarker()
{
    const SimpleWheeledVehicleDef* wheeledDef = WheeledDef();
    if (!wheeledDef)
        return;
    objects::UpdateTargetMarker(hudElement, this, target, skin, wheeledDef->settings.field_400,
                                TargetMarkerLock{lockedTarget, lockedFrame});
}

// @func 0x00248E00 SimpleWheeledVehicle::ProbeAhead
// Above probeMinSpeed (or probeMinSpeed2 for entities whose listener asks
// for it; never backwards unless probeReversing) the probe sphere is swept
// from half the body height over the next two frames of motion. Every
// entity of type bit 1 it touches takes an impact hit (Vehicle.
// SimpleWheeled.CollisionDamage / CollisionImpulse, along the backward
// axis); a player's vehicle rumbles the pad when the hit cost health.
void SimpleWheeledVehicle::ProbeAhead(float dt)
{
    constexpr float kSweepFrames = 2.0f;
    const SimpleWheeledVehicleDef* wheeledDef = WheeledDef();
    auto* probe = static_cast<physics::WorldObject*>(phantom);
    if (!wheeledDef || !probe || !probe->GetWorld() || probe->Type() != physics::ObjectType::Phantom)
        return;
    const SimpleWheeledVehicleSettings& s = wheeledDef->settings;
    if (s.probeMinSpeed <= 0.0f && s.probeMinSpeed2 <= 0.0f)
        return;

    const ape::Vec3 velocity = GetVelocity();
    const float speed = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);
    const float forward = velocity.x * transform.zAxis.x + velocity.y * transform.zAxis.y + velocity.z * transform.zAxis.z;
    if (forward < 0.0f && !s.probeReversing)
        return;
    const bool fastA = s.probeMinSpeed >= 0.0f && speed >= s.probeMinSpeed;
    const bool fastB = s.probeMinSpeed2 >= 0.0f && speed >= s.probeMinSpeed2;
    if (!fastA && !fastB)
        return;

    const float lift = s.colSize.y * 0.5f;
    const ape::Vec3 from{transform.translation.x + transform.yAxis.x * lift,
                         transform.translation.y + transform.yAxis.y * lift,
                         transform.translation.z + transform.yAxis.z * lift, 0.0f};
    const ape::Vec3 step = GetVelocity();
    const ape::Vec3 to{from.x + step.x * dt * kSweepFrames, from.y + step.y * dt * kSweepFrames,
                       from.z + step.z * dt * kSweepFrames, 0.0f};
    std::vector<physics::ShapeCastResult> hits;
    probe->AsPhantom()->LinearCastAll(from, to, hits);

    for (const physics::ShapeCastResult& contact : hits) {
        auto* other = reinterpret_cast<entity::Entity*>(
            (uintptr_t)(contact.object ? contact.object->GetProperty(physics::kProp_OwnerPtr, 0) : 0));
        if (!other || other == this || !other->HasTypeBit(1))
            continue;
        const bool fastEnough = other->listener && entity::ListenerSlot32(other->listener) ? fastB : fastA;
        if (!fastEnough)
            continue;

        entity::EntityHitRecord hit;
        hit.source = this;
        hit.reaction = 0;
        hit.damageBits = 0;
        hit.flags = uint16_t(1u << 13);
        if (classBits & 1)
            hit.flags |= entity::EntityHitRecord::kHit_FromPlayer;
        hit.vec10 = transform.translation;
        hit.data.impact.direction = {-transform.zAxis.x, -transform.zAxis.y, -transform.zAxis.z, 0.0f};
        hit.data.impact.direction2 = velocity;
        hit.data.impact.damage = g_vehicleSimpleWheeledCollisionDamage.Get();
        hit.data.impact.push = g_vehicleSimpleWheeledCollisionImpulse.Get();
        hit.data.impact.flags_48 = 0x80000000u;
        hit.data.impact.linked = nullptr;

        auto* target = static_cast<entity::ScriptedEntity*>(other);
        target->AddRef();
        const float healthBefore = target->health;
        target->OnHitCategory1(hit);
        target->Release(false);
        const float strength = g_vehicleSimpleWheeledCollisionRumbleStrength.Get();
        const float duration = g_vehicleSimpleWheeledCollisionRumbleDuration.Get();
        if (target->health < healthBefore && strength > 0.0f && duration > 0.0f && (classBits & 1) && g_game) {
            const uint32_t player = (flags >> 24) & 0xFF;
            const uint8_t pad = g_game->players[player].padIndex;
            if (pad < kLocalPlayerCount)
                GetAppRuntime().players[pad].Rumble(strength, duration);
        }
    }
}

// @func 0x00248470 SimpleWheeledVehicle::IntegrateBody
// Hands the frame's motion to the body. Linear: the world's gravity (times
// GravityScaler) and this frame's impulses (over the mass) are added to the
// body velocity kept in field_4A0. On firm ground gravity only pulls the
// body down by the distance it floats above the surface (at most one frame
// of gravity); sliding, gravity acts along the slope. Angular: the rotation
// from the current transform to the chassis orientation, as Euler rates
// over the frame.
void SimpleWheeledVehicle::IntegrateBody(float dt)
{
    constexpr float kMinStep = 0.001f;
    if (!def || dt <= kMinStep || !shape || !body || !BodyInWorld(body))
        return;
    const SimpleWheeledVehicleSettings& s = WheeledDef()->settings;
    const ape::Vec3 g = WorldGravityVector();
    const ape::Vec3 gravity = {g.x * s.gravityScaler, g.y * s.gravityScaler, g.z * s.gravityScaler, 0.0f};

    if (grounded[0]) {
        const float settle = std::fmax(0.0f, std::fmin(std::fabs(gravity.y) * dt, groundDistance / dt));
        field_4A0.y -= settle;
    } else {
        ape::Vec3 step = {gravity.x * dt, gravity.y * dt, gravity.z * dt, 0.0f};
        if (grounded[1]) {
            const ape::Vec3& n = groundNormal;
            const float along = step.x * n.x + step.y * n.y + step.z * n.z;
            step = {step.x - n.x * along, step.y - n.y * along, step.z - n.z * along, 0.0f};
        }
        field_4A0 = {field_4A0.x + step.x, field_4A0.y + step.y, field_4A0.z + step.z, 0.0f};
    }

    const float impulseSq = impulse.x * impulse.x + impulse.y * impulse.y + impulse.z * impulse.z;
    if (impulseSq > 0.0f && s.mass > kMinStep) {
        field_4A0 = {field_4A0.x + impulse.x / s.mass, field_4A0.y + impulse.y / s.mass,
                     field_4A0.z + impulse.z / s.mass, 0.0f};
        impulse = {0.0f, 0.0f, 0.0f, 0.0f};
    }
    BodySetLinearVelocity(body, {field_4A0.x, field_4A0.y, field_4A0.z, 0.0f});

    // Rotation still to do: chassis * inverse(current).
    ape::Quat wanted;
    ape::Quat current;
    ape::QuatFromMatrix34(wanted, chassis);
    ape::QuatFromMatrix34(current, transform);
    const float normSq = current.x * current.x + current.y * current.y + current.z * current.z + current.w * current.w;
    const ape::Quat inverse = {-current.x / normSq, -current.y / normSq, -current.z / normSq, current.w / normSq};
    ape::Quat& q = wanted;
    ape::QuatMulInPlace(q, inverse);

    const float pitch = std::asin(2.0f * (q.x * q.y + q.z * q.w));
    float yaw;
    float bank;
    if (std::fabs(pitch) >= 3.14159265f) {
        // NOTE: the console guards the gimbal case with pi (not pi/2), so
        // this branch never runs in practice.
        const float a = std::atan2(q.x, q.w);
        yaw = pitch >= 0.0f ? a : -a;
        bank = 0.0f;
    } else {
        yaw = std::atan2(2.0f * (q.y * q.w - q.x * q.z), 1.0f - 2.0f * q.y * q.y - 2.0f * q.z * q.z);
        bank = std::atan2(2.0f * (q.x * q.w - q.y * q.z), 1.0f - 2.0f * q.x * q.x - 2.0f * q.z * q.z);
    }
    const float invDt = 1.0f / dt;
    BodySetAngularVelocity(body, {bank * invDt, yaw * invDt, pitch * invDt, 0.0f});
}

// @func 0x0024C860 SimpleWheeledVehicle::PlaceWheels
// Runs after the transform update:
//  * chassis orientation: airborne for more than 0.4 s, its up axis turns
//    back to world up at 45 degrees/s; on the ground it turns towards the
//    ground normal tilted sideways by the cornering lean (lateral
//    acceleration, at most 0.15), at field_200 degrees/s (90 while moving
//    faster than 1 m/s, decaying to 0 when nearly still), never more than
//    45 degrees from world up;
//  * the four wheels cast a ray down from hub height at the box corners
//    (ColSize inset by 0.1) through attributes 0x08DE1355 + 0xFA3B9D65 + 0.1;
//  * the spinning bones (wheelNames) take their rest pose dropped onto the
//    ground, spin with the forward speed over the wheel radius, and the
//    front pair turns with the stick (up to 20 degrees at 70 degrees/s);
//    the second bone set (wheelNames2) only follows the ground;
//  * the render object and its skeleton are brought up to date.
void SimpleWheeledVehicle::PlaceWheels(float dt)
{
    constexpr float kDegToRad = 0.017453292f;
    constexpr float kTwoPi = 6.2831855f;
    constexpr float kMaxTilt = 0.7853982f;          // 45 degrees from world up
    constexpr float kWheelInset = 0.1f;
    constexpr float kMaxWheelSteer = -20.0f;        // degrees at full stick
    constexpr float kWheelSteerRate = 1.2217305f;   // 70 degrees/s
    constexpr uint32_t kLayer_Vehicle = 8;
    const SimpleWheeledVehicleDef* wheeledDef = WheeledDef();
    if (!wheeledDef || !body)
        return;
    const SimpleWheeledVehicleSettings& s = wheeledDef->settings;
    static const ape::Vec3 kWorldUp{0.0f, 1.0f, 0.0f, 0.0f};

    // Rebuilds the chassis axes around a new up axis, keeping its heading.
    auto setChassisUp = [this](const ape::Vec3& up) {
        chassis.yAxis = {up.x, up.y, up.z, chassis.yAxis.pad};
        const ape::Vec3& z = chassis.zAxis;
        ape::Vec3 x{up.y * z.z - up.z * z.y, up.z * z.x - up.x * z.z, up.x * z.y - up.y * z.x, 0.0f};
        const float inv = 1.0f / std::sqrt(x.x * x.x + x.y * x.y + x.z * x.z);
        chassis.xAxis = {x.x * inv, x.y * inv, x.z * inv, chassis.xAxis.pad};
        x = chassis.xAxis;
        chassis.zAxis = {x.y * up.z - x.z * up.y, x.z * up.x - x.x * up.z, x.x * up.y - x.y * up.x, chassis.zAxis.pad};
    };

    if (!grounded[0] && !grounded[1]) {
        field_200 = 90.0f;
        if (airTime > 0.4f) {
            ape::Vec3 up;
            camera::RotateTowards(kMaxTilt * dt, up, transform.yAxis, kWorldUp);
            setChassisUp(up);
        }
    } else {
        ape::Vec3 targetUp = groundNormal;
        if (dt > 0.001f) {
            const ape::Vec3& side = transform.xAxis;
            const float inv = 1.0f / dt;
            const float lateral = side.x * (field_4A0.x - lastVelocity.x) * inv +
                                  side.y * (field_4A0.y - lastVelocity.y) * inv +
                                  side.z * (field_4A0.z - lastVelocity.z) * inv;
            const float target = std::fmax(-1.0f, std::fmin(1.0f, lateral)) * -0.15f;
            lean = ApproachExp(lean, target, 0.03f, dt);
            targetUp = {targetUp.x + side.x * lean, targetUp.y + side.y * lean, targetUp.z + side.z * lean, 0.0f};
            lastVelocity = {field_4A0.x, field_4A0.y, field_4A0.z, 0.0f};
        }
        ape::Vec3 up;
        camera::RotateTowards(field_200 * kDegToRad * dt, up, transform.yAxis, targetUp);
        const float speedSq = field_4A0.x * field_4A0.x + field_4A0.y * field_4A0.y + field_4A0.z * field_4A0.z;
        field_200 = speedSq > 1.0f ? 90.0f : ApproachExp(field_200, 0.0f, 0.1f, dt);
        ape::Vec3 limited;
        camera::RotateTowards(kMaxTilt, limited, kWorldUp, up);
        setChassisUp(limited);
    }

    // Ground under each wheel.
    const float reach = s.field_330 + s.field_334 + kWheelInset;
    const float x = s.colSize.x * 0.5f - kWheelInset;
    const float z = s.colSize.z * 0.5f - kWheelInset;
    const ape::Vec3 hubs[4] = {{x, kWheelInset, z, 0.0f}, {-x, kWheelInset, z, 0.0f},
                               {x, kWheelInset, -z, 0.0f}, {-x, kWheelInset, -z, 0.0f}};
    float drop[4] = {reach, reach, reach, reach};
    const uint32_t filter = (BodyCollisionGroup(body) << 16) | kLayer_Vehicle;
    for (int i = 0; i < 4; ++i) {
        ape::Vec3 from;
        ape::Vec3 to;
        ape::Matrix34TransformPoint(from, hubs[i], transform);
        ape::Matrix34TransformPoint(to, {hubs[i].x, hubs[i].y - reach, hubs[i].z, 0.0f}, transform);
        physics::RayHit hits[8];
        const int count = physics::CastRayAll(from, to, hits, 8, filter);
        float nearest = 1.0f;
        for (int h = 0; h < count; ++h) {
            if (hits[h].body != static_cast<void*>(body))
                nearest = std::fmin(nearest, hits[h].fraction);
        }
        drop[i] = reach * nearest;
    }

    for (int i = 0; i < 4; ++i) {
        Wheel& wheel = wheels[i];
        ape::world::ApeSkeletonBone* bone = GetBoneByName(s.wheelNames[i]);
        if (!bone)
            continue;
        ape::Matrix34& local = *bone->local;
        local = wheel.local;
        local.translation.y += s.wheelValues[i] - drop[i];
        if (wheel.radius > 0.0f) {
            wheel.spin += speed * dt / wheel.radius;
            wheel.spin = std::fmod(wheel.spin, kTwoPi);
        }
        ape::Matrix34 roll;
        ape::Matrix34RotationZ(-wheel.spin, roll);
        ape::Matrix34PreMultiply(local, roll);
        if (i < 2) {
            const float target = field_1AC * kMaxWheelSteer * kDegToRad;
            const float step = kWheelSteerRate * dt;
            wheelSteer = std::fmax(wheelSteer - step, std::fmin(wheelSteer + step, target));
            ape::Matrix34 steer;
            ape::Matrix34RotationY(wheelSteer, steer);
            const ape::Matrix34 rolled = local;
            ape::Matrix34MulRotationKeepTranslation(local, rolled, steer);
        }
        ape::Matrix34NormalizeAxes(local);
    }
    for (int i = 0; i < 4; ++i) {
        if (ape::world::ApeSkeletonBone* bone = GetBoneByName(s.wheelNames2[i])) {
            *bone->local = wheels[i].world;
            bone->local->translation.y += s.wheelValues[i] - drop[i];
        }
    }

    if (!object)
        return;
    object->UpdateWorld(false, false);
    object->MarkDirty();
    if (ape::world::ApeSkeleton* skeleton = object->GetSkeleton()) {
        skeleton->flags |= ape::world::kSkelFlag_Dirty;
        skeleton->UpdateModel();
    }
}

// @func 0x0024C784 SimpleWheeledVehicle::QueuedUpdateTransform
void SimpleWheeledVehicle::QueuedUpdateTransform(void* unused, void* context, float dt)
{
    (void)unused;
    if (auto* vehicle = static_cast<SimpleWheeledVehicle*>(context))
        vehicle->UpdateTransform(dt);
}

// @func 0x0024D6B0 SimpleWheeledVehicle::UpdateTransform
void SimpleWheeledVehicle::UpdateTransform(float dt)
{
    Entity::UpdateTransform(dt);
    PlaceWheels(dt);
}

// @func 0x0024D744 SimpleWheeledVehicle::UpdateFade
void SimpleWheeledVehicle::UpdateFade()
{
    Entity::UpdateFade();
    if (!fadeActive)
        return;
    const bool visible = (flags & entity::kEnt_Visible) != 0;
    if (visible)
        entity::EntityApplyFade(this, fadeColor, true);
    fadeVisible = visible;
    SetVisible(false, true, true, false);
}

// @func 0x0024D804 SimpleWheeledVehicle::GetVelocity
ape::Vec3 SimpleWheeledVehicle::GetVelocity()
{
    if (body && BodyInWorld(body))
        return BodyLinearVelocity(body);
    return velocity;
}

// @func 0x0024D6F8 SimpleWheeledVehicle::GetUpVector
ape::Vec3 SimpleWheeledVehicle::GetUpVector()
{
    if (!def)
        return {0.0f, 0.0f, 0.0f, 0.0f};
    return WheeledDef()->settings.colSize;
}

// @func 0x0024D9C0 SimpleWheeledVehicle::GetMass
float SimpleWheeledVehicle::GetMass()
{
    return (body && BodyInWorld(body)) ? BodyMass(body) : 0.0f;
}

// @func 0x0024DC5C SimpleWheeledVehicle::ApplyPointImpulse
// The impulses are collected and applied by the driving model; the point
// is not used.
void SimpleWheeledVehicle::ApplyPointImpulse(const ape::Vec3& push, const ape::Vec3& point)
{
    (void)point;
    impulse.x += push.x;
    impulse.y += push.y;
    impulse.z += push.z;
}

// @func 0x0024DC98 SimpleWheeledVehicle::SetEnabled
void SimpleWheeledVehicle::SetEnabled(bool on)
{
    const bool wasOn = (vehicleFlags & kVehicle_Enabled) != 0;
    if (on != wasOn) {
        field_1AC = 0.0f;
        field_1B0 = 0.0f;
        const ape::Vec3 zero{0.0f, 0.0f, 0.0f, 0.0f};
        SetVelocity(zero);
        SetAngularVelocity(zero);
        speed = 0.0f;
        velocity = zero;
        field_4A0 = zero;
        impulse = zero;
        turbo = false;
        driveMode = kDrive_Idle;
        UpdateScriptState();
    }
    VehicleEntity::SetEnabled(on);
}

// @func 0x0024DDD0 SimpleWheeledVehicle::OnContact
// @func 0x0024DEC4 SimpleWheeledVehicle::OnContact (contact listener thunk)
// Steep contacts (normals within 30 degrees of horizontal) are summed up as
// walls for the driving model.
void SimpleWheeledVehicle::OnContact(const void* event)
{
    if (!body)
        return;
    ape::Vec3 normal;
    if (!ContactNormal(event, body, normal))
        return;
    static const float kSteep = std::sin(0.5235988f);
    if (std::fabs(normal.y) < kSteep) {
        wallNormal.x += normal.x;
        wallNormal.y += normal.y;
        wallNormal.z += normal.z;
    }
}

// @func 0x0024C530 SimpleWheeledVehicle::SetTransform
void SimpleWheeledVehicle::SetTransform(const ape::Matrix34& m)
{
    transform = m;
    if (entity::PhysicsWorldExists() && body) {
        BodySetTransform(body, m);
        chassis = transform;
    }
}

// @func 0x0024D8A0 SimpleWheeledVehicle::SetVelocity
void SimpleWheeledVehicle::SetVelocity(const ape::Vec3& v)
{
    velocity = {v.x, v.y, v.z, 0.0f};
    field_4A0 = velocity;
    if (body && BodyInWorld(body))
        BodySetLinearVelocity(body, field_4A0);
}

// @func 0x0075DBB4 SimpleWheeledVehicle::GetRigidBody
void* SimpleWheeledVehicle::GetRigidBody() { return body; }

// @func 0x0075DB90 SimpleWheeledVehicle::GetCenterOfMass
ape::Vec3 SimpleWheeledVehicle::GetCenterOfMass() { return transform.translation; }

// @func 0x0024DA10 SimpleWheeledVehicle::OnHitReaction
void SimpleWheeledVehicle::OnHitReaction()
{
    const ape::Vec3 zero{0.0f, 0.0f, 0.0f, 0.0f};
    field_1AC = 0.0f;
    field_1B0 = 0.0f;
    SetVelocity(zero);
    SetAngularVelocity(zero);
    speed = 0.0f;
    velocity = zero;
    field_4A0 = zero;
    impulse = zero;
    driveMode = kDrive_Idle;
    turbo = false;
    // The hit pushes the vehicle along the definition's direction (in the
    // vehicle's frame), scaled by its mass.
    const ape::Vec3& push = WheeledDef()->settings.field_3E0;
    if (push.x != 0.0f || push.y != 0.0f || push.z != 0.0f) {
        const ape::Matrix34& m = transform;
        const ape::Vec3 dir{m.xAxis.x * push.x + m.yAxis.x * push.y + m.zAxis.x * push.z,
                            m.xAxis.y * push.x + m.yAxis.y * push.y + m.zAxis.y * push.z,
                            m.xAxis.z * push.x + m.yAxis.z * push.y + m.zAxis.z * push.z, 0.0f};
        const float mass = GetMass();
        const ape::Vec3 point = GetCenterOfMass();
        ApplyPointImpulse({dir.x * mass, dir.y * mass, dir.z * mass, 0.0f}, point);
    }
    spawnDelay = 0.5f;
    if (animScript)
        animScript->SetStateAndUpdate(kScript_HitReaction);
}

// @func 0x0024E6EC SimpleWheeledVehicle::OnMessage
bool SimpleWheeledVehicle::OnMessage(const Message& message)
{
    bool dying = false;
    switch (message.type) {
    case kMsg_Enter: dying = message.newState == kState_Dying; break;
    case kMsg_Exit: dying = message.state == kState_Dying; break;
    case kMsg_Update: dying = GetState(0) == kState_Dying; break;
    default: break;
    }
    return dying ? OnDyingMessage(message) : true;
}

namespace {
constexpr uint32_t kDeath_Default = 0x03D3CDC0u;   // see TriggerDeath.h
constexpr uint32_t kDeath_Water = 0x04E8CCF7u;
constexpr uint64_t kClass_Player = 0x01;
}

// @func 0x0024DF08 SimpleWheeledVehicle::OnDyingMessage
// The vehicle was killed by a death trigger. A player vehicle killed by a
// default death freezes the game camera where it is, looking at the
// vehicle; in water the vehicle stops dead, otherwise it rolls out
// (10 units/s^2 of horizontal braking). After a short delay the death is
// handed to the game (game layer 1 state 6) unless the game is already
// failing or changing state, and the vehicle resets.
bool SimpleWheeledVehicle::OnDyingMessage(const Message& message)
{
    auto* data = reinterpret_cast<DyingStateData*>(StateData(0));
    if (message.type == kMsg_Enter) {
        if (message.layer == 0)
            data->cameraMode = nullptr;
        return true;
    }
    if (message.type == kMsg_Exit) {
        if (message.layer == 0 && data->cameraMode) {
            data->cameraMode->camera->RemoveMode(0.75f, data->cameraMode);
            delete data->cameraMode;
            data->cameraMode = nullptr;
        }
        return true;
    }
    if (message.type != kMsg_Update)
        return true;

    const float dt = message.dt;
    if (FramesInState(0) == 0) {
        entity::GameCamera* camera = g_game->camera;
        if (data->deathType == kDeath_Default && !data->cameraMode && (classBits & kClass_Player) && camera) {
            camera::CameraMode* top = camera->TopMode();
            if (top && top->GetType() == camera::kCamMode_Default) {
                // Look from the camera's position at the vehicle.
                const ape::Vec3 eye = camera->transform.translation;
                const ape::Vec3 at = GetLocatorPosition(nullptr);
                ape::Vec3 dir{at.x - eye.x, at.y - eye.y, at.z - eye.z, 0.0f};
                ape::Vec3Normalize(dir);
                const ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};   // 0x01164B60
                ape::Vec3 side;
                ape::Vec3Cross(side, up, dir);
                ape::Vec3Normalize(side);
                ape::Vec3 viewUp;
                ape::Vec3Cross(viewUp, dir, side);
                ape::Matrix34 view{};
                view.xAxis = side;
                view.yAxis = viewUp;
                view.zAxis = dir;
                view.translation = eye;
                auto* hold = new camera::FixedCameraMode(camera, view, -1.0f, this);
                data->cameraMode = hold;
                camera->PushMode(0.75f, hold, true);
            }
        }
    } else {
        const float delay = data->deathType == kDeath_Default ? 0.2f
                          : data->deathType == kDeath_Water ? 0.5f : -1.0f;
        if (delay >= 0.0f && TimeInState(0) > delay && GetState(1) != kLayer1_DeathReported &&
            g_game->requestedMainState == 1) {
            const uint8_t gameState = g_game->GetState(1);
            game::JobManager* jobs = game::GetJobManager();
            if (gameState != 3 && gameState != 6 && gameState != 5 && !(jobs && jobs->failingGoal)) {
                SetState(1, kLayer1_DeathReported);
                g_game->ChangeState(1, 6);
                ResetState();
            }
        }
    }

    if (data->deathType == kDeath_Water) {
        const ape::Vec3 zero{0.0f, 0.0f, 0.0f, 0.0f};
        field_4A0 = zero;
        SetVelocity(zero);
        SetAngularVelocity(zero);
    } else {
        // Brake the horizontal motion; the vertical speed is kept.
        const float brake = 10.0f * dt;
        const float speed = std::sqrt(field_4A0.x * field_4A0.x + field_4A0.z * field_4A0.z);
        const float scale = speed > brake ? (speed - brake) / speed : 0.0f;
        field_4A0.x *= scale;
        field_4A0.z *= scale;
    }
    return true;
}

} // namespace objects
} // namespace sly
