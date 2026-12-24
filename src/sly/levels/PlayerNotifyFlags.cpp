// openTIT - Per-player notification flags.
#include "sly/levels/PlayerNotifyFlags.h"
#include "sly/game/SlyGame.h"
#include "sly/game/goals/JobManager.h"

#include "ape/core/ApeString.h"

namespace sly {
namespace levels {

namespace {
// Flag names by bit (console table 0x00F6453C). NOTE: the names behind the
// hashes are not known.
constexpr uint32_t kNotifyFlagNames[PlayerNotifyFlags::kFlagCount] = {
    0x4A4CFD32u, 0xAFD10295u, ape::NameHash("ReplayJob"), 0x06F637F9u, 0xF8D84999u, ape::NameHash("Treasure"),
    ape::NameHash("TreasureHub"), ape::NameHash("Upgrades"), 0xC7AA004Fu, ape::NameHash("BottlesSafe"), ape::NameHash("westCostumeChangeHud"), ape::NameHash("iceAgeCostumeChangeHud"),
    ape::NameHash("englandCostumeChangeHud"), ape::NameHash("arabiaCostumeChangeHud"), 0x5D4F7873u, ape::NameHash("CopterDamaged"), ape::NameHash("JapanBossFightDamaged"), 0xFB756250u,
};
} // namespace

int PlayerNotifyFlags::FlagIndex(uint32_t nameHash)
{
    for (int i = 0; i < kFlagCount; ++i) {
        if (kNotifyFlagNames[i] == nameHash)
            return i;
    }
    return -1;
}

// @func 0x000AE2BC PlayerNotifyFlags::Set
void PlayerNotifyFlags::Set(uint32_t nameHash, bool value)
{
    if (nameHash == 0)
        return;
    int index = FlagIndex(nameHash);
    if (index < 0) {
        ape::TempHexString(nameHash);  // the release build's warning prints nothing
        return;
    }
    if (value)
        *m_bits |= 1u << index;
    else
        *m_bits &= ~(1u << index);
}

// @func 0x000AE35C PlayerNotifyFlags::IsSet
bool PlayerNotifyFlags::IsSet(uint32_t nameHash) const
{
    if (nameHash == 0)
        return false;
    int index = FlagIndex(nameHash);
    if (index < 0) {
        ape::TempHexString(nameHash);
        return false;
    }
    return (*m_bits & (1u << index)) != 0;
}

// The record of the profile the player is signed in with.
PlayerNotifyFlags PlayerNotifyFlagsOf(int playerIndex)
{
    if (!g_game || playerIndex < 0 || playerIndex >= int(SlyGame::kMaxPlayers))
        return PlayerNotifyFlags();
    return PlayerNotifyFlags(&game::ProfileProgress(g_game->Player(playerIndex).index).notifyBits);
}

} // namespace levels
} // namespace sly
