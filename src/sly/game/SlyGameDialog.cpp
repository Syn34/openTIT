// openTIT - Game world: the speaker dialog / freeze screen (level sub state
// 8).
//
// The dialog shows two texts and its speakers on a HUD element named by the
// caller: a tracker list (texts in fields 0/1 and 2/3, the speakers as the
// tracked entities) or a plain text element. With an amount it is the
// monetary collect freeze screen: after "FreezeScreen.DelayTime" fields 2/3
// count the amount up, and once the count ends the coins fly to the coin
// counter. The dialog ends with the element's outro.
#include "sly/game/SlyGame.h"
#include "ape/core/ApeString.h"

#include <cstdio>

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/AudioVoices.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudTracker.h"
#include "sly/tuning/GameTuning.h"

namespace sly {

namespace {

// Dialog flags (+0xB4).
constexpr uint32_t kDialogOption = 0x80000000u;
constexpr uint32_t kDialogBusy = 0x40000000u;
constexpr uint32_t kDialogCountSound = 0x20000000u;

constexpr uint32_t kHudCoinCounter = ape::NameHash("CoinCounter");  // "CoinCounter" (0x00F64CDC)
// Integer variable of the element's anim script that receives the amount.
constexpr uint32_t kAmountVar = ape::NameHash("MonetaryValue");
// Sounds of the default menu bank.
constexpr uint32_t kSoundCountStart = 0x1EF09B4Du;
constexpr uint32_t kSoundCountDone = 0x27B8586Fu;
constexpr uint32_t kSoundCoinsFly = 0xEF586B1Du;
// Text tint of the plain element (0x01164CA4).
const uint8_t kNoTint[4] = {0, 0, 0, 0};

void PlayMenuSound(uint32_t sound)
{
    audio::SoundName* name = audio::CreateSoundName(sound, g_audioDefaultMenuSoundBank.Get());
    audio::PlaySound(name, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
    audio::SoundNameRelease(name);
}

// Hands the amount to the element's anim script.
void SetScriptAmount(hud::HudObject* element, float amount)
{
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(element->animScript);
    if (!script)
        return;
    ape::ApeAnimScriptVar* var = script->FindVar(kAmountVar);
    if (var && var->GetType() == ape::AnimScriptVarType::Int)
        static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(static_cast<int32_t>(amount));
}

// Fields 2/3 of the dialog's element.
void SetAmountFields(DialogState& dialog, const char* text)
{
    if (dialog.tracker) {
        auto* tracker = static_cast<hud::HudTracker*>(dialog.tracker);
        tracker->SetTrackerFieldText(text, 2);
        tracker->SetTrackerFieldText(text, 3);
    } else {
        dialog.textElement->SetFieldText(text, 2);
        dialog.textElement->SetFieldText(text, 3);
    }
}

} // namespace

// @func 0x0048A6B0 SlyGame::UpdateSpeakerDialog
bool SlyGame::UpdateSpeakerDialog(float dt)
{
    if (!(dialog.flags & kDialogBusy)) {
        EndDialog(false);
        return true;
    }

    const int step = GetState(2);
    if (step == 0) {
        // Show the element.
        hud::HudObject* element = nullptr;
        if (dialog.field_98) {
            if (hud::HudObject** slot = hud::Hud().objects.Find(dialog.field_98))
                element = *slot;
        }
        dialog.tracker = (element && (element->typeFlags & hud::kHud_Tracker)) ? element : nullptr;
        if (dialog.tracker) {
            hud::HudTracker::ShowListOf(static_cast<hud::HudTracker*>(dialog.tracker), dialog.text, dialog.sound,
                                        reinterpret_cast<const ape::ApeTArray<hud::HudTracker::Entry>*>(
                                            &dialog.speakers),
                                        (dialog.flags & kDialogOption) != 0);
            SetScriptAmount(dialog.tracker, dialog.duration);
        } else {
            dialog.textElement = (element && (element->typeFlags & hud::kHud_Object)) ? element : nullptr;
            if (dialog.textElement) {
                dialog.textElement->ShowText(-1.0f, dialog.text, true, false, nullptr, kNoTint);
                SetScriptAmount(dialog.textElement, dialog.duration);
            }
        }
        if (dialog.duration > 0.0f) {
            if (hud::HudObject* counter = hud::Find(kHudCoinCounter))
                counter->Show(false, true, false);
        }
        // Fields 2/3 start the count at "0" (hidden without an amount on
        // plain elements).
        if (dialog.tracker) {
            if (dialog.duration > 0.0f) {
                auto* tracker = static_cast<hud::HudTracker*>(dialog.tracker);
                tracker->SetTrackerFieldVisible(true, 2);
                tracker->SetTrackerFieldText("0", 2);
                tracker->SetTrackerFieldVisible(true, 3);
                tracker->SetTrackerFieldText("0", 3);
            }
        } else if (dialog.textElement) {
            const bool counting = dialog.duration > 0.0f;
            dialog.textElement->SetFieldVisible(counting, 2);
            if (counting)
                dialog.textElement->SetFieldText("0", 2);
            dialog.textElement->SetFieldVisible(counting, 3);
            if (counting)
                dialog.textElement->SetFieldText("0", 3);
        }
        previousMainState = m_states[0];
        gameplay::StateMachine::SetState(2, step + 1);
        return true;
    }
    if (step != 1)
        return true;

    // Count the amount up once the delay has passed.
    if (dialog.counted != dialog.duration && TimeInState(2) > g_gameMonetaryCollectFreezeScreenDelayTime.Get()) {
        if (!(dialog.flags & kDialogCountSound)) {
            dialog.flags |= kDialogCountSound;
            PlayMenuSound(kSoundCountStart);
        }
        dialog.counted += dialog.countRate * dt;
        if (dialog.counted > dialog.duration) {
            dialog.counted = dialog.duration;
            PlayMenuSound(kSoundCountDone);
            dialog.finishDelay = g_gameMonetaryCollectFreezeScreenMovementDelayTime.Get();
        }
        if ((dialog.tracker || dialog.textElement) && dialog.duration > 0.0f) {
            char text[0x20];
            std::snprintf(text, sizeof(text), "%i", static_cast<int>(dialog.counted));
            SetAmountFields(dialog, text);
        }
    }

    // After the count: the coins fly from fields 3 to the coin counter.
    if (dialog.finishDelay > 0.0f) {
        dialog.finishDelay -= dt;
        if (dialog.finishDelay <= 0.0f) {
            dialog.finishDelay = 0.0f;
            ape::Vec3 from = {0.0f, 0.0f, 0.0f, 0.0f};
            if (dialog.tracker)
                from = static_cast<hud::HudTracker*>(dialog.tracker)->TrackerFieldPosition(3);
            else if (dialog.textElement)
                from = dialog.textElement->FieldPosition(3);
            PlayMenuSound(kSoundCoinsFly);
            hud::ShowCoinCount(dialog.duration, &players[0].index, from);
        }
    }

    // The dialog ends once the element has left.
    bool waiting = false;
    if (dialog.tracker)
        waiting = (dialog.tracker->animState >> 1) == 1;
    else if (dialog.textElement)
        waiting = (dialog.textElement->stateFlags & hud::HudObject::kState_Shown) != 0;
    if (!waiting)
        EndDialog(StateData(1)[0] != 0);
    return true;
}

} // namespace sly
