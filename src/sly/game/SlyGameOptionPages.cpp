// openTIT - Game world: the option menu pages' refresh functions (labels
// and sliders of a page show the current settings).
#include "sly/game/SlyGame.h"
#include "sly/game/FrameRate.h"
#include "sly/game/PcTexts.h"
#include "sly/game/Resolution.h"
#include "sly/game/Sixaxis.h"
#include "sly/game/SaveSlotsMenu.h"

#include "ape/core/ApeString.h"
#include "ape/level/ApeGui.h"
#include "sly/game/SystemMessages.h"
#include "ape/level/ApeGuiScript.h"
#include "sly/tuning/GameTuning.h"
#include "agl/AglDisplay.h"
#include "sly/game/Localization.h"
#include "sly/levels/ARServer.h"
#include "sly/game/hud/HudHideoutMenu.h"
#include "sly/game/hud/HudHooks.h"
#include "sly/game/AppRuntime.h"
#include "platform/Platform.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/AudioVoices.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/LevelParams.h"
#include "sly/entity/EntityDef.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/SlyGameStateData.h"
#include "sly/game/SlyGameStates.h"
#include "sly/save/SaveGame.h"
#include "sly/save/GameSettings.h"
#include "sly/entity/Awards.h"
#include "sly/entity/GameCamera.h"
#include "sly/camera/CameraModes.h"
#include "sly/components/CustomModel.h"
#include "sly/components/Binocucom.h"
#include "ape/math/ApeMatrixOps.h"

#include <cstdio>
#include <cstring>

#include <algorithm>
#include <cmath>

namespace sly {

extern bool g_settingsLoadFailed;   // SlyGameFrontEnd.cpp

namespace {

// GUI object type of the labels (ApeGuiObject::GetType).
constexpr int32_t kGuiType_Label = 3;

// Sets the text of the label `name` under `menu` (other object types are
// left alone).
void SetLabel(ape::ApeGuiObject* menu, const char* name, const char* text)
{
    ape::ApeGuiObject* label = ape::FindGuiObject(name, menu);
    if (label && label->GetType() == kGuiType_Label)
        label->SetText(text, false);
}

// Places a slider's tick along "UI.Slider.PositionMin/Max" for a 0..1 value.
void SetSliderTick(ape::ApeGuiObject* menu, const char* name, float value)
{
    ape::ApeGuiObject* tick = ape::FindGuiObject(name, menu);
    if (!tick)
        return;
    ape::Vec3 position = tick->GetPosition();
    const float minimum = g_uISliderPositionMin.Get();
    position.x = minimum + (g_uISliderPositionMax.Get() - minimum) * value;
    tick->SetPosition(position);
}

const char* OnOff(bool on)
{
    return on ? "$STR_ON" : "$STR_OFF";
}

const char* NormalInverted(bool inverted)
{
    return inverted ? "$STR_INVERTED" : "$STR_NORMAL";
}

} // namespace

// @func 0x0046D398 SlyGame::RefreshControlsPage
// NOTE: the console passes the menu page record (its GUI screen at +0x0C).
void SlyGame::RefreshControlsPage(ape::ApeGuiObject* screen)
{
    ape::ApeGuiObject* menu = ape::FindGuiObject("Menu", screen);
    if (!menu)
        return;
    SetLabel(menu, "CameraX", NormalInverted(settings.flags & GameSettings::kFlag_InvertCameraX));
    SetLabel(menu, "CameraY", NormalInverted(settings.flags & GameSettings::kFlag_InvertCameraY));
    SetLabel(menu, "Vibration", OnOff(settings.flags & GameSettings::kFlag_Vibration));
    BuildSixaxisLine(screen);   // PC
}

// @func 0x0046D5C8 SlyGame::RefreshAudioPage
void SlyGame::RefreshAudioPage(ape::ApeGuiObject* screen)
{
    ape::ApeGuiObject* menu = ape::FindGuiObject("Menu", screen);
    if (!menu)
        return;
    SetSliderTick(menu, "VolumeSFX.Tick", settings.volumes[0]);
    SetSliderTick(menu, "VolumeMusic.Tick", settings.volumes[1]);
    SetSliderTick(menu, "VolumeVO.Tick", settings.volumes[2]);
    SetSliderTick(menu, "VolumeMovie.Tick", settings.volumes[3]);

    static const char* const kFormats[] = {"$STR_DEFAULT", "$STR_AUDIO_FORMAT_SS", "$STR_AUDIO_FORMAT_SH",
                                           "$STR_AUDIO_FORMAT_DPRII", "5.1", "7.1"};
    static const char* const kCenterSpeaker[] = {"$STR_DEFAULT", "$STR_AUDIO_CSS_SMALL", "$STR_AUDIO_CSS_LARGE"};
    static const char* const kDynamicRange[] = {"$STR_DEFAULT", "$STR_AUDIO_DR_MAX", "$STR_AUDIO_DR_WIDE",
                                                "$STR_AUDIO_DR_NORMAL", "$STR_AUDIO_DR_NARROW",
                                                "$STR_AUDIO_DR_MIDNIGHT"};
    // NOTE: the console does not check the indices.
    if (settings.audioFormat < 6)
        SetLabel(menu, "Format", kFormats[settings.audioFormat]);
    if (settings.centerSpeaker < 3)
        SetLabel(menu, "CenterSpeakerSize", kCenterSpeaker[settings.centerSpeaker]);
    if (settings.dynamicRange < 6)
        SetLabel(menu, "DynamicRange", kDynamicRange[settings.dynamicRange]);
}

} // namespace sly

namespace sly {

namespace {

// Greys out a control that the TV cannot use: no pad focus and a low alpha.
void DimControl(ape::ApeGuiObject* object)
{
    if (!object)
        return;
    object->SetFlag30(false);
    ape::xml::Color8 color = object->GetColor();
    color.a = 0x41;
    object->SetColor(color);
}

} // namespace

namespace {

// PC: the resolution takes the line of the AR server, a second screen on a
// PS Vita that the PC version has no use for.
void BuildResolutionLine(ape::ApeGuiObject* screen)
{
    for (const char* column : {"Data", "Menu"}) {
        ape::ApeGuiObject* parent = ape::FindGuiObject(column, screen);
        ape::ApeGuiObject* arServer = parent ? ape::FindGuiObject("ARServer", parent) : nullptr;
        if (!arServer)
            continue;
        ape::ApeGuiObject* line = ape::FindGuiObject("Resolution", parent);
        if (!line)
            line = arServer->Clone("Resolution", parent, parent->owner, true);
        arServer->SetVisible(false);
        arServer->SetFlag30(false);
        line->SetVisible(true);
    }
    SetLabel(screen, "Data.Resolution", GetPcText(PcText::Resolution));
    SetLabel(screen, "Menu.Resolution", ResolutionName());
}

} // namespace

// @func 0x0046C988 SlyGame::RefreshDisplayPage
// Subtitles, brightness (applied to the display at once), radar, the 3D
// strength slider and switch (greyed out without a 3D TV), language and
// the AR server switch.
void SlyGame::RefreshDisplayPage(ape::ApeGuiObject* screen)
{
    constexpr uint32_t kFlag_Subtitles = 1u << 27;
    constexpr uint32_t kFlag_Stereo = 1u << 26;
    constexpr uint32_t kFlag_Radar = 1u << 25;
    const bool stereoTv = agl::GetDisplaySettings().stereoAvailable;

    ape::ApeGuiObject* menu = ape::FindGuiObject("Menu", screen);
    if (menu) {
        SetLabel(menu, "Subtitles", OnOff(settings.flags & kFlag_Subtitles));
        SetSliderTick(menu, "Brightness.Tick", settings.brightness);
        ApplyBrightness();
        SetLabel(menu, "Radar", OnOff(settings.flags & kFlag_Radar));
        if (!stereoTv) {
            DimControl(ape::FindGuiObject("Strength", menu));
            ape::ApeGuiObject* state = ape::FindGuiObject("State", menu);
            if (state && state->GetType() == kGuiType_Label)
                state->SetText(OnOff(settings.flags & kFlag_Stereo), false);
            DimControl(state);
        } else {
            const float strength = std::clamp(settings.screenScale, 0.0f, 1.0f);
            if (std::fabs(strength - settings.screenScale) > 1e-5f)
                field_1054[0] = 1;   // the options changed
            settings.screenScale = strength;
            SetSliderTick(menu, "Strength.Tick", strength);
            SetLabel(menu, "State", OnOff(settings.flags & kFlag_Stereo));
        }
        if (settings.language < kLanguageCount)
            SetLabel(menu, "Language", GetLanguageInfo(settings.language).nativeName);
        if (stereoTv)
            ApplyStereoOptions();
    }
    ape::ApeGuiObject* data = ape::FindGuiObject("Data", screen);
    BuildResolutionLine(screen);
    BuildFrameRateLine(screen);   // PC
    if (!stereoTv) {
        // NOTE: the console looks these up under "Data" (null scope when
        // there is none).
        DimControl(ape::FindGuiObject("Strength", data));
        DimControl(ape::FindGuiObject("State", data));
    }
}

} // namespace sly

namespace sly {

// @func 0x0046F944 SlyGame::OnControlsPageAccept
void SlyGame::OnControlsPageAccept(const ape::GuiEvent& event)
{
    // Option objects of the controls page. NOTE: their names are unknown.
    constexpr uint32_t kObj_Vibration = ape::NameHash("Vibration");
    constexpr uint32_t kObj_CameraX = ape::NameHash("CameraX");
    constexpr uint32_t kObj_CameraY = ape::NameHash("CameraY");
    constexpr uint32_t kGuiEvent_Refresh = 0x10;
    if (!event.object)
        return;
    uint32_t flag = 0;
    switch (event.object->nameHash) {
    case kObj_Vibration: flag = GameSettings::kFlag_Vibration; break;
    case kObj_CameraX: flag = GameSettings::kFlag_InvertCameraX; break;
    case kObj_CameraY: flag = GameSettings::kFlag_InvertCameraY; break;
    case ape::NameHash("Sixaxis"): UseSixaxis(!UsesSixaxis()); break;   // PC
    default: return;
    }
    settings.flags ^= flag;
    hud::PlayHudSound(toggleSound);
    field_1054[0] = 1;   // the options changed
    ape::ApeGuiObject* menuGui = nullptr;
    if (auto* hideout = static_cast<hud::HudHideoutMenu*>(hud::FindActiveMenu()))
        menuGui = hideout->gui;
    ape::SendGuiEvent(kGuiEvent_Refresh, event.pad, menuGui, 0);
}

} // namespace sly

namespace sly {

// @func 0x0046EA98 SlyGame::OnMovesPageEvent
void SlyGame::OnMovesPageEvent(const ape::GuiEvent& event)
{
    constexpr uint32_t kGuiEvent_FocusGained = 1;
    constexpr uint32_t kGuiEvent_FocusLost = 2;
    constexpr uint32_t kGuiEvent_Right = 10;
    constexpr uint32_t kGuiEvent_Left = 11;
    constexpr uint32_t kGuiEvent_Refresh = 0x10;
    constexpr uint8_t kCategoryCount = 4;
    if (!event.object || (event.type != kGuiEvent_Right && event.type != kGuiEvent_Left))
        return;
    hud::PlayHudSound(toggleSound);
    if (event.type == kGuiEvent_Right)
        movesCategory = uint8_t((movesCategory + 1) % kCategoryCount);
    else
        movesCategory = movesCategory != 0 ? uint8_t(movesCategory - 1) : uint8_t(kCategoryCount - 1);
    movesPage = 0;
    field_1285C7 = 0;

    const uint8_t pad = players[activePlayer % kMaxPlayers].padIndex;
    if (menuFocus)
        ape::SendGuiEvent(kGuiEvent_FocusLost, pad, menuFocus, 0);
    ape::ApeGuiObject* menuGui = nullptr;
    if (auto* hideout = static_cast<hud::HudHideoutMenu*>(hud::FindActiveMenu()))
        menuGui = hideout->gui;
    ape::SendGuiEvent(kGuiEvent_Refresh, event.pad, menuGui, 0);

    menuFocus = FindFocusableGuiObject(event.object->parent);
    if (!menuFocus)
        return;
    // Both pointers jump to the focused object (screen centre -1..1).
    const ape::Vec3 centre = menuFocus->GetCenter();
    for (AppPlayer& player : GetAppRuntime().players) {
        float screen[2];
        ape::GetGuiScreenSize(screen);
        const float x = centre.x * 2.0f / screen[0] - 1.0f;
        const float y = centre.y * 2.0f / screen[1] - 1.0f;
        std::memcpy(&player.field_D0[0], &x, sizeof x);
        std::memcpy(&player.field_D0[1], &y, sizeof y);
        menuFocusPad = pad;
        ape::SendGuiEvent(kGuiEvent_FocusGained, pad, menuFocus, 0);
        ape::SetGuiSlot(pad, menuFocus);
    }
}

} // namespace sly

namespace sly {

// @func 0x0046EFB8 SlyGame::OnAudioPageEvent
void SlyGame::OnAudioPageEvent(const ape::GuiEvent& event)
{
    // Option objects of the audio page. NOTE: their names are unknown.
    constexpr uint32_t kObj_Format = ape::NameHash("Format");
    constexpr uint32_t kObj_Volume1 = ape::NameHash("VolumeMusic");
    constexpr uint32_t kObj_Volume3 = ape::NameHash("VolumeMovie");
    constexpr uint32_t kObj_Volume0 = ape::NameHash("VolumeSFX");
    constexpr uint32_t kObj_CenterSpeaker = ape::NameHash("CenterSpeakerSize");
    constexpr uint32_t kObj_Volume2 = ape::NameHash("VolumeVO");
    constexpr uint32_t kObj_DynamicRange = ape::NameHash("DynamicRange");
    constexpr uint32_t kGuiEvent_Right = 10;
    constexpr uint32_t kGuiEvent_Refresh = 0x10;
    if (!event.object)
        return;
    const bool up = event.type == kGuiEvent_Right;

    // Moves a volume one slider step; returns false when it did not change.
    auto stepVolume = [&](float& volume) {
        const float before = volume;
        const float step = 1.0f / float(g_uISliderNumSteps.Get());
        volume = std::clamp(up ? volume + step : volume - step, 0.0f, 1.0f);
        hud::PlayHudSound(before == volume ? sliderStopSound : sliderSound);
        return before != volume;
    };
    // Cycles a choice over `count` options.
    auto cycle = [&](uint8_t& choice, uint8_t count) {
        choice = up ? uint8_t((choice + 1) % count) : (choice != 0 ? uint8_t(choice - 1) : uint8_t(count - 1));
        hud::PlayHudSound(toggleSound);
    };

    audio::AudioVolumeSettings& scales = audio::g_volumeSettings;
    switch (event.object->nameHash) {
    case kObj_Format:
        cycle(settings.audioFormat, 6);
        audio::SetSpeakerFormat(settings.audioFormat);
        break;
    case kObj_Volume1:
        stepVolume(settings.volumes[1]);
        scales.musicScale = settings.volumes[1];
        break;
    case kObj_Volume3:
        stepVolume(settings.volumes[3]);
        break;
    case kObj_Volume0:
        stepVolume(settings.volumes[0]);
        scales.sfxScale = settings.volumes[0];
        break;
    case kObj_CenterSpeaker:
        cycle(settings.centerSpeaker, 3);
        audio::SetCenterSpeakerSize(settings.centerSpeaker);
        break;
    case kObj_Volume2:
        stepVolume(settings.volumes[2]);
        scales.voiceScale = settings.volumes[2];
        break;
    case kObj_DynamicRange:
        cycle(settings.dynamicRange, 6);
        audio::SetDynamicRange(settings.dynamicRange);
        break;
    default:
        return;
    }
    field_1054[0] = 1;   // the options changed
    ape::ApeGuiObject* menuGui = nullptr;
    if (auto* hideout = static_cast<hud::HudHideoutMenu*>(hud::FindActiveMenu()))
        menuGui = hideout->gui;
    ape::SendGuiEvent(kGuiEvent_Refresh, event.pad, menuGui, 0);
}

} // namespace sly

namespace sly {

// @func 0x0046E438 SlyGame::RefreshMoviesPage
// NOTE: the console passes the menu page record (its GUI screen at +0x0C).
void SlyGame::RefreshMoviesPage(ape::ApeGuiObject* screen)
{
    constexpr uint8_t kSub_FrontEndExtras = 0x18;   // NOTE: name from use
    constexpr uint8_t kMenu_Movies = 0x0E;
    constexpr uint32_t kMoviesPerPage = 8;
    constexpr uint32_t kGroup_Cinematics = 0;
    constexpr uint32_t kGroup_Other = 1;

    ape::ApeTArray<game::Unlockable*> movies;
    const bool cinematics = (GetState(0) == 0 && GetState(1) == kSub_FrontEndExtras) || menu == kMenu_Movies;
    game::CollectUnlockables(cinematics ? kGroup_Cinematics : kGroup_Other, movies);

    ape::ApeGuiObject* list = ape::FindGuiObject("Moves", screen);
    if (!list)
        return;
    for (uint32_t i = 0; i < kMoviesPerPage; ++i) {
        ape::ApeGuiObject* label = ape::FindGuiObject(ape::TempFormat("Move%02d", i + 1), list);
        if (!label || label->GetType() != kGuiType_Label)
            continue;
        const uint32_t index = moviesPage * kMoviesPerPage + i;
        if (index < movies.Count()) {
            const game::Unlockable* movie = movies[index];
            const bool known = game::IsUnlocked(static_cast<uint32_t>(movie->index)) || movie->defaultUnlocked;
            label->SetText(known ? movie->movieName : "$STR_UNKNOWN", false);
            label->SetFlag30(true);
        } else {
            label->SetText("", false);
            label->SetFlag30(false);
        }
    }
}

} // namespace sly

namespace sly {

// @func 0x0046FBD0 SlyGame::OnDisplayPageEvent
void SlyGame::OnDisplayPageEvent(const ape::GuiEvent& event)
{
    constexpr uint32_t kGuiEvent_Right = 10;
    constexpr uint32_t kGuiEvent_Left = 11;
    constexpr uint32_t kGuiEvent_Refresh = 0x10;
    constexpr uint32_t kObj_Brightness = ape::NameHash("Brightness");
    constexpr uint32_t kObj_State = ape::NameHash("State");  // "State" (3D on/off)
    constexpr uint32_t kObj_Radar = ape::NameHash("Radar");
    constexpr uint32_t kObj_ArServer = ape::NameHash("ARServer");
    constexpr uint32_t kObj_Language = ape::NameHash("Language");
    constexpr uint32_t kObj_Subtitles = ape::NameHash("Subtitles");
    constexpr uint32_t kObj_Strength = ape::NameHash("Strength");  // "Strength" (3D)
    constexpr uint32_t kFlag_Subtitles = 1u << 27;
    constexpr uint32_t kFlag_Stereo = 1u << 26;
    constexpr uint32_t kFlag_Radar = 1u << 25;
    constexpr uint32_t kFlag_ArServer = 1u << 24;
    if (!event.object)
        return;

    auto refresh = [&]() {
        ape::ApeGuiObject* menuGui = nullptr;
        if (auto* hideout = static_cast<hud::HudHideoutMenu*>(hud::FindActiveMenu()))
            menuGui = hideout->gui;
        ape::SendGuiEvent(kGuiEvent_Refresh, event.pad, menuGui, 0);
    };
    // A slider step of 1 / UI.Slider.NumSteps, kept within 0..1.
    auto slide = [&](float& value, bool up) {
        const float before = value;
        const float step = 1.0f / float(g_uISliderNumSteps.Get());
        value = std::clamp(up ? before + step : before - step, 0.0f, 1.0f);
        hud::PlayHudSound(value == before ? sliderStopSound : sliderSound);
        field_1054[0] = 1;   // the options changed
        refresh();
    };
    auto toggle = [&](uint32_t flag) {
        settings.flags ^= flag;
        hud::PlayHudSound(toggleSound);
        field_1054[0] = 1;
        refresh();
    };

    switch (event.object->nameHash) {
    case ape::NameHash("Resolution"):   // PC
        if (event.type != kGuiEvent_Right && event.type != kGuiEvent_Left)
            break;
        hud::PlayHudSound(StepResolution(event.type == kGuiEvent_Right) ? toggleSound : sliderStopSound);
        refresh();
        break;
    case ape::NameHash("FPS"):   // PC
        if (event.type != kGuiEvent_Right && event.type != kGuiEvent_Left)
            break;
        hud::PlayHudSound(StepFrameRate(event.type == kGuiEvent_Right) ? sliderSound : sliderStopSound);
        refresh();
        break;
    case kObj_Brightness:
        slide(settings.brightness, event.type == kGuiEvent_Right);
        break;
    case kObj_Strength:
        if (event.type == kGuiEvent_Right || event.type == kGuiEvent_Left)
            slide(settings.screenScale, event.type == kGuiEvent_Right);
        break;
    case kObj_State:
        toggle(kFlag_Stereo);
        break;
    case kObj_Radar:
        toggle(kFlag_Radar);
        break;
    case kObj_Subtitles:
        toggle(kFlag_Subtitles);
        break;
    case kObj_ArServer: {
        // Look for the client again unless one is known (turning on).
        const bool on = (settings.flags & kFlag_ArServer) != 0;
        if (!on || levels::ARDiscoveredHost() != 0)
            levels::DiscoverARClient();
        settings.flags ^= kFlag_ArServer;
        hud::PlayHudSound(toggleSound);
        field_1054[0] = 1;
        if (!(settings.flags & kFlag_ArServer)) {
            delete arServer;
            arServer = nullptr;
        } else if (!arServer) {
            arServer = new levels::ARServer();
        }
        refresh();
        break;
    }
    case kObj_Language: {
        if (!g_gameLanguageSelectEnabled.Get())
            break;
        const int count = SupportedLanguageCount();
        if (event.type == kGuiEvent_Right)
            field_1058 = uint8_t((field_1058 + 1) % count);
        else if (event.type == kGuiEvent_Left)
            field_1058 = field_1058 == 0 ? uint8_t(count - 1) : uint8_t(field_1058 - 1);
        else
            break;
        settings.language = uint8_t(SupportedLanguage(field_1058));
        field_1054[3] = 1;   // NOTE: +0x1057, the language changed
        field_1054[0] = 1;
        hud::PlayHudSound(toggleSound);
        refresh();
        break;
    }
    default:
        break;
    }
}

// @func 0x0046DB28 SlyGame::RefreshExtrasPage
void SlyGame::RefreshExtrasPage(ape::ApeGuiObject* screen)
{
    const game::PlayerProgress& profile = game::ProfileProgress(players[activePlayer].index);
    game::JobManager* jobs = game::GetJobManager();
    const uint32_t masks = jobs ? uint32_t(jobs->CountCollectedMasks()) : 0;
    const uint32_t totalMasks = jobs ? uint32_t(jobs->TotalMaskCount()) : 0;
    auto label = [](int i) { return ape::TempFormat("Extra%02d", i + 1); };

    if (ape::ApeGuiObject* menu = ape::FindGuiObject("Menu", screen)) {
        for (int i = 0; i < kExtraCount; ++i) {
            const char* text = "$STR_UNKNOWN";
            if (ExtraEarned(i, masks, kExtras[i].masksNeeded))
                text = (profile.extraStates[i] & 0x02) ? "$STR_ON" : "$STR_OFF";
            SetLabel(menu, label(i), text);
        }
    }
    if (ape::ApeGuiObject* cost = ape::FindGuiObject("Cost", screen)) {
        for (int i = 0; i < kExtraCount; ++i)
            SetLabel(cost, label(i), ape::TempFormat("%d", kExtras[i].masksNeeded));
        SetLabel(cost, "MaskCount", ape::TempFormat("%d/%d", masks < totalMasks ? masks : totalMasks, totalMasks));
    }
    if (ape::ApeGuiObject* data = ape::FindGuiObject("Data", screen)) {
        for (int i = 0; i < kExtraCount; ++i)
            SetLabel(data, label(i),
                     ExtraEarned(i, masks, kExtras[i].masksNeeded) ? kExtras[i].name : "$STR_UNKNOWN");
    }
}

// @func 0x00473228 SlyGame::OnExtrasPageAccept
void SlyGame::OnExtrasPageAccept(const ape::GuiEvent& event)
{
    constexpr uint32_t kGuiEvent_Refresh = 0x10;
    constexpr uint8_t kExtraOn = 0x02;
    // The extras that replace the cane, by the damage type they give it.
    constexpr uint32_t kDamage_Wrench = ape::NameHash("RatchetWrench");  // extra 7
    constexpr uint32_t kDamage_Amp = ape::NameHash("ColeAmp");  // extra 8
    if (!event.object)
        return;
    int number = 0;
    if (std::sscanf(event.object->name, "Extra%d", &number) != 1)
        return;
    const int index = number - 1;
    if (index < 0 || index >= kExtraCount)
        return;
    game::JobManager* jobs = game::GetJobManager();
    const uint32_t masks = jobs ? uint32_t(jobs->CountCollectedMasks()) : 0;
    if (!ExtraEarned(index, masks, kExtras[index].masksNeeded)) {
        hud::PlayHudSound(sliderStopSound);
        return;
    }

    game::PlayerProgress& profile = game::ProfileProgress(players[activePlayer].index);
    profile.extraStates[index] ^= kExtraOn;
    hud::PlayHudSound(toggleSound);
    field_1054[1] = 1;   // NOTE: +0x1055, the options changed
    // Pairs that exclude each other: the two paragliders, the two canes.
    static const int kPartner[kExtraCount] = {1, 0, -1, -1, -1, -1, 7, 6};
    if (kPartner[index] >= 0)
        profile.extraStates[kPartner[index]] &= ~kExtraOn;
    if (profile.extraStates[7] & kExtraOn)
        profile.caneDamageType = kDamage_Amp;
    else if (profile.extraStates[6] & kExtraOn)
        profile.caneDamageType = kDamage_Wrench;
    else
        profile.caneDamageType = 0;

    ape::ApeGuiObject* menuGui = nullptr;
    if (auto* hideout = static_cast<hud::HudHideoutMenu*>(hud::FindActiveMenu()))
        menuGui = hideout->gui;
    ape::SendGuiEvent(kGuiEvent_Refresh, event.pad, menuGui, 0);
}

// @func 0x00472DF8 SlyGame::OnMoviesPageEvent
void SlyGame::OnMoviesPageEvent(const ape::GuiEvent& event)
{
    constexpr uint32_t kGuiEvent_FocusGained = 1;
    constexpr uint32_t kGuiEvent_FocusLost = 2;
    constexpr uint32_t kGuiEvent_Right = 10;
    constexpr uint32_t kGuiEvent_Left = 11;
    constexpr uint32_t kGuiEvent_Refresh = 0x10;
    // NOTE: both directions do the same on the console.
    if (!event.object || (event.type != kGuiEvent_Right && event.type != kGuiEvent_Left))
        return;
    moviesPage = 0;
    field_1285C9 = 0;

    const uint8_t pad = players[activePlayer % kMaxPlayers].padIndex;
    if (menuFocus)
        ape::SendGuiEvent(kGuiEvent_FocusLost, pad, menuFocus, 0);
    ape::ApeGuiObject* menuGui = nullptr;
    if (auto* hideout = static_cast<hud::HudHideoutMenu*>(hud::FindActiveMenu()))
        menuGui = hideout->gui;
    ape::SendGuiEvent(kGuiEvent_Refresh, event.pad, menuGui, 0);

    menuFocus = FindFocusableGuiObject(event.object->parent);
    if (!menuFocus)
        return;
    const ape::Vec3 centre = menuFocus->GetCenter();
    for (AppPlayer& player : GetAppRuntime().players) {
        float screen[2];
        ape::GetGuiScreenSize(screen);
        const float x = centre.x * 2.0f / screen[0] - 1.0f;
        const float y = centre.y * 2.0f / screen[1] - 1.0f;
        std::memcpy(&player.field_D0[0], &x, sizeof x);
        std::memcpy(&player.field_D0[1], &y, sizeof y);
        menuFocusPad = pad;
        ape::SendGuiEvent(kGuiEvent_FocusGained, pad, menuFocus, 0);
        ape::SetGuiSlot(pad, menuFocus);
    }
}

} // namespace sly

namespace sly {

namespace {

// A move of the moves page (title and description string keys).
struct MoveText {
    const char* title;
    const char* desc;
};
#define MOVE(id) {"$MOVE_" id "_TITLE", "$MOVE_" id "_DESC"}
// Tables 0x00AE7164, 0x00AE7468, 0x00AE7C9C and 0x00AE8058.
const MoveText kGeneralMoves[] = {
    MOVE("ALL_GROUNDMOVEMENT"), MOVE("ALL_JUMP"), MOVE("ALL_INTERACT"), MOVE("ALL_SPRINT"),
    MOVE("ALL_PRIMARYATTACK"), MOVE("ALL_CAMERAMOVEMENT"), MOVE("ALL_BINOCUCOM"), MOVE("ALL_COMPASS"),
};
const MoveText kCooperMoves[] = {
    MOVE("COOPER_JUMPATTACK"), MOVE("COOPER_KNOCKOUTDIVE"), MOVE("COOPER_STEALTHSLAM"),
    MOVE("COOPER_CANECHARGE"), MOVE("COOPER_PICKPOCKET"), MOVE("COOPER_ATTACHRAIL"),
    MOVE("COOPER_ATTACHSPIRE"), MOVE("COOPER_ATTACHPOLE"), MOVE("COOPER_ATTACHHOOK"),
    MOVE("COOPER_ATTACHSPRING"), MOVE("COOPER_ATTACHSIDLE"),
};
const MoveText kAncestorMoves[] = {
    MOVE("ANCESTOR_RIOICHI_COMBO"), MOVE("ANCESTOR_RIOICHI_MEGACHARGE"), MOVE("ANCESTOR_RIOICHI_TAKEDOWN"),
    MOVE("ANCESTOR_RIOICHI_SUPERSPIRE"), MOVE("ANCESTOR_RIOICHI_SILENTSPRINT"),
    MOVE("ANCESTOR_KIDCOOPER_COMBO"), MOVE("ANCESTOR_KIDCOOPER_MEGACHARGE"),
    MOVE("ANCESTOR_KIDCOOPER_TAKEDOWN"), MOVE("ANCESTOR_KIDCOOPER_CRACKSHOT"),
    MOVE("ANCESTOR_CAVEMAN_COMBO"), MOVE("ANCESTOR_CAVEMAN_MEGACHARGE"), MOVE("ANCESTOR_CAVEMAN_TAKEDOWN"),
    MOVE("ANCESTOR_CAVEMAN_ROAR"), MOVE("ANCESTOR_CAVEMAN_WALLCLIMB"),
    MOVE("ANCESTOR_SIRGALLETH_COMBO"), MOVE("ANCESTOR_SIRGALLETH_MEGACHARGE"),
    MOVE("ANCESTOR_SIRGALLETH_TAKEDOWN"), MOVE("ANCESTOR_SIRGALLETH_SUPERSPRING"),
    MOVE("ANCESTOR_SIRGALLETH_SHIELDCHARGE"),
    MOVE("ANCESTOR_SALIM_COMBO"), MOVE("ANCESTOR_SALIM_MEGACHARGE"), MOVE("ANCESTOR_SALIM_TAKEDOWN"),
    MOVE("ANCESTOR_SALIM_SUPERPOLE"), MOVE("ANCESTOR_SALIM_MAGICCARPET"),
};
const MoveText kCostumeMoves[] = {
    MOVE("COSTUME_SAMURAISHIELD"), MOVE("COSTUME_SAMURAIFIRERESIST"), MOVE("COSTUME_JAILBIRDBALL"),
    MOVE("COSTUME_JAILBIRDBALLTHROW"), MOVE("COSTUME_NEANDERTHALPLAYDEAD"), MOVE("COSTUME_NEANDERTHALPOUNCE"),
    MOVE("COSTUME_ARCHERSHOOT"), MOVE("COSTUME_THIEFSWORD"), MOVE("COSTUME_THIEFTIME"),
};
#undef MOVE

// The job each ancestor move comes with (table 0x00AE7D5C). NOTE: the job
// names are unknown.
constexpr uint32_t kAncestorJobs[] = {
    ape::NameHash("Japan_SushiStartup"), ape::NameHash("Japan_SushiStartup"), ape::NameHash("Japan_SushiStartup"), ape::NameHash("Japan_SushiStartup"), ape::NameHash("Japan_SushiStartup"),
    ape::NameHash("West_ToothpicksVault"), ape::NameHash("West_ToothpicksVault"), ape::NameHash("West_ToothpicksVault"), ape::NameHash("West_ToothpicksVault"),
    ape::NameHash("IceAge_GettingStronger"), ape::NameHash("IceAge_GettingStronger"), ape::NameHash("IceAge_GettingStronger"), ape::NameHash("IceAge_GettingStronger"), ape::NameHash("IceAge_GettingStronger"),
    ape::NameHash("England_CaneSwipe"), ape::NameHash("England_CaneSwipe"), ape::NameHash("England_CaneSwipe"), ape::NameHash("England_CaneSwipe"), ape::NameHash("England_CaneSwipe"),
    ape::NameHash("Arabia_SpecialDelivery"), ape::NameHash("Arabia_SpecialDelivery"), ape::NameHash("Arabia_SpecialDelivery"), ape::NameHash("Arabia_SpecialDelivery"), ape::NameHash("Arabia_SpecialDelivery"),
};
// The costume each costume move comes with (table 0x00AE80A0).
constexpr uint32_t kCostumeKeys[] = {
    ape::NameHash("Sly_SamuraiArmor"), ape::NameHash("Sly_SamuraiArmor"),
    ape::NameHash("SlyJail"), ape::NameHash("SlyJail"),
    ape::NameHash("SlySabertooth"), ape::NameHash("SlySabertooth"),
    ape::NameHash("SlyRobin"),
    ape::NameHash("SlySinbad"), ape::NameHash("SlySinbad"),
};

// Category names (table 0x00F65DD4).
const char* const kMoveCategories[] = {
    "$MOVE_CATEGORY_GENERAL", "$MOVE_CATEGORY_COOPER", "$MOVE_CATEGORY_ANCESTORS", "$MOVE_CATEGORY_COSTUME",
};

} // namespace

// @func 0x0046DFF0 SlyGame::RefreshMovesPage
// NOTE: the console passes the menu page record (its GUI screen at +0x0C).
void SlyGame::RefreshMovesPage(ape::ApeGuiObject* screen)
{
    constexpr uint32_t kMovesPerPage = 5;
    enum : uint8_t { kGeneral, kCooper, kAncestors, kCostume };
    if (ape::ApeGuiObject* label = ape::FindGuiObject("Category.Msg", screen);
        label && label->GetType() == kGuiType_Label)
        label->SetText(kMoveCategories[movesCategory & 3], false);

    ape::ApeGuiObject* list = ape::FindGuiObject("Moves", screen);
    if (!list)
        return;
    game::JobManager* jobs = game::GetJobManager();
    for (uint32_t i = 0; i < kMovesPerPage; ++i) {
        ape::ApeGuiObject* label = ape::FindGuiObject(ape::TempFormat("Move%02d", i + 1), list);
        if (!label || label->GetType() != kGuiType_Label)
            continue;
        const MoveText* moves = nullptr;
        uint32_t count = 0;
        switch (movesCategory) {
        case kGeneral: moves = kGeneralMoves; count = 8; break;
        case kCooper: moves = kCooperMoves; count = 11; break;
        case kAncestors: moves = kAncestorMoves; count = 24; break;
        case kCostume: moves = kCostumeMoves; count = 9; break;
        default: break;
        }
        const uint32_t index = movesPage * kMovesPerPage + i;
        if (index >= count) {
            label->SetText("", false);
            label->SetFlag30(false);
            continue;
        }
        bool known = true;
        if (movesCategory == kCostume) {
            known = jobs && jobs->IsJobValueFlagged(kCostumeKeys[index]);
        } else if (movesCategory == kAncestors) {
            const game::Episode* job = jobs ? jobs->FindEpisode(kAncestorJobs[index]) : nullptr;
            known = job && job->State() >= 1;
        }
        label->SetText(known ? moves[index].title : "$STR_UNKNOWN", false);
        label->SetFlag30(true);
    }
}

namespace {

// GUI events the menus handle (see also the page handlers above).
constexpr uint32_t kGuiEvent_FocusGained = 1;
constexpr uint32_t kGuiEvent_FocusLost = 2;
constexpr uint32_t kGuiEvent_CanFocus = 3;
constexpr uint32_t kGuiEvent_PointerFocus = 4;   // NOTE: name from use (a pad's pointer moved onto an object)
constexpr uint32_t kGuiEvent_Accept = 5;
constexpr uint32_t kGuiEvent_Answer = 6;         // NOTE: name from use (sent for the prompt's yes button)
constexpr uint32_t kGuiEvent_ScreenOpen = 0x0C;  // 0x0C and 0x0D. NOTE: names from use
constexpr uint32_t kGuiEvent_ScreenOpen2 = 0x0D;
constexpr uint32_t kGuiEvent_ScreenClose = 0x0F;
constexpr uint32_t kGuiEvent_Refresh = 0x10;

constexpr uint32_t kHideoutMenu_Goals = ape::NameHash("GoalSelect");   // NOTE: name from its "Goal_*" scripts

// Option descriptions by option object.
struct OptionDesc {
    uint32_t object;
    const char* desc;
};
const OptionDesc kDisplayOptionDescs[] = {
    {ape::NameHash("Brightness"), "$STR_BRIGHTNESS_DESC"},
    {ape::NameHash("State"), "$STR_3DMODE_DESC"},
    {ape::NameHash("Radar"), "$STR_RADAR_DESC"},
    {ape::NameHash("ARServer"), "$STR_ARSERVER_DESC"},
    {ape::NameHash("Language"), "$STR_LANGUAGE_DESC"},
    {ape::NameHash("Subtitles"), "$STR_SUBTITLES_DESC"},
    {ape::NameHash("Strength"), "$STR_3DSTRENGTH_DESC"},
};
const OptionDesc kControlOptionDescs[] = {
    {ape::NameHash("Vibration"), "$STR_VIBRATION_DESC"},
    {ape::NameHash("CameraX"), "$STR_LOOK_LEFT_RIGHT_DESC"},
    {ape::NameHash("CameraY"), "$STR_LOOK_UP_DOWN_DESC"},
};
const OptionDesc kAudioOptionDescs[] = {
    {ape::NameHash("Format"), "$STR_AUDIO_FORMAT_DESC"},
    {ape::NameHash("VolumeMusic"), "$STR_MUSIC_VOLUME_DESC"},
    {ape::NameHash("VolumeMovie"), "$STR_MOVIE_VOLUME_DESC"},
    {ape::NameHash("VolumeSFX"), "$STR_SOUND_EFFECT_VOLUME_DESC"},
    {ape::NameHash("CenterSpeakerSize"), "$STR_AUDIO_CSS_DESC"},
    {ape::NameHash("VolumeVO"), "$STR_SPEECH_VOLUME_DESC"},
    {ape::NameHash("DynamicRange"), "$STR_AUDIO_DR_DESC"},
};

template <size_t N>
const char* FindOptionDesc(const OptionDesc (&table)[N], uint32_t object)
{
    switch (object) {   // PC
    case ape::NameHash("Resolution"): return GetPcText(PcText::ResolutionHelp);
    case ape::NameHash("FPS"): return GetPcText(PcText::FpsHelp);
    case ape::NameHash("Sixaxis"): return GetPcText(PcText::SixaxisHelp);
    default: break;
    }
    for (const OptionDesc& entry : table) {
        if (entry.object == object)
            return entry.desc;
    }
    return "";
}

// The "Desc.Msg" label of the page holding `object` (its grandparent).
ape::ApeGuiObject* PageDescLabel(const ape::ApeGuiObject* object)
{
    if (!object->parent || !object->parent->parent)
        return nullptr;
    ape::ApeGuiObject* label = ape::FindGuiObject("Desc.Msg", object->parent->parent);
    return label && label->GetType() == kGuiType_Label ? label : nullptr;
}

// Points both local players' GUI pointers at the centre of `object`
// (screen coordinates mapped to -1..1).
void PointPlayersAt(ape::ApeGuiObject* object)
{
    const ape::Vec3 centre = object->GetCenter();
    for (AppPlayer& player : GetAppRuntime().players) {
        float screen[2];
        ape::GetGuiScreenSize(screen);
        const float pointer[2] = {centre.x * 2.0f / screen[0] - 1.0f, centre.y * 2.0f / screen[1] - 1.0f};
        player.SetField_D0(pointer);
    }
}

// Shows or hides the selection arrows of an option: its own "SelectL" /
// "SelectR" and the page's "Menu.<name>.SelectL/R".
void ShowSelectArrows(ape::ApeGuiObject* object, bool visible)
{
    for (const char* name : {"SelectR", "SelectL"}) {
        if (ape::ApeGuiObject* arrow = ape::FindGuiObject(name, object))
            arrow->SetVisible(visible);
    }
    if (object->parent && object->parent->parent) {
        for (const char* format : {"Menu.%s.SelectL", "Menu.%s.SelectR"}) {
            if (ape::ApeGuiObject* arrow =
                    ape::FindGuiObject(ape::TempFormat(format, object->name), object->parent->parent))
                arrow->SetVisible(visible);
        }
    }
}

// Places a list's scroll tick: `range` units over the list, from `offset`.
void PlaceScrollTick(ape::ApeGuiObject* screen, uint32_t index, uint32_t count, float range, float offset)
{
    ape::ApeGuiObject* tick = ape::FindGuiObject("Moves.ScrollTick", screen);
    if (!tick)
        return;
    ape::Vec3 position = tick->GetPosition();
    position.y = range / float(int(count) - 1) * float(index) + offset;
    tick->SetPosition(position);
}

const MoveText* MoveTable(uint8_t category, uint32_t& count)
{
    switch (category) {
    case 0: count = 8; return kGeneralMoves;
    case 1: count = 11; return kCooperMoves;
    case 2: count = 24; return kAncestorMoves;
    case 3: count = 9; return kCostumeMoves;
    default: count = 0; return nullptr;
    }
}

} // namespace

bool SlyGame::MenuUpPressed() const { return (menuInput.buttons & menuInput.edges & ape::kGuiPad_Up) != 0; }
bool SlyGame::MenuDownPressed() const { return (menuInput.buttons & menuInput.edges & ape::kGuiPad_Down) != 0; }

void SlyGame::ReleaseGuiFocusSlots()
{
    for (int pad = 0; pad < ape::kGuiSlotCount; ++pad) {
        if (auto* focused = static_cast<ape::ApeGuiObject*>(ape::GetGuiSlot(pad))) {
            ape::SendGuiEvent(kGuiEvent_FocusLost, pad, focused, 0);
            ape::SetGuiSlot(pad, nullptr);
        }
    }
}

// @func 0x00479400 SlyGame::OnGuiEvent
// The game's GUI event filter. A running time source and the menu pages
// of the current state get the event first; then the common handling:
// focus scripts and selection arrows, the option descriptions, the paged
// moves / movies lists (focus moving off the end of a page scrolls it),
// pointer focus and the focus slots of the screens. True lets the GUI go
// on with the event (false refuses a focus change).
bool SlyGame::OnGuiEvent(const ape::GuiEvent& event)
{
    if (timeSource && timeSource->OnGuiEvent(event))
        return true;

    const uint8_t mainState = GetState(0);
    if (mainState == 0) {
        if (OnFrontEndMenuEvent(event))
            return true;
    } else if (mainState == 1) {
        constexpr uint8_t kSubState_SystemMessage = 0x23;   // NOTE: name from use
        if (menu != 0) {
            if (GetState(2) == kSubState_SystemMessage) {
                if (PollSystemMessage() != kSystemMessage_Open) {
                    screenFade.Stop();
                    ChangeState(2, 0);
                }
                return true;
            }
            if (OnPauseMenuEvent(event))
                return true;
        }
        if (OnStatsPageEvent(event))
            return true;
    }

    ape::ApeGuiObject* object = event.object;
    const uint32_t pad = event.pad;

    switch (event.type) {
    case kGuiEvent_FocusGained: {
        ape::StopGuiScripts("", object);
        ape::ApeGuiObject* hideout = ActiveHideoutMenuGui();
        if (hideout && hideout->nameHash == kHideoutMenu_Goals)
            ape::PlayGuiScript("Goal_FocusIn", object, true, false);
        else
            ape::PlayGuiScript("Default_FocusIn", object, true, false);
        menuFocus = object;
        menuFocusPad = int32_t(pad);
        ShowSelectArrows(object, true);

        // Extras page: what the extra is, once earned.
        if (FrontEndSubStateIs(0x17) || menu == 0x0D) {
            ape::ApeGuiObject* desc = ape::FindGuiObject("Desc.Msg", object->parent->parent);
            if (desc && desc->GetType() == kGuiType_Label) {
                int number = 0;
                if (std::sscanf(object->name, "Extra%d", &number) == 1) {
                    game::JobManager* jobs = game::GetJobManager();
                    const uint32_t masks = jobs ? uint32_t(jobs->CountCollectedMasks()) : 0;
                    const ExtraDef& extra = kExtras[number - 1];
                    desc->SetText(ExtraEarned(number - 1, masks, extra.masksNeeded) ? extra.desc : "$STR_UNKNOWN",
                                  false);
                } else {
                    desc->SetText("", false);
                }
            }
        }
        // Option pages: the option's description.
        if (FrontEndSubStateIs(0x10) || menu == 6) {
            if (ape::ApeGuiObject* desc = PageDescLabel(object))
                desc->SetText(FindOptionDesc(kDisplayOptionDescs, object->nameHash), false);
        } else if (FrontEndSubStateIs(0x11) || menu == 7) {
            if (ape::ApeGuiObject* desc = PageDescLabel(object))
                desc->SetText(FindOptionDesc(kControlOptionDescs, object->nameHash), false);
        } else if (FrontEndSubStateIs(0x12) || menu == 8) {
            if (ape::ApeGuiObject* desc = PageDescLabel(object))
                desc->SetText(FindOptionDesc(kAudioOptionDescs, object->nameHash), false);
        }
        if (FrontEndSubStateIs(0x18) || FrontEndSubStateIs(0x19) || menu == 0x0E || menu == 0x0F)
            OnMoviesFocus(event);
        if (FrontEndSubStateIs(0x13) || menu == 9)
            OnMovesFocus(event);
        if (SaveSlotsOpen())
            OnSaveSlotFocus(event);
        return true;
    }

    case kGuiEvent_FocusLost: {
        ShowSelectArrows(object, false);
        menuFocus = nullptr;
        ape::StopGuiScripts("", object);
        ape::ApeGuiObject* hideout = ActiveHideoutMenuGui();
        if (hideout && hideout->nameHash == kHideoutMenu_Goals)
            ape::PlayGuiScript("Goal_FocusOut", object, true, false);
        else
            ape::PlayGuiScript("Default_FocusOut", object, true, false);
        return true;
    }

    case kGuiEvent_CanFocus:
        if (FrontEndSubStateIs(0x13) || menu == 9)
            return CanFocusMove(event);
        if (FrontEndSubStateIs(0x18) || FrontEndSubStateIs(0x19) || menu == 0x0E || menu == 0x0F)
            return CanFocusMovie(event);
        if (SaveSlotsOpen())
            return CanFocusSaveSlot();
        return true;

    case kGuiEvent_PointerFocus: {
        if (pad >= uint32_t(kLocalPlayerCount))
            return true;
        audio::PlaySound(field_1285F8, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
        const ape::Vec3 centre = object->GetCenter();
        if (ape::ApeGuiObject* cursor = ape::FindGuiObject(ape::TempFormat("Common.Cursors.%02d", pad + 1), nullptr))
            cursor->SetPosition(centre);
        PointPlayersAt(object);
        menuFocus = object;
        menuFocusPad = int32_t(pad);
        return true;
    }

    case kGuiEvent_Accept:
        if (object && object->nameHash == ape::NameHash("Cancel"))  // the prompt's yes button
            return ape::SendGuiEvent(kGuiEvent_Answer, pad, object, 0);
        return true;

    // Only the first of the two opening events places the focus; the second
    // would put it back on the page's first entry.
    case kGuiEvent_ScreenOpen: {
        ReleaseGuiFocusSlots();
        // A focus saved for a player takes over.
        for (int i = 0; i < 2; ++i) {
            if (savedFocusPending[i] != 0) {
                menuFocus = savedFocus[i];
                savedFocus[i] = nullptr;
                savedFocusPending[i] = 0;
                break;
            }
        }
        if (!menuFocus)
            menuFocus = FindFocusableGuiObject(object);
        if (!menuFocus)
            return true;
        PointPlayersAt(menuFocus);
        // NOTE: the console repeats this once per local player.
        for (int i = 0; i < kLocalPlayerCount; ++i) {
            const uint8_t focusPad = ActivePlayer().padIndex;
            menuFocusPad = focusPad;
            ape::SendGuiEvent(kGuiEvent_FocusGained, focusPad, menuFocus, 0);
            ape::SetGuiSlot(focusPad, menuFocus);
        }
        return true;
    }

    case kGuiEvent_ScreenClose:
        menuFocus = nullptr;
        (void)ActiveHideoutMenuGui();
        ReleaseGuiFocusSlots();
        return true;

    default:
        return true;
    }
}

// Part of 0x00479400: a moves page entry got the focus. Focus wrapping
// from the first entry of the page to the last (up) or back (down) turns
// the page instead; then the description and the scroll tick follow the
// focused move.
void SlyGame::OnMovesFocus(const ape::GuiEvent& event)
{
    constexpr uint32_t kMovesPerPage = 5;
    ape::ApeGuiObject* object = event.object;
    if (!object->parent || !object->parent->parent)
        return;
    ape::ApeGuiObject* screen = object->parent->parent;
    ape::ApeGuiObject* desc = ape::FindGuiObject("Desc.Msg", screen);
    if (!desc || desc->GetType() != kGuiType_Label)
        return;
    int number = 0;
    if (std::sscanf(object->name, "Move%d", &number) != 1)
        return;

    const uint32_t previous = field_1285C7;
    const uint32_t first = movesPage * kMovesPerPage;
    const uint8_t index = uint8_t(first + number - 1);
    field_1285C7 = index;
    uint32_t count = 0;
    const MoveText* moves = MoveTable(movesCategory, count);
    const uint32_t last = first + kMovesPerPage > count ? count - 1 : first + kMovesPerPage - 1;

    if (previous == first && index == last && first != 0 && MenuUpPressed()) {
        --movesPage;
        field_1285C7 = uint8_t(movesPage * kMovesPerPage + number - 1);
        ape::SendGuiEvent(kGuiEvent_Refresh, event.pad, ActiveHideoutMenuGui(), 0);
        ape::SendGuiEvent(kGuiEvent_FocusLost, event.pad, object, 0);
        if (ape::ApeGuiObject* bottom = ape::FindGuiObject("Move05", object->parent)) {
            menuFocus = bottom;
            ape::SendGuiEvent(kGuiEvent_FocusGained, event.pad, bottom, 0);
        }
    } else if (previous == last && index == first && last < count - 1 && MenuDownPressed()) {
        ++movesPage;
        field_1285C7 = uint8_t(movesPage * kMovesPerPage + number - 1);
        ape::SendGuiEvent(kGuiEvent_Refresh, event.pad, ActiveHideoutMenuGui(), 0);
        ape::SendGuiEvent(kGuiEvent_FocusGained, event.pad, object, 0);
    }

    const uint32_t focused = field_1285C7;
    if (focused >= count) {
        desc->SetText("", false);
        return;
    }
    bool known = true;
    game::JobManager* jobs = game::GetJobManager();
    if (movesCategory == 3) {
        known = jobs && jobs->IsJobValueFlagged(kCostumeKeys[focused]);
    } else if (movesCategory == 2) {
        const game::Episode* episode = jobs ? jobs->FindEpisode(kAncestorJobs[focused]) : nullptr;
        known = episode && episode->State() >= 1;
    }
    desc->SetText(known ? moves[focused].desc : "$STR_UNKNOWN", false);
    PlaceScrollTick(screen, focused, count, 255.0f, 50.0f);
}

// Part of 0x00479400: a movies page entry got the focus. Paging as on the
// moves page (eight per page), then the labels are refilled and the
// scroll tick placed.
void SlyGame::OnMoviesFocus(const ape::GuiEvent& event)
{
    constexpr uint32_t kMoviesPerPage = 8;
    ape::ApeGuiObject* object = event.object;
    if (!object->parent || !object->parent->parent)
        return;
    ape::ApeTArray<game::Unlockable*> movies;
    const bool cinematics = FrontEndSubStateIs(0x18) || menu == 0x0E;
    game::CollectUnlockables(cinematics ? 0 : 1, movies);
    int number = 0;
    if (std::sscanf(object->name, "Move%d", &number) != 1)
        return;

    const uint32_t count = movies.Count();
    const uint32_t previous = field_1285C9;
    const uint32_t first = moviesPage * kMoviesPerPage;
    const uint8_t index = uint8_t(first + number - 1);
    field_1285C9 = index;
    const uint32_t last = first + kMoviesPerPage > count ? count - 1 : first + kMoviesPerPage - 1;

    if (previous == first && index == last && first != 0 && MenuUpPressed()) {
        --moviesPage;
        field_1285C9 = uint8_t(moviesPage * kMoviesPerPage + number - 1);
        ape::SendGuiEvent(kGuiEvent_Refresh, event.pad, ActiveHideoutMenuGui(), 0);
        ape::SendGuiEvent(kGuiEvent_FocusLost, event.pad, object, 0);
        if (ape::ApeGuiObject* bottom = ape::FindGuiObject(ape::TempFormat("Move%02d", 8), object->parent)) {
            menuFocus = bottom;
            ape::SendGuiEvent(kGuiEvent_FocusGained, event.pad, bottom, 0);
        }
    } else if (previous == last && index == first && last < count - 1 && MenuDownPressed()) {
        ++moviesPage;
        field_1285C9 = uint8_t(moviesPage * kMoviesPerPage + number - 1);
        ape::SendGuiEvent(kGuiEvent_Refresh, event.pad, ActiveHideoutMenuGui(), 0);
        ape::SendGuiEvent(kGuiEvent_FocusGained, event.pad, object, 0);
    }

    if (field_1285C9 >= count)
        return;
    for (uint32_t i = 0; i < kMoviesPerPage; ++i) {
        ape::ApeGuiObject* label = ape::FindGuiObject(ape::TempFormat("Move%02d", i + 1), object->parent);
        if (!label || label->GetType() != kGuiType_Label)
            continue;
        const uint32_t movieIndex = moviesPage * kMoviesPerPage + i;
        if (movieIndex < count) {
            const game::Unlockable* movie = movies[movieIndex];
            const bool known = game::IsUnlocked(uint32_t(movie->index)) || movie->defaultUnlocked;
            label->SetText(known ? movie->movieName : "$STR_UNKNOWN", false);
            label->SetFlag30(true);
        } else {
            label->SetText("", false);
            label->SetFlag30(false);
        }
    }
    PlaceScrollTick(object->parent->parent, field_1285C9, count, 430.0f, -45.0f);
}

// Part of 0x00479400: may a moves page entry take the focus? Not when
// the focus would wrap past the ends of the whole list (up from the first
// move, down from the last); up from the top of a later page turns back a
// page and puts the focus on its bottom entry.
bool SlyGame::CanFocusMove(const ape::GuiEvent& event)
{
    constexpr uint32_t kMovesPerPage = 5;
    int number = 0;
    if (std::sscanf(event.object->name, "Move%d", &number) != 1)
        return true;
    const uint32_t index = movesPage * kMovesPerPage + number - 1;
    const uint32_t current = field_1285C7;
    uint32_t count = 0;
    (void)MoveTable(movesCategory, count);

    if (index > current && current == 0 && MenuUpPressed())
        return false;
    if (index < current && current == count - 1 && MenuDownPressed())
        return false;
    if (index == current && movesPage > 0 && MenuUpPressed()) {
        --movesPage;
        --field_1285C7;
        if (menuFocus)
            ape::SendGuiEvent(kGuiEvent_FocusLost, ActivePlayer().padIndex, menuFocus, 0);
        ape::SendGuiEvent(kGuiEvent_Refresh, event.pad, ActiveHideoutMenuGui(), 0);
        menuFocus = ape::FindGuiObject(ape::TempFormat("Move%02d", 5), event.object->parent);
        if (menuFocus)
            ape::SendGuiEvent(kGuiEvent_FocusGained, ActivePlayer().padIndex, menuFocus, 0);
        audio::PlaySound(field_1285F8, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
    }
    return true;
}

// Part of 0x00479400: the same for the movies page (eight per page, no
// sound).
bool SlyGame::CanFocusMovie(const ape::GuiEvent& event)
{
    constexpr uint32_t kMoviesPerPage = 8;
    int number = 0;
    if (std::sscanf(event.object->name, "Move%d", &number) != 1)
        return true;
    const uint32_t index = moviesPage * kMoviesPerPage + number - 1;
    ape::ApeTArray<game::Unlockable*> movies;
    const bool cinematics = FrontEndSubStateIs(0x18) || menu == 0x0E;
    game::CollectUnlockables(cinematics ? 0 : 1, movies);
    const uint32_t count = movies.Count();
    const uint32_t current = field_1285C9;

    if (index > current && current == 0 && MenuUpPressed())
        return false;
    if (index < current && current == count - 1 && MenuDownPressed())
        return false;
    if (index == current && moviesPage > 0 && MenuUpPressed()) {
        --moviesPage;
        --field_1285C9;
        if (menuFocus)
            ape::SendGuiEvent(kGuiEvent_FocusLost, ActivePlayer().padIndex, menuFocus, 0);
        ape::SendGuiEvent(kGuiEvent_Refresh, event.pad, ActiveHideoutMenuGui(), 0);
        menuFocus = ape::FindGuiObject(ape::TempFormat("Move%02d", 8), event.object->parent);
        if (menuFocus)
            ape::SendGuiEvent(kGuiEvent_FocusGained, ActivePlayer().padIndex, menuFocus, 0);
    }
    return true;
}

namespace {

// Pause menu pages (ActiveHideoutMenuGui()->nameHash) and the buttons on
// them. NOTE: names from the menu numbers they open and the handlers they
// reach.
constexpr uint32_t kPausePage_Online = ape::NameHash("Cloud");  // upload / download (menu 0x12)
constexpr uint32_t kPausePage_Main = ape::NameHash("Pause");  // menu 4
constexpr uint32_t kPausePage_Options = ape::NameHash("Options");  // menu 5
constexpr uint32_t kPausePage_Display = ape::NameHash("Options_Game");  // menu 6
constexpr uint32_t kPausePage_Controls = ape::NameHash("Options_Controls");  // menu 7
constexpr uint32_t kPausePage_Audio = ape::NameHash("Options_Audio");  // menu 8
constexpr uint32_t kPausePage_Moves = ape::NameHash("Options_MoveList");  // menu 9
constexpr uint32_t kPausePage_0A = ape::NameHash("Options_Help");  // menu 0x0A (back only)
constexpr uint32_t kPausePage_Extras = ape::NameHash("Unlockables");  // menu 0x0C
constexpr uint32_t kPausePage_ExtrasList = ape::NameHash("extras");  // menu 0x0D
constexpr uint32_t kPausePage_Cinematics = ape::NameHash("Cinematics");  // menu 0x0E
constexpr uint32_t kPausePage_ChalkTalks = ape::NameHash("ChalkTalks");  // menu 0x0F
constexpr uint32_t kPausePage_Costume = 0x06269C23u;      // debug costume / camera page

constexpr uint32_t kButton_Download = ape::NameHash("Download");
constexpr uint32_t kButton_Upload = ape::NameHash("Upload");
constexpr uint32_t kButton_Quit = 0x00261A4Fu;
constexpr uint32_t kButton_Save = ape::NameHash("SaveGame");
constexpr uint32_t kButton_Load = ape::NameHash("LoadGame");
constexpr uint32_t kButton_SkipCinematic = ape::NameHash("SkipCinematic");
constexpr uint32_t kButton_Safehouse = ape::NameHash("SafeHouse");
constexpr uint32_t kButton_Resume = ape::NameHash("Continue");
constexpr uint32_t kButton_Restart = ape::NameHash("Reset");
constexpr uint32_t kButton_Reset = ape::NameHash("ResetDefaults");  // "reset to defaults" of the option pages
constexpr uint32_t kButton_Moves = ape::NameHash("MoveList");
constexpr uint32_t kButton_Controls = ape::NameHash("Controls");
constexpr uint32_t kButton_Audio = ape::NameHash("Audio");
constexpr uint32_t kButton_Page0A = 0x0021C741u;
constexpr uint32_t kButton_Display = 0x002143F2u;

// More GUI events of the pause pages. NOTE: names from use; event 6 is the
// back button here (OnGuiEvent sends it for a prompt's yes answer).
constexpr uint32_t kGuiEvent_Back = kGuiEvent_Answer;
constexpr uint32_t kGuiEvent_Start = 9;                   // the pause button: leave the menu
constexpr uint32_t kGuiEvent_Right = 0x0A;
constexpr uint32_t kGuiEvent_Left = 0x0B;
constexpr uint32_t kGuiEvent_0E = 0x0E;

// Menu pages (OpenMenu) and pause actions (+0x22), as in SlyGameMenuGate.cpp.
constexpr int kPage_Settings = 0x0B;
constexpr int kPage_Cinematics = 0x0E;
constexpr int kPage_ChalkTalks = 0x0F;
constexpr int kPage_Upload = 0x13;
constexpr int kPage_Download = 0x14;
constexpr int kPage_ClosePause = 0x17;
constexpr int kPage_AutoSave = 0x1B;
constexpr uint8_t kAction_None = 0;
constexpr uint8_t kAction_QuitToFrontEnd = 1;
constexpr uint8_t kAction_ReturnToHideout = 2;
constexpr uint8_t kAction_RestartCheckpoint = 3;
constexpr uint8_t kAction_SkipCinematic = 4;

// The debug view of the costume page: a fixed camera looking at the
// player from these Euler angles (degrees) and offset (0x010BE6C8..).
const ape::Vec3 kCostumeViewAngles = {10.0f, 135.0f, 5.0f, 0.0f};
const ape::Vec3 kCostumeViewOffset = {-1.25f, 0.25f, 4.5f, 0.0f};

constexpr float kCostumeViewFov = 45.0f;
constexpr float kCostumeViewBlend = 0.25f;
constexpr float kDegToRad = 0.0174533f;

// The pause pages' fades: "Game.Save.ColorStart" to ".ColorEnd".
void PauseFade(SlyGame& game, bool hideWhenDone)
{
    game.screenFade.Start(g_gameSaveTransitionTime.Get(), g_gameSaveColorStart.Get(), g_gameSaveColorEnd.Get(),
                          hideWhenDone, false);
}

hud::HudHideoutMenu* PauseMenuHud()
{
    return static_cast<hud::HudHideoutMenu*>(hud::FindActiveMenu());
}

// The pause menu has finished opening (its HUD element is in state 5).
bool PauseMenuReady()
{
    hud::HudHideoutMenu* menu = PauseMenuHud();
    return menu && menu->InState5();
}

void SetVisibleIfFound(const char* name, ape::ApeGuiObject* screen, bool visible)
{
    if (ape::ApeGuiObject* object = ape::FindGuiObject(name, screen))
        object->SetVisible(visible);
}

entity::Entity* PlayerEntity(const GamePlayer& player)
{
    entity::Entity* character = player.character;
    return character && character->HasTypeBit(3) ? character : nullptr;
}

// The language switch on the game world's own fields.
void ApplyGameLanguage(SlyGame& game, int32_t language)
{
    LocalizationState state;
    state.strings = game.strings;
    state.savedLanguage = game.settings.language;
    state.saveDirty = game.field_1054[0] != 0;
    SetLanguage(state, language);
    game.strings = state.strings;
    game.settings.language = state.savedLanguage;
    game.field_1054[0] = state.saveDirty ? 1 : 0;
}

} // namespace

void SlyGame::RefreshPauseMenu(uint32_t pad)
{
    ape::SendGuiEvent(kGuiEvent_Refresh, pad, ActiveHideoutMenuGui(), 0);
}

// Back out of an option page to the options list (menu 5), restoring the
// focus there.
void SlyGame::BackToPauseOptions()
{
    hud::PlayHudSound(field_128600);
    savedFocusPending[1] = 1;
    OpenMenu(5, 0);
}

// @func 0x00476C70 SlyGame::OnPauseMenuEvent
// The pause menu pages' events. The pause button closes the menu (saving
// changed settings or a pending profile first); then the open page (the
// active hideout menu GUI) handles accept / back / left-right / show /
// refresh for its buttons. True when the event was used up.
bool SlyGame::OnPauseMenuEvent(const ape::GuiEvent& event)
{
    // Accept and back wait until the menu has finished its transition.
    if (event.type == kGuiEvent_Accept || event.type == kGuiEvent_Back) {
        hud::HudHideoutMenu* menu = PauseMenuHud();
        if (menu && states::HideoutMenuEnabled(menu) && !menu->InState5())
            return true;
    }

    switch (event.type) {
    case kGuiEvent_ScreenClose:
        break;
    case kGuiEvent_ScreenOpen2:
        field_22 = kAction_None;
        break;
    case kGuiEvent_ScreenOpen:
        field_22 = kAction_None;
        field_23 = 0;
        ape::SendGuiEvent(kGuiEvent_Refresh, event.pad, event.object, 0);
        break;
    case kGuiEvent_Start:
        if (PauseMenuReady() && field_23 == 0) {
            if (field_1054[0] == 1) {
                SaveSettings(&settings);
                field_1054[0] = 0;
                hud::ShowBusyElement();
                OpenMenu(kPage_Settings, kPage_ClosePause);
            } else if (field_1054[1] == 1) {
                if (AutoSaveGame(&progress, kSaveGameSize) != kSave_Busy)
                    AutoSaveGame(&progress, kSaveGameSize);
                field_1054[1] = 0;
                hud::ShowBusyElement();
                OpenMenu(kPage_AutoSave, kPage_ClosePause);
                field_1054[2] = 1;
            } else {
                OpenMenu(kPage_ClosePause, 0);
            }
        }
        break;
    default:
        break;
    }

    ape::ApeGuiObject* page = ActiveHideoutMenuGui();
    if (!page)
        return false;
    switch (page->nameHash) {
    case kPausePage_Online: return OnPauseOnlineEvent(event);
    case kPausePage_Main: return OnPauseMainEvent(event);
    case kSaveSlotsPage: return OnSaveSlotsEvent(event);
    case kPausePage_Extras: return OnPauseExtrasEvent(event);
    case kPausePage_ExtrasList: return OnPauseExtrasListEvent(event);
    case kPausePage_Cinematics:
    case kPausePage_ChalkTalks: return OnPauseMoviesEvent(event);
    case kPausePage_Costume: return OnPauseCostumeEvent(event);
    case kPausePage_Options: return OnPauseOptionsEvent(event);
    case kPausePage_0A:
        if (event.type == kGuiEvent_Back)
            BackToPauseOptions();
        return false;
    case kPausePage_Moves:
        switch (event.type) {
        case kGuiEvent_CanFocus:
            return false;
        case kGuiEvent_Back:
            BackToPauseOptions();
            break;
        case kGuiEvent_Right:
        case kGuiEvent_Left:
            OnMovesPageEvent(event);
            break;
        case kGuiEvent_ScreenOpen:
        case kGuiEvent_ScreenOpen2:
            movesCategory = 0;
            movesPage = 0;
            field_1285C7 = 0;
            RefreshPauseMenu(event.pad);
            break;
        case kGuiEvent_Refresh:
            RefreshMovesPage(event.object);
            break;
        default:
            break;
        }
        return false;
    case kPausePage_Audio:
    case kPausePage_Controls:
    case kPausePage_Display:
        return OnPauseSettingsPageEvent(page->nameHash, event);
    default:
        return false;
    }
}

// Part of 0x00476C70: the online page (upload / download of the progress).
bool SlyGame::OnPauseOnlineEvent(const ape::GuiEvent& event)
{
    constexpr uint8_t kMenu_OnlineConfirm = 0x12;   // NOTE: the page opened over this one
    switch (event.type) {
    case kGuiEvent_Accept: {
        const uint32_t button = event.object->nameHash;
        if (button == kButton_Download) {
            PauseFade(*this, false);
            ChangeState(2, 0);
            OpenMenu(kPage_Download, 0);
            field_23 = 1;
        } else if (button == kButton_Upload && (stateFlags & 0x80)) {
            PauseFade(*this, false);
            ChangeState(2, 0);
            RecordResumePoint();
            OpenMenu(kPage_Upload, 0);
            field_23 = 1;
        }
        break;
    }
    case kGuiEvent_Back:
        if (menu == kPage_Upload || menu == kPage_Download)
            break;
        if (menu != kMenu_OnlineConfirm)
            PauseFade(*this, true);
        hud::PlayHudSound(field_128600);
        savedFocusPending[0] = 1;   // PC: the console asks for player two's, which is never set here
        OpenMenu(4, 0);
        break;
    case kGuiEvent_ScreenOpen:
        if (ape::ApeGuiObject* upload = ape::FindGuiObject("Menu.Menu.Upload", event.object)) {
            upload->SetVisible(true);
            upload->SetFlag30(true);
        }
        break;
    default:
        break;
    }
    return false;
}

// Part of 0x00476C70: the main pause page.
bool SlyGame::OnPauseMainEvent(const ape::GuiEvent& event)
{
    game::JobManager* jobs = game::GetJobManager();
    switch (event.type) {
    case kGuiEvent_Accept: {
        if (!PauseMenuReady())
            return false;
        hud::PlayHudSound(menuPageSound);
        ape::ApeGuiObject* button = event.object;
        if (!button)
            return false;
        switch (button->nameHash) {
        case kPausePage_Online:
            hud::PlayHudSound(menuOpenSound);
            savedFocus[0] = button;
            OpenMenu(0x12, 0);
            break;
        case kButton_Quit:
            OpenMenu(kPage_ClosePause, 0);
            field_22 = kAction_QuitToFrontEnd;
            break;
        case kPausePage_Options:
            hud::PlayHudSound(menuOpenSound);
            savedFocus[0] = button;
            OpenMenu(5, 0);
            break;
        // PC: both open the save slot page; the console starts the operation
        // here and its system asks for the save.
        case kButton_Save:
        case kButton_Load:
            hud::PlayHudSound(menuOpenSound);
            savedFocus[0] = button;
            OpenSaveSlots(button->nameHash == kButton_Save);
            break;
        case kButton_SkipCinematic:
            OpenMenu(kPage_ClosePause, 0);
            field_22 = kAction_SkipCinematic;
            break;
        case kButton_Safehouse:
            OpenMenu(kPage_ClosePause, 0);
            if (jobs->CurrentHideoutLevel() != 0) {
                field_22 = kAction_ReturnToHideout;
                break;
            }
            if (levelParams->hashes158C[4] != 0) {
                field_22 = kAction_ReturnToHideout;
                break;
            }
            // NOTE: the console then closes the binocucom and asks for the
            // hideout level directly (the hideout level is 0 on this path).
            if (entity::Entity* character = PlayerEntity(players[0])) {
                if (auto* gadget = static_cast<components::BinocucomComponent*>(entity::EntityGadget(character)))
                    gadget->Open(false, 1, false);
            }
            RequestLevel(jobs->CurrentHideoutLevel(), false);
            break;
        case kPausePage_Extras:
            hud::PlayHudSound(menuOpenSound);
            savedFocus[0] = button;
            OpenMenu(0x0C, 0);
            break;
        case kButton_Resume:
            OpenMenu(kPage_ClosePause, 0);
            field_22 = kAction_None;
            break;
        case kButton_Restart:
            OpenMenu(kPage_ClosePause, 0);
            field_22 = kAction_RestartCheckpoint;
            break;
        default:
            break;
        }
        if (menu == kPage_ClosePause) {
            if (hud::HudHideoutMenu* hud = PauseMenuHud())
                hud->SetGui(nullptr);
        }
        return true;
    }
    case kGuiEvent_Back:
        if (PauseMenuReady() && field_23 == 0)
            OpenMenu(kPage_ClosePause, 0);
        return false;
    case kGuiEvent_ScreenOpen:
    case kGuiEvent_ScreenOpen2:
    case kGuiEvent_Refresh: {
        ape::ApeGuiObject* screen = event.object;
        if (!screen)
            return false;
        // Back to the safehouse: not in it already or on the way there,
        // unless the level forces the option.
        if (ape::ApeGuiObject* safehouse = ape::FindGuiObject("Menu.SafeHouse", screen)) {
            const uint32_t hideout = jobs->CurrentHideoutLevel();
            safehouse->SetVisible(hideout != 0 && g_game->pendingLevelHash != jobs->CurrentHideoutLevel());
            constexpr uint32_t kLevel_ForceSafehouse = (1u << 21) | (1u << 20);   // NOTE: names unknown
            if (levelParams && (levelParams->flags & kLevel_ForceSafehouse))
                safehouse->SetVisible(true);
        }
        const bool skippable = g_game->cutsceneQueue.Count() != 0 && !g_game->cutsceneHudLocked;
        const bool inCutscene = resumeAfterCutscenes || cutscenePlaying;
        SetVisibleIfFound("Menu.Reset", screen, !skippable && !g_game->LevelParamsMode1() && !inCutscene);
        SetVisibleIfFound("Menu.SkipCinematic", screen, skippable && (flags2D & 0x20) && !inCutscene);
        SetVisibleIfFound("Menu.Safehouse", screen, (flags2E & 0x80) != 0);
        SetVisibleIfFound("Menu.Quit", screen, (flags2E & 0x40) != 0);
        return false;
    }
    default:
        return false;
    }
}

// Part of 0x00476C70: the extras page (extras list, cinematics, chalk
// talks). Leaving it saves the profile when extras were changed.
bool SlyGame::OnPauseExtrasEvent(const ape::GuiEvent& event)
{
    switch (event.type) {
    case kGuiEvent_Accept: {
        const uint32_t button = event.object->nameHash;
        int page = 0;
        if (button == kPausePage_ExtrasList)
            page = 0x0D;
        else if (button == kPausePage_ChalkTalks)
            page = kPage_ChalkTalks;
        else if (button == kPausePage_Cinematics)
            page = kPage_Cinematics;
        if (page != 0) {
            hud::PlayHudSound(menuOpenSound);
            savedFocus[1] = event.object;
            OpenMenu(page, 0);
        }
        return false;
    }
    case kGuiEvent_Back:
        hud::PlayHudSound(field_128600);
        savedFocusPending[0] = 1;   // PC: as on the online page
        if ((stateFlags & 0x80) && field_1054[1] == 1) {
            if (AutoSaveGame(&progress, kSaveGameSize) != kSave_Busy)
                AutoSaveGame(&progress, kSaveGameSize);
            field_1054[1] = 0;
            hud::ShowBusyElement();
            OpenMenu(kPage_AutoSave, 4);
            field_1054[2] = 1;
        } else {
            OpenMenu(4, 0);
        }
        return false;
    case kGuiEvent_Refresh:
        return true;
    default:
        return false;
    }
}

// Part of 0x00476C70: the extras list.
bool SlyGame::OnPauseExtrasListEvent(const ape::GuiEvent& event)
{
    switch (event.type) {
    case kGuiEvent_Accept:
        if (event.object->nameHash != kButton_Reset)
            return false;
        game::ProfileProgress(ActivePlayer().index).ClearExtras();
        field_1054[1] = 1;
        hud::PlayHudSound(menuPageSound);
        RefreshPauseMenu(event.pad);
        return false;
    case kGuiEvent_Back:
        hud::PlayHudSound(field_128600);
        savedFocusPending[1] = 1;
        OpenMenu(0x0C, 0);
        return false;
    case kGuiEvent_Right:
    case kGuiEvent_Left:
        OnExtrasPageAccept(event);
        return false;
    case kGuiEvent_Refresh:
        RefreshExtrasPage(event.object);
        return true;
    default:
        return false;
    }
}

// Part of 0x00476C70: the cinematics / chalk talks lists. Accept plays the
// focused movie (and the credits after the last one once every trophy is
// won); a locked one only buzzes.
bool SlyGame::OnPauseMoviesEvent(const ape::GuiEvent& event)
{
    switch (event.type) {
    case kGuiEvent_CanFocus:
        return false;
    case kGuiEvent_Accept: {
        ape::ApeTArray<game::Unlockable*> movies;
        const bool cinematics = FrontEndSubStateIs(0x18) || menu == kPage_Cinematics;
        game::CollectUnlockables(cinematics ? 0 : 1, movies);
        const uint32_t index = field_1285C9;
        if (index >= uint32_t(movies.Count()))
            return false;
        const game::Unlockable* movie = movies[index];
        if (!game::IsUnlocked(uint32_t(movie->index)) && !movie->defaultUnlocked) {
            hud::PlayHudSound(sliderStopSound);
            return false;
        }
        MenuMovieList& list = g_menuMovies;
        list = MenuMovieList{};
        list.files[0] = movie->movieFile;
        list.count = 1;
        if (cinematics && index == uint32_t(movies.Count()) - 1 && TrophyTotal() == CountUnlockedTrophies()) {
            list.files[1] = "Movies/CreditsEgypt.bik";
            ++list.count;
        }
        // NOTE: the console also resets the list's colour (+0x24) to its
        // default and clears flag bits 28/29 (+0x3C); unused by the port.
        g_darkScreenWasOn = g_gameDarkScreenEnabled.Get();
        g_gameDarkScreenEnabled.SetBool(false);
        field_20 = 1;
        screenFade.Start(g_gameFadeTime.Get(), ape::xml::Color8{0, 0, 0, 0}, ape::xml::Color8{0, 0, 0, 0xFF}, true,
                         false);
        return false;
    }
    case kGuiEvent_Back:
        hud::PlayHudSound(field_128600);
        savedFocusPending[1] = 1;
        OpenMenu(0x0C, 0);
        return false;
    case kGuiEvent_Right:
    case kGuiEvent_Left:
        OnMoviesPageEvent(event);
        return false;
    case kGuiEvent_ScreenOpen:
    case kGuiEvent_ScreenOpen2:
        moviesPage = 0;
        field_1285C9 = 0;
        RefreshPauseMenu(event.pad);
        return false;
    case kGuiEvent_Refresh:
        RefreshMoviesPage(event.object);
        return false;
    default:
        return false;
    }
}

// Part of 0x00476C70: a debug page that cycles the player's costume
// pieces (left / right on a "Group<n>" entry) and shows the player through
// a fixed camera while open.
bool SlyGame::OnPauseCostumeEvent(const ape::GuiEvent& event)
{
    constexpr uint32_t kComponent_CustomModel = 0x15;
    GamePlayer& player = ActivePlayer();
    switch (event.type) {
    case kGuiEvent_Right:
    case kGuiEvent_Left: {
        entity::Entity* character = PlayerEntity(player);
        auto* custom = character ? static_cast<components::CustomModelComponent*>(
                                       character->GetComponent(kComponent_CustomModel))
                                 : nullptr;
        if (!custom || !event.object || !event.object->parent)
            return false;
        int number = 0;
        if (std::sscanf(event.object->parent->name, "Group%d", &number) != 1 || number < 1 ||
            number - 1 >= custom->groupCount)
            return false;
        const components::CustomModelGroup& group = custom->groups[number - 1];
        if (group.optionCount == 0)
            return false;
        // NOTE: the console scans eight choice records.
        game::PlayerProgress& progress = game::ProfileProgress(player.index);
        game::PlayerProgress::CostumeChoice* choice = nullptr;
        for (game::PlayerProgress::CostumeChoice& c : progress.costume) {
            if (c.slot == group.nameHash) {
                choice = &c;
                break;
            }
        }
        if (!choice)
            return false;
        uint32_t current = 0;
        while (current < group.optionCount && group.options[current].nameHash != choice->option)
            ++current;
        if (current >= group.optionCount)
            current = 0;
        uint32_t next;
        if (event.type == kGuiEvent_Right)
            next = current < group.optionCount - 1 ? current + 1 : 0;
        else
            next = current == 0 ? group.optionCount - 1 : current - 1;
        choice->option = group.options[next].nameHash;
        custom->Rebuild();
        RefreshPauseMenu(event.pad);
        return true;
    }
    case kGuiEvent_ScreenOpen: {
        if (!camera)
            return false;
        entity::Entity* character = PlayerEntity(player);
        if (!character)
            return false;
        ape::Matrix34 view = character->transform;
        ape::Quat turn;
        QuatFromEuler(kCostumeViewAngles.x * kDegToRad, kCostumeViewAngles.y * kDegToRad,
                      kCostumeViewAngles.z * kDegToRad, turn);
        ape::Matrix34 rotation;
        Matrix34FromQuat(rotation, turn, ape::Vec3{});
        Matrix34PreMultiply(view, rotation);
        ape::Vec3 offset = kCostumeViewOffset;
        Matrix34RotateVectorInPlace(offset, view);
        ape::Vec3Sub(view.translation, character->GetLocatorPosition(nullptr), offset);
        auto* mode = new camera::FixedCameraMode(camera, view, kCostumeViewFov, nullptr);
        camera->PushMode(kCostumeViewBlend, mode, false);
        return false;
    }
    case kGuiEvent_0E: {
        if (!camera)
            return false;
        if (camera::CameraMode* mode = camera->TopMode()) {
            camera->RemoveMode(kCostumeViewBlend, mode);
            delete mode;
        }
        return false;
    }
    case kGuiEvent_Refresh: {
        for (ape::ApeGuiObject* row = ape::FindGuiObject("Data.Group01", event.object); row; row = row->nextSibling)
            row->SetVisible(false);
        entity::Entity* character = PlayerEntity(player);
        auto* custom = character ? static_cast<components::CustomModelComponent*>(
                                       character->GetComponent(kComponent_CustomModel))
                                 : nullptr;
        if (!custom)
            return false;
        for (uint32_t i = 0; i < custom->groupCount; ++i) {
            ape::ApeGuiObject* row = ape::FindGuiObject(ape::TempFormat("Data.Group%02d", i + 1), event.object);
            if (!row)
                continue;
            const components::CustomModelGroup& group = custom->groups[i];
            ape::ApeGuiObject* name = ape::FindGuiObject("Name", row);
            if (name && name->GetType() == kGuiType_Label)
                name->SetText(ape::TempFormat("%s:", group.name), false);
            ape::ApeGuiObject* option = ape::FindGuiObject("Option", row);
            if (option && option->GetType() == kGuiType_Label)
                option->SetText(group.options[custom->selected[i]].name, false);
            row->SetVisible(true);
        }
        return false;
    }
    default:
        return false;
    }
}

// Part of 0x00476C70: the options list.
bool SlyGame::OnPauseOptionsEvent(const ape::GuiEvent& event)
{
    switch (event.type) {
    case kGuiEvent_Accept: {
        ape::ApeGuiObject* button = event.object;
        if (!button)
            return false;
        hud::PlayHudSound(menuPageSound);
        hud::PlayHudSound(menuOpenSound);
        if (button->GetType() != kGuiType_Label)
            return true;
        int page = 0;
        switch (button->nameHash) {
        case kButton_Moves: page = 9; break;
        case kButton_Controls: page = 7; break;
        case kButton_Audio: page = 8; break;
        case kButton_Page0A: page = 0x0A; break;
        case kButton_Display: page = 6; break;
        default: break;
        }
        if (page != 0) {
            savedFocus[1] = button;
            OpenMenu(page, 0);
        }
        return true;
    }
    case kGuiEvent_Back:
        hud::PlayHudSound(field_128600);
        savedFocusPending[0] = 1;
        if (field_1054[0] == 1) {
            SaveSettings(&settings);
            field_1054[0] = 0;
            hud::ShowBusyElement();
            OpenMenu(kPage_Settings, 4);
        } else {
            OpenMenu(4, 0);
        }
        return false;
    default:
        return false;
    }
}

// Part of 0x00476C70: the audio, controls and display pages share their
// layout: accept on "reset" restores the page's defaults, back returns to
// the options list, left / right go to the page's handler, opening
// refreshes and refresh fills the labels.
bool SlyGame::OnPauseSettingsPageEvent(uint32_t page, const ape::GuiEvent& event)
{
    switch (event.type) {
    case kGuiEvent_Accept:
        if (!event.object || event.object->nameHash != kButton_Reset)
            return false;
        if (page == kPausePage_Audio) {
            settings.ResetAudio();
            audio::g_volumeSettings.sfxScale = settings.volumes[0];
            audio::g_volumeSettings.musicScale = settings.volumes[1];
            audio::g_volumeSettings.voiceScale = settings.volumes[2];
        } else if (page == kPausePage_Controls) {
            settings.ResetControls();
            UseSixaxis(true);
            for (AppPlayer& player : GetAppRuntime().players)
                player.SetRumblePaused(!(settings.flags & GameSettings::kFlag_Vibration));
        } else {
            settings.ResetDisplay();
            ResetResolution();
            ResetFrameRate();
            ApplyGameLanguage(*this, settings.language);
            ApplyBrightness();
            ApplyStereoOptions();
        }
        hud::PlayHudSound(menuPageSound);
        field_1054[0] = 1;
        RefreshPauseMenu(event.pad);
        return false;
    case kGuiEvent_Back:
        BackToPauseOptions();
        return false;
    case kGuiEvent_Right:
    case kGuiEvent_Left:
        if (page == kPausePage_Audio)
            OnAudioPageEvent(event);
        else if (page == kPausePage_Controls)
            OnControlsPageAccept(event);
        else
            OnDisplayPageEvent(event);
        return false;
    case kGuiEvent_ScreenOpen:
    case kGuiEvent_ScreenOpen2:
        if (page == kPausePage_Display)
            ShowLanguageMenu(event.object, g_gameLanguageSelectInPauseEnabled.Get());
        RefreshPauseMenu(event.pad);
        return false;
    case kGuiEvent_Refresh:
        if (page == kPausePage_Audio)
            RefreshAudioPage(event.object);
        else if (page == kPausePage_Controls)
            RefreshControlsPage(event.object);
        else
            RefreshDisplayPage(event.object);
        return true;
    default:
        return false;
    }
}

namespace {

// Front end sub states (layer 1) the menu handler knows. NOTE: names from
// the pages they show.
enum FrontEndSubState : uint8_t {
    kFront_Language = 0x03,
    kFront_Title = 0x07,
    kFront_Main = 0x08,
    kFront_Continue = 0x09,
    kFront_NewGame = 0x0A,
    kFront_Load = 0x0B,
    kFront_Online = 0x0C,
    kFront_Options = 0x0D,
    kFront_Download = 0x0F,
    kFront_Display = 0x10,
    kFront_Controls = 0x11,
    kFront_Audio = 0x12,
    kFront_Moves = 0x13,
    kFront_Page14 = 0x14,
    kFront_SaveSettings = 0x15,
    kFront_Extras = 0x16,
    kFront_ExtrasList = 0x17,
    kFront_Cinematics = 0x18,
    kFront_ChalkTalks = 0x19,
    kFront_AutoSave = 0x1A,
    kFront_Delete = 0x1B,
    kFront_Debug1D = 0x1D,
    kFront_LevelSelectA = 0x1E,
    kFront_Servers = 0x1F,
    kFront_ServerJoin = 0x20,
    kFront_LevelSelectB = 0x21,
};

constexpr uint8_t kSubState_SystemMessage = 0x23;

// Main menu buttons not shared with the pause menu.
constexpr uint32_t kButton_NewGame = ape::NameHash("NewGame");
constexpr uint32_t kButton_ExitToDesktop = ape::NameHash("ExitToDesktop");   // PC
constexpr uint32_t kButton_DeleteSave = ape::NameHash("Delete");
constexpr uint32_t kButton_Continue = kButton_Resume;   // 0x0CD71CA7, also "go" on the level pages
// Title page buttons.
constexpr uint32_t kTitle_LevelSelect = ape::NameHash("SinglePlayer");
constexpr uint32_t kTitle_Debug1D = ape::NameHash("LevelEditor");
constexpr uint32_t kTitle_Main = ape::NameHash("ArtViewer");
constexpr uint32_t kTitle_Servers = ape::NameHash("MultiPlayer");
// Server list buttons.
constexpr uint32_t kServers_Join = ape::NameHash("Create");
constexpr uint32_t kServers_Refresh = ape::NameHash("Refresh");
constexpr uint32_t kServers_Entry = ape::NameHash("HostName");
// Levels the two level pages start. NOTE: names unknown.
constexpr uint32_t kLevel_SelectA = ape::NameHash("Fight Room");
constexpr uint32_t kLevel_SelectB = 0x27D2FA74u;

constexpr uint32_t kGuiEvent_ShutdownScripts = 0x0E;

// The language page lays its items out in a grid of up to this many.
constexpr uint32_t kLanguageSlots = 16;

void SetContinueLook(ape::ApeGuiObject* button, bool enabled)
{
    ape::xml::Color8 color = button->GetColor();
    color.a = enabled ? 0xFF : 0x41;
    button->SetColor(color);
    button->SetFlag30(enabled);
}

// PC: the last entry of the main menu, below `last`, ends the game.
void BuildExitLine(ape::ApeGuiObject* last)
{
    ape::ApeGuiObject* menu = last->parent;
    ape::ApeGuiObject* options = ape::FindGuiObject("Options", menu);
    if (!menu || !options)
        return;
    ape::ApeGuiObject* line = ape::FindGuiObject("ExitToDesktop", menu);
    if (!line) {
        line = options->Clone("ExitToDesktop", menu, menu->owner, true);
        if (!line)
            return;
        ape::Vec3 position = last->GetPosition();
        position.y += last->GetPosition().y - options->GetPosition().y;
        line->SetPosition(position);
        for (const char* arrow : {"SelectL", "SelectR"})
            if (ape::ApeGuiObject* object = ape::FindGuiObject(arrow, line))
                object->SetVisible(false);
    }
    line->SetText(GetPcText(PcText::ExitToDesktop), false);
}

} // namespace

// Part of 0x004734E0: the language page. Its items are built when it
// opens (one "Item%02d" clone of "Menu.Item" per language, laid out in a
// centred grid that fits "Menu.Items"), removed when it closes; choosing
// one switches the language and plays the page's shutdown script.
bool SlyGame::OnFrontLanguageEvent(const ape::GuiEvent& event)
{
    switch (event.type) {
    case kGuiEvent_ScreenClose: {
        ape::ApeGuiObject* items = ape::FindGuiObject("Menu.Items", event.object);
        if (items) {
            while (items->firstChild)
                delete items->firstChild;
        }
        return false;
    }
    case kGuiEvent_ScreenOpen: {
        ape::ApeGuiObject* items = ape::FindGuiObject("Menu.Items", event.object);
        ape::ApeGuiObject* item = items ? ape::FindGuiObject("Menu.Item", event.object) : nullptr;
        if (!item)
            return true;
        float area[2];
        float cell[2];
        items->GetSize(area);
        item->GetSize(cell);
        const ape::Vec3 origin = item->GetPosition();
        // Rows that fit, then the columns needed and the rows they use.
        const uint32_t fit = std::max(1, int(area[1] / cell[1]));
        const uint32_t columns = std::max(1u, (kLanguageSlots - 1 + fit) / fit);
        const uint32_t rows = std::max(1u, (kLanguageSlots - 1 + columns) / columns);
        const float left = float(columns - 1) * cell[0] * -0.5f;
        const float top = float(rows - 1) * cell[1] * -0.5f;
        while (items->firstChild)
            delete items->firstChild;

        // NOTE: the console walks all sixteen slots of its language table.
        const uint32_t count = std::min<uint32_t>(kLanguageSlots, uint32_t(SupportedLanguageCount()));
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t column = i / rows;
            const uint32_t row = i % rows;
            ape::ApeGuiObject* entry = item->Clone(ape::TempFormat("Item%02d", i), items, item->owner, true);
            if (!entry)
                continue;
            const int32_t language = SupportedLanguage(int(i));
            ape::ApeGuiObject* name = ape::FindGuiObject("Name", entry);
            if (name && name->GetType() == kGuiType_Label)
                name->SetText(GetLanguageInfo(language).nativeName, false);
            ape::Vec3 position = origin;
            position.x = float(column) * cell[0] + left;
            position.y = float(row) * cell[1] + top;
            entry->SetPosition(position);
            entry->SetVisible(true);
            // The focus starts on the current language (else the first).
            if (CurrentLanguage() == language || i == 0) {
                menuFocus = entry;
                savedFocus[0] = savedFocus[1] = nullptr;
                savedFocusPending[0] = savedFocusPending[1] = 0;
            }
        }
        if (menuFocus) {
            const uint8_t pad = ActivePlayer().padIndex;
            menuFocusPad = pad;
            // PC: the pointer goes along, or the focus is lost again at the
            // next update (the console leaves the pointer where it was).
            PointPlayersAt(menuFocus);
            ape::SendGuiEvent(kGuiEvent_FocusGained, pad, menuFocus, 0);
            ape::SetGuiSlot(pad, menuFocus);
        }
        return true;
    }
    case kGuiEvent_Accept: {
        int number = 0;
        if (!event.object || std::sscanf(event.object->name, "Item%d", &number) != 1)
            return false;
        const int32_t language = SupportedLanguage(number);
        settings.language = uint8_t(language);
        ApplyGameLanguage(*this, uint8_t(language));
        ape::SendGuiEvent(kGuiEvent_ShutdownScripts, event.pad, ActiveHideoutMenuGui(), 0);
        ape::ApeGuiObject* page = ActiveHideoutMenuGui();
        if (!ape::PlayGuiScript(ape::TempFormat("%s_Shutdown", page->name), page, true, false) &&
            !ape::PlayGuiScript("Default_Shutdown", ActiveHideoutMenuGui(), true, false))
            return false;
        menuFocus = nullptr;
        // Without a settings file the title page comes next, else the
        // health warning. NOTE: state names from SlyGameFrontEnd.
        ChangeState(1, g_settingsLoadFailed ? 1 : 4);
        return true;
    }
    default:
        return false;
    }
}

// Part of 0x004734E0: the main menu.
bool SlyGame::OnFrontMainEvent(const ape::GuiEvent& event)
{
    field_44 = ContinueSaveAvailable() ? 1 : 0;
    if (ape::ApeGuiObject* resume =
            ape::FindGuiObject("FrontEnd.3DElements.MainPauseMenu.Menu.Menu.Continue", nullptr))
        SetContinueLook(resume, field_44 != 0);

    switch (event.type) {
    case kGuiEvent_Accept: {
        ape::ApeGuiObject* button = event.object;
        if (!button)
            return false;
        if (button->GetType() != kGuiType_Label)
            return true;
        switch (button->nameHash) {
        case kPausePage_Online:
            savedFocus[0] = button;
            ChangeState(1, kFront_Online);
            break;
        case kPausePage_Options:
            savedFocus[0] = button;
            ChangeState(1, kFront_Options);
            break;
        case kPausePage_Cinematics:
            hud::PlayHudSound(menuOpenSound);
            savedFocus[0] = button;
            ChangeState(1, kFront_Cinematics);
            break;
        case kButton_Load:
            // PC: the save slot page; the console starts loading here and its system asks
            // for the save.
            hud::PlayHudSound(menuOpenSound);
            savedFocus[0] = button;
            OpenSaveSlots(false);
            break;
        case kButton_ExitToDesktop:   // as closing the window
            hud::PlayHudSound(menuOpenSound);
            plat::PostSystemEvent(plat::kSystemEvent_RequestExitGame);
            break;
        case kButton_NewGame:
            PauseFade(*this, false);
            ChangeState(1, kFront_NewGame);
            ChangeState(2, 0);
            break;
        case kPausePage_ExtrasList:
            hud::PlayHudSound(menuOpenSound);
            savedFocus[0] = button;
            ChangeState(1, kFront_ExtrasList);
            break;
        case kButton_DeleteSave:
            DeleteGame();
            PauseFade(*this, false);
            ChangeState(1, kFront_Delete);
            break;
        case kPausePage_Extras:
            savedFocus[0] = button;
            ChangeState(1, kFront_Extras);
            break;
        case kPausePage_ChalkTalks:
            hud::PlayHudSound(menuOpenSound);
            savedFocus[0] = button;
            ChangeState(1, kFront_ChalkTalks);
            break;
        case kButton_Continue:
            if (field_44 == 1) {
                ContinueGame(&progress);
                PauseFade(*this, false);
                ChangeState(1, kFront_Continue);
            }
            break;
        default:
            break;
        }
        return true;
    }
    case kGuiEvent_Back:
        ChangeState(1, kFront_Title);
        return true;
    case kGuiEvent_ScreenOpen:
        if (ape::ApeGuiObject* unlockables = ape::FindGuiObject("Menu.Menu.Unlockables", event.object)) {
            SetContinueLook(unlockables, (stateFlags & 0x80) != 0);
            BuildExitLine(unlockables);   // PC
        }
        return false;
    default:
        return false;
    }
}

// Part of 0x004734E0: the two level pages (0x1E, 0x21) and the server page
// (0x20): "go" starts the level (0x1E/0x21 set the level first), the next
// close of the screen leaves the front end.
bool SlyGame::OnFrontLevelPageEvent(uint8_t sub, const ape::GuiEvent& event)
{
    uint8_t* started = sub == kFront_ServerJoin ? StateData(2) : StateData(1);
    switch (event.type) {
    case kGuiEvent_Accept:
        if (!event.object || event.object->nameHash != kButton_Continue)
            return false;
        if (sub == kFront_LevelSelectA)
            pendingLevel = kLevel_SelectA;
        else if (sub == kFront_LevelSelectB)
            pendingLevel = kLevel_SelectB;
        *started = 1;
        if (hud::HudHideoutMenu* hud = PauseMenuHud())
            hud->SetGui(nullptr);
        return true;
    case kGuiEvent_Back:
        ChangeState(1, sub == kFront_LevelSelectA ? kFront_Title : kFront_Servers);
        return true;
    case kGuiEvent_ScreenClose:
        if (*started)
            ChangeState(0, 1);
        return false;
    default:
        return false;
    }
}

// @func 0x004734E0 SlyGame::OnFrontEndMenuEvent
// The front end menus' events, by front end sub state: the language
// page, title and main menus, the online, option, extras and movie pages
// and the debug level / server pages. True when the event was used up.
bool SlyGame::OnFrontEndMenuEvent(const ape::GuiEvent& event)
{
    if (event.type == kGuiEvent_Accept || event.type == kGuiEvent_Back) {
        hud::HudHideoutMenu* menu = PauseMenuHud();
        if (menu && states::HideoutMenuEnabled(menu) && !menu->InState5())
            return true;
    }

    const uint8_t sub = GetState(1);
    switch (sub) {
    case kFront_Language:
        return OnFrontLanguageEvent(event);

    case kFront_Title: {
        if (event.type != kGuiEvent_Accept || !event.object)
            return false;
        switch (event.object->nameHash) {
        case kTitle_LevelSelect: ChangeState(1, kFront_LevelSelectA); return true;
        case kTitle_Debug1D: ChangeState(1, kFront_Debug1D); return true;
        case kTitle_Main: ChangeState(1, kFront_Main); return true;
        case kTitle_Servers: ChangeState(1, kFront_Servers); return true;
        default: return false;
        }
    }

    case kFront_Main:
        return OnFrontMainEvent(event);

    case kFront_SaveSlots:
        return OnSaveSlotsEvent(event);

    case kFront_Online:
        switch (event.type) {
        case kGuiEvent_Accept:
            if (event.object && event.object->GetType() == kGuiType_Label &&
                event.object->nameHash == kButton_Download) {
                PauseFade(*this, false);
                ChangeState(1, kFront_Download);
            }
            return true;
        case kGuiEvent_Back:
            savedFocusPending[0] = 1;
            hud::PlayHudSound(field_128600);
            ChangeState(1, kFront_Main);
            return true;
        case kGuiEvent_ScreenOpen:
            if (ape::ApeGuiObject* upload = ape::FindGuiObject("Menu.Menu.Upload", event.object)) {
                upload->SetVisible(false);
                upload->SetFlag30(false);
            }
            return false;
        default:
            return false;
        }

    case kFront_Options:
        switch (event.type) {
        case kGuiEvent_Accept: {
            ape::ApeGuiObject* button = event.object;
            if (!button)
                return false;
            if (button->GetType() != kGuiType_Label)
                return true;
            uint8_t page = 0;
            switch (button->nameHash) {
            case kButton_Moves: page = kFront_Moves; break;
            case kButton_Controls: page = kFront_Controls; break;
            case kButton_Audio: page = kFront_Audio; break;
            case kButton_Page0A: page = kFront_Page14; break;
            case kButton_Display: page = kFront_Display; break;
            default: break;
            }
            if (page != 0) {
                savedFocus[1] = button;
                ChangeState(1, page);
            }
            return true;
        }
        case kGuiEvent_Back:
            savedFocusPending[0] = 1;
            hud::PlayHudSound(field_128600);
            if (field_1054[0] == 1) {
                SaveSettings(&settings);
                field_1054[0] = 0;
                hud::ShowBusyElement();
                ChangeState(1, kFront_SaveSettings);
            } else {
                ChangeState(1, kFront_Main);
            }
            return true;
        default:
            return false;
        }

    case 0x0E:
        return false;

    case kFront_Download:
        UpdateCloudDownloadPage(true);
        return false;

    case kFront_Display:
        if (GetState(2) == kSubState_SystemMessage) {
            if (PollSystemMessage() != kSystemMessage_Open) {
                screenFade.Stop();
                ChangeState(2, 0);
            }
            return false;
        }
        [[fallthrough]];
    case kFront_Controls:
    case kFront_Audio:
        return OnFrontSettingsPageEvent(sub, event);

    case kFront_Moves:
        switch (event.type) {
        case kGuiEvent_CanFocus:
            return false;
        case kGuiEvent_Back:
            savedFocusPending[1] = 1;
            hud::PlayHudSound(field_128600);
            ChangeState(1, kFront_Options);
            return true;
        case kGuiEvent_Right:
        case kGuiEvent_Left:
            OnMovesPageEvent(event);
            return false;
        case kGuiEvent_ScreenOpen:
        case kGuiEvent_ScreenOpen2:
            movesCategory = 0;
            movesPage = 0;
            field_1285C7 = 0;
            RefreshPauseMenu(event.pad);
            return false;
        case kGuiEvent_Refresh:
            RefreshMovesPage(event.object);
            return false;
        default:
            return false;
        }

    case kFront_Page14:
        if (event.type != kGuiEvent_Back)
            return false;
        savedFocusPending[1] = 1;
        hud::PlayHudSound(field_128600);
        ChangeState(1, kFront_Options);
        return true;

    case kFront_SaveSettings: {
        const int8_t step = int8_t(GetState(2));
        if (step == 4) {
            hud::HideBusyElement();
            ChangeState(1, kFront_Main);
        } else if (step == 0) {
            const int32_t result = SaveSettings(&settings);
            if (result == kSave_Success || result == kSave_Failed)
                ChangeState(2, 4);
        }
        return false;
    }

    case kFront_Extras:
        switch (event.type) {
        case kGuiEvent_Accept: {
            ape::ApeGuiObject* button = event.object;
            if (!button)
                return false;
            if (button->GetType() == kGuiType_Label) {
                uint8_t page = 0;
                if (button->nameHash == kPausePage_ExtrasList)
                    page = kFront_ExtrasList;
                else if (button->nameHash == kPausePage_ChalkTalks)
                    page = kFront_ChalkTalks;
                else if (button->nameHash == kPausePage_Cinematics)
                    page = kFront_Cinematics;
                if (page != 0) {
                    savedFocus[1] = button;
                    ChangeState(1, page);
                }
            }
            return true;
        }
        case kGuiEvent_Back:
            savedFocusPending[0] = 1;
            hud::PlayHudSound(field_128600);
            if ((stateFlags & 0x80) && field_1054[1] == 1) {
                if (AutoSaveGame(&progress, kSaveGameSize) != kSave_Busy)
                    AutoSaveGame(&progress, kSaveGameSize);
                field_1054[1] = 0;
                hud::ShowBusyElement();
                ChangeState(1, kFront_AutoSave);
                field_1054[2] = 1;
            } else {
                ChangeState(1, kFront_Main);
            }
            return true;
        default:
            return false;
        }

    case kFront_ExtrasList:
        switch (event.type) {
        case kGuiEvent_Accept:
            if (event.object->nameHash != kButton_Reset)
                return false;
            game::ProfileProgress(ActivePlayer().index).ClearExtras();
            hud::PlayHudSound(menuPageSound);
            field_1054[1] = 1;
            RefreshPauseMenu(event.pad);
            return false;
        case kGuiEvent_Back:
            savedFocusPending[1] = 1;
            hud::PlayHudSound(field_128600);
            ChangeState(1, kFront_Extras);
            return true;
        case kGuiEvent_Right:
        case kGuiEvent_Left:
            OnExtrasPageAccept(event);
            return false;
        case kGuiEvent_ScreenOpen:
        case kGuiEvent_ScreenOpen2:
            RefreshPauseMenu(event.pad);
            return false;
        case kGuiEvent_Refresh:
            RefreshExtrasPage(event.object);
            return true;
        default:
            return false;
        }

    case kFront_Cinematics:
    case kFront_ChalkTalks:
        return OnFrontMoviesEvent(event);

    case kFront_AutoSave: {
        const int8_t step = int8_t(GetState(2));
        if (step == 1) {
            hud::HideBusyElement();
            field_1054[2] = 0;
            ChangeState(1, kFront_Main);
        } else if (step == 0) {
            const int32_t result = AutoSaveGame(&progress, kSaveGameSize);
            if (result == kSave_Success || result == kSave_Failed)
                ChangeState(2, 1);
        }
        return false;
    }

    case kFront_LevelSelectA:
    case kFront_ServerJoin:
    case kFront_LevelSelectB:
        return OnFrontLevelPageEvent(sub, event);

    case kFront_Servers:
        switch (event.type) {
        case kGuiEvent_Accept: {
            ape::ApeGuiObject* button = event.object;
            if (!button)
                return false;
            if (button->nameHash == kServers_Join) {
                ChangeState(1, kFront_LevelSelectB);
                return true;
            }
            if (button->nameHash == kServers_Refresh) {
                ape::SendGuiEvent(kGuiEvent_Refresh, event.pad, button, 0);
                return true;
            }
            if (button->nameHash != kServers_Entry || !button->parent)
                return false;
            int number = 0;
            if (std::sscanf(button->parent->name, "Server%d", &number) != 1)
                return false;
            ChangeState(1, kFront_ServerJoin);
            *reinterpret_cast<int32_t*>(StateData(1)) = number - 1;   // the server chosen
            return true;
        }
        case kGuiEvent_Back:
            ChangeState(1, kFront_Title);
            return true;
        case kGuiEvent_ScreenOpen:
            ape::SendGuiEvent(kGuiEvent_Refresh, event.pad, event.object, 0);
            return false;
        default:
            return false;
        }

    default:
        return false;
    }
}

// Part of 0x004734E0: the display / controls / audio pages of the front
// end (as the pause ones, but a language change is applied on leaving the
// display page).
bool SlyGame::OnFrontSettingsPageEvent(uint8_t sub, const ape::GuiEvent& event)
{
    const uint32_t page = sub == kFront_Display ? kPausePage_Display
                        : sub == kFront_Controls ? kPausePage_Controls
                                                 : kPausePage_Audio;
    switch (event.type) {
    case kGuiEvent_Back:
        savedFocusPending[1] = 1;
        hud::PlayHudSound(field_128600);
        if (sub == kFront_Display && field_1054[3] == 1) {
            field_1054[3] = 0;
            ApplyGameLanguage(*this, settings.language);
        }
        ChangeState(1, kFront_Options);
        return true;
    case kGuiEvent_ScreenOpen:
    case kGuiEvent_ScreenOpen2:
        if (sub == kFront_Display) {
            ShowLanguageMenu(event.object, g_gameLanguageSelectEnabled.Get());
            RefreshPauseMenu(event.pad);
            return false;
        }
        RefreshPauseMenu(event.pad);
        return false;
    case kGuiEvent_Refresh:
        if (sub == kFront_Display) {
            RefreshDisplayPage(event.object);
            return false;
        }
        return OnPauseSettingsPageEvent(page, event);
    default:
        return OnPauseSettingsPageEvent(page, event);
    }
}

// Part of 0x004734E0: the front end's cinematics / chalk talk lists.
// Accept plays the focused movie through the movie box (layer 2 state 1).
bool SlyGame::OnFrontMoviesEvent(const ape::GuiEvent& event)
{
    switch (event.type) {
    case kGuiEvent_Accept: {
        ape::ApeTArray<game::Unlockable*> movies;
        const bool cinematics = FrontEndSubStateIs(kFront_Cinematics) || menu == kPage_Cinematics;
        game::CollectUnlockables(cinematics ? 0 : 1, movies);
        const uint32_t index = field_1285C9;
        if (index >= uint32_t(movies.Count()))
            return false;
        const game::Unlockable* movie = movies[index];
        if (!game::IsUnlocked(uint32_t(movie->index)) && !movie->defaultUnlocked) {
            hud::PlayHudSound(sliderStopSound);
            return false;
        }
        ChangeState(2, 1);
        auto* box = reinterpret_cast<ModalBoxData*>(StateData(1));
        box->pages[0] = movie->movieFile;
        box->pageCount = 1;
        if (cinematics && index == uint32_t(movies.Count()) - 1 && TrophyTotal() == CountUnlockedTrophies())
            box->pages[box->pageCount++] = "Movies/CreditsEgypt.bik";
        box->page = 0;
        // NOTE: the console also copies the box's default position and size
        // (+0x24..+0x30) from a constant block.
        box->flags &= ~(0x20000000u | 0x10000000u);
        g_darkScreenWasOn = g_gameDarkScreenEnabled.Get();
        g_gameDarkScreenEnabled.SetBool(false);
        screenFade.Start(g_gameFadeTime.Get(), ape::xml::Color8{0, 0, 0, 0}, ape::xml::Color8{0, 0, 0, 0xFF}, true,
                         false);
        return false;
    }
    case kGuiEvent_Back:
        savedFocusPending[1] = 1;
        hud::PlayHudSound(field_128600);
        ChangeState(1, kFront_Extras);
        return true;
    default:
        return OnPauseMoviesEvent(event);
    }
}

namespace {

// Counts of the statistics screen, taken from the event log.
struct LevelStats {
    int alerted = 0;   // events 3
    int killed = 0;    // events 1 of definitions with class bit 3
    int coins = 0;     // events 2 of "Coin*" definitions
    int gems = 0;      // events 2 of "Gem*" definitions
};

LevelStats CountLevelStats(const GameEventRing<4096>& log)
{
    LevelStats stats;
    constexpr uint32_t kDefClass_Enemy = 0x08;   // NOTE: name guessed from the label
    for (uint16_t i = log.read; i != log.write; i = uint16_t((i + 1) % 4096)) {
        const GameEvent& e = log.events[i];
        // The group id of these events is the source's definition name.
        if (e.type == kEvent_01) {
            const entity::EntityDef* def = entity::FindEntityDef(e.groupId);
            if (def && (def->classBits & kDefClass_Enemy))
                ++stats.killed;
        } else if (e.type == kEvent_02) {
            if (const entity::EntityDef* def = entity::FindEntityDef(e.groupId)) {
                if (std::strncmp(def->name, "Coin", 4) == 0)
                    ++stats.coins;
                else if (std::strncmp(def->name, "Gem", 3) == 0)
                    ++stats.gems;
            }
        } else if (e.type == kEvent_03) {
            ++stats.alerted;
        }
    }
    return stats;
}

} // namespace

// @func 0x0047675C SlyGame::OnStatsPageEvent
bool SlyGame::OnStatsPageEvent(const ape::GuiEvent& event)
{
    constexpr uint8_t kSubState_Stats = 9;
    constexpr uint32_t kGuiEvent_Accept = 5;
    constexpr uint32_t kGuiEvent_Show = 0x0C;   // NOTE: name guessed (the labels are filled)
    constexpr uint32_t kButton_Exit = ape::NameHash("Exit");
    constexpr uint32_t kButton_Restart = ape::NameHash("Restart");
    if (GetState(1) != kSubState_Stats)
        return false;

    if (event.type == kGuiEvent_Accept) {
        if (!event.object)
            return false;
        if (event.object->nameHash == kButton_Exit) {
            RequestMainState(0);
            RequestSubState(7);
        } else if (event.object->nameHash == kButton_Restart) {
            const uint32_t job = levelParams ? levelParams->hashes158C[0] : 0;
            if (job == 0)
                RequestSubState(6);
            else
                game::GetJobManager()->StartJobFromHubByName(job, 0, false, false, false, false, false);
        }
        if (auto* menu = static_cast<hud::HudHideoutMenu*>(hud::FindActiveMenu()))
            menu->SetGui(nullptr);
        return true;
    }

    if (event.type == kGuiEvent_Show) {
        ape::ApeGuiObject* names = ape::FindGuiObject("Stats1", event.object);
        if (!names || names->GetType() != kGuiType_Label)
            return false;
        ape::ApeGuiObject* values = ape::FindGuiObject("Stats2", event.object);
        if (!values || values->GetType() != kGuiType_Label)
            return false;
        const LevelStats stats = CountLevelStats(players[0].eventLog);
        names->SetText(ape::TempFormat("%s\n%s\n%s\n%s", "Enemies Alerted:", "Enemies Killed:", "Coins Collected:",
                                       "Gems Collected:"),
                       false);
        values->SetText(ape::TempFormat("%d\n%d\n%d\n%d", stats.alerted, stats.killed, stats.coins, stats.gems),
                        false);
    }
    return false;
}

} // namespace sly
