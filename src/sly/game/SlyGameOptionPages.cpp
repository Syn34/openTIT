// openTIT - Game world: the option menu pages' refresh functions (labels
// and sliders of a page show the current settings).
#include "sly/game/SlyGame.h"

#include "ape/core/ApeString.h"
#include "ape/level/ApeGui.h"
#include "sly/tuning/GameTuning.h"
#include "agl/AglDisplay.h"
#include "sly/game/Localization.h"
#include "sly/levels/ARServer.h"
#include "sly/game/hud/HudHideoutMenu.h"
#include "sly/game/hud/HudHooks.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/AudioVoices.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/LevelParams.h"
#include "sly/entity/EntityDef.h"
#include "sly/game/hud/HudManager.h"

#include <cstdio>
#include <cstring>

#include <algorithm>
#include <cmath>

namespace sly {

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

// @func 0x0046C988 SlyGame::RefreshDisplayPage
// Subtitles, brightness (applied to the display at once), radar, the 3D
// strength slider and switch (greyed out without a 3D TV), language and
// the AR server switch.
void SlyGame::RefreshDisplayPage(ape::ApeGuiObject* screen)
{
    constexpr uint32_t kFlag_Subtitles = 1u << 27;
    constexpr uint32_t kFlag_Stereo = 1u << 26;
    constexpr uint32_t kFlag_Radar = 1u << 25;
    constexpr uint32_t kFlag_ArServer = 1u << 24;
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
        if (ape::ApeGuiObject* ar = ape::FindGuiObject("ARServer", menu); ar && ar->GetType() == kGuiType_Label) {
            ar->SetVisible(true);
            const bool on = (settings.flags & kFlag_ArServer) && levels::ARDiscoveredHost() == 0;
            ar->SetText(OnOff(on), false);
        }
        if (stereoTv)
            ApplyStereoOptions();
    }
    ape::ApeGuiObject* data = ape::FindGuiObject("Data", screen);
    if (data) {
        if (ape::ApeGuiObject* ar = ape::FindGuiObject("ARServer", data))
            ar->SetVisible(true);
    }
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
    constexpr uint32_t kObj_Vibration = 0xA1370272u;
    constexpr uint32_t kObj_CameraX = 0x4B8A2DD3u;
    constexpr uint32_t kObj_CameraY = 0x4B8A2DD4u;
    constexpr uint32_t kGuiEvent_Refresh = 0x10;
    if (!event.object)
        return;
    uint32_t flag = 0;
    switch (event.object->nameHash) {
    case kObj_Vibration: flag = GameSettings::kFlag_Vibration; break;
    case kObj_CameraX: flag = GameSettings::kFlag_InvertCameraX; break;
    case kObj_CameraY: flag = GameSettings::kFlag_InvertCameraY; break;
    default: return;
    }
    settings.flags ^= flag;
    hud::PlayHudSound(toggleSound);
    field_1054[0] = 1;   // the options changed
    ape::ApeGuiObject* menuGui = nullptr;
    if (auto* hideout = static_cast<hud::HudHideoutMenu*>(hud::FindActiveType200()))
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
    if (auto* hideout = static_cast<hud::HudHideoutMenu*>(hud::FindActiveType200()))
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
    constexpr uint32_t kObj_Format = 0x7BF2EBF7u;
    constexpr uint32_t kObj_Volume1 = 0x4CF5FB2Bu;
    constexpr uint32_t kObj_Volume3 = 0x4CF34C36u;
    constexpr uint32_t kObj_Volume0 = 0x273D570Bu;
    constexpr uint32_t kObj_CenterSpeaker = 0x1431E4EBu;
    constexpr uint32_t kObj_Volume2 = 0xBF338753u;
    constexpr uint32_t kObj_DynamicRange = 0xADCB105Eu;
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
        scales.masterScale = settings.volumes[1];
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
        scales.musicScale = settings.volumes[2];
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
    if (auto* hideout = static_cast<hud::HudHideoutMenu*>(hud::FindActiveType200()))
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
    constexpr uint32_t kObj_Brightness = 0x438C1851u;   // "Brightness"
    constexpr uint32_t kObj_State = 0x04B8CC71u;        // "State" (3D on/off)
    constexpr uint32_t kObj_Radar = 0x04A21AE6u;        // "Radar"
    constexpr uint32_t kObj_ArServer = 0xE38082B4u;     // "ARServer"
    constexpr uint32_t kObj_Language = 0xCE788358u;     // "Language"
    constexpr uint32_t kObj_Subtitles = 0xC6D2473Bu;    // "Subtitles"
    constexpr uint32_t kObj_Strength = 0x996B4041u;     // "Strength" (3D)
    constexpr uint32_t kFlag_Subtitles = 1u << 27;
    constexpr uint32_t kFlag_Stereo = 1u << 26;
    constexpr uint32_t kFlag_Radar = 1u << 25;
    constexpr uint32_t kFlag_ArServer = 1u << 24;
    if (!event.object)
        return;

    auto refresh = [&]() {
        ape::ApeGuiObject* menuGui = nullptr;
        if (auto* hideout = static_cast<hud::HudHideoutMenu*>(hud::FindActiveType200()))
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
    constexpr uint32_t kDamage_Wrench = 0xCBEBC6C2u;   // extra 7
    constexpr uint32_t kDamage_Amp = 0x635FB09Fu;      // extra 8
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
    if (auto* hideout = static_cast<hud::HudHideoutMenu*>(hud::FindActiveType200()))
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
    if (auto* hideout = static_cast<hud::HudHideoutMenu*>(hud::FindActiveType200()))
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
    0x1E4E5AE4u, 0x1E4E5AE4u, 0x1E4E5AE4u, 0x1E4E5AE4u, 0x1E4E5AE4u,
    0x1FE86318u, 0x1FE86318u, 0x1FE86318u, 0x1FE86318u,
    0x78E08CFDu, 0x78E08CFDu, 0x78E08CFDu, 0x78E08CFDu, 0x78E08CFDu,
    0x54066C8Fu, 0x54066C8Fu, 0x54066C8Fu, 0x54066C8Fu, 0x54066C8Fu,
    0x28FE05F8u, 0x28FE05F8u, 0x28FE05F8u, 0x28FE05F8u, 0x28FE05F8u,
};
// The costume each costume move comes with (table 0x00AE80A0).
constexpr uint32_t kCostumeKeys[] = {
    0x0E84789Au, 0x0E84789Au,   // "Sly_SamuraiArmor"
    0xAD5E51BAu, 0xAD5E51BAu,   // "SlyJail"
    0xD4B7F507u, 0xD4B7F507u,   // "SlySabertooth"
    0xFEE2E46Au,                // "SlyRobin"
    0xDEDF4D4Du, 0xDEDF4D4Du,   // "SlySinbad"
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
    constexpr uint32_t kButton_Exit = 0x0020B11E;      // "Exit"
    constexpr uint32_t kButton_Restart = 0x6C3629EF;   // "Restart"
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
        if (auto* menu = static_cast<hud::HudHideoutMenu*>(hud::FindActiveType200()))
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
