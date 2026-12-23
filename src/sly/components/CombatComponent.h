// openTIT - <Combat> component (type 3, vtable 0x00B1C050, 0xBC bytes): the
// owner's six attacks (looked up by name in the attack registry) and its hit
// reactions by type (reaction registry), with the combat state the
// character code drives.
#pragma once

#include "sly/components/CombatDefs.h"
#include "sly/components/CombatHitVolume.h"
#include "sly/components/ComponentDescs.h"
#include "sly/entity/Entity.h"

#include "ape/memory/ApeTArray.h"

namespace ape { class ApeAnimScriptInstance; }

namespace sly {
namespace components {

class CombatComponent : public entity::EntityComponent {
public:
    static constexpr int kAttackCount = 6;

    // 0x0025FE94
    explicit CombatComponent(const CombatComponentDesc* desc);
    ~CombatComponent() override;
    // Slot 2: the combat state block (+0x18).
    // @func 0x007630BC CombatComponent::DataBlockA
    void* DataBlockA() override { return &state; }
    // 0x00276978: the attack slot (0-5) of an attack kind (0-7; 0xFF: none).
    // Characters whose physics component is in movement mode 2 use the
    // second group of attacks. NOTE: which mode 2 is (water or wall
    // climbing) is not established.
    uint8_t AttackSlot(uint32_t kind) const;
    // NOTE: the mode requests once listed here (0x00276558/0x00275110) belong
    // to the FX component (FxComponent.h).
    // Slot 6: the combat state machine (0x002794F0). A pending hit starts
    // the hit reaction it names (or the default one); a reaction runs its
    // course (switching to its landing reaction on touching ground) and
    // ends in its loop animation. Otherwise the attack being performed goes
    // through its phases: 1 start (charge), 2 windup, 3 active (the hit
    // volume grows from ColSize/ColOffset start to end and hits what it
    // touches), 4 recovery (a queued attack may chain), 5 combo window;
    // phase 0 starts the attack requested in the state block.
    void Update(float dt) override;
    // The attack in slot `slot`; null for slot 0xFF (none). NOTE: the
    // console indexes the table unchecked.
    // @func 0x00760BC8 CombatComponent::Attack
    CombatAttack* Attack(int slot) const { return slot < kAttackCount ? attacks[slot] : nullptr; }
    // Slot 4: back to idle: a reaction that drives an FX mode ends it, the
    // hit volumes go, the attack's layer and every animation sound stop,
    // the combat script ends and the combat state is cleared (0x002766A8).
    void ResetState() override;
    // Runs `combatScript` as the combat script (one frame of it at once)
    // and returns it. A running script is sent to "End" and let go first
    // when a new one starts or `restart` is set; no script keeps the
    // current one (0x00274EB0). The script's int
    // variable 0x25431D90 receives the collision group of the owner's
    // physics component.
    ape::ApeAnimScriptInstance* PlayScript(ape::ApeAnimScript* combatScript, bool restart);
    // Pad rumble for a player character owner (0x00279414).
    void Rumble(float strength, float duration) const;
    // Hit volumes: every one is taken out of its physics world and dropped
    // (0x00275030), or only the one following `part` (0x0027B530).
    void RemoveAllHitVolumes();
    void RemoveHitVolume(uint32_t part);
    // Puts a hit volume of `shape` on the owner's locator or bone `part`,
    // placed by `offset` relative to it, dealing `damage` (0x00278830).
    // Nothing happens while Combat.Mode bit 0 is clear, with four volumes
    // already up or for a shape of no size. The volume takes the owner's
    // collision group; its layer is the attack layer (10 for players, 11
    // otherwise, or the owner's own layer for attacks with flag bit 13) or,
    // for AI characters, the one their controller asks for. The entities
    // hit so far are forgotten.
    void AddHitVolume(const CombatAttack::VolumeShape& shape, const HitVolumeDamage& damage,
                      const ape::Matrix34& offset, uint32_t part, HitVolumeFilter filter = nullptr,
                      void* filterData = nullptr);
    // Moves every hit volume with its bone (optionally with a new `offset`
    // and, for all of them, a new `shape`) and lets each hit what it
    // touches; true when any volume touched something (0x00278000).
    bool UpdateHitVolumes(float dt, const ape::Matrix34* offset = nullptr,
                          const CombatAttack::VolumeShape* shape = nullptr);
    // @func 0x0074BBEC CombatComponent::IsAttacking
    bool IsAttacking() const { return (field_28 & kWord_Attacking) != 0; }
    // Attack switch 12 of the combat word (passed to the character code;
    // a character ignores damage while it is set).
    // @func 0x0074B570 CombatComponent::Switch12
    bool Switch12() const { return (field_28 & kWord_12) != 0; }
    // @func 0x0074B66C CombatComponent::IsReacting
    bool IsReacting() const { return (field_28 & kWord_Reacting) != 0; }
    // @func 0x0074E720 CombatComponent::IsFree
    bool IsFree() const { return (field_28 & kWord_Free) != 0; }
    // Fastest movement the attack being performed allows (its MoveLimit);
    // sprint when not attacking or free to act.
    // @func 0x0074E7D0 CombatComponent::CurrentMoveLimit
    CombatAttack::MoveLimit CurrentMoveLimit() const
    {
        if (!IsAttacking() || IsFree())
            return CombatAttack::kMove_Sprint;
        return static_cast<const CombatAttack*>(field_88[0])->moveLimit;
    }
    int HitVolumeCount() const { return int((field_28 >> 7) & 0xF); }
    // The first target of the owner's targeting list (kind 0) that the
    // attack being performed would finish: an opposing character whose aim
    // point the hit volume touches, whose health is at most the attack's
    // minimum damage and whose AI takes hits (0x00279158).
    entity::Entity* FindFinishableTarget() const;

    // 0x18 combat state block, written by the character code: bits 29-31
    // the attack kind requested (0 none), bits 26-28 a held request, bit 25
    // a hit is pending, bit 24 the hit is fatal, bit 23 cancel the attack
    // (also: landed, for a reaction in the air).
    enum StateBits : uint32_t {
        kState_Cancel     = 1u << 23,
        kState_Fatal      = 1u << 24,
        kState_HitPending = 1u << 25,
    };
    uint32_t RequestedKind() const { return state >> 29; }
    uint32_t HeldKind() const { return (state >> 26) & 7; }
    // 0x28 combat word: bit 31 attacking, 30 reacting, 29 the reaction
    // started in the air, 28 the request was let go, 25-27 the queued attack
    // kind, 17-24 the attack phase, 16 free to act, 15 combo window, 14 /
    // 13 / 12 attack switches passed to the character code, 11 the start
    // loop is playing, 7-10 the hit volume count, 6 a finishable target was
    // found, 5 the attack was held.
    enum WordBits : uint32_t {
        kWord_Attacking   = 1u << 31,
        kWord_Reacting    = 1u << 30,
        kWord_ReactAir    = 1u << 29,
        kWord_NoRequest   = 1u << 28,
        kWord_Free        = 1u << 16,
        kWord_Combo       = 1u << 15,
        kWord_14          = 1u << 14,
        kWord_13          = 1u << 13,
        kWord_12          = 1u << 12,
        kWord_StartLoop   = 1u << 11,
        kWord_Finishable  = 1u << 6,
        kWord_Held        = 1u << 5,
    };
    // Drops the attack being performed: not attacking, phase 0.
    // @func 0x0074C42C CombatComponent::StopAttack
    void StopAttack()
    {
        field_28 &= ~(kWord_Attacking | (0xFFu << 17));
        field_88[0] = nullptr;
    }
    uint32_t Phase() const { return (field_28 >> 17) & 0xFF; }
    void SetPhase(uint32_t phase) { field_28 = (field_28 & ~(0xFFu << 17)) | (phase << 17); }
    uint32_t QueuedKind() const { return (field_28 >> 25) & 7; }
    void SetQueuedKind(uint32_t kind) { field_28 = (field_28 & ~(7u << 25)) | ((kind & 7) << 25); }

    uint32_t state = 0;                   // 0x18 combat state block
    CombatAttack* queuedAttack = nullptr; // 0x1C attack to start next (taken over by phase 0)
    CombatReaction* pendingReaction = nullptr;   // 0x20 reaction of the pending hit (null: default)
    float field_24 = 0.0f;                // 0x24 control value of the attack animations
    uint32_t field_28 = 0x10000;          // 0x28 WordBits
    float phaseTime = 0.0f;               // 0x2C time in the phase / reaction
    // 0x30 a phase mark: the start animation's length, the recovery
    // window's minimum, the reaction's minimum.
    float phaseMark = 0.0f;
    float phaseEnd = 0.0f;                // 0x34 when the phase / reaction ends
    float freezeTimer = 0.0f;             // 0x38 time since the last finisher slow motion
    float controlValue = 0.0f;            // 0x3C field_24 when the attack started
    float value44 = 1.0f;                 // 0x44 CombatComponentDesc::value2C
    CombatAttack* attacks[kAttackCount] = {};   // 0x48 attack records (registry 0x0105752C)
    uint32_t field_60[4] = {};            // 0x60
    ape::ApeTSortedMap<CombatReaction*> reactions{0x10};   // 0x70 reaction type -> reaction
    // 0x88 the attack being performed (CombatAttack*) and 0x8C the hit
    // reaction being played (CombatReaction*). NOTE: kept as an array for
    // the users that clear them by index.
    void* field_88[2] = {};
    // 0x90 the attacks' hit volumes; their count is bits 7-10 of field_28.
    static constexpr int kMaxHitVolumes = 4;
    HitVolume* hitVolumes[kMaxHitVolumes] = {};
    // 0xA0 entities the hit volumes have hit (each once; nulled when a new
    // volume comes up).
    ape::ApeTArray<entity::Entity*> hitEntities{4};
    ape::ApeAnimScriptInstance* script = nullptr;   // 0xB4 let go with the component
    uint32_t voice = 0;                   // 0xB8
};

} // namespace components
} // namespace sly
