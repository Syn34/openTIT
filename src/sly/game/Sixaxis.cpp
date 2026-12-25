// openTIT - The "Sixaxis" entry of the controls page, see Sixaxis.h.
#include "sly/game/Sixaxis.h"

#include "ape/level/ApeGui.h"
#include "platform/UserFiles.h"
#include "platform/Window.h"

namespace sly {

namespace {

constexpr const char* kSetting = "Sixaxis";
constexpr const char* kEntry = "Sixaxis";
constexpr const char* kAbove = "Vibration";

bool g_sixaxis = true;

void MoveDown(ape::ApeGuiObject* object, float distance)
{
    if (!object)
        return;
    ape::Vec3 position = object->GetPosition();
    position.y += distance;
    object->SetPosition(position);
}

} // namespace

void ApplySavedSixaxis()
{
    g_sixaxis = plat::ReadSetting(kSetting) != "0";
    plat::UseMotionSensors(g_sixaxis);
}

void UseSixaxis(bool on)
{
    g_sixaxis = on;
    plat::UseMotionSensors(on);
    plat::WriteSetting(kSetting, on ? "1" : "0");
}

bool UsesSixaxis()
{
    return g_sixaxis;
}

void BuildSixaxisLine(ape::ApeGuiObject* screen)
{
    for (const char* name : {"Data", "Menu"}) {
        ape::ApeGuiObject* column = ape::FindGuiObject(name, screen);
        ape::ApeGuiObject* above = column ? ape::FindGuiObject(kAbove, column) : nullptr;
        ape::ApeGuiObject* before = column ? ape::FindGuiObject("CameraY", column) : nullptr;
        if (!above || !before || ape::FindGuiObject(kEntry, column))
            continue;
        const float line = above->GetPosition().y - before->GetPosition().y;
        MoveDown(above->Clone(kEntry, column, column->owner, true), line);
        MoveDown(ape::FindGuiObject("ResetDefaults", column), line);
        if (column == ape::FindGuiObject("Data", screen))
            MoveDown(ape::FindGuiObject("Desc.Msg", screen), line);
    }
    if (ape::ApeGuiObject* label = ape::FindGuiObject("Data.Sixaxis", screen))
        label->SetText("Sixaxis", false);   // the same in every language
    if (ape::ApeGuiObject* value = ape::FindGuiObject("Menu.Sixaxis", screen))
        value->SetText(g_sixaxis ? "$STR_ON" : "$STR_OFF", false);
}

} // namespace sly
