// openTIT - The HUD element factory: one element per loaded definition.
#include "sly/game/hud/HudCostumeWheel.h"
#include "ape/core/ApeString.h"
#include "sly/game/hud/HudElement.h"
#include "sly/game/hud/HudEpisodeElements.h"
#include "sly/game/hud/HudHideoutMenu.h"
#include "sly/game/hud/HudJobList.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudPopup.h"
#include "sly/game/hud/HudPrompt.h"
#include "sly/game/hud/HudScreen.h"
#include "sly/game/hud/HudSubtitle.h"
#include "sly/game/hud/HudTracker.h"
#include "sly/game/hud/HudType8000.h"

#include "ape/anim/ApeAnimScript.h"

namespace sly {
namespace hud {

namespace {

// Name of the element cached in HudManagerState::element394 (0x00F64D28).
constexpr uint32_t kElementMonetaryCollectText = ape::NameHash("MonetaryCollectText");
constexpr uint32_t kCoinCounter = ape::NameHash("CoinCounter");  // "CoinCounter" (0x00F64CDC)

// The element class for a definition: the first type bit that matches, in
// the order the console tests them.
HudObject* CreateElement(HudObjectDef* def)
{
    const uint32_t mask = def->typeMask;
    if (mask & kHud_Object) {
        if (mask & kHud_Type4000)
            return new HudSubtitle(def, &def->timedLines);
        if (mask & kHud_Type20000)
            return new HudArElement(def);
        auto* plain = new HudPlainElement(def);
        plain->typeFlags |= kHud_Object;
        return plain;
    }
    if (mask & kHud_Type2)
        return new HudScreen(def);
    if (mask & kHud_Type4) {
        // Tracker lists are also updated every frame.
        auto* tracker = new HudTracker(def);
        Hud().updateList.Add(def->name, (tracker->typeFlags & kHud_Type4) ? tracker : nullptr);
        return tracker;
    }
    if (mask & kHud_Type40)
        return new HudPrompt(def);
    if (mask & kHud_Type200)
        return new HudHideoutMenu(def);
    if (mask & kHud_Type20)
        return new HudPopup(def);
    if (mask & kHud_Type400)
        return new HudCostumeWheel(def);
    if (mask & kHud_Type800)
        return new HudType800(def);
    if (mask & kHud_Type1000)
        return new HudType1000(def);
    if (mask & kHud_Type2000)
        return new HudJobList(def);
    if (mask & kHud_Type8000)
        return new HudType8000(def);
    if (mask & kHud_Type10000)
        return new HudType10000(def);
    return nullptr;
}

HudObject* FindObjectElement(uint32_t name)
{
    if (name == 0)
        return nullptr;
    HudObject** found = Hud().objects.Find(name);
    HudObject* element = found ? *found : nullptr;
    return (element && (element->typeFlags & kHud_Object)) ? element : nullptr;
}

} // namespace

// @func 0x0035AC7C BuildHudElements
void BuildHudElements()
{
    HudManagerState& hud = Hud();
    for (uint32_t i = 0; i < hud.defs.Count(); ++i) {
        HudObjectDef* def = hud.defs.Data()[i].value;
        if (!def)
            continue;
        if (HudObject* element = CreateElement(def))
            hud.objects.Add(def->name, element);
    }
    hud.element394 = FindObjectElement(kElementMonetaryCollectText);
    hud.coinCounter = FindObjectElement(kCoinCounter);
    hud.hudSuspended = false;
    hud.openWheel = nullptr;
}

// @func 0x0035B984 hud::ResetHudElements
void ResetHudElements(bool flagMap)
{
    constexpr uint32_t kScript_Reset = ape::NameHash("ForceReset");  // NOTE: state name unknown
    constexpr uint32_t kMapElement = ape::NameHash("MapMenu");  // 0x00F64D48. NOTE: name unknown
    HudManagerState& hud = Hud();
    for (uint32_t i = 0; i < hud.objects.Count(); ++i) {
        HudObject* element = hud.objects.Data()[i].value;
        if (!element)
            continue;
        if (element->typeFlags & kHud_Type2)
            static_cast<HudScreen*>(element)->locked = true;
        if (element->animScript)
            static_cast<ape::ApeAnimScriptInstance*>(element->animScript)->SetStateAndUpdate(kScript_Reset);
        element->Refresh();
    }
    hud.suspended.Clear();
    for (auto& stack : hud.stacks)
        stack.Clear();
    // Meters made for an owner go away with the level. NOTE: the console
    // advances its index after each swap-remove, so it deletes only every
    // other meter before emptying the list; the port deletes them all.
    while (hud.meters.Count() != 0) {
        HudObject* meter = hud.meters[0];
        hud.objects.Remove(meter ? meter->RegisteredName() : 0);
        delete meter;
        hud.meters.RemoveAtSwap(0);
    }
    hud.retiredMeters.Clear();
    for (uint32_t i = 0; i < hud.hideList.Count(); ++i) {
        HudObject* element = hud.hideList.Data()[i].value;
        hud.objects.Remove(hud.hideList.Data()[i].key);
        delete element;
    }
    hud.hideList.Clear();
    ResetTextOverride(TextOverride());
    hud.hudSuspended = false;
    hud.openWheel = nullptr;
    if (flagMap) {
        HudObject** found = hud.objects.Find(kMapElement);
        if (found && *found && ((*found)->typeFlags & kHud_Type10000))
            static_cast<HudType10000*>(*found)->mapFlags |= 0x00100000u;
    }
}

} // namespace hud
} // namespace sly
