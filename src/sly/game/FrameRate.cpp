// openTIT - The frame rate of the game options page, see FrameRate.h.
#include "sly/game/FrameRate.h"

#include "agl/AglRenderThread.h"
#include "ape/core/ApeString.h"
#include "ape/level/ApeGui.h"
#include "platform/Platform.h"
#include "platform/UserFiles.h"
#include "platform/Window.h"
#include "sly/tuning/GameTuning.h"

#include <algorithm>
#include <cstdlib>
#include <string>

namespace sly {

namespace {

constexpr int kLowest = 60;
constexpr int kHighest = 250;
constexpr int kDefault = 60;
constexpr int kStep = 5;
constexpr size_t kMostDigits = 3;
constexpr float kTypingPause = 1.5f;     // seconds without a key after which the number stands
constexpr float kNumberOffset = 335.0f;  // of the number from the left end of the slider
constexpr float kHelpHeight = 525.0f;    // of the help text, 500 before the entries moved down
constexpr const char* kSetting = "FPS";
constexpr const char* kEntry = "FPS";
constexpr const char* kNumber = "FPSValue";

int g_frameRate = kDefault;
std::string g_typed;       // digits typed so far
float g_typingTime = 0.0f; // since the last of them

void Use(int framesPerSecond)
{
    g_frameRate = std::clamp(framesPerSecond, kLowest, kHighest);
    agl::SetDisplayFrameRate(float(g_frameRate));
}

void Choose(int framesPerSecond)
{
    const int before = g_frameRate;
    Use(framesPerSecond);
    if (g_frameRate == before)
        return;
    plat::WriteSetting(kSetting, std::to_string(g_frameRate));
    plat::Log(plat::LogLevel::Info, "FPS: %d\n", g_frameRate);
}

ape::ApeGuiObject* CopyEntry(ape::ApeGuiObject* column, const char* from, const char* name)
{
    if (ape::ApeGuiObject* entry = ape::FindGuiObject(name, column))
        return entry;
    ape::ApeGuiObject* source = ape::FindGuiObject(from, column);
    return source ? source->Clone(name, column, column->owner, true) : nullptr;
}

void SetHeight(ape::ApeGuiObject* object, float y)
{
    if (!object)
        return;
    ape::Vec3 position = object->GetPosition();
    position.y = y;
    object->SetPosition(position);
}

void ShowValue(ape::ApeGuiObject* screen)
{
    ape::ApeGuiObject* menu = ape::FindGuiObject("Menu", screen);
    if (!menu)
        return;
    if (ape::ApeGuiObject* tick = ape::FindGuiObject("FPS.Tick", menu)) {
        const float left = g_uISliderPositionMin.Get(), right = g_uISliderPositionMax.Get();
        ape::Vec3 position = tick->GetPosition();
        position.x = left + (right - left) * float(g_frameRate - kLowest) / float(kHighest - kLowest);
        tick->SetPosition(position);
    }
    if (ape::ApeGuiObject* number = ape::FindGuiObject(kNumber, menu))
        number->SetText((g_typed.empty() ? std::to_string(g_frameRate) : g_typed).c_str(), false);
}

} // namespace

void ApplySavedFrameRate()
{
    const int saved = std::atoi(plat::ReadSetting(kSetting).c_str());
    Use(saved > 0 ? saved : kDefault);
}

bool StepFrameRate(bool up)
{
    g_typed.clear();
    const int before = g_frameRate;
    // Onto the next multiple of the step, also from a typed number between two of them.
    Choose(up ? (before / kStep + 1) * kStep : ((before - 1) / kStep) * kStep);
    return g_frameRate != before;
}

void ResetFrameRate()
{
    g_typed.clear();
    plat::WriteSetting(kSetting, "");
    Use(kDefault);
}

void BuildFrameRateLine(ape::ApeGuiObject* screen)
{
    for (const char* name : {"Data", "Menu"}) {
        ape::ApeGuiObject* column = ape::FindGuiObject(name, screen);
        ape::ApeGuiObject* above = column ? ape::FindGuiObject("Strength", column) : nullptr;
        ape::ApeGuiObject* resolution = column ? ape::FindGuiObject("Resolution", column) : nullptr;
        ape::ApeGuiObject* entry = above && resolution ? CopyEntry(column, "Brightness", kEntry) : nullptr;
        if (!entry)
            continue;
        const float line = resolution->GetPosition().y - above->GetPosition().y;
        const float y = resolution->GetPosition().y + line;
        SetHeight(entry, y);
        SetHeight(ape::FindGuiObject("ResetDefaults", column), y + line);
        SetHeight(ape::FindGuiObject("Blank", column), y + line);   // the empty right side of that entry
    }
    SetHeight(ape::FindGuiObject("Desc.Msg", screen), kHelpHeight);
    if (ape::ApeGuiObject* label = ape::FindGuiObject("Data.FPS", screen))
        label->SetText("FPS", false);
    // The number stands to the right of the slider and is no entry of its own.
    ape::ApeGuiObject* menu = ape::FindGuiObject("Menu", screen);
    ape::ApeGuiObject* slider = menu ? ape::FindGuiObject(kEntry, menu) : nullptr;
    if (ape::ApeGuiObject* number = slider ? CopyEntry(menu, "Resolution", kNumber) : nullptr) {
        ape::Vec3 position = slider->GetPosition();
        position.x += kNumberOffset;
        number->SetPosition(position);
        for (const char* arrow : {"SelectL", "SelectR"})
            if (ape::ApeGuiObject* object = ape::FindGuiObject(arrow, number))
                object->SetVisible(false);
    }
    ShowValue(screen);
}

void UpdateFrameRateTyping(ape::ApeGuiObject* focus, float dt)
{
    const bool focused = focus && focus->nameHash == ape::NameHash("FPS") && focus->parent && focus->parent->parent;
    plat::AcceptTyping(focused);
    if (!focused) {
        // Leaving the entry takes what was typed.
        if (g_typed.empty())
            return;
        Choose(std::atoi(g_typed.c_str()));
        g_typed.clear();
        if (focus && focus->parent && focus->parent->parent)
            ShowValue(focus->parent->parent);
        return;
    }
    const std::string keys = plat::TakeTyping();
    if (keys.empty() && g_typed.empty())
        return;
    bool done = false;
    for (const char key : keys) {
        g_typingTime = 0.0f;
        if (key == '\n')
            done = true;
        else if (key == '\b')
            g_typed.erase(g_typed.empty() ? 0 : g_typed.size() - 1);
        else if (g_typed.size() < kMostDigits)
            g_typed += key;
    }
    g_typingTime += dt;
    // A number that is still too small can become a larger one; it waits for enter.
    done = done || g_typed.size() == kMostDigits ||
           (g_typingTime > kTypingPause && std::atoi(g_typed.c_str()) >= kLowest);
    if (done && !g_typed.empty()) {
        Choose(std::atoi(g_typed.c_str()));
        g_typed.clear();
    }
    ShowValue(focus->parent->parent);
}

} // namespace sly
