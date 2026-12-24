// openTIT - Character helpers and entity-slot overrides (0x0011F000-0x0012A000).
//
// Model variants, the weapon attachment, profile costumes, tinting, ability
// states and the small overrides of the entity interface. The character
// component and the game world's profile records are reached through
// CharacterHooks.h.
#include "sly/entity/Character.h"
#include "ape/core/ApeShift.h"
#include "sly/entity/CharacterStateData.h"
#include "sly/entity/PropObjectEntity.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/levels/ai/AIController.h"
#include "sly/entity/ActorEntities.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/RopeEntity.h"
#include "sly/game/GameMath.h"
#include "sly/game/GameMessages.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/memory/ApeMem.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeInstances.h"
#include "ape/math/ApeBounds.h"
#include "sly/components/Binocucom.h"
#include "sly/components/ShootingComponent.h"
#include "sly/components/FxComponent.h"
#include "sly/game/PlayerAbilities.h"
#include "crt/libc/Libc.h"
#include "sly/components/WallClimb.h"
#include "sly/components/CombatComponent.h"
#include "sly/components/Components.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/ComponentDescs.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudMeter.h"
#include "sly/game/GameShellHooks.h"
#include "sly/tuning/GameTuning.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/levels/ai/AICharacter.h"
#include <cstdio>
#include "sly/game/goals/Goal.h"
#include "sly/camera/CameraModes.h"
#include "sly/entity/GameCamera.h"
#include "ape/world/ApeBase.h"
#include "sly/anim/AnimController.h"
#include "sly/levels/ai/AIBehaviours.h"
#include "sly/game/SlyGame.h"
#include "sly/game/FileStreaming.h"
#include "sly/objects/Trigger.h"
#include <cstring>
#include "sly/objects/CharacterMoveTuning.h"
#include "sly/components/ComponentTuning.h"
#include "sly/components/ControlComponents.h"
#include "agl/AglRenderTarget.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace entity {

namespace {

// Child link part the weapon hangs from. NOTE: name of the hash unknown.
constexpr uint32_t kPart_Weapon = ape::NameHash("Crook");

constexpr uint32_t kChar_Sly = ape::NameHash("Sly");
constexpr uint32_t kChar_Bentley = ape::NameHash("Bentley");
constexpr uint32_t kChar_Murray = ape::NameHash("Murray");
// NOTE: the fourth playable character of the costume table; name unknown.
constexpr uint32_t kChar_DF0611F9 = ape::NameHash("CarmelitaFox");

// Default selections when the profile holds none.
constexpr uint32_t kDefaultWeapon = ape::NameHash("SlyCrook");
constexpr uint32_t kDefaultOutfit = ape::NameHash("default");

// Director script played when the model is swapped. NOTE: name unknown.
constexpr uint32_t kScript_CostumeSwap = ape::NameHash("UltimateChange_FX");
// World flag that enlarges the swapped model's bounding radius. NOTE: name unknown.
constexpr uint32_t kFlag_LargeBounds = ape::NameHash("Fencing");

// Class bit 36: the character holds a non-default weapon.
constexpr uint64_t kClass_CustomWeapon = 1ull << 36;
// Class bit 33: the model is never tinted.
constexpr uint64_t kClass_NoTint = 1ull << 33;

// Profile record offsets of the selections (record-relative).
constexpr uint32_t kSel_Weapon = 0x124;
constexpr uint32_t kSel_Murray = 0x128;
constexpr uint32_t kSel_Bentley = 0x12C;
constexpr uint32_t kSel_DF0611F9 = 0x130;

// Costume table (0x00AC8C28): the costume flag of each playable character
// and its two models (the second is worn with the alternate costume flag).
struct CostumeEntry {
    uint32_t costume;
    uint32_t character;
    uint32_t model;
    uint32_t alternateModel;
};
constexpr CostumeEntry kCostumes[] = {
    { 2, kChar_Sly, ape::NameHash("STATIC_Sly"), ape::NameHash("Static_SlyUltimate") },
    { 3, kChar_Bentley, ape::NameHash("STATIC_Bentley"), ape::NameHash("STATIC_BentleyUltimate") },
    { 4, kChar_Murray, ape::NameHash("STATIC_Murray"), ape::NameHash("STATIC_MurrayMarine") },
    { 5, kChar_DF0611F9, ape::NameHash("STATIC_CarmelitaFox"), ape::NameHash("STATIC_CarmelitaUltimate") },
};

constexpr uint32_t kComp_Weapon = 0x10;
constexpr uint32_t kComp_Props = 0x15;

ape::world::ApeGeomDef* FindGeomDef(uint32_t name)
{
    ape::world::ApeDef** def = ape::world::ApeTDefList<ape::world::ApeGeomDef>::Map().Find(name);
    return def ? static_cast<ape::world::ApeGeomDef*>(*def) : nullptr;
}

// Index of an ability name in the ability table, -1 when it is not there.
int AbilityIndex(uint32_t name)
{
    for (int i = 0; i < kAbilityCount; ++i) {
        if (AbilityHash(i) == name)
            return i;
    }
    return -1;
}

const CharacterDef* DefOf(const Character* character)
{
    return static_cast<const CharacterDef*>(character->def);
}

// Swaps the counted reference in `slot`.
void SetCountedReference(Entity*& slot, Entity* entity)
{
    if (slot)
        slot->Release(false);
    slot = entity;
    if (entity)
        entity->AddRef();
}

const ape::Matrix34 kIdentity = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 0 } };
// Entity flag 13: the entity follows its root animation.

float ByteToUnit(uint8_t value) { return float(value) * (1.0f / 255.0f); }

} // namespace

// -- entity base ------------------------------------------------------------------

// Base version of slot 30: tints the world object unless the entity is never
// tinted (class bit 33).
// @func 0x00743658 Entity::SetTint
void Entity::SetTint(float amount, const uint8_t color[4], bool immediate)
{
    (void)immediate;
    if (classBits & (1ull << 33)) {
        const uint8_t none[4] = {};
        ObjectSetTint(0.0f, object, none);
    } else {
        ObjectSetTint(amount, object, color);
    }
}

// -- camera settings block --------------------------------------------------------

// @func 0x00119C00 CameraSettingsBlock::LoadDefaults
void CameraSettingsBlock::LoadDefaults()
{
    const float fovInterp = settings.fovInterp;
    const int32_t lookAheadVelMode = settings.lookAheadVelMode;
    const float headingMaxRate = settings.headingMaxRate;
    settings.LoadDefaults();
    settings.fovInterp = fovInterp;
    settings.lookAheadVelMode = lookAheadVelMode;
    settings.headingMaxRate = headingMaxRate;
}

// -- definition -------------------------------------------------------------------

// @func 0x0011F010 CharacterDef::GetBounds
void CharacterDef::GetBounds(ape::Aabb& out) const
{
    const auto* physics = static_cast<const components::PhysicsComponentDesc*>(
        FindComponentDesc(components::kCompDesc_Physics));
    if (!physics) {
        EntityDefBaseBounds(this, out);
        return;
    }
    // The capsule stands on the offset point: half extents in x/z, full
    // height (twice the half height) in y.
    const ape::Vec3& size = physics->size;
    const ape::Vec3& offset = physics->offset;
    out.min = { offset.x - size.x, offset.y, offset.z - size.z, out.min.pad };
    out.max = { offset.x + size.x, offset.y + size.y * 2.0f, offset.z + size.z, out.max.pad };
}

uint32_t CharacterDef::SkinModel(int mode) const
{
    switch (mode) {
    case Character::kSkin_Variant3: return skinModels[0];
    case Character::kSkin_Variant2: return skinModels[1];
    case Character::kSkin_Variant1: return skinModels[2];
    case Character::kSkin_Variant4: return skinModels[3];
    case Character::kSkin_Variant5: return skinModels[4];
    default: return 0;
    }
}

// -- models and costumes ----------------------------------------------------------

// @func 0x0011F0E4 Character::UpdateSkin
void Character::UpdateSkin(bool resetPose)
{
    // Class bits that force a variant, in priority order. Bit 26 forces the
    // default model; without any of them variants 3-5 fall back to the
    // default while variants 1 and 2 stay.
    if (classBits & 0x8000)
        skinMode = kSkin_Variant4;
    else if (classBits & 0x80000)
        skinMode = kSkin_Variant5;
    else if (classBits & 0x4000000)
        skinMode = kSkin_Default;
    else if (classBits & 0x4)
        skinMode = kSkin_Variant2;
    else if (classBits & 0x8)
        skinMode = kSkin_Variant3;
    else if (skinMode >= kSkin_Variant3)
        skinMode = kSkin_Default;

    EntityComponent* component = GetCharacterComponent();
    const uint32_t model = skinMode == kSkin_Default ? CharacterCompDefaultModel(component)
                                                     : DefOf(this)->SkinModel(skinMode);
    if (model == CharacterCompModel(component))
        return;
    if (resetPose)
        CharacterCompResetPose(component);
    CharacterCompSetModel(component, model);
}

// @func 0x0011F2C8 Character::WeaponEntity
Entity* Character::WeaponEntity() const
{
    if (!children)
        return nullptr;
    for (const EntityChildLink& link : *children) {
        if (link.partName == kPart_Weapon)
            return link.child;
    }
    return nullptr;
}

// @func 0x0011F32C Character::AttachWeapon
void Character::AttachWeapon(uint32_t defName)
{
    if (Entity* old = WeaponEntity()) {
        DetachChild(old);
        old->Release(true);
    }

    EntityDef* weaponDef = FindEntityDef(defName);
    if (!weaponDef)
        return;

    EntityPlacement placement(ape::TempFormat("%s_Weapon", object ? object->GetName() : "<unknown>"), weaponDef);
    if (Entity* weapon = weaponDef->Spawn(&placement))
        EntityAttachSpawned(this, placement, weapon);
}

// @func 0x0011F7B8 Character::ApplyProfileCostume
void Character::ApplyProfileCostume(bool force)
{
    const CharacterDef* charDef = DefOf(this);
    const uint32_t name = charDef->characterName;
    if (name == 0)
        return;
    const uint8_t profile = PlayerProfileIndex(0);

    for (const CostumeEntry& entry : kCostumes) {
        if (entry.character != name)
            continue;
        const bool alternate = ProfileAlternateCostume(profile, entry.costume);
        const uint32_t wanted = alternate ? entry.alternateModel : entry.model;
        const uint32_t other = alternate ? entry.model : entry.alternateModel;
        if (!object || !object->GetDef() || object->GetDef()->GetAnimHash() != other)
            break;

        // Swapping in the middle of something would pop: only an inactive
        // character in its idle states may change unless forced.
        if (!force) {
            if (flags & kEnt_Active)
                break;
            if (EntityGetState(this, 0) != 0)
                break;
            const int layer1 = EntityGetState(this, 1);
            if (layer1 != 0 && layer1 != 2)
                break;
            if (carried)
                break;
            if (EntityComponent* holder = EntityComponent03(this); holder && Component03Busy(holder))
                break;
        }

        ape::world::ApeGeomDef* geom = FindGeomDef(wanted);
        if (!geom)
            break;
        if (!force && !(flags & kEnt_Active))
            EntityPlayDirectorScript(this, kScript_CostumeSwap);
        object->SetDef(geom);
        for (EntityComponent* weapon = GetComponent(kComp_Weapon); weapon;
             weapon = GetComponent(kComp_Weapon, weapon))
            Component10SetAlternate(weapon, alternate);
        if (WorldFlag(kFlag_LargeBounds))
            object->SetBoundingRadius(20.0f);
        break;
    }

    if (flags3C8 & 0x01)
        return;

    if (name == kChar_Murray) {
        // Murray's outfit is an anim script state.
        uint32_t outfit = ProfileSelection(profile, kSel_Murray);
        if (outfit == 0)
            outfit = kDefaultOutfit;
        if (animScript) {
            ape::ApeAnimScriptState* state = animScript->GetState();
            if (!state || state->GetNameHash() != outfit)
                animScript->SetState(outfit);
        }
    } else if (name == kChar_Sly) {
        // Sly's cane is a weapon entity.
        Entity* weapon = WeaponEntity();
        const uint32_t current = (weapon && weapon->def) ? weapon->def->nameHash : 0;
        uint32_t selected = ProfileSelection(profile, kSel_Weapon);
        if (selected == 0)
            selected = kDefaultWeapon;
        if (current != selected)
            AttachWeapon(selected);
        if (selected == kDefaultWeapon) {
            classBits &= ~kClass_CustomWeapon;
        } else {
            classBits |= kClass_CustomWeapon;
            if (skinMode == kSkin_Variant1) {
                skinMode = kSkin_Default;
                UpdateSkin(true);
            }
        }
    }
}

// @func 0x0011FCC0 Character::FindAimUiObjects
void Character::FindAimUiObjects()
{
    const CharacterDef* charDef = DefOf(this);
    if (!aimArcObject) {
        ape::world::ApeGeomDef* arcDef = FindGeomDef(charDef->aimArcName);
        ape::world::ApeObj* arc = arcDef ? CreateGeomInstance(arcDef, true) : nullptr;
        if (!arc) {
            if (charDef->aimArcName != 0)
                ape::TempFormat("couldn't find aim UI arc object '%s'.", ape::TempHexString(charDef->aimArcName));
        } else {
            aimArcObject = arc;
            arc->SetVisible(false, false);
            uint8_t color[4];
            CharacterHudColor(def, color);
            SetGeomMaterialColor(arc, color);
        }
    }
    if (!aimEndObject) {
        ape::world::ApeGeomDef* endDef = FindGeomDef(charDef->aimEndName);
        ape::world::ApeObj* end = endDef ? CreateGeomInstance(endDef, false) : nullptr;
        if (!end) {
            if (charDef->aimEndName != 0)
                ape::TempFormat("couldn't find aim UI endpoint object '%s'.", ape::TempHexString(charDef->aimEndName));
        } else {
            aimEndObject = end;
            end->SetVisible(false, false);
        }
    }
}

// -- tint ---------------------------------------------------------------------------

// @func 0x0011FFF0 Character::UpdateTint
void Character::UpdateTint(float t, bool force)
{
    const float blend = 1.0f - DampFactor(1.0f - objects::g_characterOutlineInterp.Get(), t);
    uint8_t color[4];
    for (int i = 0; i < 4; ++i) {
        const float from = ByteToUnit(tintColor[i]);
        const float to = ByteToUnit(tintTargetColor[i]);
        color[i] = uint8_t(int(((to - from) * blend + from) * 255.0f));
    }
    const float amount = (tintTargetAmount - tintAmount) * blend + tintAmount;

    const bool changed = !std::equal(color, color + 4, tintColor) || amount != tintAmount;
    if (!force && !changed)
        return;

    for (EntityComponent* props = GetComponent(kComp_Props); props; props = GetComponent(kComp_Props, props)) {
        for (uint32_t i = 0; i < Component15ObjectCount(props); ++i) {
            if (ape::world::ApeObj* prop = Component15Object(props, i))
                ObjectSetTint(amount, prop, color);
        }
    }
    if (classBits & kClass_NoTint) {
        const uint8_t none[4] = {};
        ObjectSetTint(0.0f, object, none);
    } else {
        ObjectSetTint(amount, object, color);
    }
    std::copy(color, color + 4, tintColor);
    tintAmount = amount;
}

// @func 0x00120338 Character::SetTint
void Character::SetTint(float amount, const uint8_t color[4], bool immediate)
{
    std::copy(color, color + 4, tintTargetColor);
    tintTargetAmount = amount;
    if (immediate) {
        std::copy(color, color + 4, tintColor);
        tintAmount = amount;
        UpdateTint(0.0f, true);
    }
    if (!children)
        return;
    for (EntityChildLink& link : *children)
        link.child->SetTint(amount, color, immediate);
}

// -- setup ----------------------------------------------------------------------------

// @func 0x00120490 Character::InitAnimation
void Character::InitAnimation()
{
    if (animController) {
        AnimControllerSetFlag(animController, 0x200, DefOf(this)->forwardRootMotion);
        if (classBits & 1)
            AnimControllerSetFlag(animController, 0x400, false);
        AnimControllerSetEventSink(animController, this);
        if (EntityComponent* component = GetCharacterComponent())
            CharacterCompSetAnimController(component, animController);
    }
    UpdateSkin(false);
    if (EntityComponent* component = EntityComponent11(this))
        Component11Refresh(component);
}

// NOTE: PC only. The lines have no end time in the HUD. The console only forgets
// them when the character is exchanged or changes its costume: "Interact" or
// "Bomb" then stayed on the screen for the next character.
void Character::DropAbilityPrompts()
{
    for (int s = 0; s < 3; ++s) {
        if (abilityPrompts[s].ability >= 0 && (classBits & 1))
            hud::ShowByName(AbilityPromptHudName(s), false, true, false);
        abilityPrompts[s].ability = -1;
    }
}

// @func 0x001205FC Character::RefreshAbilities
void Character::RefreshAbilities()
{
    const CharacterDef* charDef = DefOf(this);
    abilities = AbilitySet{};
    for (int i = 0; i < kAbilityCount; ++i) {
        if (charDef->abilityBits[i >> 5] & (1u << (i & 31)))
            abilities.state[i] |= kAbility_Available;
    }
    DropAbilityPrompts();

    // Only players learn more than their definition gives them.
    if (!(classBits & 1))
        return;
    const uint32_t player = PlayerSlot() & 0xFF;
    for (int i = 0; i < kAbilityCount; ++i) {
        if (LevelPlayerHasAbility(player, i))
            abilities.state[i] |= kAbility_Available;
    }
    if (charDef->characterName == 0)
        return;

    const uint8_t profile = PlayerProfileIndex(player);
    uint32_t bought[kAbilityCount];
    const uint32_t count = PurchasedAbilities(charDef->characterName, bought, kAbilityCount);
    for (uint32_t i = 0; i < count; ++i) {
        if (bought[i] == 0)
            continue;
        const int index = AbilityIndex(bought[i]);
        if (index >= 0)
            abilities.state[index] |= kAbility_Available;
    }

    // The selected outfit of some characters grants one more ability.
    uint32_t selection = 0;
    switch (charDef->characterName) {
    case kChar_Bentley: selection = ProfileSelection(profile, kSel_Bentley); break;
    case kChar_DF0611F9: selection = ProfileSelection(profile, kSel_DF0611F9); break;
    case kChar_Murray: selection = ProfileSelection(profile, kSel_Murray); break;
    default: break;
    }
    if (selection != 0) {
        // NOTE: the console indexes with -1 when the name is not in the table.
        const int index = AbilityIndex(selection);
        if (index >= 0)
            abilities.state[index] |= kAbility_Available;
    }
}

// @func 0x00121E8C Character::SetReference1A4
void Character::SetReference1A4(Entity* entity)
{
    SetCountedReference(reference1A4, entity);
}

// @func 0x00121F10 Character::SetReference1AC
void Character::SetReference1AC(Entity* entity)
{
    SetCountedReference(reference1AC, entity);
}

// -- release and reset ------------------------------------------------------------------

namespace {

// World callback (0x00130430, queued on the game world's list 12 when a
// character leaves): characters with a fade in progress go back on the
// fade update list (entity list B) unless they are on it already.
void RequeueFadingCharacter(void* owner, Entity* entity)
{
    (void)owner;
    auto* character = static_cast<Character*>(entity);
    if (!character || !(character->flags3C8 & (Character::kFlag3C8_FadeA | Character::kFlag3C8_FadeB |
                                                Character::kFlag3C8_FadeBuffer)))
        return;
    for (uint32_t i = EntityCount(kList_B); i-- > 0;) {
        if (EntityAt(kList_B, i) == character)
            return;
    }
    RegisterEntity(kList_B, character);
}

} // namespace

// @func 0x00130430 Character::RequeueFading (world callback)
void Character::QueueFadeRequeue()
{
    GameWorldQueueCallback(12, &RequeueFadingCharacter, this, this);
}

// @func 0x00122518 Character::Release
bool Character::Release(bool kill)
{
    if (kill) {
        DropAbilityPrompts();
        QueueFadeRequeue();
        UnregisterEntity(kList_B, this);
        EntityShutdown(this);
        SetCarried(nullptr, nullptr, nullptr, nullptr, true);
        SetCountedReference(reference1AC, nullptr);
        SetCountedReference(reference1A4, nullptr);
        field_17C = nullptr;
        cachedComponents[0] = cachedComponents[1] = cachedComponents[2] = nullptr;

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

        if (animScript198) {
            DetachAnimScript(animScript198);
            animScript198 = nullptr;
        }
        if (animScript19C) {
            DetachAnimScript(animScript19C);
            animScript19C = nullptr;
        }
        for (void*& script : animScripts) {
            if (script) {
                DetachAnimScript(script);
                script = nullptr;
            }
        }
        if (aimArcObject) {
            aimArcObject->Release();
            aimArcObject = nullptr;
        }
        if (aimEndObject) {
            aimEndObject->Release();
            aimEndObject = nullptr;
        }
        // Each watcher takes itself off the list.
        while (watchers530.Count() != 0)
            watchers530[0]->ForgetCharacter(this);
        watchers530.Clear();
    }
    return ScriptedEntity::Release(kill);
}

// @func 0x00122830 Character::ResetState
void Character::ResetState()
{
    EntitySetState(this, 0, 0);
    for (EntityComponent* physics = GetComponent(kComp_00); physics; physics = GetComponent(kComp_00, physics)) {
        PhysicsCompReset(physics);
        PhysicsCompResetAfterSwap(physics);
    }
    for (EntityComponent* props = GetComponent(kComp_Props); props; props = GetComponent(kComp_Props, props))
        Component15Reset(props);
    field_1B4 = 0.0f;
    poisonTime = 0.0f;
    if (aimArcObject)
        aimArcObject->SetVisible(false, false);
    if (aimEndObject)
        aimEndObject->SetVisible(false, false);
}

// -- carrying ----------------------------------------------------------------------------

namespace {

constexpr uint64_t kClass_Carrying = 0x8000;           // bit 15 (also picks skin variant 4)
constexpr uint64_t kClass_HeavyCarry = 1ull << 39;     // the carried entity blocks two abilities
constexpr uint64_t kClass_Carried = 0x20000;           // bit 17, on the carried entity
// Abilities blocked while carrying something heavy. NOTE: names from the
// ability table order (indices 2 and 3).
constexpr int kAbility_BlockedByCarry[] = { 2, 3 };

// Message posted when something is picked up. NOTE: names unknown.
constexpr uint32_t kMsgKey_PickedUp = 0x600AE700u;
constexpr uint32_t kMsg_EntityCarried = ape::NameHash("EntityCarried");

// Quaternion of Euler angles in degrees (x, y, z), composed as the console's
// carry setup does.
ape::Vec4 QuatFromEulerDegrees(const ape::Vec3& angles)
{
    constexpr float kDegToRad = 0.017453292f;
    const float hx = angles.x * kDegToRad * 0.5f;
    const float hy = angles.y * kDegToRad * 0.5f;
    const float hz = angles.z * kDegToRad * 0.5f;
    const float cx = ape::FastCos(hx), cy = ape::FastCos(hy), cz = ape::FastCos(hz);
    const float sx = ape::FastSin(hx), sy = ape::FastSin(hy), sz = ape::FastSin(hz);
    return { sy * sz * cx + cy * cz * sx,
             cz * sy * cx + cy * sz * sx,
             cy * sz * cx - cz * sy * sx,
             cy * cz * cx - sy * sz * sx };
}

} // namespace

// @func 0x00121FA8 Character::SetCarried
void Character::SetCarried(Entity* entity, const uint32_t* part, const ape::Vec3* offset,
                           const ape::Vec4* rotation, bool parentRotation)
{
    if (entity == carried)
        return;
    const CharacterDef* charDef = DefOf(this);

    if (carried) {
        if (classBits & kClass_HeavyCarry) {
            for (int index : kAbility_BlockedByCarry)
                abilities.state[index] &= ~kAbility_Blocked;
        }
        carried->SetFlag80(false);
        carried->SetAlpha(0xFF, true, true, false);
        DetachChild(carried);
        carried->Release(false);
        carried->classBits &= ~kClass_Carried;
        carried = nullptr;
    }

    if (entity) {
        carried = entity;
        EntityChildLink link;
        link.child = entity;
        link.partName = part ? *part : charDef->move.carryAttachBone;
        const ape::Vec3& at = offset ? *offset : charDef->move.carryAttachOffset;
        link.offset = { at.x, at.y, at.z, link.offset.pad };
        link.rotation = rotation ? *rotation : QuatFromEulerDegrees(charDef->move.carryAttachRot);
        link.flags = kChild_RestoreState | (parentRotation ? kChild_ParentRotation : 0u);
        EntityAttachChild(this, link);

        classBits |= kClass_Carrying;
        EntityPostScriptMessage(this, kMsgKey_PickedUp, kMsg_EntityCarried, entity->nameHash);
        entity->SetFlag80(true);
        entity->AddRef();
        entity->classBits |= kClass_Carried;
        if (entity->listener && ListenerIsHeavy(entity->listener)) {
            for (int index : kAbility_BlockedByCarry)
                abilities.state[index] |= kAbility_Blocked;
            classBits |= kClass_HeavyCarry;
        }
    }

    if (!carried) {
        skinMode = kSkin_Default;
        classBits &= ~(kClass_Carrying | kClass_HeavyCarry);
    } else {
        classBits |= kClass_Carrying;
        if (carried->listener && ListenerIsHeavy(carried->listener))
            classBits |= kClass_HeavyCarry;
    }
}

// @func 0x001244A4 Character::DropCarried
void Character::DropCarried(bool release)
{
    Entity* held = carried;
    if (!held)
        return;
    EntityListener* listener = held->listener;
    if (listener)
        ListenerOnDropped(listener, DefOf(this)->move.carryDamageVelocity);
    SetCarried(nullptr, nullptr, nullptr, nullptr, true);
    if (!listener && release)
        held->Release(true);
}

// -- opacity -------------------------------------------------------------------------------

namespace {

// Tint amount the opacity path uses. NOTE: what the value means to the
// material is not known.
constexpr float kOpacityTintAmount = 7.25f;

// Children that fade with their parent have entity type bit 70 (+0xC8 bit 6).
bool FadesWithParent(const Entity* child)
{
    return child && (child->typeBits[2] & 0x40);
}

} // namespace

// @func 0x001241A0 Character::SetOpacity
void Character::SetOpacity(uint8_t alpha)
{
    opacity = alpha;
    flags3C8 &= ~kFlag3C8_FadeBuffer;
    if (fadeBuffer) {
        ape::MemFree(fadeBuffer);
        fadeBuffer = nullptr;
    }
    const uint8_t color[4] = { opacityColor[0], opacityColor[1], opacityColor[2], opacity };
    opacityColor[3] = opacity;
    SetTint(kOpacityTintAmount, color, true);
    SetAlpha(opacity, false, false, true);
    if (object)
        RenderObjectSetLodField(object, lodField);
    if (!children)
        return;
    for (EntityChildLink& link : *children) {
        Entity* child = link.child;
        if (FadesWithParent(child) && child->object) {
            EntitySetFadeAlpha(child, false, opacity, true);
            ObjectSetTint(kOpacityTintAmount, child->object, color);
        }
    }
}

// @func 0x00123F70 Character::ApplyFadeBuffer
void Character::ApplyFadeBuffer()
{
    ObjectApplyAlphaBuffer(object, fadeBuffer, opacity);
    if (!children)
        return;
    for (EntityChildLink& link : *children) {
        if (FadesWithParent(link.child))
            EntityApplyFadeBuffer(link.child);
    }
}

// @func 0x001243D0 Character::ResetFade
void Character::ResetFade()
{
    SetTint(kOpacityTintAmount, opacityColor, true);
    EntityComponent* driver = GetComponent(kComp_17);
    if (driver) {
        // FX modes 2-5 (electricity, fire, poison, ice) tint the character.
        const uint32_t state = FxCurrentMode(driver);
        if (state > 1 && state < 6) {
            FxSetMode(driver, 0);
            SetOpacity(0xFF);
            flags3C8 |= kFlag3C8_Opaque;
        }
    }
    poisonTime = 0.0f;
    classBits &= ~uint64_t(0x40);
}

// -- activity --------------------------------------------------------------------------------

namespace {
constexpr uint32_t kComp_24 = 0x24;
// Anim event sent to the character component's controller when the
// character is deactivated. NOTE: name unknown.
constexpr uint32_t kAnimEvent_Deactivated = 0x001F3381u;
} // namespace

// @func 0x00124598 Character::SetActive
void Character::SetActive(bool active)
{
    if (EntityComponent* physics = GetComponent00()) {
        if (!(classBits & 1)) {
            PhysicsCompSetBodyEnabled(physics, !active);
        } else {
            physics->SetOption(!active);
            if (!active)
                PhysicsCompSetBodyEnabled(physics, true);
            else
                field_17C = controller;
        }
    }
    for (EntityComponent* weapon = GetComponent(kComp_Weapon); weapon; weapon = GetComponent(kComp_Weapon, weapon))
        Component10SetHidden(weapon, !active);

    if (active) {
        DropCarried(true);
        if (EntityComponent* holder = EntityComponent03(this))
            holder->ResetState();
        if (EntityComponent* comp25 = EntityComponent25(this))
            comp25->ResetState();
        if (EntityComponent* comp24 = GetComponent(kComp_24))
            Component24Reset(comp24);
        ResetFade();
        if (EntityComponent* character = GetCharacterComponent())
            CharacterCompSendAnimEvent(character, kAnimEvent_Deactivated);
        SetCountedReference(reference1A4, nullptr);
        classBits &= ~uint64_t(0x80004);
    }
    Entity::SetActive(active);
    ApplyProfileCostume(true);
}

// @func 0x00124A04 Character::SetRenderId
void Character::SetRenderId(uint32_t id)
{
    if (PhysicsWorldPresent()) {
        EntityComponent* physics = GetComponent00();
        if (void* body = physics ? PhysicsCompRigidBody(physics) : nullptr)
            RigidBodySetCollisionGroup(body, id);
    }
    Entity::SetRenderId(id);
}

// -- damage ---------------------------------------------------------------------------------

namespace {

// Damage types handed to ApplyDamage per hit category. NOTE: names unknown;
// the actor base uses the same values.
constexpr uint32_t kType_PhysicsImpact = ape::NameHash("Impact");  // category 0
constexpr uint32_t kType_Melee = ape::NameHash("Melee");  // category 1
constexpr uint32_t kType_Blast = ape::NameHash("Blast");  // category 2
constexpr uint32_t kType_Environment = ape::NameHash("environmental");  // category 3
constexpr uint32_t kType_Projectile = ape::NameHash("Projectile");  // category 4
// Damage type that posts no "damaged" game event. NOTE: name unknown.
constexpr uint32_t kType_Silent = 0x20CE2C3Au;

// Hit reactions with their own environment scale. NOTE: names unknown.
constexpr uint32_t kReaction_Fire = ape::NameHash("Fire");
constexpr uint32_t kReaction_Electric = ape::NameHash("Electric");
constexpr uint32_t kReaction_Poison = ape::NameHash("Poison");

// Entity type bits used to find who is behind a hit.
constexpr uint32_t kType_CharacterBit = 0x08;     // +0xC0 bit 3
constexpr uint32_t kType_ThrownBit = 0x20;        // +0xC0 bit 5 (owner at +0x1AC)
constexpr uint32_t kType_OwnedBit = 0x1000;       // +0xC0 bit 12 (owner at +0x188)
constexpr uint32_t kType_SpawnedBit = 0x04;       // +0xC0 bit 2 (owner at +0x190)
constexpr uint32_t kType_EnvironmentBit = 0x10000000;   // +0xC0 bit 28: no reaction scaling

// Class bits of the friendly-fire rule.
constexpr uint64_t kClass_Disguised = 0x20;          // bit 5: disguised (on the other team; full damage)
constexpr uint64_t kClass_HurtsFriends = 0x8000000;     // bit 27 on the attacker

bool IsCharacterEntity(const Entity* entity)
{
    return entity && (entity->typeBits[0] & kType_CharacterBit);
}

// Character responsible for a hit: the source itself, or the character that
// threw, owns or spawned it.
Entity* AttackingCharacter(Entity* source)
{
    if (!source)
        return nullptr;
    Entity* owner = source;
    const uint32_t type = source->typeBits[0];
    if (type & kType_ThrownBit)
        owner = HitSourceOwner(source, kHitOwner_Thrower);
    else if (type & kType_OwnedBit)
        owner = HitSourceOwner(source, kHitOwner_Owner);
    else if (type & kType_SpawnedBit)
        owner = HitSourceOwner(source, kHitOwner_Spawner);
    return IsCharacterEntity(owner) ? owner : nullptr;
}

uint32_t TeamOf(const Entity* entity) { return (entity->flags >> 22) & 3; }

} // namespace

// Friendly fire between characters of one team is scaled down (the
// Entity.Character.Damage.GlobalFriendly tuning), unless the victim always
// takes full damage or the attacker always hurts friends.
bool Character::IsFriendlyHit(const Entity* attacker) const
{
    return attacker && TeamOf(this) == TeamOf(attacker) && !(classBits & kClass_Disguised) &&
           !(attacker->classBits & kClass_HurtsFriends);
}

// @func 0x00126E04 Character::OnHitCategory0
// Physics impacts: the impact speed times the scalar of keyframed or of
// dynamic bodies (by the mass of the body that hit).
void Character::OnHitCategory0(EntityHitRecord& hit)
{
    if (!ReceiveHit(hit))
        return;
    void* otherBody = HitOtherBody(hit);
    if (!otherBody)
        return;
    Entity* attacker = AttackingCharacter(hit.source);
    if (attacker == this)
        return;

    float amount;
    if (RigidBodyIsKeyframed(otherBody))
        amount = hit.data.collision.speed * damage.impactScalarKey;
    else
        amount = hit.data.collision.speed * RigidBodyMass(otherBody) * damage.impactScalarDyn;
    if (attacker && IsFriendlyHit(attacker))
        amount *= objects::g_characterDamageGlobalFriendly;
    ApplyDamage(amount, attacker, hit, kType_PhysicsImpact);
}

// @func 0x00127048 Character::OnHitCategory1
void Character::OnHitCategory1(EntityHitRecord& hit)
{
    if (!ReceiveHit(hit))
        return;
    float amount = hit.data.impact.damage * damage.melee;
    float scale = 1.0f;
    if (hit.reaction == kReaction_Fire)
        scale = damage.environmentFire;
    else if (hit.reaction == kReaction_Electric)
        scale = damage.environmentElectric;

    Entity* source = hit.source;
    if (IsCharacterEntity(source)) {
        // Friendly melee: players hurt their own team only through their
        // own (non-player) hits, and the friendly scale caps the reaction scale.
        const bool fromPlayer = (hit.flags & EntityHitRecord::kHit_FromPlayer) != 0;
        if (TeamOf(this) == TeamOf(source) && (!fromPlayer || TeamOf(this) == 0) &&
            !(classBits & kClass_Disguised) && !(source->classBits & kClass_HurtsFriends) &&
            objects::g_characterDamageGlobalFriendly <= scale)
            scale = objects::g_characterDamageGlobalFriendly;
        amount *= scale;
    }
    if (scale != 0.0f) {
        ApplyDamage(amount, source, hit, kType_Melee);
        RecordMeleeHit(this, hit);
    }
}

// @func 0x001271D8 Character::OnHitCategory2
// Blasts: full damage inside the inner radius, falling off to the outer one.
void Character::OnHitCategory2(EntityHitRecord& hit)
{
    if (!ReceiveHit(hit))
        return;
    const auto& blast = hit.data.blast;
    float falloff = 1.0f;
    if (blast.innerRadius < blast.distance && blast.innerRadius < blast.outerRadius)
        falloff = (blast.outerRadius - blast.distance) / (blast.outerRadius - blast.innerRadius);
    float amount = blast.damage * falloff * damage.blast;

    Entity* source = hit.source;
    Entity* attacker = IsCharacterEntity(source) ? source : nullptr;
    // A character's own thrown explosive never hurts it.
    if (source && (source->typeBits[0] & kType_ThrownBit) && ThrownBySelf(source, this))
        amount = 0.0f;
    if (attacker && IsFriendlyHit(attacker))
        amount *= objects::g_characterDamageGlobalFriendly;
    ApplyDamage(amount, attacker, hit, kType_Blast);
    hit.flags |= EntityHitRecord::kHit_Fatal;
}

// @func 0x00127358 Character::OnHitCategory3
// Environment damage, scaled by the kind of reaction (fire, electricity,
// poison) unless the source is an environment entity.
void Character::OnHitCategory3(EntityHitRecord& hit)
{
    if (!ReceiveHit(hit))
        return;
    Entity* source = hit.source;
    float scale = 1.0f;
    if (!source || !(source->typeBits[0] & kType_EnvironmentBit)) {
        if (hit.reaction == kReaction_Electric)
            scale = damage.environmentElectric;
        else if (hit.reaction == kReaction_Fire)
            scale = damage.environmentFire;
        else if (hit.reaction == kReaction_Poison)
            scale = damage.environment * objects::g_characterPoisonDamageRatio;
        else
            scale = damage.environment;
    }
    float amount = hit.data.knock.amount * scale;
    if (IsCharacterEntity(source) && TeamOf(this) == TeamOf(source) &&
        (!(classBits & kClass_Disguised) || scale <= 0.0f) && !(source->classBits & kClass_HurtsFriends))
        amount *= objects::g_characterDamageGlobalFriendly;
    ApplyDamage(amount, source, hit, kType_Environment);
}

// @func 0x001274D4 Character::OnHitCategory4
void Character::OnHitCategory4(EntityHitRecord& hit)
{
    if (!ReceiveHit(hit))
        return;
    Entity* source = hit.source;
    float amount = hit.data.projectile.damage * damage.projectile;
    if (IsCharacterEntity(source) && IsFriendlyHit(source))
        amount *= objects::g_characterDamageGlobalFriendly;
    ApplyDamage(amount, source, hit, kType_Projectile);
}

// @func 0x001275B8 Character::Damage
bool Character::Damage(float amount, Entity* source, uint32_t type)
{
    if (health <= 0.0f)
        return false;
    const bool isPlayer = (classBits & 1) != 0;
    if (isPlayer && objects::g_cheatInvulnerable) {
        amount = 0.0f;
    } else if (!isPlayer && listener) {
        // AI characters that ignore damage, and neutral ones, take none.
        if (ListenerIgnoresDamage(listener) || (TeamOf(this) == 0 && !(classBits & kClass_HurtsFriends)))
            amount = 0.0f;
    }
    const bool alive = ScriptedEntity::Damage(amount, source, type);
    if (amount > 0.0f) {
        DropCarried(false);
        if (isPlayer)
            GameWorldPlayerDamaged(PlayerSlot() & 0xFF);
        else if (classBits & kClass_400000)
            GameWorldNpcDamaged(this);
        if (type != kType_Silent)
            GameWorldPostEntityEvent(uint8_t(PlayerSlot()), 0x10, this);
    }
    return alive;
}

namespace {
// Ability a spline attach kind needs (0x00ACAB74, by layer 1 state of state 3).
constexpr int kSplineAttachAbility[14] = {17, 18, 19, 20, 21, 22, 23, 24, 24, 25, 26, 38, 27, 28};
constexpr uint32_t kDef_Sly = 0x00014120u;
constexpr uint8_t kState0_OnSpline = 3;
constexpr uint8_t kState0_5 = 5;   // NOTE: name unknown; keeps a disguise on respawn
constexpr uint64_t kClass_Disguise = 0x20;
constexpr uint64_t kClass_800000 = 0x800000;
constexpr uint8_t kPlayer_Undisguised = 0x40;   // GamePlayer::flags NOTE: name from use

bool BitSet(const goals::GoalBlob& blob, int index)
{
    return blob.data && (blob.data[index >> 3] & (1u << (index & 7))) != 0;
}
} // namespace

// @func 0x0012C250 Character::RespawnAtRestorePoint
void Character::RespawnAtRestorePoint()
{
    if (EntityComponent* reaction = EntityComponent03(this))
        reaction->ResetState();
    field_1B4 = objects::g_characterReactInvulnerableTime.Get();

    // A disguise that cannot ride the restored spline is dropped.
    if ((classBits & kClass_Disguise) && restoreStates[0] == kState0_OnSpline && restoreStates[1] < 14 &&
        !abilities.IsUsable(kSplineAttachAbility[restoreStates[1]]) && GetState(0) != kState0_5) {
        SwapCharacter(FindEntityDef(kDef_Sly), false);
        GamePlayer& player = g_game->Player(int(PlayerSlot()));
        player.flags |= kPlayer_Undisguised;
        player.meter = 0.0f;
    }

    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    if (physics) {
        physics->SetBodyEnabled(false);
        physics->SetBodyEnabled(true);
    }

    // The tracked goal's checkpoint may move the point.
    bool settle = false;
    GamePlayer& player = g_game->Player(int(PlayerSlot()));
    game::JobManager* jobs = game::GetJobManager();
    if (goals::Goal* goal = jobs ? jobs->trackedGoal : nullptr) {
        int index = goal->CheckpointIndexOf(player.character);
        if (index == -1)
            index = player.field_02;
        const uint32_t entityName = goal->field_8F4[9 + index];
        if (entityName) {
            if (Entity* marker = FindEntity(entityName)) {
                float height;
                std::memcpy(&height, &goal->field_8F4[18 + index], sizeof(height));
                restoreTransform = marker->transform;
                restoreStates[0] = restoreStates[1] = 0;
                field_282[0] = field_282[1] = 0;
                restoreSpline = nullptr;
                restoreSplineT = 0.0f;
                restoreTransform.translation.y += height;
                settle = BitSet(goal->blobs[1], index);
            }
        } else if (BitSet(goal->blobs[0], index)) {
            const uint32_t pointName = goal->Field8F4(index);
            if (pointName) {
                if (ape::world::ApeObj* point =
                        ape::world::FindObject(pointName, ape::world::kObjType_PointInstance)) {
                    restoreTransform = point->GetLocal();
                    restoreStates[0] = restoreStates[1] = 0;
                    field_282[0] = field_282[1] = 0;
                    restoreSpline = nullptr;
                    restoreSplineT = 0.0f;
                    settle = BitSet(goal->blobs[1], index);
                }
            }
        }
    }

    physics->SetMovementMode(components::kPhysMode_Ground);
    SetTransform(restoreTransform);
    SetState(0, restoreStates[0]);
    SetState(1, restoreStates[1]);
    if (settle)
        SettleAfterTeleport();
    else if (restoreStates[0] == kState0_OnSpline)
        ResumeRestoreSpline();

    if (GameCamera* camera = g_game->camera) {
        camera->RestartBlend(-1.0f);
        camera->resetTimer = 0.1f;
        camera::CameraMode* mode = camera->TopMode();
        while (mode) {
            camera::CameraMode* below = camera->ModeBelow(mode);
            if (mode->GetType() == camera::kCamMode_Default)
                static_cast<camera::DefaultCameraMode*>(mode)->LoadTargetSettings();
            else
                camera->RemoveMode(0.0f, mode);
            mode = below;
        }
    }
    classBits &= ~kClass_800000;
}

namespace {

// Hit reactions by the side the hit came from (front, back, left, right),
// light and heavy (more than half the maximum health) (0x00ACA8F4).
constexpr uint32_t kDirectionalReaction[2][4] = {
    {ape::NameHash("light_F"), ape::NameHash("light_B"), ape::NameHash("Light_L"), ape::NameHash("Light_R")},
    {ape::NameHash("heavy_F"), ape::NameHash("heavy_B"), ape::NameHash("heavy_L"), ape::NameHash("heavy_R")},
};
// Reaction 0x20CE2C3A plays the poison reaction; a melee hit on an enemy
// (team 1) by an attack of kind 8 (sneak) the sneak reaction. NOTE: names
// unknown.
constexpr uint32_t kReaction_Silent = 0x20CE2C3Au;
constexpr uint32_t kReaction_Sneaked = ape::NameHash("SneakAttack");
constexpr float kSideHitAngle = 0.698132f;              // 40 degrees off the x axis
constexpr uint32_t kType_EnvSourceBit = 28;             // hit source type bit: no hit stun lockout
constexpr uint64_t kClass_NoDamage = 0x800010;
constexpr uint64_t kClass_Poisoned = 0x40;
constexpr uint32_t kSourceType_400000 = 0x00400000;     // NOTE: source type bit 22, copied into the reaction data
constexpr uint8_t kState_HitReaction = 2;
constexpr uint8_t kState_Ball = 6;
constexpr uint8_t kState_WallClimb = 7;
constexpr uint32_t kBall_NoEvent = 0x10000000u;          // layer 0 word of the ball state
constexpr uint32_t kWallClimb_Hit = 0x80000000u;         // layer 1 word of the wall climb state
constexpr uint32_t kPhysInput_Knocked = 0x40000000u;     // PhysicsComponent::input.flags NOTE: name from use

// Layer 0 data of the hit reaction state (state 2).
struct HitReactionData {
    ape::Vec3 position;     // +0x00 where the hit was taken
    ape::Quat rotation;     // +0x10 the character's rotation then
    ape::Quat faceRotation; // +0x20 facing away from the attacker (or the same)
    uint8_t pad30[0x10];
    uint32_t flags;         // +0x40
    enum : uint32_t {
        kFrontHit   = 0x80000000u,   // light directional hit from the front (not environment)
        kDamaged    = 0x40000000u,
        kHitBit11   = 0x08000000u,   // EntityHitRecord::flags bit 11
        kHitBit10   = 0x04000000u,   // EntityHitRecord::flags bit 10
        kSource400000 = 0x00800000u,
    };
};

} // namespace

// @func 0x00125A80 Character::ApplyDamage
// Takes a hit: AI characters hand it to their controller; otherwise the
// character is pushed by the hit (by category), loses its aim, gadget and
// disguise, picks a hit reaction from its combat component (named by the
// hit, or by the side the hit came from) and plays it through the hit
// reaction state or as a knockback, then takes the damage. NOTE: the
// `attacker` argument is not used: the console reads hit.source.
void Character::ApplyDamage(float amount, Entity* attacker, EntityHitRecord& hit, uint32_t type)
{
    (void)attacker;
    auto* ai = static_cast<levels::ai::AIController*>(listener);
    if (ai && !ai->Slot24()) {
        // NOTE: the console leaves the kind argument unset.
        const levels::ai::AIDamageInfo info = levels::ai::MakeDamageInfo(hit);
        ai->OnDamaged(amount, 0, &info);
        return;
    }
    Entity* source = hit.source;
    const int category = hit.Category();
    auto* combat = static_cast<components::CombatComponent*>(EntityComponent03(this));
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* gadget = static_cast<components::BinocucomComponent*>(EntityGadget(this));
    const bool player = (classBits & 1) != 0;

    // Ignored hits: invulnerable or in the hit stun lockout (except from
    // environment sources), already dead, using a locked gadget, or the
    // character is out of play.
    const bool lockedOut = IsInvulnerable() || (combat && combat->Switch12()) ||
                           field_1B4 > 0.0f;
    const bool stunnable = !source || !source->HasTypeBit(kType_EnvSourceBit);
    if (!(health > 0.0f) || (lockedOut && stunnable) || (gadget && gadget->IsLocked()) ||
        (classBits & kClass_NoDamage) || IsActive()) {
        hit.flags &= ~EntityHitRecord::kHit_Fatal;
        return;
    }

    // The push of the hit.
    if (physics) {
        ape::Vec3 push = {0.0f, 0.0f, 0.0f, 0.0f};
        if (category == 1) {
            const ape::Vec3& away = hit.data.impact.direction;
            push = {-away.x * hit.data.impact.push, -away.y * hit.data.impact.push, -away.z * hit.data.impact.push, 0.0f};
        } else if (category == 2) {
            const auto& blast = hit.data.blast;
            float falloff = 1.0f;
            if (blast.distance > blast.innerRadius && blast.outerRadius > blast.innerRadius)
                falloff = (blast.outerRadius - blast.distance) / (blast.outerRadius - blast.innerRadius);
            const float strength = blast.force * falloff;
            push = {blast.pushDirection.x * strength, blast.pushDirection.y * strength,
                    blast.pushDirection.z * strength, 0.0f};
        } else if (category == 3) {
            float scale = damage.environment;
            if (hit.reaction == kReaction_Electric) {
                scale = damage.environmentElectric;
            } else if (hit.reaction == kReaction_Fire) {
                scale = damage.environmentFire;
            } else if (hit.reaction == kReaction_Poison) {
                // Poison: most of the damage comes over time.
                const float ratio = objects::g_characterPoisonDamageRatio;
                poisonTime = damage.environmentPoisonDuration;
                poisonDamageRate = hit.data.knock.amount * scale * (1.0f - ratio) / poisonTime;
                scale *= ratio;
                SetClassBit(kClass_Poisoned, true);
            }
            const float strength = hit.data.knock.knockback * physics->mass * scale;
            push = {hit.vec10.x * strength, hit.vec10.y * strength, hit.vec10.z * strength, 0.0f};
        }
        const float inv = 1.0f / physics->mass;
        physics->SetSteering({push.x * inv, push.y * inv, push.z * inv, 0.0f}, false);
    }

    if (player && game::PlayerProfileRef{g_game->players[int8_t(flags >> 24)].index}.HasAbility(game::kAbility_IncreaseDefense))
        amount -= amount * objects::g_playerAbilityIncreaseDefensePercentDamageScaled;

    auto takeDamage = [&]() {
        const bool alive = Damage(amount, source, type);
        if (alive)
            hit.flags &= ~EntityHitRecord::kHit_Fatal;
        else
            hit.flags |= EntityHitRecord::kHit_Fatal;
    };
    if (!(amount > 0.0f)) {
        takeDamage();
        return;
    }

    if (source && source->HasTypeBit(3)) {
        // NOTE: the attacker's controller slot 48 receives the victim.
        if (auto* attackerAi = static_cast<levels::ai::AIController*>(source->listener))
            attackerAi->OnTauntChance();
    }

    // Aiming: a deadly or environment hit cancels the aim; otherwise an
    // aim dodge may avoid the reaction.
    if (auto* shooting = static_cast<components::ShootingComponent*>(EntityComponent25(this))) {
        if (amount >= health || category == 3) {
            shooting->CancelAttack();
            shooting->canAttack = false;
            shooting->reticleAllowed = false;
            shooting->canAim = false;
            shooting->cooldownTimer = 0.0f;
            shooting->cooldownRunning = true;
        } else if (shooting->TryAimDodge()) {
            takeDamage();
            field_1B4 = shooting->field_BC;
            if (player)
                levels::ai::GetAIManager()->RestartAttackRecovery();
            return;
        }
    }

    // Cloak and slow time end; the gadget closes; the disguise may drop.
    if (auto* fx = static_cast<components::FxComponent*>(GetComponent(kComp_17))) {
        if (fx->CurrentMode() == 1 || fx->CurrentMode() == 7)
            fx->SetMode(0);
    }
    if (gadget) {
        gadget->SetLocked(false);
        gadget->Close();
    }
    if (objects::g_characterDamageKillCostume || amount >= health)
        EndDisguise();
    // Ending the disguise swaps the character with all its components: they are asked for again.
    combat = static_cast<components::CombatComponent*>(EntityComponent03(this));
    physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    if (player)
        levels::ai::GetAIManager()->RestartAttackRecovery();

    // Small hits do not interrupt a running reaction.
    if (!combat || (amount < health && (combat->IsReacting() || amount < combat->value44))) {
        takeDamage();
        return;
    }

    float ratio = amount / maxHealth;
    // NPC against NPC damage is scaled.
    Entity* attackerChar = category == 0 ? AttackingCharacter(source) : (IsCharacterEntity(source) ? source : nullptr);
    if (attackerChar && !player && !(attackerChar->classBits & 1))
        amount *= objects::g_characterDamageGlobalNPC;
    if (amount >= health)
        ratio = 1.0f;
    const bool heavy = ratio > 0.5f;
    const bool fatal = amount >= health && !(stateFlags & kState_Immortal);

    // The reaction: named by the hit, or by the side the hit came from.
    uint32_t reactionName = hit.reaction;
    int side = heavy ? 4 : 0;   // direction index | heavy << 2
    if (reactionName == kReaction_Silent) {
        reactionName = kReaction_Poison;
    } else if (reactionName == 0 && !player && TeamOf(this) == 1 && category == 1 && hit.data.impact.linked &&
               hit.data.impact.linked->type == components::CombatAttack::kType_Sneak) {
        reactionName = kReaction_Sneaked;
    }
    if (reactionName == 0) {
        const ape::Vec3 center = physics ? physics->BodyCenter() : transform.translation;
        ape::Vec3 toHit = {0.0f, 0.0f, 0.0f, 0.0f};
        const ape::Vec3& from = (category == 1 && source) ? source->transform.translation : hit.vec10;
        if (category <= 2)
            toHit = {from.x - center.x, from.y - center.y, from.z - center.z, 0.0f};
        ape::Matrix34InvRotateVectorInPlace(toHit, transform);
        const float length = std::sqrt(toHit.x * toHit.x + toHit.y * toHit.y + toHit.z * toHit.z);
        if (length >= 1e-05f) {
            toHit = {toHit.x / length, toHit.y / length, toHit.z / length, 0.0f};
            int direction;
            if (crt::ACosF(std::fmin(std::fabs(toHit.x), 1.0f)) < kSideHitAngle)
                direction = toHit.x < 0.0f ? 3 : 2;
            else
                direction = toHit.z < 0.0f ? 1 : 0;
            side = direction | (heavy ? 4 : 0);
        }
        reactionName = kDirectionalReaction[heavy ? 1 : 0][side & 3];
    }
    components::CombatReaction* const* found = combat->reactions.Find(reactionName);
    components::CombatReaction* reaction = found ? *found : nullptr;
    if (!reaction) {
        found = combat->reactions.Find(0);
        reaction = found ? *found : nullptr;
        side = 0;
    }
    if (!reaction) {
        takeDamage();
        return;
    }

    ape::Matrix34 frame = transform;
    if (GetState(0) == kState_WallClimb && side < 4 && ratio <= 0.5f) {
        // Light hits on a wall: the climb state shakes.
        SetState(1, kState_WallClimb);
        auto* word = reinterpret_cast<uint32_t*>(StateData(1));
        *word = (*word & ~kWallClimb_Hit) | (ratio > 0.0f ? kWallClimb_Hit : 0u);
    } else {
        if (physics) {
            // Knockback: the reaction's launch (or its death reaction's,
            // for a deadly hit on a wall), in a frame facing the attacker.
            ape::Vec3 knock = {reaction->field_50, reaction->field_54, reaction->knockbackSpeed, 0.0f};
            if (GetState(0) == kState_WallClimb && amount >= health && knock.y <= 0.0f) {
                if (components::CombatReaction* const* death = components::CombatReactions().Find(reaction->reactionDeath);
                    death && *death)
                    knock = {(*death)->field_50, std::fmax((*death)->field_54, 1.0f), (*death)->knockbackSpeed, 0.0f};
            }
            if (std::fabs(knock.x) >= 1e-05f || std::fabs(knock.y) >= 1e-05f || std::fabs(knock.z) >= 1e-05f) {
                if (source) {
                    const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};
                    const ape::Vec3& at = source->transform.translation;
                    const float dx = at.x - transform.translation.x;
                    const float dz = at.z - transform.translation.z;
                    ape::Vec3 x = {up.y * dz, up.z * dx - up.x * dz, -up.y * dx, 0.0f};
                    const float length = std::sqrt(x.x * x.x + x.y * x.y + x.z * x.z);
                    if (length > 1e-05f) {
                        x = {x.x / length, x.y / length, x.z / length, 0.0f};
                        frame.xAxis = x;
                        frame.yAxis = up;
                        frame.zAxis = {x.y * up.z - x.z * up.y, x.z * up.x - x.x * up.z, x.x * up.y - x.y * up.x, 0.0f};
                    }
                }
                const ape::Vec3 launch = {
                    frame.xAxis.x * knock.x + frame.yAxis.x * knock.y + frame.zAxis.x * knock.z,
                    frame.xAxis.y * knock.x + frame.yAxis.y * knock.y + frame.zAxis.y * knock.z,
                    frame.xAxis.z * knock.x + frame.yAxis.z * knock.y + frame.zAxis.z * knock.z, 0.0f};
                if (launch.y > 0.0f) {
                    physics->SetMovementMode(components::kPhysMode_Air);
                    physics->input.flags |= kPhysInput_Knocked;
                }
                // NOTE: as on the console, a freezing reaction adds to the
                // pending launch instead of replacing it.
                physics->SetSteering(launch, !(reaction->flags & components::CombatReaction::kReact_Freeze));
            }
        }

        // The hit reaction state.
        if (GetState(0) == kState_Ball && fatal) {
            *reinterpret_cast<uint32_t*>(StateData(0)) |= kBall_NoEvent;
        } else if (GetState(0) == kState_Ball) {
            *reinterpret_cast<uint32_t*>(StateData(0)) &= ~kBall_NoEvent;
        }
        SetState(0, kState_HitReaction);
        auto* data = reinterpret_cast<HitReactionData*>(StateData(0));
        ape::QuatFromMatrix34(data->rotation, transform);
        data->position = transform.translation;
        ape::QuatFromMatrix34(data->faceRotation, frame);
        uint32_t word = data->flags & ~(HitReactionData::kFrontHit | HitReactionData::kDamaged |
                                        HitReactionData::kHitBit11 | HitReactionData::kHitBit10 |
                                        HitReactionData::kSource400000);
        if (category != 3 && (side & 3) == 0)
            word |= HitReactionData::kFrontHit;
        if (ratio > 0.0f)
            word |= HitReactionData::kDamaged;
        if (hit.flags & 0x0800)
            word |= HitReactionData::kHitBit11;
        if (hit.flags & 0x0400)
            word |= HitReactionData::kHitBit10;
        if (source && (source->typeBits[0] & kSourceType_400000))
            word |= HitReactionData::kSource400000;
        data->flags = word;
    }

    // Hand the reaction to the combat component.
    field_1B4 = reaction->field_40;
    combat->state |= components::CombatComponent::kState_HitPending;
    combat->state = (combat->state & ~components::CombatComponent::kState_Fatal) | (fatal ? components::CombatComponent::kState_Fatal : 0u);
    combat->pendingReaction = reaction;
    takeDamage();
}

// -- attach projection ----------------------------------------------------------------------

namespace {
// Spline kinds the feet and the hands may grab (0x00AC8C20).
constexpr uint32_t kProjectKindMask[2] = {0xF44Cu, 0x0BB0u};
constexpr uint32_t kAttachMode_Highlights = 0x1;   // candidates: the climb highlights
constexpr uint32_t kAttachMode_AllRegrab = 0x2;    // every highlight keeps its own parameter
constexpr uint32_t kAttachMode_Screen = 0x4;       // pick the candidate nearest the screen centre
constexpr uint32_t kHighlight_KeepT = 0x4;         // highlightFlags: the highlight's parameter is used
constexpr uint8_t kState0_Air = 1;
constexpr uint32_t kAir_NoControl = 0x40000000u;   // layer 0 move flags (+0x30) of the air state
} // namespace

// @func 0x0012A840 Character::ProjectAttachSpline
ape::world::ApeSplineInstance* Character::ProjectAttachSpline(float* outT, float* outTime,
                                                              const ape::world::ApeSplineInstance* regrab)
{
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const uint32_t controlMask = AbilityControlMask(abilities, GetState(0));
    const int steps = objects::g_characterAttachProjectNSteps.Get();
    const float timeMin = objects::g_characterAttachProjectTimeMin.Get();
    float dt = 0.0f;
    if (steps > 1)
        dt = (objects::g_characterAttachProjectTimeMax.Get() - timeMin) / float(steps - 1);
    const float gScale = components::g_physicsGravityScalar.Get() * physics->gravityFactor *
                         objects::g_characterAttachGravityScalar.Get();
    const ape::Vec3 gravity = {physics->gravity.x * gScale, physics->gravity.y * gScale, physics->gravity.z * gScale, 0.0f};

    // Start velocity, steered by the stick while air control is allowed.
    ape::Vec3 velocity = GetVelocity();
    if (field_17C && GetState(0) == kState0_Air &&
        !(reinterpret_cast<const charstate::AirStateData*>(StateData(0))->moveFlags & kAir_NoControl)) {
        const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
        const float push = input->magnitude * objects::g_characterAttachProjectStickVelXZ.Get();
        velocity = {velocity.x + input->move.x * push, velocity.y + input->move.y * push,
                    velocity.z + input->move.z * push, 0.0f};
        const float speedMax = static_cast<const CharacterDef*>(def)->move.airSpeedMaxDefault;
        const float speedXZ = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
        if (speedMax < speedXZ) {
            velocity.x *= speedMax / speedXZ;
            velocity.z *= speedMax / speedXZ;
        }
    }

    ape::world::ApeSplineInstance* best = nullptr;
    float bestT = 0.0f;
    float bestTime = 0.0f;
    float bestScore = 3.4028235e38f;
    for (int pass = 0; pass < 2; ++pass) {
        const uint32_t kindMask = kProjectKindMask[pass] & controlMask;
        if (!kindMask)
            continue;
        const ape::TuningVec3& radiusMinTuning = pass == 0 ? objects::g_characterAttachProjectRadiusMinFeet
                                                           : objects::g_characterAttachProjectRadiusMinHands;
        const ape::TuningVec3& radiusMaxTuning = pass == 0 ? objects::g_characterAttachProjectRadiusMaxFeet
                                                           : objects::g_characterAttachProjectRadiusMaxHands;
        const float* radiusMax = radiusMaxTuning.Get();
        ape::Matrix34 frame = transform;

        // The feet (below the body centre) or the hands (above), moved
        // along the path to ProjectTimeMin.
        const ape::Vec3 centre = physics->BodyCenter();
        const float reach = pass == 0 ? -physics->CollisionSize().y : physics->CollisionSize().y;
        float time = timeMin;
        const float half = 0.5f * time * time;
        ape::Vec3 point = {centre.x + frame.yAxis.x * reach + velocity.x * time + gravity.x * half,
                           centre.y + frame.yAxis.y * reach + velocity.y * time + gravity.y * half,
                           centre.z + frame.yAxis.z * reach + velocity.z * time + gravity.z * half, 0.0f};
        ape::Vec3 v = {velocity.x + gravity.x * time, velocity.y + gravity.y * time, velocity.z + gravity.z * time, 0.0f};

        // Candidates and their parameters.
        ape::ApeTArray<ape::world::ApeSplineInstance*> splines;
        ape::ApeTArray<float> params;
        uint32_t keepParam = 0;   // bit per highlight index whose parameter is kept
        const int mode = objects::g_characterAttachMode.Get();
        if (mode & kAttachMode_Highlights) {
            for (int i = 0; i < 8 && highlightSplines[i]; ++i) {
                ape::world::ApeSplineInstance* spline = highlightSplines[i];
                if (!(kindMask & ape::BitMask(spline->GetKind())) || !spline->IsVisible())
                    continue;
                splines.PushBack(spline);
                params.PushBack(highlightT[i]);
                if ((highlightFlags[i] & kHighlight_KeepT) || (mode & kAttachMode_AllRegrab))
                    keepParam |= 1u << i;
            }
        } else {
            // Splines within reach of the whole path.
            ape::Vec3 end = point;
            ape::Vec3 endV = v;
            for (int i = 0; i < steps; ++i) {
                end = {end.x + endV.x * dt, end.y + endV.y * dt, end.z + endV.z * dt, 0.0f};
                endV = {endV.x + gravity.x * dt, endV.y + gravity.y * dt, endV.z + gravity.z * dt, 0.0f};
            }
            const ape::Vec3 mid = {(end.x + point.x) * 0.5f, (end.y + point.y) * 0.5f, (end.z + point.z) * 0.5f, 0.0f};
            const float dx = mid.x - point.x, dy = mid.y - point.y, dz = mid.z - point.z;
            CharacterSplineQuery query;
            query.point = mid;
            // NOTE: as on the console, half the distance from the middle to the start.
            query.radius = std::sqrt(dx * dx + dy * dy + dz * dz) * 0.5f +
                           std::max(radiusMax[0], std::max(radiusMax[1], radiusMax[2]));
            query.character = this;
            query.kindMask = kindMask;
            query.exclude = nullptr;
            auto filter = [](ape::world::ApeSplineInstance* candidate, void* user) {
                return CharacterSplineFilter(candidate, static_cast<const CharacterSplineQuery*>(user));
            };
            ape::world::CollectSplinesNear(splines, mid, filter, &query, query.radius);
            while (params.Count() < splines.Count())
                params.PushBack(0.0f);
        }

        if (mode & kAttachMode_Screen) {
            // The candidate drawn nearest the middle of the screen.
            const ape::Matrix44* viewProj = g_game && g_game->mainView ? &g_game->mainView->viewProj : nullptr;
            for (uint32_t i = 0; viewProj && i < splines.Count(); ++i) {
                ape::Vec3 at{};
                splines[i]->EvaluatePosition(params[i], at, false);
                const ape::Vec4* r = viewProj->rows;
                const float x = r[0].x * at.x + r[1].x * at.y + r[2].x * at.z + r[3].x;
                const float y = r[0].y * at.x + r[1].y * at.y + r[2].y * at.z + r[3].y;
                const float z = r[0].z * at.x + r[1].z * at.y + r[2].z * at.z + r[3].z;
                const float w = r[0].w * at.x + r[1].w * at.y + r[2].w * at.z + r[3].w;
                if (z < 0.0f)
                    continue;
                const float sx = (x / w + 1.0f) * 0.5f - 0.5f;
                const float sy = (y / w - 1.0f) * -0.5f - 0.5f;
                const float score = sx * sx + sy * sy;
                if (score < bestScore) {
                    best = splines[i];
                    bestT = params[i];
                    bestTime = 0.0f;
                    bestScore = score;
                }
            }
            continue;
        }

        const float* radiusMin = radiusMinTuning.Get();
        for (int step = 0; step < steps; ++step) {
            float radius[3] = {radiusMin[0], radiusMin[1], radiusMin[2]};
            const float along = steps > 1 ? float(step) / float(steps - 1) : 0.0f;
            if (steps > 1)
                for (int k = 0; k < 3; ++k)
                    radius[k] += along * along * (radiusMax[k] - radiusMin[k]);
            frame.translation = point;

            float t = 0.0f;
            float distance = 0.0f;
            const int index = ape::world::FindClosestSpline(splines, point, &t, &distance, nullptr, nullptr);
            if (index >= 0) {
                ape::world::ApeSplineInstance* spline = splines[size_t(index)];
                if ((keepParam & (1u << index)) && spline->GetKind() > 3 && spline->GetKind() <= 5)
                    t = params[size_t(index)];
                ape::Vec3 at{};
                spline->EvaluatePosition(t, at, false);
                distance = std::sqrt((at.x - point.x) * (at.x - point.x) + (at.y - point.y) * (at.y - point.y) +
                                     (at.z - point.z) * (at.z - point.z));
                // Reach of the step's ellipsoid towards the spline point.
                ape::Matrix34InvTransformPointInPlace(at, frame);
                const float inv = 1.0f / std::sqrt(at.x * at.x + at.y * at.y + at.z * at.z);
                const float ex = at.x * inv * radius[0], ey = at.y * inv * radius[1], ez = at.z * inv * radius[2];
                if (distance < std::sqrt(ex * ex + ey * ey + ez * ez)) {
                    float score = distance;
                    if (steps > 1)
                        score += objects::g_characterAttachProjectDistFactor.Get() * float(step) / float(steps - 1);
                    if (spline == regrab)
                        score *= objects::g_characterAttachProjectRegrabFactor.Get();
                    if (score < bestScore) {
                        best = spline;
                        bestT = t;
                        bestTime = time;
                        bestScore = score;
                    }
                }
            }
            point = {point.x + v.x * dt, point.y + v.y * dt, point.z + v.z * dt, 0.0f};
            time += dt;
            v = {v.x + gravity.x * dt, v.y + gravity.y * dt, v.z + gravity.z * dt, 0.0f};
        }
    }
    *outT = bestT;
    *outTime = bestTime;
    return best;
}

// -- animation ----------------------------------------------------------------------------------

// @func 0x001280F8 Character::SetTransformAll
void Character::SetTransformAll(const ape::Matrix34& m)
{
    if (ape::Matrix34Equal(1e-05f, m, transform))
        return;
    transform.xAxis = { m.xAxis.x, m.xAxis.y, m.xAxis.z, transform.xAxis.pad };
    transform.yAxis = { m.yAxis.x, m.yAxis.y, m.yAxis.z, transform.yAxis.pad };
    transform.zAxis = { m.zAxis.x, m.zAxis.y, m.zAxis.z, transform.zAxis.pad };
    transform.translation = { m.translation.x, m.translation.y, m.translation.z, transform.translation.pad };
    if (EntityComponent* physics = GetComponent00())
        PhysicsCompSetTransform(physics, m);
    if (listener)
        ListenerSetTransform(listener, m);
}

// @func 0x0012852C Character::ApplyRootMotion
// Called for every AI character each frame, moving or not: without the flag
// the character's own transform must stay as the AI left it.
void Character::ApplyRootMotion(float dt)
{
    if (animController) {
        const ape::Matrix34 delta = EntityRootMotionDelta(this, dt);
        const bool moved = !ape::Matrix34Equal(0.0f, delta, kIdentity);
        if (moved && (flags & kEnt_RootMotion)) {
            ape::Matrix34 world;
            ape::world::Matrix34Mul(world, delta, transform);
            EntitySetWorldTransform(this, world);
            SetLocalTransform(world);
        }
    }
    // The root animation ended: stop following it.
    if (IsAnimDone(0, false) && !IsAnimLooping(0))
        flags &= ~kEnt_RootMotion;
}

// @func 0x001287F8 Character::FindAnimClip
void* Character::FindAnimClip(uint32_t nameHash)
{
    EntityComponent* animMap = EntityComponent0E(this);
    void* clip = animMap ? AnimMapFindClip(animMap, nameHash) : nullptr;
    if (!clip)
        clip = Entity::FindAnimClip(nameHash);
    if (!clip && animMap)
        ape::TempFormat("%s: no animation clip %s", object ? object->GetName() : "<unknown>",
                        ape::TempHexString(nameHash));
    return clip;
}

// @func 0x001288C8 Character::FindAnimClipByName
// Without an animation map clips are named "<prefix>_<name>".
void* Character::FindAnimClipByName(const char* name)
{
    EntityComponent* animMap = EntityComponent0E(this);
    if (!animMap)
        return Entity::FindAnimClipByName(ape::TempFormat("%s_%s", DefOf(this)->animPrefix, name));
    void* clip = AnimMapFindClip(animMap, ape::HashNameNoCase(name));
    if (!clip)
        ape::TempFormat("%s: no animation clip %s", object ? object->GetName() : "<unknown>", name);
    return clip;
}

// @func 0x00127AB4 Character::GetUpVector
ape::Vec3 Character::GetUpVector()
{
    EntityComponent* physics = GetComponent00();
    return physics ? PhysicsCompUpVector(physics) : ape::Vec3{ 0.0f, 0.0f, 0.0f, 0.0f };
}

// @func 0x00127B3C Character::GetSideVector
ape::Vec3 Character::GetSideVector()
{
    EntityComponent* physics = GetComponent00();
    return physics ? PhysicsCompSideVector(physics) : ape::Vec3{ 0.0f, 0.0f, 0.0f, 0.0f };
}

namespace {
ape::Vec3 LocalToWorld(const ape::Matrix34& m, float x, float y, float z)
{
    return { m.translation.x + m.xAxis.x * x + m.yAxis.x * y + m.zAxis.x * z,
             m.translation.y + m.xAxis.y * x + m.yAxis.y * y + m.zAxis.y * z,
             m.translation.z + m.xAxis.z * x + m.yAxis.z * y + m.zAxis.z * z, 0.0f };
}
} // namespace

// @func 0x00127ED8 Character::SetTransform
void Character::SetTransform(const ape::Matrix34& m)
{
    if (ape::Matrix34Equal(1e-05f, m, transform))
        return;
    transform.xAxis = { m.xAxis.x, m.xAxis.y, m.xAxis.z, transform.xAxis.pad };
    transform.yAxis = { m.yAxis.x, m.yAxis.y, m.yAxis.z, transform.yAxis.pad };
    transform.zAxis = { m.zAxis.x, m.zAxis.y, m.zAxis.z, transform.zAxis.pad };
    transform.translation = { m.translation.x, m.translation.y, m.translation.z, transform.translation.pad };
    if (EntityComponent* physics = GetComponent00()) {
        const ape::Vec3 offset = PhysicsCompSideVector(physics);
        ape::Matrix34 placed = m;
        const ape::Vec3 at = LocalToWorld(m, offset.x, offset.y, offset.z);
        placed.translation = { at.x, at.y, at.z, m.translation.pad };
        PhysicsCompSetTransform(physics, placed);
    }
    if (listener)
        ListenerSetTransform(listener, m);
}

// @func 0x001277F8 Character::GetAimPoint
ape::Vec3 Character::GetAimPoint()
{
    if (EntityGetState(this, 0) == 0 && EntityGetState(this, 1) == 6) {
        if (const uint8_t* data = EntityStateData(this, 1)) {
            Entity* holder = *reinterpret_cast<Entity* const*>(data);
            if (holder && (holder->typeBits[0] & 0x1))
                return holder->GetAimPoint();
        }
    }
    float x = 0.0f, y = 1.0f, z = 0.0f;
    const auto* d = static_cast<const CharacterDef*>(def);
    if (d && d->aimOffset.x != 3.4028235e38f) {
        x = d->aimOffset.x;
        y = d->aimOffset.y;
        z = d->aimOffset.z;
    } else {
        x = 0.0f;
        z = 0.0f;
        if (EntityComponent* physics = GetComponent00()) {
            const ape::Vec3 side = PhysicsCompSideVector(physics);
            const ape::Vec3 up = PhysicsCompUpVector(physics);
            x = side.x;
            y = up.y * 1.25f + side.y;
            z = side.z;
        }
    }
    return LocalToWorld(transform, x, y, z);
}

// @func 0x00128230 Character::GetLocatorPosition
ape::Vec3 Character::GetLocatorPosition(const ape::Matrix34* locator)
{
    EntityComponent* physics = GetComponent00();
    if (!physics)
        return locator ? locator->translation : transform.translation;
    const ape::Vec3 side = PhysicsCompSideVector(physics);
    const ape::Vec3 up = PhysicsCompUpVector(physics);
    const float* offset = objects::g_characterCamPosOffset.Get();
    ape::Vec3 at = LocalToWorld(locator ? *locator : transform, side.x + offset[0], side.y + up.y + offset[1],
                                side.z + offset[2]);
    if (EntityGetState(this, 0) == 2 && EntityGetState(this, 1) == 3) {
        if (const auto* data = reinterpret_cast<const charstate::HurtStateData*>(EntityStateData(this, 0)))
            at.y = data->surfaceHeight;
    }
    return at;
}

namespace {
constexpr uint32_t kMsg_TakeHeld = ape::NameHash("SneakAttackAttach");
constexpr uint32_t kPart_HeldParent = ape::NameHash("Crook");
constexpr uint32_t kPart_HeldChild = ape::NameHash("Locator_StealthKill");
} // namespace

// @func 0x001289B4 Character::HandleMessage
void Character::HandleMessage(const EntityMessage& msg)
{
    if (msg.id == kMsg_TakeHeld && EntityGetState(this, 0) == 0 && EntityGetState(this, 1) == 4) {
        const auto* data = reinterpret_cast<const charstate::TakedownData*>(EntityStateData(this, 1));
        Entity* held = data ? data->target : nullptr;
        // NOTE: the console calls the listener without checking it.
        if (held && (held->typeBits[0] & 0x10) && held->listener && !ListenerIsHeavy(held->listener)) {
            levels::ai::SignalAIControllerOn(held);
            if (EntityComponent* physics = held->GetComponent00())
                PhysicsCompSetBodyEnabled(physics, false);
            EntityChildLink link;
            link.child = held;
            link.offset = {0.0f, 0.0f, 0.0f, 0.0f};
            link.rotation = {0.0f, 0.0f, 0.0f, 1.0f};   // identity (0x01164C90)
            link.partName = kPart_HeldParent;
            link.childPartName = kPart_HeldChild;
            link.flags = kChild_ForwardAnim | kChild_KeepScale;
            EntityAttachChild(this, link);
        }
    }
    ScriptedEntity::HandleMessage(msg);
}

// -- interaction ----------------------------------------------------------------------------------

// @func 0x00127E20 Character::InteractionOffer
// Players offer kind 0; anyone offers kind 3 to things they threw, own or spawned.
uint32_t Character::InteractionOffer(int kind, Entity* other)
{
    (void)kind;
    uint32_t offer = (classBits & 1) ? 1u : 0u;
    if (other) {
        const uint32_t type = other->typeBits[0];
        if (((type & kType_ThrownBit) && HitSourceOwner(other, kHitOwner_Thrower) == this) ||
            ((type & kType_OwnedBit) && HitSourceOwner(other, kHitOwner_Owner) == this) ||
            ((type & kType_SpawnedBit) && HitSourceOwner(other, kHitOwner_Spawner) == this))
            offer |= 8;
    }
    return offer;
}

// @func 0x00127BC8 Character::CanInteractWith
bool Character::CanInteractWith(Entity* other, int kind, float* priority)
{
    const bool isPlayer = (classBits & 1) != 0;
    if (kind == 5)
        return false;
    if (kind == kInteract_Player && !DefOf(this)->allowPlayerInteraction)
        return false;
    if (health <= 0.0f)
        return false;
    // Characters of one team do not interact (except kind 4 and friendly-fire characters).
    if (kind != 4 && IsCharacterEntity(other) && TeamOf(this) == TeamOf(other) && !(classBits & kClass_Disguised))
        return false;
    if (isPlayer) {
        if (kind == 0) {
            EntityComponent* driver = GetComponent(kComp_17);
            if (driver && FxCurrentMode(driver) == 1)
                return false;
        }
        if (classBits & (0x10 | 0x1000000))
            return false;
    }
    if (kind == 1) {
        // Only from the idle states, and only without ability 12.
        if (EntityGetState(this, 0) != 0 || EntityGetState(this, 1) != 0 || EntityGetState(this, 2) != 3)
            return false;
        if (abilities.IsUsable(12))
            return false;
    }
    if (kind == 4 && listener && ListenerIsAlly(listener))
        return false;
    return Entity::CanInteractWith(other, kind, priority);
}

// -- scripts and character swaps -----------------------------------------------------------------

namespace {
constexpr uint32_t kState_End = ape::NameHash("End");
}

// @func 0x00124034 Character::UpdateFade
void Character::UpdateFade()
{
    Entity::UpdateFade();
    auto recordVisibility = [this]() {
        flags3C8 = uint8_t((flags3C8 & ~kFlag3C8_Visible) | ((flags & kEnt_Visible) ? kFlag3C8_Visible : 0));
        SetVisible(false, true, true, false);
    };
    if (flags3C8 & (kFlag3C8_FadeA | kFlag3C8_FadeB)) {
        if (flags & kEnt_Visible)
            EntityApplyFade(this, fadeColor, (flags3C8 & kFlag3C8_FadeB) != 0);
        recordVisibility();
    }
    if (flags3C8 & kFlag3C8_FadeBuffer) {
        if (flags & kEnt_Visible)
            ApplyFadeBuffer();
        recordVisibility();
    }
}

// @func 0x00128EE0 Character::UseAIController
void Character::UseAIController()
{
    if (!aiController) {
        components::ControlAIComponentDesc desc(ape::HashNameNoCase("ControlAI"));
        aiController = AddComponent(&desc, false);
        aiController->OnOwnerSpawned(this);
    }
    field_17C = aiController;
}

// @func 0x00128C74 Character::PlayCharacterScript
ape::ApeAnimScriptInstance* Character::PlayCharacterScript(uint32_t scriptName, bool stopCurrent)
{
    ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0);
    if (!library)
        return nullptr;
    ape::ApeAnimScript* script = library->FindScript(scriptName);
    ape::ApeAnimScriptInstance* instance = nullptr;
    if (animScript198 && (script || stopCurrent)) {
        auto* current = static_cast<ape::ApeAnimScriptInstance*>(animScript198);
        current->SetState(kState_End);
        DetachAnimScript(current);
        animScript198 = nullptr;
    }
    if (script) {
        instance = EntityStartScript(this, script, false, true);
        animScript198 = instance;
        if (instance)
            AttachAnimScript(instance);
    }
    return instance;
}

// @func 0x00125950 Character::BecomeSly
void Character::BecomeSly()
{
    SwapCharacter(FindEntityDef(kChar_Sly), false);
}

// @func 0x00125998 Character::EndDisguise
// A disguised character that is hit turns back into Sly; the player block
// forgets the disguise.
void Character::EndDisguise()
{
    if (EntityGetState(this, 0) == 5 || !(classBits & kClass_Disguised))
        return;
    SwapCharacter(FindEntityDef(kChar_Sly), false);
    PlayerBlockDisguiseEnded(PlayerSlot() & 0xFF);
}

// @func 0x00129C18 Character::EndScript19C
void Character::EndScript19C()
{
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(animScript19C);
    if (!script)
        return;
    ape::ApeAnimScriptState* state = script->GetState();
    if (state && state->GetNameHash() != kState_End) {
        script->SetState(kState_End);
        script->Update(1.0f / 60.0f);
    }
    DetachAnimScript(script);
    animScript19C = nullptr;
}

// @func 0x00129CB8 Character::PlayScript19C
void Character::PlayScript19C(uint32_t scriptName)
{
    EndScript19C();
    void* script = EntityPlayDirectorScriptInstance(this, scriptName);
    animScript19C = script;
    if (script)
        AttachAnimScript(static_cast<ape::ApeAnimScriptInstance*>(script));
}

// @func 0x00129B58 Character::ReleaseCullHandle
void Character::ReleaseCullHandle()
{
    if (cullHandleUsed != 0) {
        CullManagerRelease(cullHandle);
        cullHandleUsed = 0;
    }
}

// @func 0x0012BC20 Character::SetPhysicsTarget
void Character::SetPhysicsTarget(const ape::Vec3& point)
{
    if (EntityComponent* physics = GetComponent00())
        PhysicsCompSetTarget(physics, point);
}

namespace {
// Layer 0 state data while a launch is pending. NOTE: field names from the
// launch; the layout is the one of the character's movement states.
using LaunchStateData = charstate::AirStateData;
constexpr uint32_t kLaunch_Pending = 0x40000000u;
} // namespace

// @func 0x0012BCA8 Character::Launch
// Throws the character with `velocity`: the physics component takes it as
// its steering vector, and the movement state is told a launch began.
void Character::Launch(const ape::Vec3& velocity)
{
    EntityComponent* physics = GetComponent00();
    if (!physics)
        return;
    PhysicsCompSetTarget(physics, velocity);
    if (auto* data = reinterpret_cast<LaunchStateData*>(EntityStateData(this, 0))) {
        data->noAirControlTime = -1.0f;
        data->moveFlags |= kLaunch_Pending;
    }
}

namespace {
constexpr uint32_t kLaunch_Ballistic = 0x00400000u;
constexpr uint32_t kLaunch_100 = 0x00000100u;
constexpr uint32_t kLayer1_Thrown = 0x80000000u;
constexpr uint32_t kClip_Thrown = ape::NameHash("Jump");
} // namespace

// @func 0x0012B908 Character::ThrowTowards
// The character is thrown at `target`: the physics component goes into the
// air steering to it (a player's stick pushes the point along the stick by
// ThrownXZPushImpulse once it is deflected past ThrownXZPushJoyMin), both
// state layers go to state 1, the movement state starts a ballistic flight
// of ThrownBallisticTime (when positive), layer 1 is marked thrown and the
// thrown clip plays.
void Character::ThrowTowards(const ape::Vec3& target)
{
    EntityComponent* physics = GetComponent00();
    if (!physics)
        return;
    PhysicsCompSetMovementMode(physics, components::kPhysMode_Air);

    ape::Vec3 point = target;
    if (classBits & 1) {
        const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
        if (input->magnitude >= objects::g_characterThrownXZPushJoyMin.Get()) {
            const float push = input->magnitude * objects::g_characterThrownXZPushImpulse.Get();
            point.x += input->move.x * push;
            point.y += input->move.y * push;
            point.z += input->move.z * push;
        }
    }
    auto* pc = static_cast<components::PhysicsComponent*>(physics);
    pc->field_2A0 = {point.x, point.y, point.z, pc->field_2A0.pad};
    pc->flags |= 0x00800000u;

    SetState(0, 1);
    SetState(1, 1);
    const float ballisticTime = objects::g_characterThrownBallisticTime.Get();
    if (ballisticTime > 0.0f) {
        if (auto* data = reinterpret_cast<LaunchStateData*>(EntityStateData(this, 0))) {
            data->moveFlags |= kLaunch_Pending;
            data->noAirControlTime = ballisticTime;
            data->moveFlags |= kLaunch_Ballistic | kLaunch_100;
        }
    }
    if (auto* layer1 = reinterpret_cast<uint32_t*>(EntityStateData(this, 1)))
        *layer1 |= kLayer1_Thrown;
    if (auto* anim = static_cast<components::AnimComponent*>(GetCharacterComponent()))
        anim->PlayAnim(1.0f, 0.0f, 0.0f, 0.0f, kClip_Thrown, 0, false, -1);
}

// @func 0x0015F104 Character::EnterAirState
// Puts the character into the air movement state (both layers restart, the
// lower one in its first sub state) keeping its current facing as the
// physics orientation, and marks the movement state ballistic.
void Character::EnterAirState()
{
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    ape::QuatFromMatrix34(physics->field_50, transform);
    physics->SetMovementMode(components::kPhysMode_Air);
    SetState(0, 1);
    SetState(1, 0);
    if (auto* data = reinterpret_cast<LaunchStateData*>(EntityStateData(this, 0)))
        data->moveFlags |= kLaunch_Ballistic;
}

namespace {
// Ability 42 ("Crawl").
constexpr int kAbility_Crawl = 42;
constexpr uint32_t kLaunch_Placed200000 = 0x00200000u;   // NOTE: meaning unknown
constexpr uint32_t kLaunch_Placed400000 = 0x00400000u;   // NOTE: meaning unknown

// Layer 1 data of the crawl state.
using CrawlStateData = charstate::CrawlData;

} // namespace

// @func 0x0012BF70 Character::SettleAfterTeleport
// A character that can crawl and stands by a crawl spline starts crawling
// on it; any other is dropped into the air (falling state, launch flags).
void Character::SettleAfterTeleport()
{
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    if (!physics)
        return;
    if (AbilityUsable(kAbility_Crawl)) {
        CharacterSidleQuery query;
        query.point = transform.translation;
        query.direction = {0.0f, 0.0f, 0.0f, 0.0f};
        query.radius = objects::g_characterAttachCrawlRadiusMax.Get();
        query.limitAngle = false;
        float t = 0.0f;
        float distance = 0.0f;
        auto filter = [](ape::world::ApeSplineInstance* candidate, void* user) {
            return CharacterCrawlSplineFilter(candidate, static_cast<const CharacterSidleQuery*>(user));
        };
        ape::world::ApeSplineInstance* spline =
            ape::world::FindClosestSpline(transform.translation, &t, &distance, filter, &query);
        if (spline && distance <= objects::g_characterAttachCrawlRadiusMax.Get()) {
            SetState(0, 0);
            SetState(1, 10);
            SetState(2, 0);
            physics->SetBodyEnabled(true);
            PhysicsCompSetMovementMode(physics, components::kPhysMode_Crawl);
            if (auto* data = reinterpret_cast<CrawlStateData*>(EntityStateData(this, 1))) {
                data->spline = spline;
                data->t = t;
                data->mode = uint8_t(spline->GetKind());
                data->flags &= uint8_t(~charstate::kCrawl_EntryClip);
            }
            return;
        }
    }
    PhysicsCompSetMovementMode(physics, components::kPhysMode_Air);
    SetState(0, 1);
    SetState(1, 0);
    if (auto* data = reinterpret_cast<LaunchStateData*>(EntityStateData(this, 0)))
        data->moveFlags |= kLaunch_Placed200000 | kLaunch_Placed400000;
}

namespace {
// Spline kind groups tried in turn after the crawl check (console table
// 0x00AC8C20), as control-mask bits.
constexpr uint32_t kSettleKindGroups[2] = {0x0000F44Cu, 0x00000BB0u};
constexpr uint32_t kControl_Crawl = 0x00010000u;
// Layer 1 data of the spline-riding state (state 2).
using SplineRideStateData = charstate::ApproachData;
} // namespace

// @func 0x0012C968 Character::SettleAfterMove
// Called after the game moved a character. When the allowed controls
// (`controlMask` and the usable abilities) include crawling and a crawl
// spline lies under the body within Attach.CrawlRadiusMax, the character
// crawls on it. Otherwise each kind group is searched within `radius` for
// the closest acceptable spline; the first found is ridden (state 2) from
// its closest point (from its start for kinds 3, 8 and 11).
void Character::SettleAfterMove(float radius, uint32_t controlMask)
{
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    if (!physics || !field_17C)
        return;
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    const uint32_t allowed = controlMask & AbilityControlMask(abilities, GetState(0));

    if (allowed & kControl_Crawl) {
        const ape::Vec3 center = physics->BodyCenter();
        const ape::Vec3 size = physics->CollisionSize();
        const ape::Vec3& up = transform.yAxis;
        CharacterSidleQuery query;
        query.point = {center.x - up.x * size.y, center.y - up.y * size.y, center.z - up.z * size.y, 0.0f};
        query.direction = input->move;
        query.radius = objects::g_characterAttachCrawlRadiusMax.Get();
        query.limitAngle = objects::g_characterAutoSidle.Get();
        float t = 0.0f;
        float distance = 0.0f;
        auto filter = [](ape::world::ApeSplineInstance* candidate, void* user) {
            return CharacterCrawlSplineFilter(candidate, static_cast<const CharacterSidleQuery*>(user));
        };
        ape::world::ApeSplineInstance* spline =
            ape::world::FindClosestSpline(query.point, &t, &distance, filter, &query);
        if (spline && distance <= objects::g_characterAttachCrawlRadiusMax.Get()) {
            SetState(1, 10);
            SetState(2, 0);
            physics->SetBodyEnabled(true);
            physics->SetMovementMode(components::kPhysMode_Crawl);
            if (auto* data = reinterpret_cast<CrawlStateData*>(EntityStateData(this, 1))) {
                data->spline = spline;
                data->t = t;
                data->mode = uint8_t(spline->GetKind());
                data->flags &= uint8_t(~charstate::kCrawl_EntryClip);
            }
            return;
        }
    }

    for (uint32_t group : kSettleKindGroups) {
        const uint32_t kinds = group & allowed;
        if (!kinds)
            continue;
        ape::ApeTArray<ape::world::ApeSplineInstance*> splines;
        CharacterSplineQuery query;
        query.point = transform.translation;
        query.radius = radius;
        query.character = this;
        query.kindMask = kinds;
        query.exclude = nullptr;
        auto filter = [](ape::world::ApeSplineInstance* candidate, void* user) {
            return CharacterSplineFilter(candidate, static_cast<const CharacterSplineQuery*>(user));
        };
        ape::world::CollectSplinesNear(splines, query.point, filter, &query, radius);
        float t = 0.0f;
        float distance = 0.0f;
        const int index = ape::world::FindClosestSpline(splines, query.point, &t, &distance, nullptr, nullptr);
        if (index < 0 || !(distance < radius) || !splines[size_t(index)])
            continue;
        ape::world::ApeSplineInstance* spline = splines[size_t(index)];
        if (EntityComponent* component = GetComponent00())
            static_cast<components::PhysicsComponent*>(component)->SetMovementMode(components::kPhysMode_Air);
        SetState(0, 1);
        SetState(1, 2);
        if (auto* data = reinterpret_cast<SplineRideStateData*>(EntityStateData(this, 1))) {
            const int kind = spline->GetKind();
            data->spline = spline;
            data->t = (kind == 3 || kind == 8 || kind == 11) ? 0.0f : t;
            data->duration = 0.0f;
            data->velocity = {0.0f, 0.0f, 0.0f, 0.0f};
        }
        return;
    }
}

namespace {
// The entity attached to the touched object, or to its parent.
Entity* SwingContactEntity(const CharacterSwingContact& contact)
{
    constexpr uint32_t kTag = ape::NameHash("pEntity");
    for (ape::world::ApeObj* object = contact.object; object; object = object->GetParent()) {
        if (reinterpret_cast<uintptr_t>(object->field_114) == kTag && object->field_118)
            return static_cast<Entity*>(object->field_118);
        if (object != contact.object)
            break;   // only the object and its parent are looked at
    }
    return nullptr;
}
constexpr uint32_t kTypeBit_Actor = 2;
constexpr uint32_t kTypeBit_Chain = 43;
constexpr uint32_t kTypeBit_Rope = 44;
} // namespace

namespace {
CharacterSwingContact s_lastSwingContact;
} // namespace

const CharacterSwingContact& LastSwingContact()
{
    return s_lastSwingContact;
}

// @func 0x0012CEA8 SwingContactPush
// NOTE: the listener key is the entity's address (its low 32 bits); the
// contact goes through LastSwingContact.
void SwingContactPush(const CharacterSwingContact& contact)
{
    Entity* target = SwingContactEntity(contact);
    if (!target)
        return;
    if (target->HasTypeBit(kTypeBit_Actor))
        static_cast<ActorEntity*>(target)->OnSwingPush(contact);
    else if (target->HasTypeBit(kTypeBit_Chain))
        static_cast<ChainEntity*>(target)->PushLink(contact.character, contact.impulse, contact.along);
    else if (target->HasTypeBit(kTypeBit_Rope))
        static_cast<RopeEntity*>(target)->PushSegment(contact.impulse, contact.along);
    s_lastSwingContact = contact;
    PostToListeners(target, reinterpret_cast<uintptr_t>(target) & 0xFFFFFFFFu, ape::NameHash("SplineAttach"), 0);
}

// @func 0x0012CFCC SwingContactTouch
void SwingContactTouch(const CharacterSwingContact& contact)
{
    Entity* target = SwingContactEntity(contact);
    if (!target)
        return;
    if (target->HasTypeBit(kTypeBit_Actor))
        static_cast<ActorEntity*>(target)->OnSwingTouch(contact);
    else if (target->HasTypeBit(kTypeBit_Chain))
        static_cast<ChainEntity*>(target)->PlayTouchSound(contact.character);
    else if (target->HasTypeBit(kTypeBit_Rope))
        static_cast<RopeEntity*>(target)->RequestUpdate();
    s_lastSwingContact = contact;
    PostToListeners(target, reinterpret_cast<uintptr_t>(target) & 0xFFFFFFFFu, ape::NameHash("SplineDetach"), 0);
}

// @func 0x0012D0F0 Character::BeginInteraction
// The character starts using `partner`'s interaction: a player shows the
// character hint, an interaction with flag bit 29 switches the character's
// physics off, the layers go to the interaction states (0, 6, 1) and the
// partner is kept (referenced) in the layer 1 state data.
void Character::BeginInteraction(Entity* partner)
{
    // NOTE: name from use; the interaction flag bit is not named elsewhere.
    constexpr uint32_t kInteraction_NoUserPhysics = 0x20000000u;
    if (!partner)
        return;
    auto* interaction = static_cast<InteractionComponent*>(EntityInteraction(partner));
    if (!interaction)
        return;
    if (classBits & 1)
        ShowCharacterHint();
    if (auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00())) {
        if (interaction->interactFlags & kInteraction_NoUserPhysics) {
            physics->SetOption(false);
            physics->SetBodyEnabled(false);
        }
    }
    SetState(0, 0);
    SetState(1, 6);
    SetState(2, 1);
    if (auto* data = reinterpret_cast<Entity**>(EntityStateData(this, 1)))
        *data = partner;
    partner->AddRef();
}

// @func 0x0012BB9C Character::DropTowards
// Only a character on the ground or climbing (movement modes 1 and 3) is
// thrown towards `target`.
void Character::DropTowards(const ape::Vec3& target)
{
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    if (!physics)
        return;
    const uint32_t mode = physics->MovementMode();
    if (mode == components::kPhysMode_Ground || mode == components::kPhysMode_Climb)
        ThrowTowards(target);
}

// @func 0x0012E41C Character::ClearGadgetAbilities
void Character::ClearGadgetAbilities()
{
    if (!def || DefOf(this)->characterName != kChar_Bentley)
        return;
    void* list = GadgetAbilityList();
    if (!list)
        return;
    for (int i = 0; i < GadgetAbilityCount(list); ++i) {
        const uint32_t name = GadgetAbility(list, i);
        if (name == 0)
            continue;
        const int index = AbilityIndex(name);
        if (index >= 0)
            abilities.state[index] &= ~kAbility_Available;
    }
}

// @func 0x0012E534 Character::SetGadget
void Character::SetGadget(uint32_t templateName)
{
    if (EntityComponent* gadget = EntityGadget(this)) {
        if (gadget->id == templateName)
            return;
        RemoveComponent(gadget);
    }
    if (templateName == 0)
        return;
    ClearGadgetAbilities();
    if (ComponentDesc* desc = FindComponentTemplate(templateName)) {
        AddComponent(desc, true);
        desc->owner = nullptr;
    }
}

namespace {
constexpr int kAbility_Binocucom = 0x36;
// Layer 1 states of layer 0 state 3 (what the character hangs from: point,
// pole, chain, zipline, swing, hang, grind, track, spring, sidle, edge,
// vehicle, stealth, none; table 0x00ACA644): whether the binocucom may be
// used there (flag 0x20 of each entry). Only a point allows it.
constexpr int kAttachState = 3;
constexpr bool kAttachAllowsBinocucom[14] = {true,  false, false, false, false, false, false,
                                             false, false, false, false, false, false, false};
} // namespace

// @func 0x0012E664 Character::CanUseBinocucom
bool Character::CanUseBinocucom()
{
    EntityComponent* gadget = EntityGadget(this);
    EntityComponent* combat = EntityComponent03(this);
    EntityComponent* shooting = EntityComponent25(this);
    if (!gadget || !static_cast<components::BinocucomComponent*>(gadget)->IsPutAway())
        return false;
    if (!AbilityUsable(kAbility_Binocucom) || (classBits & kClass_Carrying))
        return false;
    if (combat) {
        // An attack is running (bit 31) and may not be cut short (bit 16 clear).
        const uint32_t word = static_cast<components::CombatComponent*>(combat)->field_28;
        if ((word & 0x80000000u) && !(word & 0x10000u))
            return false;
    }
    if (shooting && ShootingCompBusy(shooting))
        return false;

    const uint32_t move = GetState(0);
    const uint32_t sub = GetState(1);
    if (move == 0 && sub == 0)
        return true;
    if (move != kAttachState)
        return false;
    const uint32_t attach = GetState(1);
    return attach < 14 && kAttachAllowsBinocucom[attach];
}

namespace {
constexpr int kAbility_Disguise = 0x2B;
constexpr uint32_t kAction_Disguise = 15;          // "Disguise" of the player controller
constexpr uint32_t kHud_Message = 0x0001447Bu;     // NOTE: name of the HUD element unknown
// Layer 0 movement states the disguise may change in, and the layer 1
// states each allows.
constexpr uint32_t kMove_Idle = 0, kMove_Track = 1, kMove_Rail = 3, kMove_Costume = 6;
// Layer 0 data flag: the track state is busy. NOTE: meaning guessed.
constexpr uint32_t kTrack_Busy = 0x00400000u;
constexpr uint8_t kTransparentBlack[4] = {0, 0, 0, 0};   // console global 0x01164CA4
} // namespace

// @func 0x0012B650 Character::CanToggleDisguise
bool Character::CanToggleDisguise()
{
    if (IsGameTimeFrozen())
        return false;
    if (EntityComponent* combat = EntityComponent03(this)) {
        if (static_cast<components::CombatComponent*>(combat)->field_28 & 0x80000000u)
            return false;
    }
    if (EntityComponent* gadget = EntityGadget(this)) {
        if (static_cast<components::BinocucomComponent*>(gadget)->IsVisible())
            return false;
    }
    switch (GetState(0)) {
    case kMove_Costume:
        return true;
    case kMove_Rail: {
        const uint32_t sub = GetState(1);
        return sub <= 1 || sub == 10 || sub == 2;
    }
    case kMove_Track: {
        const auto* data = reinterpret_cast<const LaunchStateData*>(EntityStateData(this, 0));
        if ((data && (data->moveFlags & kTrack_Busy)) || GetState(1) > 1)
            return false;
        if (classBits & kClass_Disguised) {
            // A disguised player only where the job's disguise allows it.
            const auto* disguise = static_cast<const CharacterDef*>(FindEntityDef(game::RunningLevelJobValue()));
            return disguise && disguise->disguise.trackToggle;
        }
        return true;
    }
    case kMove_Idle: {
        const uint32_t sub = GetState(1);
        return sub == 0 || sub == 2 || sub == 15;
    }
    default:
        return false;
    }
}

// @func 0x0012E930 Character::UpdateDisguiseButton
void Character::UpdateDisguiseButton(float dt)
{
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    if (input->WentDown(kAction_Disguise)) {
        disguiseHoldTime = dt;
        return;
    }
    if (input->IsHeld(kAction_Disguise)) {
        disguiseHoldTime += dt;
        return;
    }
    const bool tapped = disguiseHoldTime > 0.0f && disguiseHoldTime < g_hudWheelButtonHoldTime.Get();
    disguiseHoldTime = 0.0f;
    if (!tapped || !CanToggleDisguise())
        return;

    const uint8_t state = abilities.state[kAbility_Disguise];
    if ((state & kAbility_Available) && !(state & kAbility_Blocked)) {
        // A disguised character turns back into Sly; anyone else puts on the
        // job's disguise, once its episode allows it.
        const bool disguised = (classBits & kClass_Disguised) != 0;
        const uint32_t target = disguised ? kChar_Sly : game::RunningLevelJobValue();
        EntityDef* targetDef = FindEntityDef(target);
        if (!disguised) {
            game::JobManager* jobs = game::GetJobManager();
            if (jobs->currentJob && !jobs->IsJobValueFlagged(target))
                return;
        }
        if (targetDef)
            SwapCharacter(targetDef, true);
    } else if (state & kAbility_Blocked) {
        hud::ShowTextByName(-1.0f, kHud_Message, "$STR_COST_NOT_AVAILABLE", true, false, nullptr,
                            kTransparentBlack);
    }
}

// @func 0x00140B9C Character::HandleState16
bool Character::HandleState16(const StateMessage& msg)
{
    if (msg.type == gameplay::StateMachine::kMsg_Exit)
        classBits &= ~uint64_t(0x80);
    else if (msg.type == gameplay::StateMachine::kMsg_Update)
        classBits |= 0x80;
    return true;
}

namespace {

// Body property naming the "no respawn" surface flag (the prop object
// attribute 0xA78B0427, PropObjectDef::propDefFlags bit 28).
// NOTE: name descriptive.
constexpr uint32_t kBodyProp_NoRespawn = ape::NameHash("NoRespawn");
constexpr uint32_t kPropDefFlag_NoRespawn = 0x10000000u;
constexpr int kState0_Ground = 0;
constexpr int kState0_RailRide = 3;
constexpr int kState1_Stand = 0;
constexpr int kState1_Ledge = 15;     // with a layer 2 state 1-5: hanging safely
constexpr uint32_t kGroundRaysAll = 0xF;
constexpr uint32_t kTypeBit_Actor0 = 0x4;         // typeBits[0]
constexpr uint32_t kTypeBit_Scripted0 = 0x2;      // typeBits[0]
constexpr uint32_t kTypeBit_Rope1 = 0x800;        // typeBits[1] NOTE: any rope class
constexpr uint32_t kTypeBit_RopeGrab1 = 0x1000;   // typeBits[1] rope with RopeFlags kRope_1000
constexpr uint32_t kTypeBit_PropObject2 = 0x40;   // typeBits[2]

// An entity a character may record a respawn point on: alive (scripted
// entities without the immortal state are refused), not flagged against it
// by its actor or prop definition, and without a component of type 0x20.
bool AllowsRespawnOn(const Entity* owner)
{
    if ((owner->typeBits[0] & kTypeBit_Scripted0) &&
        !(static_cast<const ScriptedEntity*>(owner)->stateFlags & ScriptedEntity::kState_Immortal))
        return false;
    if ((owner->typeBits[0] & kTypeBit_Actor0) &&
        (static_cast<const ActorDef*>(owner->def)->defFlags & ActorDef::kDefFlag_NoRespawnPoint))
        return false;
    if ((owner->typeBits[2] & kTypeBit_PropObject2) &&
        (static_cast<const PropObjectDef*>(owner->def)->propDefFlags & kPropDefFlag_NoRespawn))
        return false;
    return EntityComponent20(owner) == nullptr;
}

} // namespace

// @func 0x001233C0 Character::PostUpdate
bool Character::PostUpdate(float dt)
{
    if (!ScriptedEntity::PostUpdate(dt))
        return false;

    auto* controller = dynamic_cast<levels::ai::AIController*>(listener);
    if (controller && !controller->Slot36()) {
        // An AI drives the character: its rotation, the body's position.
        auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
        if (physics && !controller->IsAlly()) {
            const ape::Vec3 position = physics->CurrentFrame().translation;
            transform = controller->transform;
            transform.translation = position;
        }
        return true;
    }

    if (auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00())) {
        ape::Matrix34 frame = physics->CurrentFrame();
        const uint32_t mode = physics->MovementMode();
        if (mode != components::kPhysMode_None && mode != components::kPhysMode_Climb &&
            mode != components::kPhysMode_7) {
            // The body sits on its collision offset; the character's frame
            // is at its feet.
            ape::Vec3 offset = physics->CollisionOffset();
            Matrix34RotateVectorInPlace(offset, frame);
            frame.translation.x -= offset.x;
            frame.translation.y -= offset.y;
            frame.translation.z -= offset.z;
        }
        transform = frame;

        const int state0 = EntityGetState(this, 0);
        if (state0 == kState0_RailRide) {
            const int state1 = EntityGetState(this, 1);
            ape::world::ApeSplineInstance* spline = AttachedSpline(nullptr, nullptr, nullptr);
            if (state1 >= 0 && state1 <= 2 && spline && !SplineBlocksRespawn(spline)) {
                // The rail may belong to a rope: only ropes one can stand on
                // keep a respawn point.
                Entity* owner = static_cast<Entity*>(spline->GetUserData(RopeEntity::kObjectTag));
                if (!owner && spline->GetRoot())
                    owner = static_cast<Entity*>(spline->GetRoot()->GetUserData(RopeEntity::kObjectTag));
                bool allowed = true;
                if (owner) {
                    allowed = !(owner->typeBits[1] & kTypeBit_Rope1) && !EntityComponent20(owner);
                    if (allowed && (owner->typeBits[1] & kTypeBit_RopeGrab1))
                        allowed = (static_cast<RopeEntity*>(owner)->ropeFlags & RopeEntity::kRope_1000) != 0;
                }
                if (allowed)
                    StoreRestorePoint();
            }
        } else if (state0 == kState0_Ground) {
            const int state1 = EntityGetState(this, 1);
            bool ledge = false;
            if (state1 == kState1_Ledge) {
                const int state2 = EntityGetState(this, 2);
                ledge = state2 >= 1 && state2 <= 5;
            }
            // Standing or hanging safely for a while on gentle, solid
            // ground that does not refuse respawn points.
            bool safe = (ledge || state1 == kState1_Stand) &&
                        TimeInState(1) >= objects::g_characterRespawnSafeTimeMin && physics->hasGround;
            if (safe) {
                const float slopeCos = std::clamp(physics->groundNormal.y, -1.0f, 1.0f);
                safe = std::acos(slopeCos) <= objects::g_characterRespawnSafeAngleMax * 0.017453292f;
            }
            // NOTE: the console also refuses two further bits of its ground
            // record (bits 27 and 29) that the PC model does not keep.
            physics::Body* ground = safe ? physics->groundBody : nullptr;
            if (!ground) {
                safe = false;
            } else if (ground->GetProperty(kBodyProp_NoRespawn, 0) != 0) {
                safe = false;
            } else if (auto* owner = reinterpret_cast<Entity*>(
                           uintptr_t(ground->GetProperty(physics::kProp_OwnerPtr, 0)))) {
                safe = AllowsRespawnOn(owner);
            }
            if (safe && (classBits & 1)) {
                // The player also needs ground under all four probe rays.
                ape::Vec3 normal{};
                safe = objects::g_characterRespawnRaycastTest &&
                       physics->ProbeGroundNormal(normal, objects::g_characterRespawnRaycastRadius) == kGroundRaysAll;
            }
            if (safe) {
                restoreTransform = transform;
                if (ledge) {
                    restoreStates[0] = restoreStates[1] = 0;
                    field_282[0] = field_282[1] = 0;
                } else {
                    restoreStates[0] = uint8_t(EntityGetState(this, 0));
                    restoreStates[1] = uint8_t(EntityGetState(this, 1));
                }
                restoreGround = ground;
            }
        }
    }

    // NOTE: entity flags bits 5 and 6 are not named yet.
    if ((classBits & 1) && !(flags & 0x40) && !(flags & 0x20)) {
        if (flags3C8 & kFlag3C8_Bit1) {
            ShowHudPrompts(true);
            flags3C8 &= ~kFlag3C8_Bit1;
        }
        UpdateAbilityPrompts(dt);
    }
    ApplyProfileCostume(false);
    return true;
}

// @func 0x001231B8 Character::ShowHudPrompts
void Character::ShowHudPrompts(bool show)
{
    if (!(classBits & 1) || IsGameTimeFrozen())
        return;
    const CharacterDef* charDef = DefOf(this);
    for (uint32_t i = 0; i < charDef->disguise.hudPromptCount; ++i) {
        const DisguiseSettingsBlock::HudPrompt& prompt = charDef->disguise.hudPrompts[i];
        void* element = FindHudElement(prompt.hudName);
        if (!element)
            continue;
        if (!show || (!prompt.fromStart && !promptsForced) || promptsHidden) {
            HudElementHide(element);
        } else {
            const float time = promptTime < 0.0f ? prompt.time : promptTime;
            HudElementShow(element, time, prompt.text[0] ? prompt.text : nullptr);
        }
    }
}

// The HUD shows up to three prompts for abilities the player can use now
// (e.g. "$BUTTON_X $STR_HOVER"). Each frame the best three candidates are
// picked, slots whose prompt is no longer wanted are freed (counting one more
// showing of that prompt in the profile), and free slots take the new ones.
// Afterwards the second bar of meter B is shown while an ability that wants
// it is usable, while Murray has a wheel choice, or while the character
// holds something (layer 1 state 6, see below).
// @func 0x001662F4 Character::AttachToWall
void Character::AttachToWall()
{
    constexpr uint32_t kComp_WallClimb = 0x2C;
    auto* climb = static_cast<components::WallClimbComponent*>(GetComponent(kComp_WallClimb));
    if (!climb)
        return;
    EntityComponent* control = GetComponent00();
    if (!control)
        return;
    // NOTE: the console asks the component for its first data block here
    // and drops the answer.
    (void)control->DataBlockA();
    if (EntityComponent* physics = EntityComponent03(this))
        physics->ResetState();
    climb->grabTimer = -1.0f;
    climb->climbFrame = transform;
    ape::Vec3 point{};
    ape::Vec3 normal{};
    if (climb->FindWallAhead(true, &point, &normal, nullptr, nullptr))
        EntitySetState(this, 0, 7);
}

// @func 0x001229C8 Character::UpdateAbilityPrompts
void Character::UpdateAbilityPrompts(float dt)
{
    constexpr int kSlots = 3;
    const uint8_t profile = PlayerProfileIndex(PlayerSlot() & 0xFF);
    uint8_t* shownCount = ProfileAbilityPromptCounts(profile);
    uint32_t hudNames[kSlots];
    for (int s = 0; s < kSlots; ++s)
        hudNames[s] = AbilityPromptHudName(s);

    // Best candidates, best first (-1: none).
    int16_t wanted[kSlots] = {-1, -1, -1};
    if (!IsGameTimeFrozen() && (flags3C8 & 0x80)) {
        // Prompts on screen time out.
        for (AbilityPromptSlot& slot : abilityPrompts) {
            if (slot.ability < 0)
                continue;
            slot.timer -= dt;
            if (slot.timer <= 0.0f)
                abilities.state[slot.ability] |= kAbility_PromptDone;
        }

        for (int i = 0; i < kAbilityCount; ++i) {
            uint8_t& state = abilities.state[i];
            const int variant = (state >> 3) & 7;
            if (variant == 0) {
                state &= uint8_t(~kAbility_PromptDone);
                continue;
            }
            if (!abilities.IsUsable(i))
                continue;
            const AbilityInfo& info = GetAbility(i);
            const char* text = AbilityPromptText(info, variant);
            if (!text || !text[0] || (state & kAbility_PromptDone))
                continue;
            const int8_t maxShows = AbilityPromptMaxShows(info);
            if (maxShows >= 0 && shownCount[i] >= maxShows)
                continue;

            // Higher variant first, then higher priority.
            int pos = 0;
            for (; pos < kSlots; ++pos) {
                const int other = wanted[pos];
                if (other < 0)
                    break;
                const int otherVariant = (abilities.state[other] >> 3) & 7;
                if (variant > otherVariant)
                    break;
                if (AbilityPromptPriority(info) > AbilityPromptPriority(GetAbility(other)))
                    break;
            }
            if (pos == kSlots)
                continue;
            for (int k = kSlots - 1; k > pos; --k)
                wanted[k] = wanted[k - 1];
            wanted[pos] = int16_t(i);
        }
    }

    auto promptText = [this](int ability) {
        return AbilityPromptText(GetAbility(ability), (abilities.state[ability] >> 3) & 7);
    };

    // Keep (and refresh the text of) running prompts that are still wanted;
    // free the others.
    bool placed[kSlots] = {};
    for (int s = 0; s < kSlots; ++s) {
        AbilityPromptSlot& slot = abilityPrompts[s];
        if (slot.ability < 0)
            continue;
        int k = 0;
        while (k < kSlots && wanted[k] != slot.ability)
            ++k;
        if (k < kSlots) {
            if (slot.timer > 0.0f) {
                hud::SetFieldTextByName(hudNames[s], promptText(wanted[k]), 0);
                placed[k] = true;
            }
            continue;
        }
        if (hudNames[s] != 0)
            hud::ShowByName(hudNames[s], false, true, false);
        ++shownCount[slot.ability];
        // Abilities 50-52 share their count: the middle one follows the
        // larger of the other two. NOTE: which abilities these are is not
        // decoded further.
        if (slot.ability >= 50 && slot.ability <= 52)
            shownCount[51] = std::max(shownCount[50], shownCount[52]);
        slot.ability = -1;
    }

    // New prompts go into free slots.
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
    for (int k = 0; k < kSlots; ++k) {
        const int ability = wanted[k];
        if (ability < 0 || placed[k])
            continue;
        for (int s = 0; s < kSlots; ++s) {
            AbilityPromptSlot& slot = abilityPrompts[s];
            if (slot.ability >= 0)
                continue;
            if (hudNames[s] != 0)
                hud::ShowTextByName(0.0f, hudNames[s], promptText(ability), true, false, nullptr, kNoTint);
            slot.ability = int16_t(ability);
            slot.timer = GetAbility(ability).range;
            break;
        }
    }

    hud::HudObject* meter = hud::Hud().meterB;
    if (!meter)
        return;
    bool meterAbility = false;
    for (int i = 0; i < kAbilityCount && !meterAbility; ++i)
        meterAbility = AbilityShowsMeterBar(GetAbility(i)) && abilities.IsUsable(i);
    bool showBar = meterAbility
        || (DefOf(this)->characterName == kChar_Murray
            && ProfileSelection(profile, kSel_Murray) != 0);
    if (GetState(0) == 0 && GetState(1) == 6) {
        // Layer 1 state 6 keeps the held entity first in its state data.
        // NOTE: the two type bits (typeBits[2] bit 3, typeBits[1] bit 30)
        // are not named yet.
        if (auto* data = reinterpret_cast<Entity**>(EntityStateData(this, 1))) {
            const Entity* held = *data;
            if (held && ((held->typeBits[2] & 0x8) || (held->typeBits[1] & 0x40000000)))
                showBar = true;
        }
    }
    static_cast<hud::HudMeter*>(meter)->SetSecondBarVisible(showBar);
}

// @func 0x0012E5E8 Character::CheckPermanentPrompts
void Character::CheckPermanentPrompts()
{
    const CharacterDef* charDef = DefOf(this);
    for (uint32_t i = 0; i < charDef->disguise.hudPromptCount; ++i) {
        const float time = promptTime < 0.0f ? charDef->disguise.hudPrompts[i].time : promptTime;
        if (time == 0.0f) {
            flags3C8 |= kFlag3C8_Bit1;
            return;
        }
    }
}

// @func 0x0012E824 Character::AddCharacterWatcher
void Character::AddCharacterWatcher(CharacterWatcher* watcher)
{
    watchers530.PushBack(watcher);
}

// @func 0x0012E8B0 Character::RemoveCharacterWatcher
void Character::RemoveCharacterWatcher(CharacterWatcher* watcher)
{
    for (size_t i = 0; i < watchers530.Count(); ++i) {
        if (watchers530[i] == watcher) {
            watchers530.RemoveAtSwap(i);
            return;
        }
    }
}

// The world object setup and the attachment records live with the entity
// code (EntityHooks.cpp); swaps apply the definition's records directly.
void EntityApplyAttachments(Entity* entity, EntityAttachmentList* attachments);

namespace {

// Layer 0 state 5 (the animated character swap) keeps its request here.
// The layout is the console's (+0x30..+0x40 of the 0x80 bytes of state
// data).
struct SwapStateData {
    uint8_t field_00[0x30];
    EntityDef* newDef;       // +0x30
    uint32_t outAnim;        // +0x34 played leaving the old character
    uint32_t inAnim;         // +0x38 played entering the new one
    uint32_t field_3C;
    uint32_t flags;          // +0x40 bits 22-29 the state the swap began in, bit 31 the new one is a disguise
};
constexpr int kState_SwapCharacter = 5;
constexpr uint32_t kSwap_StateShift = 22;
constexpr uint32_t kSwap_StateMask = 0xFFu << kSwap_StateShift;
constexpr uint32_t kSwap_ToDisguise = 0x80000000u;

// Components that belong to the character definition (they are replaced on
// a swap); the controllers, AI, physics etc. stay.
bool IsCharacterDefComponent(uint32_t type)
{
    switch (type) {
    case 0x01: case 0x02: case 0x03: case 0x0D: case 0x0F: case 0x10:
    case 0x11: case 0x17: case 0x24: case 0x25: case 0x2D:
        return true;
    default:
        return false;
    }
}

constexpr uint32_t kObjectTag_Entity = ape::NameHash("pEntity");
constexpr int kAbility_PlayDead = 70;
constexpr int kLayer1_PlayDead = 15;

} // namespace

// @func 0x00124D58 Character::SwapCharacter
// Turns the character into another character definition. With `keepState`
// the swap is animated: layer 0 enters the swap state, which is handed the
// new definition and the leave / enter animations (the disguise's own when
// one is taken off or put on). Otherwise the swap happens now: the
// definition's components, world object, animation controller and children
// are dropped, the new definition's stream group is loaded and its world
// object, components, abilities, damage settings, attachments and lifetime
// script are set up; the animation of layer 0 carries on in the new body.
void Character::SwapCharacter(EntityDef* newDef, bool keepState)
{
    const auto* oldDef = static_cast<const CharacterDef*>(def);
    const auto* toDef = static_cast<const CharacterDef*>(newDef);
    ShowHudPrompts(false);

    if (keepState) {
        const uint8_t previous = GetState(0);
        SetState(0, kState_SwapCharacter);
        auto* data = reinterpret_cast<SwapStateData*>(StateData(0));
        data->newDef = newDef;
        data->flags = (data->flags & ~(kSwap_StateMask | kSwap_ToDisguise)) | (uint32_t(previous) << kSwap_StateShift);
        if (toDef->disguise.episode != 0)
            data->flags |= kSwap_ToDisguise;
        data->outAnim = oldDef->disguise.episode != 0 ? oldDef->disguise.names[2] : toDef->disguise.names[0];
        data->inAnim = toDef->disguise.episode != 0 ? toDef->disguise.names[1] : oldDef->disguise.names[3];
        return;
    }

    // Remember what layer 0 was playing.
    uint32_t playingClip = 0;
    bool playingLoops = false;
    if (auto* anim = static_cast<components::AnimComponent*>(GetCharacterComponent())) {
        playingClip = anim->SlotClipName(0);
        if (playingClip != 0)
            playingLoops = anim->IsLoopingLayer(0);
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
    for (ape::world::ApeObj** aimObject : {&aimArcObject, &aimEndObject}) {
        if (*aimObject) {
            (*aimObject)->Release();
            *aimObject = nullptr;
        }
    }
    if (components) {
        for (size_t i = 0; i < components->Count();) {
            EntityComponent* component = (*components)[i];
            if (component && IsCharacterDefComponent(component->type)) {
                delete component;
                components->RemoveAt(i);
            } else {
                ++i;
            }
        }
    }
    cachedComponents[1] = nullptr;
    cachedComponents[2] = nullptr;
    // Attached children go too, except those attached for good (link flag
    // bit 27) and entities of type bit 0x100 of the third word.
    if (children) {
        for (size_t i = children->Count(); i-- > 0;) {
            const EntityChildLink& link = (*children)[i];
            Entity* child = link.child;
            if (!child || (link.flags & 0x08000000u) || (child->typeBits[2] & 0x100u))
                continue;
            child->SetAttachParent(nullptr);
            child->Release(true);
            children->RemoveAtSwap(i);
        }
    }

    g_game->ForgetEntity(this);
    if (animScript) {
        animScript->SetRemoveWhenFinished(true);
        animScript = nullptr;
    }
    game::LoadStreamGroupNow(newDef->nameHash);
    // A stream group the item wheel left behind is dropped now.
    if (field_49C != 0) {
        if (game::CancelStreamGroup(field_49C))
            PhysicsMemoryGarbageCollect();
        field_49C = 0;
    }

    // The new body.
    def = newDef;
    char name[0x40];
    std::snprintf(name, sizeof(name), "Player%02d_Controllable", g_game->Player(PlayerSlot()).padIndex + 1);
    {
        EntityInstanceDesc desc(-1.0f, -1.0f, 4, 0x80, name, newDef, nullptr, "", ape::world::kWorldIdentity,
                                ape::world::kWorldUnitScale, true, false, false, true, false, false, false, false,
                                0, 0xFF, 0);
        EntitySetUpObject(this, desc);
    }
    flags = (flags & ~0x00C00000u) | ((toDef->flags_E4 & 3u) << 22);
    classBits |= 1;

    if (newDef->componentDescs) {
        for (ComponentDesc* componentDesc : *newDef->componentDescs) {
            if (!componentDesc || !IsCharacterDefComponent(componentDesc->type))
                continue;
            componentDesc->owner = this;
            EntityComponent* component = AddComponent(componentDesc, true);
            componentDesc->owner = nullptr;
            if (componentDesc->type == kComp_Character)
                cachedComponents[1] = component && component->type == kComp_Character ? component : nullptr;
            else if (componentDesc->type == kComp_01)
                cachedComponents[2] = component && component->type == kComp_01 ? component : nullptr;
        }
    }
    if (components) {
        for (EntityComponent* component : *components)
            component->OnOwnerSpawned(this);
    }
    if (aiController)
        aiController->OnOwnerSpawned(this);
    InitAnimation();
    if (playingClip != 0) {
        if (auto* anim = static_cast<components::AnimComponent*>(GetCharacterComponent()))
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, playingClip, 0, playingLoops, -1);
    }
    RefreshAbilities();
    FindAimUiObjects();
    damage.impactScalarDyn = toDef->damage.impactScalarDyn;
    damage.impactScalarKey = toDef->damage.impactScalarKey;
    damage.melee = toDef->damage.melee;
    damage.blast = toDef->damage.blast;
    damage.environment = toDef->damage.environment;
    damage.environmentFire = toDef->damage.environmentFire;
    damage.environmentElectric = toDef->damage.environmentElectric;
    damage.environmentPoisonDuration = toDef->damage.environmentPoisonDuration;
    damage.projectile = toDef->damage.projectile;
    damage.projectileReflect = toDef->damage.projectileReflect;
    damage.projectileRandomReflect = toDef->damage.projectileRandomReflect;
    damage.projectileAngle = toDef->damage.projectileAngle;
    damage.projectileVelScalar = toDef->damage.projectileVelScalar;
    EntityApplyAttachments(this, newDef->attachments);
    g_game->UpdateReturnTreasurePlacement();
    if (toDef->lifetimeScript)
        StartLifetimeScript(toDef->lifetimeScript->GetNameHash());
    if (listener)
        static_cast<levels::ai::PlayerAI*>(listener)->RefreshComponents();
    g_game->ShowPlayerHudScreen(PlayerSlot(), newDef->GetDisplayName(), true);

    // The triggers the character is in hear about the new body.
    if (!watchers)
        watchers = new ape::ApeTArray<void*>();
    for (void* watcher : *watchers) {
        if (watcher)
            static_cast<objects::TriggerBase*>(watcher)->OnStay(this);
    }

    if (toDef->disguise.episode != 0)
        classBits |= kClass_20;
    else
        classBits &= ~uint64_t(kClass_20);
    UpdateTint(0.0f, true);
    ApplyProfileCostume(true);
    ShowHudPrompts(true);
    // Playing dead ends when the new character cannot.
    if (GetState(0) == 0 && GetState(1) == kLayer1_PlayDead && !abilities.IsUsable(kAbility_PlayDead))
        SetState(1, 0);
}

// @func 0x00128E2C Character::SetVisible
void Character::SetVisible(bool visible, bool immediate, bool includeChildren, bool components)
{
    if (carried)
        carried->SetVisible(visible, immediate, includeChildren, components);
    Entity::SetVisible(visible, immediate, includeChildren, components);
}

// -- entity slot overrides ----------------------------------------------------------------

// @func 0x00124954 Character::GetRenderId
// NOTE: slots 25/26 are named "render id" on Entity; for characters the value
// is the collision group of the physics body.
uint32_t Character::GetRenderId()
{
    if (!PhysicsWorldPresent())
        return 0;
    EntityComponent* physics = GetComponent00();
    return physics ? PhysicsCompCollisionGroup(physics) : 0;
}

// @func 0x00124BC0 Character::GetGravityFactor
float Character::GetGravityFactor()
{
    // While attached the parent's link keeps the factor to restore.
    if (attachParent) {
        const EntityChildLink* link = attachParent->FindChildLink(this);
        return link ? link->restoreBlend : 0.0f;
    }
    EntityComponent* physics = GetComponent00();
    void* body = physics ? PhysicsCompRigidBody(physics) : nullptr;
    return body ? RigidBodyGravityFactor(body) : 0.0f;
}

// @func 0x00124C94 Character::Detached
void Character::Detached(float gravityFactor)
{
    EntityComponent* physics = GetComponent00();
    if (void* body = physics ? PhysicsCompRigidBody(physics) : nullptr)
        RigidBodySetGravityFactor(body, gravityFactor);
    Entity::Detached(gravityFactor);
}

// @func 0x0012905C Character::GetVelocity
ape::Vec3 Character::GetVelocity()
{
    EntityComponent* component = GetComponent00();
    return component ? CharacterCompVelocity(component) : ape::Vec3{ 0.0f, 0.0f, 0.0f, 0.0f };
}

// @func 0x001290F0 Character::GetSpeed
float Character::GetSpeed()
{
    EntityComponent* component = GetComponent00();
    return component ? CharacterCompSpeed(component) : 0.0f;
}

// An empty hook of the game module run after the interact state was left
// (also called from 0x0013F828). NOTE: compiled out on the console; its
// purpose is unknown.
// @func 0x004902F0 InteractStateLeftHook
void InteractStateLeftHook() {}

// @func 0x0012D290 Character::LeaveInteractState
void Character::LeaveInteractState()
{
    if (EntityGetState(this, 1) != 6)
        return;
    EntitySetState(this, 0, 0);
    EntitySetState(this, 1, 0);
    InteractStateLeftHook();
}

} // namespace entity
} // namespace sly
