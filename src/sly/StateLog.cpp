// openTIT - The game's state changes, for the log (see StateLog.h).
#include "sly/StateLog.h"

#include "ape/level/ApeLevelDef.h"
#include "ape/sys/ApeNameBook.h"
#include "platform/LogFile.h"
#include "platform/Platform.h"
#include "sly/game/SlyGame.h"
#include "sly/game/goals/JobManager.h"

#include <cstdint>
#include <string>

namespace sly {

namespace {

std::string MainStateName(uint8_t state)
{
    switch (state) {
    case 0: return "front end";
    case 1: return "level";
    case 2: case 3: return "movie (state " + std::to_string(state) + ")";
    case 0xFF: return "none";
    default: return "state " + std::to_string(state);
    }
}

// NOTE: named from what the states do in SlyGameFrontEnd.cpp and SlyGameOptionPages.cpp.
std::string SubStateName(uint8_t mainState, uint8_t state)
{
    static const char* const kFrontEnd[] = {
        "start", "loading the settings", "", "choosing the language", "saving the settings", "logos", "splash movie",
        "title", "main menu", "continue", "new game", "load game", "online", "options", "", "download", "display",
        "controls", "sound", "moves", "", "saving the settings", "extras", "extras list", "cinematics", "chalk talks",
        "saving the game", "delete" };
    std::string text = std::to_string(state);
    if (mainState == 0 && state < sizeof(kFrontEnd) / sizeof(kFrontEnd[0]) && *kFrontEnd[state])
        text += std::string(" (") + kFrontEnd[state] + ")";
    return text;
}

struct Snapshot {
    uint8_t main = 0xFE, requested = 0xFE, sub = 0xFE;
    uint32_t pendingLevel = 0;
    const ape::ApeLevelDef* level = nullptr;
    const void* job = nullptr;
    bool operator==(const Snapshot& o) const
    {
        return main == o.main && requested == o.requested && sub == o.sub && pendingLevel == o.pendingLevel &&
               level == o.level && job == o.job;
    }
};
Snapshot s_last;

} // namespace

void LogStateChanges(const SlyGame* game)
{
    if (!game)
        return;
    Snapshot now;
    now.main = game->gameplay::StateMachine::GetState(0);
    now.requested = game->requestedMainState;
    now.sub = game->GetState(1);
    now.pendingLevel = game->pendingLevel;
    now.level = game->levelDef;
    const game::JobManager* jobs = game::GetJobManager();
    now.job = jobs ? jobs->currentJob : nullptr;
    if (now == s_last)
        return;
    const auto log = [](const std::string& text) {
        plat::Log(plat::LogLevel::Info, "== State: %s\n", text.c_str());
    };
    if (now.pendingLevel != s_last.pendingLevel && now.pendingLevel != 0) {
        const ape::ApeLevelDef* level = ape::FindLevelDef(now.pendingLevel);
        log("level " + (level ? "'" + std::string(level->name) + "' (" + level->path + ")"
                              : ape::NameOfHash(now.pendingLevel) + ", which is not in the list of levels,") + " was asked for");
    }
    if (now.level != s_last.level)
        log(now.level ? "level '" + std::string(now.level->name) + "' is loaded" : "no level");
    if (now.main != s_last.main || now.requested != s_last.requested || now.sub != s_last.sub)
        log(MainStateName(now.main) + ", " + SubStateName(now.main, now.sub) +
            (now.requested != now.main ? ", going to " + MainStateName(now.requested) : ""));
    if (now.job != s_last.job)
        log(now.job ? "job '" + std::string(static_cast<const game::Job*>(now.job)->name) + "' runs" : "no job");
    plat::SetLogContext("state", MainStateName(now.main) + ", " + SubStateName(now.main, now.sub));
    plat::SetLogContext("level", now.level ? now.level->name : "none");
    s_last = now;
}

} // namespace sly
