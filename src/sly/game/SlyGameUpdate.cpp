// openTIT - The game world's frame (SlyGame::Update, vtable slot 4): post
// effect animations, the main-state transition, the GUI pads and cursors, the
// game clock, the state machine update and the audio listener; plus the
// loading screen texts shown during a transition.
#include "sly/game/SlyGame.h"

#include "agl/AglDisplay.h"
#include "agl/AglPostProc.h"
#include "agl/AglRenderTarget.h"
#include "ape/core/ApeString.h"
#include "ape/core/ApeSysUtil.h"
#include "ape/level/ApeGui.h"
#include "ape/level/ApeGuiScript.h"
#include "ape/sys/ApeFrameClock.h"
#include "ape/xml/ApeStringTable.h"
#include "sly/SlyApp.h"
#include "sly/LoadingScreen.h"
#include "sly/entity/Entity.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/SoundZones.h"
#include "sly/game/SunAnimation.h"
#include "sly/game/EconomyTuning.h"
#include "sly/game/GameShellHooks.h"
#include "sly/game/SystemMessages.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudScreen.h"
#include "sly/gameplay/DebugNetServer.h"
#include "sly/save/GameSettings.h"
#include "sly/tuning/GameTuning.h"

#include <cmath>
#include <cstring>
#include "sly/physics/PhysicsWorld.h"

namespace sly {


namespace {

// HUD screens of a main-state transition (console globals 0x00F64D00,
// 0x00F64CF4, 0x00F64CF0, 0x00F64CFC). NOTE: their names are unknown. The
// first shows the loading hint and the completion figures, the second is a
// plainer loading screen (a mix state of the same name plays with it), the
// third covers the switch itself and the fourth is the pause screen.
constexpr uint32_t kLoadingScreen = 0xD25005CAu;
constexpr uint32_t kPlainLoadingScreen = 0x436FF9ABu;
constexpr uint32_t kSwitchScreen = 0x63C9F89Bu;
constexpr uint32_t kPauseScreen = 0xC2AB44C8u;

// Labels of the loading screen (keys of its fields).
constexpr uint32_t kLabel_Hint = 0x0021D687u;
constexpr uint32_t kLabel_Bottles = 0x2EF12B4Du;
constexpr uint32_t kLabel_Treasures = 0xA2474384u;
constexpr uint32_t kLabel_Safes = 0x04B03A66u;
constexpr uint32_t kLabel_Masks = 0x045BDEE7u;
constexpr uint32_t kLabel_Trophies = 0x92F9BACEu;

// Smallest time step the game advances by.
constexpr float kMinStep = 1e-5f;

// HUD state of an element (animState >> 1): 0 gone, 3 shown.
uint32_t HudState(const hud::HudObject* element)
{
    return element->animState >> 1;
}

hud::HudScreen* FindScreen(uint32_t name)
{
    return static_cast<hud::HudScreen*>(hud::FindType2(name));
}

// The screen exists and is shown (its intro is over).
bool ScreenShown(uint32_t name)
{
    const hud::HudObject* screen = hud::FindType2(name);
    return screen && HudState(screen) == 3;
}

// Fast power approximation of the console: interpolates the bit patterns of
// the doubles of `x` and 1.0.
double ApproxPow(double x, double p)
{
    int64_t bitsX;
    std::memcpy(&bitsX, &x, sizeof bitsX);
    constexpr double kOneBits = 4607182418800017408.0;   // bit pattern of 1.0
    const int64_t bits = int64_t(double(bitsX) * p + (1.0 - p) * kOneBits);
    double result;
    std::memcpy(&result, &bits, sizeof result);
    return result;
}

// Text of the loading screen's hint label: a hint of the tracked goal or of
// the running job (each with its hint chance), else a general one
// ("Game.LoadingScreen.TextPrefix" + 1.."Game.LoadingScreen.NumText"; empty
// when there are none). The text goes to a static buffer (0x010C26E0).
// @func 0x004A7B30 LoadingScreenHintText
const char* LoadingScreenHintText()
{
    static char s_text[0x20];
    ape::RandomState& rng = ape::g_gameRandom;
    game::JobManager* jobs = game::GetJobManager();
    game::Job* episode = jobs->currentJob;
    game::Episode* job = jobs->CurrentStageJobForCharacter(ape::HashNameNoCase(g_game->pendingLevelName));
    if (jobs->instance)
        job = jobs->instance;

    if (const goals::Goal* goal = jobs->FindGoalToTrack()) {
        float chance;
        std::memcpy(&chance, &goal->field_9B4, sizeof chance);
        if (goal->field_9B0 != 0 && chance > 0.0f && ape::RandomUnit(rng) < chance) {
            const int index = ape::RandomInt(rng, 1, int(goal->field_9B0));
            ape::StrPrintf(s_text, sizeof s_text, "$HINT_%s_%s_%s_%03d", episode->abbrev, job->abbrev,
                           goal->field_99D, index);
            return s_text;
        }
    }
    if (job && episode && job->field_1FA != 0) {
        const float chance = job->field_1F0 < 0.0f ? episode->field_330 : job->field_1F0;
        if (chance > 0.0f && ape::RandomUnit(rng) < chance) {
            const int index = ape::RandomInt(rng, 1, job->field_1FA);
            ape::StrPrintf(s_text, sizeof s_text, "$HINT_%s_%s_%03d", episode->abbrev, job->abbrev, index);
            return s_text;
        }
    }
    const int count = g_loadingScreenNumText.Get();
    if (count == 0)
        return "";
    const int index = ape::RandomInt(rng, 1, count);
    ape::StrPrintf(s_text, sizeof s_text, "$%s%03d", g_loadingScreenTextPrefix.Get(), index);
    return s_text;
}

// Fills the loading screen: the hint and the completion figures (bottles,
// treasures, safes, masks and trophies, in whole percent).
// @func 0x004A7EC0 FillLoadingScreen
void FillLoadingScreen(hud::HudScreen* screen)
{
    if (!screen)
        return;
    auto percent = [](float value) {
        return ape::TempFormat("%d$STR_PERCENTAGE", int(std::floor(value)));
    };
    screen->SetLabelText(LoadingScreenHintText(), kLabel_Hint);
    game::JobManager* jobs = game::GetJobManager();
    screen->SetLabelText(percent(jobs->BottlePercent(nullptr)), kLabel_Bottles);
    screen->SetLabelText(percent(jobs->TreasurePercent(nullptr)), kLabel_Treasures);
    screen->SetLabelText(percent(jobs->SafePercent(nullptr)), kLabel_Safes);
    screen->SetLabelText(percent(jobs->MaskPercent(nullptr)), kLabel_Masks);
    screen->SetLabelText(percent(game::TrophyCompletion() * 100.0f), kLabel_Trophies);
}

// One of the two system notices shown while time stands still: the notice
// opens (state 0 -> 1, or straight to 2 without a string table or when the
// system refuses it), is polled until answered (1 -> 2), then the system
// flag is dropped (2 -> `doneState`).
void UpdateSystemNotice(int32_t& state, const char* stringId, uint32_t flag, int32_t doneState)
{
    if (state < 0)
        return;
    if (state == 0) {
        state = 2;
        if (const ape::StringTable* strings = ape::GetGuiStringTable()) {
            if (ShowSystemMessage(strings->Find(stringId, nullptr, false), kMessage_Notice))
                state = 1;
        }
    } else if (state == 1) {
        if (PollSystemMessage() != kSystemMessage_Open)
            state = 2;
    } else if (state == 2) {
        g_systemEventFlags &= ~flag;
        state = doneState;
    }
}

// State of the sign-in notice (0x00F65C94).
int32_t g_signInNoticeState = 0;

} // namespace

// The system's sign-in state changed: signed out (-1) asks for the sign-in
// notice (system flag 0x80, notice restarted), signed in (3) drops the
// request.
// @func 0x0049AF38 OnSignInStateChanged
void OnSignInStateChanged(int state)
{
    if (state == -1) {
        g_signInNoticeState = 0;
        g_systemEventFlags |= kSysFlag_Suspend80;
    } else if (state == 3) {
        g_systemEventFlags &= ~uint32_t(kSysFlag_Suspend80);
    }
}

// The no-pad notice's state (0x00F65C98, AppTick.cpp): 3 once shown, until
// a pad is back.
extern int32_t g_padDialogState;

// @func 0x00787408 InverseEase
// 1 - t^power (with the console's power approximation): 1 at t = 0, 0 at
// t = 1 (and for power 0).
float InverseEase(float t, float power)
{
    if (std::fabs(t - 1.0f) < 1e-5f)
        return 1.0f - t;
    if (power == 0.0f)
        return 0.0f;
    if (t == 0.0f)
        return 1.0f;
    return 1.0f - float(ApproxPow(t, power));
}

void ValueRamp::Update(float dt)
{
    if (!active)
        return;
    if (elapsed < duration || duration < 0.0f) {
        float t = 1.0f;
        if (std::fabs(blendTime) >= kMinStep) {
            elapsed += dt;
            t = std::fmin(elapsed / blendTime, 1.0f);
        }
        value = from + (to - from) * t;
    } else {
        value = to;
        active = false;
    }
}

namespace {

// @func 0x00787070 SlyGame::UpdateTimeRamp
void UpdateTimeRamp(float dt, SlyGame& game)
{
    game.timeRamp.Update(dt);
}

// @func 0x00787190 SlyGame::UpdateAudioRamp
void UpdateAudioRamp(float dt, SlyGame& game)
{
    game.audioRamp.Update(dt);
}

// @func 0x007872A8 SlyGame::UpdateGodRayFade
void UpdateGodRayFade(float dt, SlyGame& game)
{
    agl::AglRenderTarget* view = g_game->mainView;
    GodRayFade& fade = game.godRays;
    if (!view || !fade.active)
        return;
    bool on = true;
    fade.amount += fade.rate * dt;
    if (fade.amount <= 0.0f) {
        on = false;
        fade.amount = 0.0f;
        fade.active = false;
    } else if (fade.amount >= 1.0f) {
        fade.amount = 1.0f;
        fade.active = false;
    }
    auto* effect = static_cast<agl::AglGodRaysBase*>(view->postProc->effects[agl::AglPostProcChain::kGodRays]);
    effect->SetEnabled(on);
    effect->strength = fade.amount;
}


} // namespace

// Shows the time source's camera in the main view: the view matrix is the
// inverse of its transform with the X and Z axes turned around, and its
// field of view.
// @func 0x00468760 SlyGame::ApplyTimeSourceView
void ApplyTimeSourceView(SlyGame::TimeSource& source)
{
    const ape::Matrix34& m = source.transform;
    ape::Matrix34 view{};
    view.xAxis = {-m.xAxis.x, m.yAxis.x, -m.zAxis.x, 0.0f};
    view.yAxis = {-m.xAxis.y, m.yAxis.y, -m.zAxis.y, 0.0f};
    view.zAxis = {-m.xAxis.z, m.yAxis.z, -m.zAxis.z, 0.0f};
    const ape::Vec3& p = m.translation;
    view.translation = {-(p.x * view.xAxis.x + p.y * view.yAxis.x + p.z * view.zAxis.x),
                        -(p.x * view.xAxis.y + p.y * view.yAxis.y + p.z * view.zAxis.y),
                        -(p.x * view.xAxis.z + p.y * view.yAxis.z + p.z * view.zAxis.z), 0.0f};
    agl::AglRenderTarget* target = source.game->mainView;
    target->SetViewMatrix(view);
    target->SetFov(source.fov);
}

// Runs one step of the main-state transition (+0x32). The steps: 1 the
// loading screen comes up, 2 the old state is left, 5-8 the autosave,
// 9-12 the new state is entered (after the fade for the loading state),
// 13 its first update, 14/15 the screen comes back, 16 the sub state is
// reset.
static void UpdateTransition(SlyGame& game)
{
    switch (game.transition) {
    case 0:
        break;
    case 1:
        if (game.transitionTime == 0.0f) {
            if (ape::ApeGuiObject* cursors = ape::FindGuiObject("Common.Cursors", nullptr))
                cursors->SetVisible(false);
            if (hud::HudScreen* loading = FindScreen(kLoadingScreen)) {
                loading->Open();
                FillLoadingScreen(loading);
                FindScreen(kSwitchScreen)->ShowIdle();
            } else if (hud::HudScreen* plain = FindScreen(kPlainLoadingScreen)) {
                plain->Open();
                FillLoadingScreen(plain);
            }
            game.transitionTime += 0.01f;
            if (const audio::MixState* mix = audio::FindMixState(kPlainLoadingScreen))
                audio::PushMixState(mix, 0.5f);
            break;
        }
        {
            // Wait until a loading screen is up (or, without any, the fade is
            // over).
            const bool hasLoading = hud::FindType2(kLoadingScreen) != nullptr;
            const bool ready = ScreenShown(kPauseScreen) || ScreenShown(kLoadingScreen) ||
                               (!hasLoading && ScreenShown(kSwitchScreen)) ||
                               (!hasLoading && ScreenShown(kPlainLoadingScreen)) ||
                               (!hud::FindType2(kSwitchScreen) && !hasLoading &&
                                !hud::FindType2(kPlainLoadingScreen) && !game.screenFade.active);
            if (!ready)
                break;
        }
        game.transition = 2;
        game.transitionTime = 0.0f;
        if (g_fadeObject)
            g_fadeObject->SetVisible(false);
        if (!game.field_1285A4) {
            LoadingScreenGuiShow();
            g_pendingRelease = LoadingScreenGuiResource();
            g_pendingReleaseDelay = 1;
        } else {
            game.field_1285A4 = 0;
        }
        if (game.GetState(0) == 3) {
            agl::GetDisplaySettings().postProcessEnabled = false;
            game.transitionTime = 0.0f;
            game.transition = 0x10;
            // NOTE: the console also clears a word of the frame setup
            // (0x00F88958, not modelled).
        }
        break;
    case 2: {
        game.gameplay::StateMachine::SetState(0, gameplay::StateMachine::kNoState);
        const bool autosave = (game.flags1C & 0x20) && (game.stateFlags & 0x80);
        game.transitionTime = 0.0f;
        game.transition = autosave ? 5 : 9;
        if (game.requestedMainState == 2 || game.requestedMainState == 3) {
            LoadingScreenGuiHide();
        } else {
            g_tickWithoutRenderOverlap = true;
            g_loadingScreenRequest = true;
        }
        ape::StopGuiScripts(0u, nullptr);
        break;
    }
    case 5: {
        const bool autosave = (game.flags1C & 0x20) && (game.stateFlags & 0x80) &&
                              g_gameAutoSaveTimeMin.Get() <= game.autoSaveTimer;
        game.transition = autosave ? 6 : 9;
        game.transitionTime = 0.0f;
        break;
    }
    case 6:
        game.transition = 7;
        game.transitionTime = 0.0f;
        break;
    case 7:
        SaveToLooseFile("save.dat", &game.progress, 0xFE0);
        game.transitionTime = 0.0f;
        game.transition = 8;
        break;
    case 8:
        game.autoSaveTimer = 0.0f;
        game.transition = 9;
        game.transitionTime = 0.0f;
        game.flags1C &= ~0x20;
        break;
    case 9:
        game.transition = game.requestedMainState == 1 ? 10 : 12;
        game.transitionTime = 0.0f;
        break;
    case 10:
        if (!game.screenFade.active) {
            game.transition = 12;
            game.transitionTime = 0.0f;
        }
        break;
    case 12:
        game.gameplay::StateMachine::SetState(0, game.requestedMainState);
        game.gameplay::StateMachine::SetState(1, game.requestedSubState);
        game.previousMainState = game.requestedMainState;
        game.requestedSubState = 0;
        game.transitionTime = 0.0f;
        game.transition = 13;
        break;
    case 13:
        game.gameplay::StateMachine::Update(0.0f);
        game.transitionTime = 0.0f;
        game.transition = game.requestedMainState == 1 ? 14 : 15;
        break;
    case 14:
        if (game.transitionTime == 0.0f) {
            game.transition = 0;
            game.gameplay::StateMachine::SetState(1, 0);
            game.gameplay::StateMachine::SetState(2, 0);
            game.transitionTime = 0.0f;
        }
        break;
    case 15:
        if (game.transitionTime == 0.0f) {
            if (LoadingScreenThreadRunning())
                break;
            // The front end's start screens (logos, language choice) keep
            // the switch screen up.
            const bool languagePending = (g_gameStartScreensEnabled.Get() || g_gameLanguageSelectEnabled.Get()) &&
                                         game.GetState(0) == 0 && game.GetState(1) <= 6;
            if (!languagePending) {
                if (hud::HudScreen* screen = FindScreen(kSwitchScreen))
                    screen->Close();
                else
                    game.screenFade.Start(g_gameFadeTime.Get(), ape::xml::Color8{0, 0, 0, 0xFF},
                                          ape::xml::Color8{0, 0, 0, 0}, true, false);
            } else if (hud::HudObject* screen = hud::FindType2(kSwitchScreen)) {
                screen->SetActive(false);
            }
            game.transitionTime += 0.01f;
            if (!languagePending)
                audio::SetPauseAll(false);
        } else {
            if (game.GetState(0) == 0)
                g_tickWithoutRenderOverlap = false;
            const hud::HudObject* screen = hud::FindType2(kSwitchScreen);
            if ((screen && HudState(screen) == 0) || (!screen && !game.screenFade.active)) {
                game.transition = 0;
                game.transitionTime = 0.0f;
            }
        }
        break;
    case 0x10:
        game.transition = 0;
        game.ChangeState(1, 0);
        break;
    default:
        // Steps 3, 4 and 11 only wait a frame.
        ++game.transition;
        game.transitionTime = 0.0f;
        break;
    }
}

// The local pads the GUI listens to: both, except in the loading state
// where only the players' pads (or the active player's) count; the cursors
// of the listening pads follow their pointers (dimmed when the GUI does not
// take that pad).
static void UpdateGuiPads(SlyGame& game)
{
    uint32_t mask = 3;
    g_guiPadMask = mask;
    if (game.GetState(0) == 1) {
        mask = 0;
        for (uint32_t i = 0; i < game.localPlayerCount; ++i) {
            if (i == game.activePlayer || game.activePlayer == 0xFF)
                mask |= 1u << (game.players[i].padIndex & 0x3F);
        }
        g_guiPadMask = mask;
    }

    ape::ApeGuiObject* cursors = ape::FindGuiObject("Common.Cursors", nullptr);
    if (!cursors)
        return;
    AppRuntime& rt = GetAppRuntime();
    for (uint32_t i = 0; i < uint32_t(kLocalPlayerCount); ++i) {
        ape::ApeGuiObject* cursor = ape::FindGuiObject(ape::TempFormat("Cursor%02d", i + 1), cursors);
        if (!cursor)
            continue;
        const uint32_t bit = 1u << i;
        const AppPlayer& player = rt.players[i];
        if (!(bit & mask) || !(player.field_B5 & 0x80)) {
            cursor->SetVisible(false);
            continue;
        }
        float screen[2];
        ape::GetGuiScreenSize(screen);
        ape::Vec3 position = cursor->GetPosition();
        position.x = (player.field_D0[0] + 1.0f) * screen[0] * 0.5f;
        position.y = (player.field_D0[1] + 1.0f) * screen[1] * 0.5f;
        cursor->SetPosition(position);
        cursor->SetColor((g_guiPadMask & bit) ? g_uICursorColorOn.Get() : g_uICursorColorDisabled.Get());
        cursor->BringToFront(true);
        cursor->SetVisible(true);
    }
    cursors->SetVisible(false);
}

// While time stands still: the sign-in notice (system flag 0x80) or the
// no-pad notice (0x100), unless the system menu is open.
static void UpdateSystemNotices()
{
    if (g_systemEventFlags & kSysFlag_SystemMenu)
        return;
    if (g_systemEventFlags & kSysFlag_Suspend80)
        UpdateSystemNotice(g_signInNoticeState, "STR_MUST_BE_SIGNED_IN", kSysFlag_Suspend80, 0);
    else if (g_systemEventFlags & kSysFlag_Suspend100)
        UpdateSystemNotice(g_padDialogState, "STR_NO_CONTROLLERS", kSysFlag_Suspend100, 3);
}

// @func 0x00469D98 SlyGame::Update
bool SlyGame::Update(float dt)
{
    UpdateSunAnimation(dt);
    if (arServer)
        arServer->Update(ape::GetFrameClock().deltaTime);

    screenFade.Update(dt);
    UpdateTimeRamp(dt, *this);
    UpdateAudioRamp(dt, *this);
    dof.Update(dt);
    noisePulse.Update(dt);
    UpdateGodRayFade(dt, *this);
    desaturation.Update(dt);
    blur.Update(dt);
    if (flags2D & 0x02) {
        flags2D &= ~0x02;
        PhysicsMemoryGarbageCollect();
    }

    UpdateTransition(*this);
    UpdateGuiPads(*this);

    // A time source runs the clock: only callback list 12 survives, and the
    // frame ends once it has finished.
    if (timeSource) {
        for (int list = 0; list < kCallbackListCount; ++list) {
            if (list != 12)
                callbackLists[list].Clear();
        }
        if (!timeSource->Update(dt)) {
            delete timeSource;
            timeSource = nullptr;
            return true;
        }
    }

    float step;
    if (timeSource) {
        step = timeSource->deltaTime;
    } else {
        const float maxStep = 1.0f / float(g_debugClockClampFreqMin.Get());
        const float minStep = 1.0f / float(g_debugClockClampFreqMax.Get());
        step = std::fmax(minStep, std::fmin(dt, maxStep));
    }
    if (dt == 0.0f)
        step = 0.0f;
    if (timeRamp.active)
        step *= timeRamp.value;

    // The two time scales; each may run out after a while.
    struct ScaleSlot {
        float* scale;
        float* timer;
        uint8_t* flag;
    };
    const ScaleSlot scales[2] = {{&timeScaleA, &timeScaleATarget, &field_128590},
                                 {&timeScaleB, &timeScaleBTarget, &field_12859C}};
    float scale = 1.0f;
    for (const ScaleSlot& slot : scales) {
        scale *= *slot.scale;
        if (*slot.timer >= 0.0f) {
            if (step < *slot.timer) {
                *slot.timer -= step;
            } else {
                *slot.scale = 1.0f;
                *slot.timer = -1.0f;
                *slot.flag = 0;
            }
        }
    }
    step *= scale;
    UpdateSlowTimeAudio(dt);

    const bool advanced = step >= kMinStep;
    if (advanced) {
        if (!gameplay::StateMachine::Update(step))
            return false;
        // NOTE: PC addition: the PC physics world (sly/physics) advances with
        // the game step; on the console the level's Havok world is stepped by
        // code that is not ported yet.
        if (physics::World* world = physics::CurrentWorld())
            world->Step(step);
        autoSaveTimer += step;
    } else {
        UpdateSystemNotices();
        hud::UpdateHud(0.0f);
        if (timeSource) {
            RunCallbacks(12, 0.0f, false);
            ApplyTimeSourceView(*timeSource);
        }
    }

    if (ape::ApeGuiObject* hud = ape::FindGuiObject("InGame.HUD", nullptr))
        hud->SetVisible(!timeSource && menu == 0 && cutsceneQueue.Count() == 0);

    // The audio listener: the camera's axes; its position blends from the
    // player's character to the camera by the listener weight.
    if (mainView) {
        const ape::Matrix34& camera = mainView->camera;
        listener.xAxis = {camera.xAxis.x, camera.xAxis.y, camera.xAxis.z, listener.xAxis.pad};
        listener.yAxis = {camera.yAxis.x, camera.yAxis.y, camera.yAxis.z, listener.yAxis.pad};
        listener.zAxis = {camera.zAxis.x, camera.zAxis.y, camera.zAxis.z, listener.zAxis.pad};
        ape::Vec3 position = camera.translation;
        if (std::fabs(listenerWeightTime) >= kMinStep) {
            listenerWeightProgress += dt / listenerWeightTime;
            if (listenerWeightProgress > 1.0f) {
                listenerWeightProgress = 1.0f;
                listenerWeightTime = 0.0f;
            }
            const float t = 1.0f - InverseEase(listenerWeightProgress, listenerWeightCurve);
            listenerCameraWeight = listenerWeightStart + (listenerWeightTarget - listenerWeightStart) * t;
        }
        const entity::Entity* character = players[0].character;
        if (!timeSource && character && (character->flags & entity::kEnt_Alive)) {
            ape::Vec3 base = character->Position();
            if (character->HasTypeBit(0))
                base = const_cast<entity::Entity*>(character)->GetAimPoint();
            position.x = base.x + (position.x - base.x) * listenerCameraWeight;
            position.y = base.y + (position.y - base.y) * listenerCameraWeight;
            position.z = base.z + (position.z - base.z) * listenerCameraWeight;
        }
        listener.translation.x = position.x;
        listener.translation.y = position.y;
        listener.translation.z = position.z;
    }

    // Cursors pinned to a GUI object: both sit on its centre and the pointers
    // follow.
    if (cursorAnchor) {
        const ape::Vec3 centre = cursorAnchor->GetCenter();
        AppRuntime& rt = GetAppRuntime();
        for (int i = 0; i < kLocalPlayerCount; ++i) {
            if (ape::ApeGuiObject* cursor = ape::FindGuiObject(ape::TempFormat("Common.Cursors.%02d", i + 1), nullptr))
                cursor->SetPosition(centre);
            float screen[2];
            ape::GetGuiScreenSize(screen);
            rt.players[i].field_D0[0] = centre.x * 2.0f / screen[0] - 1.0f;
            rt.players[i].field_D0[1] = centre.y * 2.0f / screen[1] - 1.0f;
        }
    }
    return true;
}

} // namespace sly
