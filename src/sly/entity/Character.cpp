// openTIT - Characters (see Character.h).
#include "sly/entity/Character.h"
#include "sly/components/PhysicsComponent.h"

#include "ape/core/ApeString.h"
#include "ape/memory/ApeMem.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeBase.h"
#include "sly/camera/CameraModes.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/ComponentDescs.h"
#include "sly/components/ControlComponents.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/SlyGame.h"
#include "sly/levels/ai/AIComponent.h"
#include "sly/levels/ai/AIController.h"
#include "sly/objects/EntityPlacements.h"

#include <algorithm>

namespace sly {
namespace entity {

namespace {

// Component types of the controllers the constructor builds.
constexpr uint32_t kCompType_PadControl = 0x05;       // components::ControlPlayerComponent
constexpr uint32_t kCompType_ScriptedControl = 0x08;  // components::ControlScriptedA

constexpr uint32_t kClip_Idle = 0x002237D4u;          // "Idle"

// Per-character sounds besides the footsteps (sounds[2..6]). NOTE: the
// sound names behind the hashes are unknown; Bentley has his own [2].
constexpr uint32_t kSound2_Default = 0x9BEDC3A5u;
constexpr uint32_t kSound2_Bentley = 0xB9B21D7Du;
constexpr uint32_t kSounds3To6[4] = {0x14E7B305u, 0x4B758A58u, 0x734A2E83u, 0x35D7BD3Bu};
constexpr uint32_t kChar_Bentley = 0x1D8C2817u;       // "Bentley"

// Tint the model starts with (Character::tintAmount). NOTE: the scale of the
// amount is not known; the console uses 7.25 here.
constexpr float kInitialTintAmount = 7.25f;

} // namespace

// @func 0x00120A58 Character::Character
// @func 0x00121BB8 Character::Character (thunk)
Character::Character(const objects::ScriptedInstanceDesc& desc) : ScriptedEntity(desc)
{
    const auto* charDef = static_cast<const CharacterDef*>(def);
    const bool isPlayer = (classBits & 1) != 0;

    skinMode = isPlayer ? kSkin_Variant1 : kSkin_Default;
    centerOffset = {0.0f, 1.0f, 0.0f, 0.0f};
    flags3C8 = kFlag3C8_Bit7;
    if (desc.flags & EntityInstanceDesc::kDesc_PlacementBit31)
        flags3C8 |= kFlag3C8_Visible;
    for (uint8_t& c : opacityColor)
        c = 0x19;
    opacityColor[3] = 0xFF;

    // The restore point starts with the placement's orientation, at the origin.
    restoreTransform = {};
    restoreTransform.xAxis = desc.transform.xAxis;
    restoreTransform.yAxis = desc.transform.yAxis;
    restoreTransform.zAxis = desc.transform.zAxis;

    flags = (flags & ~0x00C00000u) | ((charDef->flags_E4 & 3u) << 22);
    if (charDef->disguise.episode != 0)
        classBits |= kClass_20;
    else
        classBits &= ~uint64_t(kClass_20);

    if (isPlayer) {
        field_D0 = 0.0f;
        g_game->Player(PlayerSlot()).meterRate = charDef->powerRecharge;
    }
    RefreshAbilities();

    // The AI component's controller listens to the character.
    EntityComponent* ai = GetComponent0D();
    listener = ai ? static_cast<levels::ai::AIComponent*>(ai)->controller : nullptr;

    if (isPlayer) {
        // A player is driven by its pad.
        components::ControlComponentDesc pad;
        pad.name = ape::HashNameNoCase("TmpControl");
        pad.owner = this;
        pad.type = kCompType_PadControl;
        pad.value = g_game->Player(PlayerSlot()).padIndex;
        RegisterComponentTemplate(pad.name, &pad);
        field_17C = AddComponent(&pad, false);
    } else if (listener && static_cast<levels::ai::AIController*>(listener)->IsAlly()) {
        // An AI ally drives the character through the "ControlAI" state machine.
        components::ControlAIComponentDesc controlAI(ape::HashNameNoCase("ControlAI"));
        controlAI.owner = this;
        aiController = AddComponent(&controlAI, false);
        field_17C = aiController;
    }
    controller = field_17C;

    {
        // The temporary external controller scripts can take over with.
        components::CodeComponentDesc external;
        external.name = ape::HashNameNoCase("TmpExtControl");
        external.owner = this;
        external.type = kCompType_ScriptedControl;
        RegisterComponentTemplate(external.name, &external);
        extController = AddComponent(&external, false);
        if (!controller)
            controller = extController;
    }

    cachedComponents[0] = GetComponent(kComp_00);
    cachedComponents[1] = GetComponent(kComp_Character);
    cachedComponents[2] = GetComponent(kComp_01);
    if (!cachedComponents[1]) {
        // Every character animates: without an <Anim> of its own it gets an
        // empty one.
        components::AnimComponentDesc anim(ape::HashNameNoCase("Temp"));
        anim.owner = this;
        cachedComponents[1] = AddComponent(&anim, true);
    }
    InitAnimation();

    // Start fully tinted with the definition's colour, children included.
    std::copy(charDef->tint, charDef->tint + 4, opacityColor);
    std::copy(opacityColor, opacityColor + 4, tintTargetColor);
    tintTargetAmount = kInitialTintAmount;
    std::copy(opacityColor, opacityColor + 4, tintColor);
    tintAmount = kInitialTintAmount;
    UpdateTint(0.0f, true);
    if (children) {
        for (EntityChildLink& link : *children)
            link.child->SetTint(kInitialTintAmount, opacityColor, true);
    }

    cullHandleUsed = 0;
    if (cachedComponents[0]) {
        const ape::Vec3 body = PhysicsCompBodyPosition(cachedComponents[0]);
        const ape::Vec3& p = transform.translation;
        centerOffset.x = body.x - p.x;
        centerOffset.y = body.y - p.y;
        centerOffset.z = body.z - p.z;
    }
    damage = charDef->damage;

    // Without an AI listening, start idling.
    if (cachedComponents[1] && !listener)
        static_cast<components::AnimComponent*>(cachedComponents[1])
            ->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_Idle, 0, true, -1);
    if (field_17C)
        field_17C->OnOwnerSpawned(this);

    for (audio::SoundName*& sound : sounds)
        audio::SoundNameRelease(sound);
    sounds[0] = audio::CreateSoundName(charDef->footstepSound, 0);
    sounds[1] = audio::CreateSoundName(charDef->pitchedFootstepSound, 0);
    sounds[2] = audio::CreateSoundName(charDef->characterName == kChar_Bentley ? kSound2_Bentley : kSound2_Default, 0);
    for (int i = 0; i < 4; ++i)
        sounds[3 + i] = audio::CreateSoundName(kSounds3To6[i], 0);

    if (isPlayer)
        FindAimUiObjects();
    ApplyProfileCostume(true);

    // Eight directions around the character: +Z turned about -Y in steps of
    // 45 degrees.
    const ape::Vec3 down = {0.0f, -1.0f, 0.0f, 0.0f};
    for (int i = 0; i < 8; ++i) {
        edgeBlock[i] = 0.0f;
        ape::Matrix34 turn;
        ape::MatrixAxisAngle(float(i) * 6.28318531f * 0.125f, turn, down);
        aroundDirections[i] = turn.zAxis;
    }

    QueueFadeRequeue();
    cameraSettings.LoadDefaults();
}

// @func 0x00121968 CharacterDef::Spawn
Entity* CharacterDef::Spawn(EntityPlacement* placement)
{
    objects::ScriptedInstanceDesc desc(4, 0x80, InstanceName(placement), this, nullptr, "",
                                       ape::world::kWorldIdentity, ape::world::kWorldUnitScale, true, false, false,
                                       true, false, true, false, false, 0, 0xFF, 0);
    desc.typeBits[0] |= 0x8;   // character type
    placement->FillInstanceDesc(desc);
    auto* character = new Character(desc);
    character->OnSpawn();
    return character;
}

// @func 0x00121BDC Character::~Character
// @func 0x00121E24 Character::~Character (deleting)
// @func 0x00121E6C Character::~Character (base object)
Character::~Character()
{
    EntityShutdown(this);

    // The active controller may be one of the other two; delete each once.
    if (extController != controller && extController)
        delete extController;
    extController = nullptr;
    if (aiController && aiController != controller)
        delete aiController;
    aiController = nullptr;
    if (controller) {
        delete controller;
        controller = nullptr;
    }

    for (void*& script : animScripts) {
        if (script) {
            DetachAnimScript(script);
            script = nullptr;
        }
    }
    if (fadeBuffer) {
        ape::MemFree(fadeBuffer);
        fadeBuffer = nullptr;
    }
    audio::SoundNameRelease(sounds[2]);
    audio::SoundNameRelease(sounds[0]);
    audio::SoundNameRelease(sounds[1]);
    for (int i = 3; i < 7; ++i)
        audio::SoundNameRelease(sounds[i]);
}

namespace {
// Footstep pitch walk: the row of kFootstepSteps used at each step
// (-12..12), and the step changes of each row, one picked at random.
// NOTE: the console reads both from one byte table (0x00ACAB30/0x00ACAB66).
constexpr int8_t kFootstepRowOfStep[25] = {6, 6, 6, 6, 6, 5, 5, 5, 5, 5, 5, 5, 5,
                                           5, 5, 5, 5, 5, 5, 5, 4, 3, 2, 1, 0};
constexpr int8_t kFootstepSteps[7][6] = {
    {-5, -5, -5, -5, -5, -5}, {-5, -5, -5, -5, -5, 1}, {-5, -5, -5, -5, 1, 1}, {-5, -5, -5, 1, 1, 1},
    {-5, -5, 1, 1, 1, 1},     {-5, 1, 1, 1, 1, 1},     {1, 1, 1, 1, 1, 1},
};
constexpr int32_t kFootstepPitchPerStep = 127;
} // namespace

// @func 0x0012BD94 Character::PlayFootstep
void Character::PlayFootstep(bool rightFoot, uint32_t attachKind)
{
    if ((classBits & kClass_Character) && audio::SoundNameHasDef(sounds[1])) {
        PlaySound(sounds[1], attachKind, 0, true, true, footstepStep * kFootstepPitchPerStep, 0);
        const int choice = ape::RandomInt(ape::g_gameRandom, 0, 5);
        const int row = kFootstepRowOfStep[std::clamp(footstepStep, -12, 12) + 12];
        footstepStep += kFootstepSteps[row][choice];
        return;
    }
    if (GetState(0) == 0 && audio::SoundNameHasDef(sounds[0]))
        PlaySound(sounds[0], attachKind, 0, true, true, 0, 0);
    classBits |= rightFoot ? kClass_FootstepRight : kClass_FootstepLeft;
}

// @func 0x0012492C Character::ApplyVisibility
void Character::ApplyVisibility(bool visible)
{
    Entity::ApplyVisibility(visible);
}

// @func 0x00738308 Character::GetCenter
ape::Vec3 Character::GetCenter()
{
    const ape::Vec3& p = transform.translation;
    return { p.x + centerOffset.x, p.y + centerOffset.y, p.z + centerOffset.z, 0.0f };
}

// @func 0x00129148 Character::GetRigidBody
void* Character::GetRigidBody()
{
    EntityComponent* component = GetComponent00();
    return component ? static_cast<components::PhysicsComponent*>(component)->body : nullptr;
}

// @func 0x0011BBC4 CharacterDef::~CharacterDef
// @func 0x0011BCF4 CharacterDef::~CharacterDef (base object)
// @func 0x0011BC50 CharacterDef::~CharacterDef (deleting)
CharacterDef::~CharacterDef()
{
    if (playerName)
        ape::FreeIfNotNull(playerName);
}

// @func 0x00124370 Character::SetForceOpaque
void Character::SetForceOpaque(bool on)
{
    if (on)
        SetOpacity(0xFF);
    flags3C8 = on ? (flags3C8 | 0x08) : (flags3C8 & ~0x08);
}

// @func 0x0012999C Character::IsVariant04318BE6
bool Character::IsVariant04318BE6() const
{
    return (classBits & 0x20) && CharacterDefWord3D4(def) == 0x04318BE6u;
}

// @func 0x00129BC0 Character::StopScriptedAnimation
void Character::StopScriptedAnimation()
{
    EntityComponent* driver = GetComponent(kComp_17);
    if (driver && FxCurrentMode(driver) == 7)
        FxSetMode(driver, 0);
}

// @func 0x0012BD5C Character::SetComponent0EMode
void Character::SetComponent0EMode()
{
    if (EntityComponent* component = EntityComponent0E(this))
        SetComponentWord1C(component, 0xCABDE7BAu);
}

// @func 0x0013AE28 Character::ReleaseCameraOverride
void Character::ReleaseCameraOverride()
{
    GameCamera* camera = MainGameCamera();
    if (camera && camera->HasMode(cameraMode)) {
        cameraMode->RemoveOverride(&cameraSettings);
        cameraMode = nullptr;
    }
}

// @func 0x0011EFDC CharacterDef::GetDisplayName
const char* CharacterDef::GetDisplayName() const
{
    return (playerName && *playerName) ? playerName : name;
}

// @func 0x00121B40 CharacterDef::LinkedName
uint32_t CharacterDef::LinkedName(uint32_t index) const
{
    return index < 4 ? linkedNames[index] : 0;
}

// @func 0x00121B68 CharacterDef::FindLinkedName
int CharacterDef::FindLinkedName(uint32_t name) const
{
    for (int i = 0; i < 4 && linkedNames[i]; ++i) {
        if (linkedNames[i] == name)
            return i;
    }
    return -1;
}

} // namespace entity
} // namespace sly
