// openTIT - Character abilities (moves and upgrades).
//
// The game knows 107 abilities (walk, jump, glide, the combat upgrades, ...).
// The static table (0x00AC9A18, stride 0x1C) gives each one its name hash,
// option flags, a range value and the two HUD prompts; a second table
// (0x00ACA980) gives the control bits an ability unlocks. Every character
// keeps one state byte per ability (+0x290).
#pragma once

#include <cstdint>

namespace sly {
namespace entity {

constexpr int kAbilityCount = 107;

struct AbilityInfo {
    const char* name;
    uint32_t nameHash;
    // Big-endian bytes: [0] keeps the second bar of the HUD meter on while
    // the ability is usable, [1] prompt priority, [2] how many times the
    // prompt is shown at most (signed, -1 = always). [3] NOTE: unknown.
    uint32_t flags;
    float range;             // seconds the prompt stays up (3.5 for nearly all; 999999 for two)
    const char* prompt;      // HUD prompt (string table keys)
    const char* altPrompt;   // prompt for the alternate costume/character
    uint32_t field_18;       // NOTE: 0x01000000 on the basic locomotion moves
    uint32_t controlMask;    // 0x00ACA980 control bits enabled by the ability
};

const AbilityInfo& GetAbility(int index);

inline bool AbilityShowsMeterBar(const AbilityInfo& info) { return (info.flags >> 24) != 0; }
inline uint8_t AbilityPromptPriority(const AbilityInfo& info) { return uint8_t(info.flags >> 16); }
inline int8_t AbilityPromptMaxShows(const AbilityInfo& info) { return int8_t(uint8_t(info.flags >> 8)); }
// Prompt text of a prompt variant (1 = prompt, 2 = altPrompt); null for
// variant 0 (no prompt) or an unknown variant.
inline const char* AbilityPromptText(const AbilityInfo& info, int variant)
{
    return variant == 1 ? info.prompt : variant == 2 ? info.altPrompt : nullptr;
}

// Index of the ability with that name hash, -1 if none (0 is never found).
int FindAbility(uint32_t nameHash);
uint32_t AbilityHash(int index);
// Whether a character definition grants the ability unless its "Abilities"
// element says otherwise: Turn, Walk, Run, Jump, Skid, Combat, CombatStrafe,
// Detach, InteractTreasure and Rewind. (On the console this is the byte in
// front of each table entry, which AbilityInfo::field_18 of the previous
// entry overlaps.)
bool AbilityKnownByDefault(int index);

// Per-character state byte of an ability.
enum AbilityState : uint8_t {
    kAbility_PromptDone = 0x04,  // its HUD prompt timed out (cleared when the variant is 0)
    kAbility_Blocked   = 0x40,   // temporarily disabled by script
    kAbility_Available = 0x80,   // learned / unlocked
};

struct AbilitySet {
    uint8_t state[kAbilityCount] = {};   // character +0x290

    bool IsUsable(int index) const
    {
        return (state[index] & kAbility_Available) && !(state[index] & kAbility_Blocked);
    }
};

// Control bits of all usable abilities. `moveState` is the character's
// current state of layer 0 (its virtual slot 8): state 1 removes bit 16 and
// state 7 bit 17.
uint32_t AbilityControlMask(const AbilitySet& set, int moveState);

} // namespace entity
} // namespace sly
