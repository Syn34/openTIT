// openTIT - The level's active game-mode object (see Minigame.h).
#include "sly/gameplay/Minigame.h"
#include "ape/core/ApeString.h"

#include "sly/gameplay/GameplayWorld.h"
#include "sly/gameplay/MinigameClasses.h"

#include "ape/anim/ApeAnimScript.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudManager.h"

namespace sly {
namespace gameplay {

namespace {

constexpr uint32_t kScriptState_End = ape::NameHash("End");
constexpr float kScriptFirstStep = 0.0167f;

// Lets the running director script finish its "End" state and leave.
void EndScript(ape::ApeAnimScriptInstance*& script)
{
    if (!script)
        return;
    script->SetState(kScriptState_End);
    script->SetRemoveWhenFinished(true);
    script = nullptr;
}

} // namespace

// @func 0x0047C5D8 Minigame::Minigame
Minigame::Minigame(SlyGame* gameIn, uint32_t library, uint32_t name, void* ownerIn)
    : StateMachine(4, 0x100, 0), scriptName(name), scriptLibrary(library), owner(ownerIn), game(gameIn)
{
    runFlags = uint8_t((runFlags & ~kRun_Started) | kRun_SavedFlag | kRun_HudHidden);
    flags1C = 0;
}

// @func 0x00490B80 Minigame::Begin
void Minigame::Begin()
{
    StateMachine::Begin();
    if (runFlags & kRun_Started)
        return;
    EndScript(script);
    if (ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(scriptLibrary)) {
        if (ape::ApeAnimScript* source = library->FindScript(scriptName)) {
            script = new ape::ApeAnimScriptInstance(source);
            script->SetRemoveWhenFinished(false);
            ape::ApeAnimScriptInstance::Register(script);
            script->Update(kScriptFirstStep);
        }
    }
    if (DrivesHud())
        hud::SetAllEnabled(false, false);
    Reset();
    runFlags = uint8_t((runFlags & ~kRun_SavedFlag) | (game->field_12828C ? kRun_SavedFlag : 0));
    game->field_12828C = 0;
    runFlags |= kRun_Started | kRun_HudHidden;
}

// @func 0x00490E40 Minigame::Stop
void Minigame::Stop()
{
    SetState(0, kNoState);
    if (!(runFlags & kRun_Started))
        return;
    if (DrivesHud())
        hud::SetAllEnabled(true, false);
    CleanUp();
    EndScript(script);
    GetGame()->field_12828C = (runFlags & kRun_SavedFlag) ? 1 : 0;
    runFlags &= ~kRun_Started;
}

// @func 0x00490F88 Minigame::SetHudHidden
void Minigame::SetHudHidden(bool hidden)
{
    runFlags = uint8_t((runFlags & ~kRun_HudHidden) | (hidden ? kRun_HudHidden : 0));
    if (DrivesHud())
        hud::SetAllEnabled(!hidden, false);
}

} // namespace gameplay
} // namespace sly
