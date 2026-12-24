// openTIT - Knowledge results (0x00391868-0x00398ED0).
#include "sly/knowledge/KnowledgeTypes.h"
#include "sly/knowledge/KnowledgeHooks.h"

#include "ape/core/ApeString.h"
#include "platform/Platform.h"
#include "sly/entity/Entity.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/FxManager.h"
#include "sly/levels/ai/AIController.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/components/ComponentHooks.h"
#include "sly/game/GameMath.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeObj.h"

#include <cmath>
#include <cstring>

namespace sly {
namespace knowledge {

namespace {

constexpr uint32_t kTypeBit_Character = 0x08;   // Entity::typeBits[0]
constexpr uint32_t kTypeBit_10 = 0x10;          // NOTE: characters the AI can highlight
constexpr uint64_t kClass_Player = 0x01;        // Entity::classBits bit 0
constexpr uint64_t kClass_NoGravity = 0x4000;   // NOTE: name from RSetGravity

bool IsCharacter(const Entity* e) { return e && (e->typeBits[0] & kTypeBit_Character); }

// Finds the variable named by field 0 of a RSetVarData* result and checks
// its type (`wantType` < 0: any type).
void LinkVariable(KRef* ref, KnowledgeData* list, int32_t wantType, const char* typeName)
{
    KRuntime* runtime = RuntimeOf(ref, list);
    const char* name = ResultValue(ref, 0).str;
    if (!name) {
        ReportResultError(ref, list, "Null var data name pass in!");
        runtime->payload.var.index = 0xFFFF;
        return;
    }
    const int index = list->vars.Find(ape::HashNameNoCase(name));
    runtime->payload.var.index = (uint16_t)index;
    if (index < 0) {
        ReportResultError(ref, list, ape::TempFormat("Cannot find KVarData with name (%s) to set!", name));
        return;
    }
    if (wantType >= 0 && list->vars.types[(size_t)index] != wantType)
        ReportResultError(ref, list, ape::TempFormat("The KVarData (%s) is not type %s!", name, typeName));
}

// Copies field 1 into the variable. Bool variables only take the first byte.
void StoreVariable(KRef* ref, KnowledgeData* list, bool asBool)
{
    const int16_t index = (int16_t)RuntimeOf(ref, list)->payload.var.index;
    if (index == -1 || (size_t)index >= list->vars.values.size())
        return;
    KValue& var = list->vars.values[(size_t)index];
    if (asBool)
        var.b = ResultValue(ref, 1).b;
    else
        var.u = ResultValue(ref, 1).u;
}

} // namespace

// @func 0x00776444 RDoNothing::Execute
bool RDoNothingExecute(KRef*, KnowledgeData*) { return false; }

// @func 0x00391868 RNachiDebug::Execute
bool RNachiDebugExecute(KRef*, KnowledgeData*) { return true; }

// @func 0x00391870 RBreakPoint::Execute
bool RBreakPointExecute(KRef*, KnowledgeData*) { return true; }

// @func 0x00391878 RChangeState::Link
void RChangeStateLink(KRef* ref, KnowledgeData* list)
{
    if (const char* name = ResultValue(ref, 0).str)
        RuntimeOf(ref, list)->payload.hash = ape::HashNameNoCase(name);
}

// Asks for the state change (the AI applies it after the rules ran).
// @func 0x003919A4 RChangeState::Execute
bool RChangeStateExecute(KRef* ref, KnowledgeData* list)
{
    const uint32_t target = RuntimeOf(ref, list)->payload.hash;
    if (!target || list->states[list->currentState].hash == target)
        return false;
    for (int i = 0; i < list->stateSlotCount; ++i) {
        if (list->states[i].hash == target) {
            list->flags |= kList_StateRequested;
            list->requestedState = (uint8_t)i;
            return false;
        }
    }
    plat::Log(plat::LogLevel::Warning, "Fail to change state since new state (%s) cannot be found!\n",
              ape::TempHexString(target));
    list->flags |= kList_Broken;
    plat::Log(plat::LogLevel::Warning, "Fail to change to new state (%s)\n",
              ResultValue(ref, 0).str ? ResultValue(ref, 0).str : "");
    return false;
}

// @func 0x00391B80 RSetVarDataInt::Link
void RSetVarDataIntLink(KRef* ref, KnowledgeData* list) { LinkVariable(ref, list, kVar_Int, "int"); }
// @func 0x00391FF4 RSetVarDataInt::Execute
bool RSetVarDataIntExecute(KRef* ref, KnowledgeData* list) { StoreVariable(ref, list, false); return false; }
// @func 0x00392130 RSetVarDataFloat::Link
void RSetVarDataFloatLink(KRef* ref, KnowledgeData* list) { LinkVariable(ref, list, kVar_Float, "float"); }
// @func 0x003925A4 RSetVarDataFloat::Execute
bool RSetVarDataFloatExecute(KRef* ref, KnowledgeData* list) { StoreVariable(ref, list, false); return false; }
// @func 0x003926E0 RSetVarDataBool::Link
void RSetVarDataBoolLink(KRef* ref, KnowledgeData* list) { LinkVariable(ref, list, kVar_Bool, "Bool"); }
// @func 0x00392B54 RSetVarDataBool::Execute
bool RSetVarDataBoolExecute(KRef* ref, KnowledgeData* list) { StoreVariable(ref, list, true); return false; }
// @func 0x00392C90 RSetVarDataHash::Link
void RSetVarDataHashLink(KRef* ref, KnowledgeData* list) { LinkVariable(ref, list, kVar_Hash, "hash"); }
// @func 0x00393104 RSetVarDataHash::Execute
bool RSetVarDataHashExecute(KRef* ref, KnowledgeData* list) { StoreVariable(ref, list, false); return false; }

// @func 0x00393240 RIncrementVarData::Link
void RIncrementVarDataLink(KRef* ref, KnowledgeData* list)
{
    KRuntime* runtime = RuntimeOf(ref, list);
    const char* name = ResultValue(ref, 0).str;
    if (!name) {
        runtime->payload.var.index = 0xFFFF;
        return;
    }
    const int index = list->vars.Find(ape::HashNameNoCase(name));
    runtime->payload.var.index = (uint16_t)index;
    if (index < 0)
        plat::Log(plat::LogLevel::Warning,
                  "RIncrementKVarDataDef: Cannot find KVarData with name (%s) to set!\n", name);
}

// Ints and floats count up by one, bools toggle.
// @func 0x00393418 RIncrementVarData::Execute
bool RIncrementVarDataExecute(KRef* ref, KnowledgeData* list)
{
    const uint16_t index = RuntimeOf(ref, list)->payload.var.index;
    if (index == 0xFFFF || index >= list->vars.values.size())
        return false;
    KValue& var = list->vars.values[index];
    const int32_t type = list->vars.types[index];
    switch (type) {
    case kVar_Int: ++var.i; return false;
    case kVar_Float: var.f += 1.0f; return false;
    case kVar_Bool: var.b = !var.b; return false;
    default: break;
    }
    const char* typeName = type == kVar_Hash ? "hash" : type == kVar_String ? "bool" : "int";
    plat::Log(plat::LogLevel::Warning,
              "RIncrementKVarDataDef: VarData (%s) data type (%s) do not support increment!\n",
              ResultValue(ref, 0).str ? ResultValue(ref, 0).str : "", typeName);
    return false;
}

// Debug text is compiled out of the release build.
// @func 0x00393664 RDisplayDebugText::Execute
bool RDisplayDebugTextExecute(KRef*, KnowledgeData*) { return false; }

// @func 0x0039366C RSendEvent::Execute
bool RSendEventExecute(KRef* ref, KnowledgeData* list)
{
    if (Entity* owner = list->owner)
        SendGameEvent(owner, owner, ResultValue(ref, 0).u, ResultValue(ref, 1).u, true);
    return false;
}

// @func 0x0039379C RBroadcastEvent::Execute
bool RBroadcastEventExecute(KRef* ref, KnowledgeData* list)
{
    const uint32_t group = ResultValue(ref, 1).u;
    if (group)
        BroadcastGameEvent(list->owner, group, ResultValue(ref, 0).u, ResultValue(ref, 2).u);
    return false;
}

// @func 0x00393944 RChangeDirectorState::Execute
bool RChangeDirectorStateExecute(KRef* ref, KnowledgeData* list)
{
    if (Entity* owner = list->owner)
        EntitySetDirectorState(owner, ResultValue(ref, 0).u);
    return false;
}

// Plays an animation on the owner, a named entity or a named child of the
// owner; characters play it on their character component.
// @func 0x00393A38 RPlayAnimDirect::Execute
bool RPlayAnimDirectExecute(KRef* ref, KnowledgeData* list)
{
    const char* anim = ResultValue(ref, 0).str;
    if (!anim)
        return false;
    Entity* target = list->owner;
    if (const char* name = ResultValue(ref, 1).str) {
        const uint32_t hash = ape::HashNameNoCase(name);
        Entity* found = !ResultValue(ref, 2).b ? entity::FindEntity(hash)
                                               : (target ? target->FindDescendant(hash) : nullptr);
        if (found)
            target = found;
    }
    if (!target)
        return false;
    if (EntityComponent* character = target->GetCharacterComponent())
        CharacterPlayAnim(character, anim);
    else
        EntityPlayAnim(target, anim);
    return false;
}

// @func 0x00393ED4 RPlaySndSFX::Release
void RPlaySndSFXRelease(KRef* ref, KnowledgeData* list)
{
    if (KRuntime* runtime = RuntimeOf(ref, list)) {
        audio::SoundNameRelease(static_cast<audio::SoundName*>(runtime->payload.object));
        runtime->payload.object = nullptr;
    }
}

// Resolves the sound.
// @func 0x00393F6C RPlaySndSFX::Link
void RPlaySndSFXLink(KRef* ref, KnowledgeData* list)
{
    KRuntime* runtime = RuntimeOf(ref, list);
    const uint32_t sound = ResultValue(ref, 0).u;
    if (!sound) {
        ReportResultError(ref, list, "ResultPlaySoundDef: Null snd name pass in, no snd will be played!");
        return;
    }
    audio::SoundNameRelease(static_cast<audio::SoundName*>(runtime->payload.object));
    runtime->payload.object = audio::CreateSoundName(sound, 0);
}

// A clone shares the sound.
// @func 0x00394174 RPlaySndSFX::Clone
void RPlaySndSFXClone(KRef* ref, KnowledgeData* list)
{
    audio::SoundNameAddRef(static_cast<audio::SoundName*>(RuntimeOf(ref, list)->payload.object));
}

// @func 0x003941F4 RPlaySndSFX::Execute
bool RPlaySndSFXExecute(KRef* ref, KnowledgeData* list)
{
    enum {
        kSndName, kPart, kUseDefaultSndLib, kIs3DSnd, kUseSurfaceData, kAttachType, kAttachTypePlayer, kLayer,
        kExclusivityGroup, kExclusivityGroupPriority
    };
    auto* sound = static_cast<audio::SoundName*>(RuntimeOf(ref, list)->payload.object);
    if (!audio::SoundNameHasDef(sound))
        return false;
    RuleSound play;
    play.attachType = ResultValue(ref, kAttachType).u;
    play.part = ResultValue(ref, kPart).u;
    play.useSurface = ResultValue(ref, kUseSurfaceData).b;
    play.layer = ResultValue(ref, kLayer).u;
    play.exclusiveGroup = ResultValue(ref, kExclusivityGroup).u;
    play.exclusivePriority = ResultValue(ref, kExclusivityGroupPriority).i;
    Entity* target = list->owner;
    if (target) {
        // A part that is an entity of its own plays the sound itself.
        Entity* child = play.part ? target->FindDescendant(play.part) : nullptr;
        if (child) {
            target = child;
            play.part = 0;
        }
        const uint32_t playerAttach = ResultValue(ref, kAttachTypePlayer).u;
        if (playerAttach && (target->classBits & kClass_Player))
            play.attachType = playerAttach;
    }
    PlayRuleSound(target, sound, play);
    return false;
}

// @func 0x0039474C RStopSndSFX::Execute
bool RStopSndSFXExecute(KRef* ref, KnowledgeData* list)
{
    if (Entity* owner = list->owner)
        audio::StopVoice(owner->FindSoundVoice(ResultValue(ref, 0).u), true);
    return false;
}

// @func 0x00394840 RPlayDirScript::Link
void RPlayDirScriptLink(KRef* ref, KnowledgeData* list)
{
    if (!ResultValue(ref, 0).u) {
        ReportResultError(ref, list, "RPlayDirScriptDef: No dir script name pass in!");
        RuntimeOf(ref, list)->payload.object = nullptr;
    }
}

// Plays a director script on the owner (or attaches it to a character);
// with InheritSurface the script learns the surface the owner stands on.
// @func 0x00394A24 RPlayDirScript::Execute
bool RPlayDirScriptExecute(KRef* ref, KnowledgeData* list)
{
    enum { kScript, kMode, kAttach, kInheritSurface };
    constexpr uint32_t kVar_Surface = ape::NameHash("Surface");
    Entity* owner = list->owner;
    if (!owner)
        return false;
    const uint32_t script = ResultValue(ref, kScript).u;
    if (ResultValue(ref, kAttach).b && IsCharacter(owner)) {
        EntityAttachDirScript(owner, script);
        return false;
    }
    void* instance = EntityPlayDirScript(owner, script);
    uint32_t surface = 0;
    if (ResultValue(ref, kInheritSurface).b && instance && EntitySurfaceType(owner, &surface))
        ScriptSetVar(instance, kVar_Surface, surface);
    return false;
}

// @func 0x00394D28 RTurnOnHighlight::Execute
bool RTurnOnHighlightExecute(KRef* ref, KnowledgeData* list)
{
    Entity* owner = list->owner;
    if (owner && (owner->typeBits[0] & kTypeBit_10))
        AIHighlight(owner, ResultValue(ref, 0).b);
    return true;
}

// Timers only exist in clones, so the timer is looked up there.
// @func 0x00394E14 RResetTimer::Clone
void RResetTimerClone(KRef* ref, KnowledgeData* list)
{
    KRuntime* runtime = RuntimeOf(ref, list);
    const char* name = ResultValue(ref, 0).str;
    if (!name) {
        ReportResultError(ref, list, "RResetTimer: No timer is specified!");
        return;
    }
    const int index = list->timers.Find(ape::HashNameNoCase(name));
    runtime->payload.var.index = (uint16_t)index;
    if (index < 0)
        ReportResultError(ref, list,
                          ape::TempFormat("RResetTimer: Cannot find the KTimer variable with name (%s)", name));
}

// @func 0x00395280 RResetTimer::Execute
bool RResetTimerExecute(KRef* ref, KnowledgeData* list)
{
    const uint16_t index = RuntimeOf(ref, list)->payload.var.index;
    if (index < list->timers.values.size())   // NOTE: the console writes without a check
        list->timers.values[index] = 0.0f;
    return false;
}

// @func 0x00395348 RSetAttackInvincibility::Execute
bool RSetAttackInvincibilityExecute(KRef* ref, KnowledgeData* list)
{
    if (list->owner && list->owner->listener)
        AISetAttackInvincible(list->owner, ResultValue(ref, 0).b);
    return false;
}

// @func 0x003953FC RSetAdditiveAlpha::Execute
bool RSetAdditiveAlphaExecute(KRef* ref, KnowledgeData* list)
{
    if (list->owner && list->owner->GetCharacterComponent())
        CharacterSetAdditiveAlpha(list->owner, ResultValue(ref, 0).f);
    return false;
}

// @func 0x003954FC RSetMaxRotationRate::Execute
bool RSetMaxRotationRateExecute(KRef* ref, KnowledgeData* list)
{
    if (list->owner->GetComponent0D())
        AISetMaxRotationRate(list->owner, ResultValue(ref, 0).f);
    return false;
}

// @func 0x003955EC RMotionExTuning::Execute
bool RMotionExTuningExecute(KRef* ref, KnowledgeData* list)
{
    if (list->owner)
        EntitySetMotionTuning(list->owner, ResultValue(ref, 0).f, ResultValue(ref, 1).f,
                              ResultValue(ref, 2).f, ResultValue(ref, 3).f);
    return false;
}

// @func 0x003957DC RSetGravity::Execute
bool RSetGravityExecute(KRef* ref, KnowledgeData* list)
{
    Entity* owner = list->owner;
    if (IsCharacter(owner))
        owner->SetClassBit(kClass_NoGravity, !ResultValue(ref, 0).b);
    return false;
}

// Queues a camera shake centred on the owner. Field 0 goes to the last
// shake value, fields 1-10 to values 1-10 (3 is a name hash), field 11 is
// the radius; values 0, 3 and 11 keep their defaults.
// @func 0x003958C8 RCameraShake::Execute
bool RCameraShakeExecute(KRef* ref, KnowledgeData* list)
{
    game::CameraShake shake;
    shake.values[1] = ResultValue(ref, 1).f;
    shake.values[2] = ResultValue(ref, 2).f;
    const uint32_t shakeName = ResultValue(ref, 3).u;   // NOTE: a name hash kept in a float slot
    std::memcpy(&shake.values[4], &shakeName, sizeof shakeName);
    shake.values[5] = ResultValue(ref, 4).f;
    shake.values[6] = ResultValue(ref, 5).f;
    shake.values[7] = ResultValue(ref, 6).f;
    shake.values[8] = ResultValue(ref, 7).f;
    shake.values[9] = ResultValue(ref, 8).f;
    shake.values[10] = ResultValue(ref, 9).f;
    shake.values[11] = ResultValue(ref, 10).f;
    shake.values[12] = ResultValue(ref, 0).f;
    shake.radius = ResultValue(ref, 11).f;
    shake.position = list->owner ? list->owner->Position() : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
    if (game::FxManager* fx = game::GetFxManager())
        fx->AddCameraShake(shake);
    return false;
}

// @func 0x00395EB4 RControllerRumble::Execute
bool RControllerRumbleExecute(KRef* ref, KnowledgeData*)
{
    PadRumble(ResultValue(ref, 0).i, ResultValue(ref, 1).f, ResultValue(ref, 2).f);
    return false;
}

// @func 0x00396068 RPlayFootstep::Execute
bool RPlayFootstepExecute(KRef* ref, KnowledgeData* list)
{
    constexpr uint32_t kHash_Right = ape::NameHash("Right");
    Entity* owner = list->owner;
    if (!IsCharacter(owner))
        return false;
    uint32_t attach = ResultValue(ref, 1).u;
    const uint32_t playerAttach = ResultValue(ref, 2).u;
    if (playerAttach && (owner->classBits & kClass_Player))
        attach = playerAttach;
    CharacterPlayFootstep(owner, ResultValue(ref, 0).u == kHash_Right, attach);
    return true;
}

// @func 0x00396250 RFootIK::Execute
bool RFootIKExecute(KRef* ref, KnowledgeData* list)
{
    Entity* owner = list->owner;
    if (!IsCharacter(owner) || !owner->GetCharacterComponent())
        return false;
    CharacterFootIK(owner, ResultValue(ref, 0).u, ResultValue(ref, 1).b);
    return true;
}

// @func 0x003963E0 REnableComponent::Execute
bool REnableComponentExecute(KRef* ref, KnowledgeData* list)
{
    Entity* owner = list->owner;
    if (!IsCharacter(owner))
        return false;
    EntityComponent* component = owner->FindComponentById(ResultValue(ref, 0).u);
    if (!component)
        return false;
    component->SetOption(ResultValue(ref, 1).b);
    return true;
}

// @func 0x003965A0 RSetProjectileParam::Execute
bool RSetProjectileParamExecute(KRef* ref, KnowledgeData* list)
{
    Entity* owner = list->owner;
    if (!IsCharacter(owner))
        return false;
    CharacterSetProjectileParams(owner, ResultValue(ref, 0).f, ResultValue(ref, 1).b, ResultValue(ref, 2).b);
    return true;
}

// @func 0x00396750 RStopDirScript::Execute
bool RStopDirScriptExecute(KRef*, KnowledgeData* list)
{
    if (!IsCharacter(list->owner))
        return false;
    EntityStopDirScript(list->owner);
    return true;
}

// With field 0 set, puts the owner back at the transform its world object had
// when the entity took it over.
// @func 0x003967B0 RSetPosition::Execute
bool RSetPositionExecute(KRef* ref, KnowledgeData* list)
{
    Entity* owner = list->owner;
    if (!owner)
        return false;
    if (ResultValue(ref, 0).b) {
        const ape::Matrix34 start = owner->objectRestoreTransform;
        owner->SetTransform(start);
    }
    return true;
}

// Speed, or with Time > 0 the speed that plays the clip in Time seconds.
// @func 0x00396930 RSetAnimSpeed::Execute
bool RSetAnimSpeedExecute(KRef* ref, KnowledgeData* list)
{
    if (!list->owner)
        return false;
    EntityComponent* character = list->owner->GetCharacterComponent();
    if (!character)
        return false;
    float speed = ResultValue(ref, 0).f;
    const float time = ResultValue(ref, 1).f;
    if (time > 0.0f)
        speed = CharacterAnimDuration(character) / time;
    CharacterSetAnimSpeed(character, speed);
    return false;
}

// Makes noise the enemies may hear.
// @func 0x00396B6C RCreateSoundAlert::Execute
bool RCreateSoundAlertExecute(KRef* ref, KnowledgeData* list)
{
    int noise = 0;
    const uint32_t type = ResultValue(ref, 0).u;
    if (type == ape::NameHash("Footsteps")) {
        noise = 1;
        if (IsCharacter(list->owner) && SoundAlertSuppressed(list->owner))
            return false;
    } else if (type == ape::NameHash("Bottle")) {
        noise = 2;
    }
    levels::ai::AlertEnemies(list->owner, noise, false);
    return false;
}

// @func 0x00396D80 RStartMeleeAttack::Link
void RStartMeleeAttackLink(KRef* ref, KnowledgeData* list)
{
    const char* bone = ResultValue(ref, 0).str;
    if (!bone) {
        ReportResultError(ref, list, "ResultSetMeleeAttackRaidus: No attach bone name associate with!");
        return;
    }
    RuntimeOf(ref, list)->payload.hash = ape::HashNameNoCase(bone);
}

// Checks the clone's owner has the attach bone.
// @func 0x00396FC0 RStartMeleeAttack::Clone
void RStartMeleeAttackClone(KRef* ref, KnowledgeData* list)
{
    Entity* owner = list->owner;
    const uint32_t bone = RuntimeOf(ref, list)->payload.hash;
    if (!owner || !bone || EntityHasAttachPoint(owner, bone))
        return;
    ReportResultError(ref, list,
                      ape::TempFormat("RStartMeleeAttack: Cannot find bone (%s) for character %s!",
                                      ResultValue(ref, 0).str, ""));
}

// Starts a melee attack of the owner (an AI character) against its living
// target, from the attach bone resolved by Link.
// @func 0x0039724C RStartMeleeAttack::Execute
bool RStartMeleeAttackExecute(KRef* ref, KnowledgeData* list)
{
    MeleeAttackParams params;
    params.field_30 = ResultValue(ref, 1).f;
    params.field_3C = ResultValue(ref, 2).f;
    params.field_40 = ResultValue(ref, 3).f;
    params.offset = {ResultValue(ref, 4).f, ResultValue(ref, 5).f, ResultValue(ref, 6).f, 0.0f};
    params.field_34 = ResultValue(ref, 7).u;
    params.field_38 = ResultValue(ref, 8).u;

    Entity* owner = list->owner;
    if (!owner || !owner->listener)
        return false;
    auto* controller = static_cast<levels::ai::AIController*>(owner->listener);
    Entity* target = controller->target;
    if (!target || !(target->typeBits[0] & 0x2u) || !target->IsAlive())
        return false;
    AIAddMeleeAttack(owner, target, RuntimeOf(ref, list)->payload.hash, params);
    return false;
}

// @func 0x003976C8 REndMeleeAttack::Link
void REndMeleeAttackLink(KRef* ref, KnowledgeData* list)
{
    const char* bone = ResultValue(ref, 0).str;
    RuntimeOf(ref, list)->payload.hash = bone ? ape::HashNameNoCase(bone) : 0;
}

// Drops the owner's attack sighting (of that bone) once its target is gone.
// @func 0x00397858 REndMeleeAttack::Execute
bool REndMeleeAttackExecute(KRef* ref, KnowledgeData* list)
{
    Entity* owner = list->owner;
    if (!owner || !owner->listener)
        return false;
    // The listener of an AI character is its controller.
    auto* controller = static_cast<levels::ai::AIController*>(owner->listener);
    Entity* target = controller->target;
    if (!target || !(target->typeBits[0] & 0x2u) || !target->IsAlive())
        return false;
    levels::ai::AIManager* manager = levels::ai::GetAIManager();
    if (!manager)
        return false;
    const uint32_t bone = RuntimeOf(ref, list)->payload.hash;
    if (!bone)
        manager->ForgetSighting(owner);
    else
        manager->ForgetSighting(owner, bone);
    return false;
}

// Resolves the bone (field 0, optional) and projectile definition (field 1)
// names; field 9 is an angle in degrees.
// @func 0x00397970 RFireProjectile::Link
void RFireProjectileLink(KRef* ref, KnowledgeData* list)
{
    KRuntime* runtime = RuntimeOf(ref, list);
    const char* bone = ResultValue(ref, 0).str;
    runtime->payload.fire.bone = bone ? ape::HashNameNoCase(bone) : 0;
    if (const char* projectile = ResultValue(ref, 1).str)
        runtime->payload.fire.projectile = ape::HashNameNoCase(projectile);
    else
        ReportResultError(ref, list, "RFireProjectile: No projectile def name defined!");
    runtime->payload.fire.angle = ResultValue(ref, 9).f * 0.017453292f;
}

// Checks the clone's owner (a character) has the attach bone.
// @func 0x00397D8C RFireProjectile::Clone
void RFireProjectileClone(KRef* ref, KnowledgeData* list)
{
    Entity* owner = list->owner;
    const uint32_t bone = RuntimeOf(ref, list)->payload.fire.bone;
    if (!IsCharacter(owner) || !bone || EntityHasAttachPoint(owner, bone))
        return;
    ReportResultError(ref, list,
                      ape::TempFormat("RFireProjectile: Cannot find bone (%s) for character %s!",
                                      ResultValue(ref, 0).str, owner->GetDebugName()));
}
namespace fire_projectile {
// @func 0x00774E1C RFireProjectile::ProjDefName
const char* ProjDefName(const KRef* ref) { return ResultValue(ref, 1).str; }
// @func 0x00774EB0 RFireProjectile::XOffset
float XOffset(const KRef* ref) { return ResultValue(ref, 2).f; }
// @func 0x00774F44 RFireProjectile::YOffset
float YOffset(const KRef* ref) { return ResultValue(ref, 3).f; }
// @func 0x00774FD8 RFireProjectile::ZOffset
float ZOffset(const KRef* ref) { return ResultValue(ref, 4).f; }
// @func 0x00775350 RFireProjectile::UseHighArc
bool UseHighArc(const KRef* ref) { return ResultValue(ref, 5).b; }
// @func 0x00775550 RFireProjectile::UseBoneOrient
bool UseBoneOrient(const KRef* ref) { return ResultValue(ref, 6).b; }
// @func 0x00775228 RFireProjectile::InvertBoneOrient
bool InvertBoneOrient(const KRef* ref) { return ResultValue(ref, 7).b; }
// @func 0x007752BC RFireProjectile::PredictTargetPos
bool PredictTargetPos(const KRef* ref) { return ResultValue(ref, 8).b; }
// @func 0x0077506C RFireProjectile::DirX
float DirX(const KRef* ref) { return ResultValue(ref, 12).f; }
// @func 0x00775100 RFireProjectile::DirY
float DirY(const KRef* ref) { return ResultValue(ref, 13).f; }
// @func 0x00775194 RFireProjectile::DirZ
float DirZ(const KRef* ref) { return ResultValue(ref, 14).f; }
// @func 0x007753E4 RFireProjectile::TargetOffset
ape::Vec3 TargetOffset(const KRef* ref)
{
    return { ResultValue(ref, 15).f, ResultValue(ref, 16).f, ResultValue(ref, 17).f, 0.0f };
}
} // namespace fire_projectile

namespace {
// Definition class bit of projectiles (physical entities).
constexpr uint32_t kDefClass_Projectile = 0x2000;
// Events the owner gets about its shot. NOTE: names unknown.
constexpr uint32_t kEvent_ProjectileFired = ape::NameHash("ProjectileFired");
constexpr uint32_t kEvent_ProjectileFailed = ape::NameHash("ProjectileFailed");
constexpr float kFireEpsilon = 1e-5f;

ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}
ape::Vec3 Normalized(const ape::Vec3& v)
{
    const float inv = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x * inv, v.y * inv, v.z * inv, 0.0f};
}
// v by the rotation part of m.
ape::Vec3 Rotate(const ape::Matrix34& m, const ape::Vec3& v)
{
    return {m.xAxis.x * v.x + m.yAxis.x * v.y + m.zAxis.x * v.z, m.xAxis.y * v.x + m.yAxis.y * v.y + m.zAxis.y * v.z,
            m.xAxis.z * v.x + m.yAxis.z * v.y + m.zAxis.z * v.z, 0.0f};
}

// The frame the shot leaves from: the attach locator or bone of the owner
// (moved by the offset fields and re-orthogonalised around its z axis),
// else the owner's own transform.
ape::Matrix34 MuzzleFrame(const KRef* ref, Entity* owner, uint32_t attach)
{
    if (attach == 0)
        return owner->transform;

    ape::Vec3 offset = {fire_projectile::XOffset(ref), fire_projectile::YOffset(ref), fire_projectile::ZOffset(ref), 0.0f};
    ape::Matrix34 frame;
    ape::world::ApeDef* def = owner->object ? owner->object->GetDef() : nullptr;
    ape::world::ApeLocator* locator = def && def->m_locators ? def->m_locators->Find(attach) : nullptr;
    if (locator) {
        frame = owner->BoneTransform(locator->bone, true, true);
        ape::Vec3 local;
        ape::Matrix34TransformPoint(local, offset, locator->transform);
        offset = local;
    } else {
        frame = owner->BoneTransformByName(attach, true, true);
    }
    const ape::Vec3 shift = Rotate(frame, offset);
    frame.translation = {frame.translation.x + shift.x, frame.translation.y + shift.y,
                         frame.translation.z + shift.z, frame.translation.pad};
    frame.xAxis = Cross(frame.yAxis, frame.zAxis);
    frame.yAxis = Cross(frame.zAxis, frame.xAxis);
    ape::Matrix34NormalizeAxes(frame);
    return frame;
}
} // namespace

// Fires a projectile of the definition named by field 1 from the owner (a
// character): from its attach bone (field 0, offset by fields 2-4) or its
// origin. A direction (fields 12-14, in the muzzle frame) shoots that way.
// Without one, a projectile with gravity is launched at the AI target
// (aligned with the muzzle's y axis, flipped by field 7): on an arc of the
// angle in field 9, else straight on the high or low arc (field 5); target
// offset in fields 15-17, lead with field 8. A projectile without gravity
// flies along the muzzle's z axis (field 6, or no AI) or at the AI target's
// position (moved by the target offset in a frame facing it). The owner
// hears whether the shot was fired; a fired shot homes on a player target
// and the AI is told.
// @func 0x00398040 RFireProjectile::Execute
bool RFireProjectileExecute(KRef* ref, KnowledgeData* list)
{
    const KRuntime* runtime = RuntimeOf(ref, list);
    Entity* owner = IsCharacter(list->owner) ? list->owner : nullptr;
    auto* def = static_cast<entity::PhysicalEntityDef*>(entity::FindEntityDef(runtime->payload.fire.projectile));
    if (!def || !(def->classBits & kDefClass_Projectile)) {
        // The console's report is compiled out.
        ape::TempFormat("RFireProjectile: Fail to find the projectile def (%s) to fire",
                        fire_projectile::ProjDefName(ref));
        return false;
    }
    if (!owner)
        return false;
    auto* ai = static_cast<levels::ai::AIController*>(owner->listener);

    uint32_t group = 0;
    if (EntityComponent* body = owner->GetComponent00())
        group = components::PhysicsComponentFilterInfo(body) >> 16;

    const ape::Matrix34 muzzle = MuzzleFrame(ref, owner, runtime->payload.fire.bone);
    const float speed = def->field_DC;
    ape::Vec3 direction = {fire_projectile::DirX(ref), fire_projectile::DirY(ref), fire_projectile::DirZ(ref), 0.0f};
    const bool hasDirection = std::fabs(direction.x) >= kFireEpsilon || std::fabs(direction.y) >= kFireEpsilon ||
                              std::fabs(direction.z) >= kFireEpsilon;

    Entity* projectile = nullptr;
    if (hasDirection) {
        direction = Rotate(muzzle, direction);
        if (direction.x * direction.x + direction.y * direction.y + direction.z * direction.z >= kFireEpsilon)
            direction = Normalized(direction);
        projectile = entity::SpawnProjectile(speed, def, owner, muzzle, direction, group, nullptr, nullptr, true);
    } else if (def->gravityScale != 0.0f) {
        Entity* target = ai ? ai->target : nullptr;
        if (ai && target && (target->typeBits[0] & 1u)) {
            entity::ProjectileLaunch launch;
            launch.def = def;
            launch.owner = owner;
            launch.muzzle = ape::world::kWorldIdentity;
            const float flip = fire_projectile::InvertBoneOrient(ref) ? -1.0f : 1.0f;
            OrientAlong({muzzle.yAxis.x * flip, muzzle.yAxis.y * flip, muzzle.yAxis.z * flip, 0.0f}, launch.muzzle);
            launch.muzzle.translation = muzzle.translation;
            launch.target = target;
            launch.targetOffset = fire_projectile::TargetOffset(ref);
            launch.group = group;
            launch.leadTarget = fire_projectile::PredictTargetPos(ref);
            const float angle = runtime->payload.fire.angle;
            if (angle <= 0.0f) {
                launch.angleOrSpeed = speed;
                projectile = LaunchDirectProjectile(launch, fire_projectile::UseHighArc(ref));
            } else {
                launch.angleOrSpeed = angle;
                launch.maxRange = def->field_C4 * speed;
                projectile = entity::LaunchAimedProjectile(launch);
            }
        }
    } else if (fire_projectile::UseBoneOrient(ref) || !ai) {
        projectile = entity::SpawnProjectile(speed, def, owner, muzzle, muzzle.zAxis, group, nullptr, nullptr, true);
    } else {
        const ape::Vec3& from = muzzle.translation;
        ape::Vec3 aim = ai->GetTargetPosition();
        const ape::Vec3 offset = fire_projectile::TargetOffset(ref);
        if (offset.x != 0.0f || offset.y != 0.0f || offset.z != 0.0f) {
            // The offset is given in a frame facing the target from the muzzle.
            ape::Matrix34 facing;
            facing.zAxis = Normalized({aim.x - from.x, aim.y - from.y, aim.z - from.z, 0.0f});
            facing.yAxis = {0.0f, 1.0f, 0.0f, 0.0f};
            facing.xAxis = Cross(facing.yAxis, facing.zAxis);
            const ape::Vec3 shift = Rotate(facing, offset);
            aim = {aim.x + shift.x, aim.y + shift.y, aim.z + shift.z, 0.0f};
        }
        direction = Normalized({aim.x - from.x, aim.y - from.y, aim.z - from.z, 0.0f});
        projectile = entity::SpawnProjectile(speed, def, owner, muzzle, direction, group, nullptr, nullptr, true);
    }

    if (!projectile) {
        SendGameEvent(owner, owner, kEvent_ProjectileFailed, 0, true);
        return false;
    }
    SendGameEvent(owner, owner, kEvent_ProjectileFired, 0, true);
    if (ai) {
        Entity* target = ai->target;
        static_cast<entity::PhysicalEntity*>(projectile)->SetTarget(target && (target->typeBits[0] & 1u) ? target : nullptr);
        ai->Slot50();   // NOTE: tells the AI it fired
    }
    return false;
}

// @func 0x00398D54 RFireWeapon::Link
void RFireWeaponLink(KRef*, KnowledgeData*) {}

// @func 0x00398D58 RFireWeapon::Execute
bool RFireWeaponExecute(KRef*, KnowledgeData* list)
{
    if (!list->owner)
        return false;
    EntityComponent* skin = entity::EntitySkin(list->owner);
    if (!skin)
        return false;
    SkinRequestFire(skin);
    return true;
}

} // namespace knowledge
} // namespace sly
