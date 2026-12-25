// openTIT - HUD object registry.
#include "sly/game/hud/HudManager.h"

#include "ape/core/ApeString.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/game/GameScripts.h"
#include "ape/level/ApeGuiScript.h"
#include "ape/level/ApeGuiTypes.h"
#include "sly/anim/AnimLayer.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "sly/anim/AnimController.h"
#include "sly/game/hud/HudHooks.h"
#include "sly/game/hud/HudElement.h"
#include "sly/game/hud/HudMeter.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/AudioSystem.h"
#include "sly/tuning/HudTuning.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cstdio>

namespace sly {
namespace hud {

namespace {

HudObject* FindTyped(uint32_t name, uint32_t type)
{
    if (name == 0)
        return nullptr;
    HudObject** slot = Hud().objects.Find(name);
    HudObject* object = slot ? *slot : nullptr;
    if (!object || !(object->typeFlags & type))
        return nullptr;
    return object;
}

} // namespace

uint32_t g_bottleCounterName = ape::NameHash("BottleCounter");
uint32_t g_busyElementName = 0x39A21479u;

HudManagerState& Hud()
{
    static HudManagerState state;
    return state;
}

bool ObjectVisible(const ape::world::ApeObj* object)
{
    return object->IsVisible();
}

// @func 0x0035695C HudObject::HudObject
HudObject::HudObject(uint32_t state, HudObjectDef* def_)
    : def(def_), field_10(def_->field_4C), object(def_->templateObject), offset(ape::world::kWorldZero),
      baseOffset(def_->baseOffset)
{
    animState = (state << 1) | 1u;
    const ape::Vec3& zero = ape::world::kWorldZero;
    if (def->anchor != kAnchor_None && baseOffset.x == zero.x && baseOffset.y == zero.y && baseOffset.z == zero.z)
        baseOffset = g_defaultHudOffset;
    typeFlags = 0;
    if (!object)
        return;
    if (def->objectFlags & HudObjectDef::kObject_Clone)
        object = HudCloneObject(object);
    else
        object->AddRef();
    object->field_118 = this;
    object->field_114 = reinterpret_cast<void*>(uintptr_t(kObjectTag));
    animController = new anim::AnimController(object);
    animController->flags |= anim::AnimController::kFlag_AlwaysAnimate;
    if ((def->objectFlags & HudObjectDef::kObject_Lod) && object->GetType() == ape::world::kObjType_GeomInstance)
        HudSetObjectLod(object, 13);
}

// @func 0x0036A098 HudObject::~HudObject
// @func 0x0036A1C0 HudObject::~HudObject (deleting)
HudObject::~HudObject()
{
    if (animScript) {
        static_cast<ape::ApeAnimScriptInstance*>(animScript)->SetState(ape::NameHash("END"));
        entity::DetachAnimScript(animScript);
    }
    if (object) {
        if (object->field_114 == reinterpret_cast<void*>(uintptr_t(kObjectTag))) {
            object->field_114 = nullptr;
            object->field_118 = nullptr;
        }
        object->SetVisible(false, true);
        object->Release();
    }
    if (animController) {
        delete animController;
        animController = nullptr;
    }
}

// @func 0x0035BD08 HudObject::StartLifetimeScript
void HudObject::StartLifetimeScript()
{
    if (!field_10)
        return;
    // NOTE: the console also hands the animation controller to "this" (the
    // object variable's +0x24 word); the port's variable keeps 32 bits there.
    ape::ApeAnimScriptInstance* script = StartObjectScript(field_10, ObjectScriptRef(object), 0, true);
    animScript = script;
    if (!script)
        return;
    if (ape::ApeRefCounted* camera = GameCameraScriptRef()) {
        ape::ApeAnimScriptVar* var = script->FindVar(ape::NameHash("camera"));
        if (var && var->GetType() == ape::AnimScriptVarType::Object)
            static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetObject(camera);
    }
    // The element owns the script: it is not dropped when it finishes.
    script->SetRemoveWhenFinished(false);
    script->Update(1.0f / 60.0f);
    // NOTE: the console warns here when the script has no commands
    // ("hud object '%s' lifetime script '%s' has no commands").
}

// @func 0x0035BFB0 hud::StartLifetimeScripts
void StartLifetimeScripts()
{
    auto& objects = Hud().objects;
    for (uint32_t i = 0; i < objects.Count(); ++i)
        objects.Data()[i].value->StartLifetimeScript();
}

namespace {

ape::ApeGuiObject* CounterLabel(HudObject* element)
{
    if (!element || !element->def || element->def->textFieldCount == 0)
        return nullptr;
    return element->textFields[0].label;
}

void PlayCounterSound(uint32_t sound)
{
    if (audio::SoundName* name = FindHudSound(sound)) {
        PlayHudSound(name);
        audio::SoundNameRelease(name);
    }
}

} // namespace

// @func 0x00369D98 hud::StartCoinCount
void StartCoinCount(float amount, HudTextOverride& state, const uint8_t* profileIndex, const ape::Vec3& position)
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
    if (state.active)
        return;
    ResetTextOverride(state);
    state.profileIndex = profileIndex;
    state.active = true;
    if (HudObject* owner = state.owner) {
        char text[16];
        std::snprintf(text, sizeof text, "%i", int(amount));
        owner->ShowText(-1.0f, text, true, false, nullptr, kNoTint);
        if (ape::world::ApeObj* object = owner->object) {
            object->SetScale({1.0f, 1.0f, 1.0f, 0.0f}, false);
            object->SetOpacity(0xFF, false);   // opaque
            ape::Matrix34 local = object->GetLocal();
            local.xAxis = {1.0f, 0.0f, 0.0f, 0.0f};
            local.yAxis = {0.0f, 1.0f, 0.0f, 0.0f};
            local.zAxis = {0.0f, 0.0f, 1.0f, 0.0f};
            local.translation = {position.x, position.y, position.z, 0.0f};
            object->SetLocal(local);
            object->MarkDirty();
        }
    }
    state.timer = g_gameMonetaryCollectCoinCounterMovementTimeMax.Get();
    state.showDelay = g_gameMonetaryCollectCoinCounterDelayTimeMax.Get();
    const float coins = profileIndex ? float(ProfileCoinCount(*profileIndex)) : 0.0f;
    state.value = coins;
    state.target = coins + amount;
    const float countTime = g_gameMonetaryCollectCoinCounterCountUpTimeMax.Get();
    state.rate = countTime > 0.0f ? amount / countTime : 0.0f;
    // Control points of the fly-in: the start, above the start, above the
    // counter and the counter.
    const float* end = g_gameMonetaryCollectCoinCounterEndHUDOffset.Get();
    const float lift = g_gameMonetaryCollectCoinCounterMoveHUDYOffset.Get();
    state.transform.xAxis = {position.x, position.y, position.z, 0.0f};
    state.transform.translation = {end[0], end[1], end[2], 0.0f};
    state.transform.yAxis = {position.x, position.y + lift, position.z, 0.0f};
    state.transform.zAxis = {end[0], end[1] + lift, end[2], 0.0f};
}

// @func 0x0036A050 hud::ShowCoinCount
void ShowCoinCount(float amount, const uint8_t* profileIndex, const ape::Vec3& position)
{
    HudTextOverride& state = TextOverride();
    if (!state.active)
        StartCoinCount(amount, state, profileIndex, position);
}

// @func 0x00363B78 hud::UpdateTextOverride
// The coin counter's count-up: the collected coin flies to the counter
// along a curve (shrinking and fading), the counter label counts up in the
// count-up colour and scale, then goes back to normal and shows for a while.
void UpdateTextOverride(float dt, HudTextOverride& state)
{
    constexpr uint32_t kSound_CountStart = 0x281AB10Cu;   // NOTE: sound names unknown
    constexpr uint32_t kSound_CountEnd = 0x27B8586Fu;
    constexpr uint32_t kScript_CountEnd = ape::NameHash("countUpFinished");
    if (!state.active)
        return;
    HudObject* element = state.element;
    if (state.timer > 0.0f)
        state.timer = std::max(state.timer - dt, 0.0f);
    if (state.showDelay > 0.0f) {
        state.showDelay -= dt;
        if (state.showDelay < 0.0f) {
            state.showDelay = 0.0f;
            char text[16];
            std::snprintf(text, sizeof text, "%i", int(state.value));
            if (element)
                element->ShowText(0.0f, text, true);
        }
    }

    switch (state.phase) {
    case HudTextOverride::kPhase_FlyIn: {
        HudObject* owner = state.owner;
        if (owner) {
            const float duration = g_gameMonetaryCollectCoinCounterMovementTimeMax.Get();
            const float t = duration > 0.0f ? state.timer / duration : 0.0f;
            // Eased 0 -> 1 as the timer runs out.
            const float e = (std::cos(t * 3.1415927f) + 1.0f) * 0.5f;
            const float u = 1.0f - e;
            const float scale = (g_gameMonetaryCollectCoinCounterMinScale.Get() - 1.0f) * e + 1.0f;
            const float alpha = (g_gameMonetaryCollectCoinCounterMinAlpha.Get() - 1.0f) * e + 1.0f;
            const ape::Vec3* p = &state.transform.xAxis;
            const float w0 = u * u * u, w1 = 3.0f * u * u * e, w2 = 3.0f * u * e * e, w3 = e * e * e;
            if (ape::world::ApeObj* object = owner->object) {
                object->SetScale({scale, scale, scale, 0.0f}, false);
                object->SetOpacity(uint8_t(int(alpha * 255.0f)), false);   // opacity
                ape::Matrix34 local = object->GetLocal();
                local.translation.x = w0 * p[0].x + w1 * p[1].x + w2 * p[2].x + w3 * p[3].x;
                local.translation.y = w0 * p[0].y + w1 * p[1].y + w2 * p[2].y + w3 * p[3].y;
                local.translation.z = w0 * p[0].z + w1 * p[1].z + w2 * p[2].z + w3 * p[3].z;
                object->SetLocal(local);
                object->MarkDirty();
            }
        }
        if (state.timer <= 0.0f) {
            state.phase = HudTextOverride::kPhase_CountUp;
            state.timer = g_gameMonetaryCollectCoinCounterCountUpTimeMax.Get();
            if (owner)
                owner->Refresh();
            if (element) {
                // Keep the label's look, then restyle it for the count-up.
                std::fill(std::begin(state.savedColor), std::end(state.savedColor), uint8_t(0xFF));
                state.savedScale = ape::world::kWorldZero;
                if (ape::ApeGuiObject* label = CounterLabel(element)) {
                    const ape::xml::Color8 c = label->GetColor();
                    state.savedColor[0] = c.r;
                    state.savedColor[1] = c.g;
                    state.savedColor[2] = c.b;
                    state.savedColor[3] = c.a;
                    label->SetColor(g_gameMonetaryCollectCoinCounterCountUpTextColor.Get());
                    state.savedScale = label->GetScale();
                    const float* s = g_gameMonetaryCollectCoinCounterCountUpTextScale.Get();
                    const ape::Vec3& own = state.savedScale;
                    label->SetScale({own.x * s[0], own.y * s[1], own.z * s[2], 0.0f});
                }
            }
            PlayCounterSound(kSound_CountStart);
        }
        break;
    }
    case HudTextOverride::kPhase_CountUp: {
        const float coins = state.profileIndex ? float(ProfileCoinCount(*state.profileIndex)) : 0.0f;
        const float goal = std::max(state.target, coins);
        state.value = std::min(state.rate * dt + state.value, goal);
        if (element) {
            char text[16];
            std::snprintf(text, sizeof text, "%i", int(state.value));
            if (ape::ApeGuiObject* label = CounterLabel(element)) {
                label->SetText(text, false);
                label->Invalidate();
            }
        }
        if (goal <= state.value) {
            state.phase = HudTextOverride::kPhase_Show;
            state.timer = g_gameMonetaryCollectCoinCounterShowTimeMax.Get();
            if (element) {
                if (ape::ApeGuiObject* label = CounterLabel(element)) {
                    label->SetColor({state.savedColor[0], state.savedColor[1], state.savedColor[2], state.savedColor[3]});
                    label->SetScale(state.savedScale);
                }
                if (element->animScript)
                    static_cast<ape::ApeAnimScriptInstance*>(element->animScript)->SetStateAndUpdate(kScript_CountEnd);
            }
            PlayCounterSound(kSound_CountEnd);
        }
        break;
    }
    case HudTextOverride::kPhase_Show:
        if (state.timer <= 0.0f) {
            ResetTextOverride(state);
            if (state.element && !state.element->Suppressed())
                state.element->PlayIntro(false, false);
        }
        break;
    default:
        break;
    }
}

// @func 0x003655D0 hud::UpdateHud
void UpdateHud(float dt)
{
    HudManagerState& hud = Hud();
    for (HudObject* meter : hud.retiredMeters) {
        hud.objects.Remove(meter->RegisteredName());
        delete meter;
    }
    hud.retiredMeters.Clear();
    for (uint32_t i = 0; i < hud.hideList.Count(); ++i) {
        const auto& entry = hud.hideList.Data()[i];
        hud.objects.Remove(entry.key);
        delete entry.value;
    }
    hud.hideList.Clear();

    if (hud.pendingScreen && !HudFrameTimeFrozen() && !GameWorldInLoadingState()) {
        UpdateMeterB();
        hud.pendingScreen = false;
        hud.pendingScreenName = 0;
    }
    if (hud.contextName) {
        UpdateMeterA();
        hud.contextName = 0;
        hud.contextEntity = nullptr;
    }
    if (hud.powMeterName && !HudFrameTimeFrozen()) {
        UpdatePowMeter();
        hud.powMeterName = 0;
    }

    UpdateTextOverride(dt, TextOverride());
    for (uint32_t i = 0; i < hud.objects.Count(); ++i) {
        HudObject* element = hud.objects.Data()[i].value;
        if (element->animState & 1u)
            element->Update(dt);
    }
    // Elements whose object was hidden or dropped give their place up.
    for (auto& stack : hud.stacks) {
        for (uint32_t i = 0; i < stack.Count();) {
            HudObject* element = stack[i];
            const uint32_t count = stack.Count();
            if (!element->object || !ObjectVisible(element->object))
                element->LeaveStack();   // removes it from `stack`
            if (stack.Count() == count)
                ++i;
        }
    }
}

namespace {
// Elements SuspendHud leaves alone (0x00F64CE4, 0x00F64CE8, 0x00F64CFC; the
// last is the pause screen element). NOTE: names unknown.
constexpr uint32_t kSuspendExemptA = ape::NameHash("LeftButton");
constexpr uint32_t kSuspendExemptB = ape::NameHash("RightButton");
constexpr uint32_t kSuspendExemptPause = ape::NameHash("HackingWipe");
} // namespace

// @func 0x00366E20 hud::SuspendHud
void SuspendHud()
{
    HudManagerState& hud = Hud();
    hud.suspended.Clear();
    for (uint32_t i = 0; i < hud.objects.Count(); ++i) {
        HudObject* element = hud.objects.Data()[i].value;
        if (!element->object || !ObjectVisible(element->object))
            continue;
        const uint32_t name = element->RegisteredName();
        if (name == g_busyElementName || name == kSuspendExemptA || name == kSuspendExemptB ||
            name == kSuspendExemptPause)
            continue;
        element->SetActive(false);
        hud.suspended.Add(element);
    }
    hud.hudSuspended = true;
}

// @func 0x00367018 hud::ResumeHud
void ResumeHud()
{
    HudManagerState& hud = Hud();
    if (hud.suspended.Count() != 0) {
        for (int32_t priority = 0; priority < 4; ++priority) {
            for (int32_t i = int32_t(hud.suspended.Count()) - 1; i >= 0; --i) {
                HudObject* element = hud.suspended[size_t(i)];
                if ((element->def ? element->def->priority : 0) != priority)
                    continue;
                element->SetActive(true);
                element->EnterStack();
            }
        }
    }
    hud.suspended.Clear();
    hud.hudSuspended = false;
}

// @func 0x003677C4 hud::CloneElement
HudObject* CloneElement(HudObject* source, uint32_t name)
{
    if (!source || !name || !source->def)
        return nullptr;
    auto* element = new HudPlainElement(source->def);
    element->typeFlags |= kHud_Object;
    Hud().objects.Add(name, element);
    element->name = name;
    return element;
}

// @func 0x00367900 hud::CloneElementByName
HudObject* CloneElementByName(uint32_t sourceName, uint32_t name)
{
    if (!sourceName || !name)
        return nullptr;
    // NOTE: the console warns (with the source's name) when nothing was made.
    return CloneElement(Find(sourceName), name);
}

// @func 0x0035B668 hud::UnloadHud
void UnloadHud()
{
    HudManagerState& hud = Hud();
    for (uint32_t i = 0; i < hud.hideList.Count(); ++i) {
        const auto& entry = hud.hideList.Data()[i];
        hud.objects.Remove(entry.key);
        delete entry.value;
    }
    hud.hideList.Clear();
    for (uint32_t i = 0; i < hud.objects.Count(); ++i)
        delete hud.objects.Data()[i].value;
    hud.objects.Clear();
    for (uint32_t i = 0; i < hud.defs.Count(); ++i)
        delete hud.defs.Data()[i].value;
    hud.defs.Clear();
    for (auto& stack : hud.stacks)
        stack.Clear();
    hud.updateList.Clear();
    hud.meterA = nullptr;
    hud.meterB = nullptr;
    hud.powMeter = nullptr;
    hud.meters.Clear();
    hud.retiredMeters.Clear();
    for (uint32_t i = 0; i < hud.defBuffers.Count(); ++i)
        std::free(hud.defBuffers.Data()[i].value);
    hud.defBuffers.Clear();
    HudTextOverride& override = TextOverride();
    override.owner = nullptr;
    override.element = nullptr;
    ResetTextOverride(override);
}

// @func 0x0036A2FC HudObject::Update
void HudObject::Update(float dt)
{
    if (animController)
        animController->UpdateLayers(dt);
    if (!object || !object->IsVisible())
        return;
    const ape::Vec3& zero = ape::world::kWorldZero;
    const bool atOrigin = baseOffset.x == zero.x && baseOffset.y == zero.y && baseOffset.z == zero.z;
    if (atOrigin || !HudPlacementEnabled())
        return;
    ape::Matrix34 local = object->GetLocal();
    local.translation.x = zero.x + baseOffset.x + offset.x;
    local.translation.y = zero.y + baseOffset.y + offset.y;
    local.translation.z = zero.z + baseOffset.z + offset.z;
    object->SetLocal(local);
    object->MarkDirty();
}

// @func 0x0036A410 HudObject::Refresh
void HudObject::Refresh()
{
    SetActive(false);
    const float origin[3] = {ape::world::kWorldZero.x, ape::world::kWorldZero.y, ape::world::kWorldZero.z};
    SetStackOffset(origin, true);
}

// @func 0x0036A470 HudObject::SetActive
void HudObject::SetActive(bool active)
{
    if (object)
        object->SetVisible(active, true);
}

// @func 0x003632C8 HudObject::SetFieldText
void HudObject::SetFieldText(const char* text, uint32_t index)
{
    if (!text || index >= def->textFieldCount)
        return;
    if (ape::ApeGuiObject* label = textFields[index].label) {
        label->SetText(text, false);
        label->Invalidate();
    }
}

// @func 0x0036336C HudObject::FieldScale
void HudObject::FieldScale(float out[3], uint32_t index) const
{
    const ape::Vec3& unit = ape::world::kWorldUnitScale;
    out[0] = unit.x;
    out[1] = unit.y;
    out[2] = unit.z;
    if (index >= def->textFieldCount)
        return;
    if (const ape::ApeGuiObject* label = textFields[index].label) {
        const ape::Vec3& scale = label->GetScale();
        out[0] = scale.x;
        out[1] = scale.y;
        out[2] = scale.z;
    }
}

// @func 0x0036BFAC HudObject::SetFieldVisible
void HudObject::SetFieldVisible(bool visible, uint32_t index)
{
    if (index >= def->textFieldCount)
        return;
    if (ape::world::ApeObj* scene = textFields[index].sceneObject)
        scene->SetVisible(visible, true);
}

// @func 0x0036C014 HudObject::FieldText
const char* HudObject::FieldText(uint32_t index) const
{
    if (index >= def->textFieldCount || !textFields[index].label)
        return nullptr;
    return static_cast<const ape::ApeGuiLabel*>(textFields[index].label)->GetText();
}

// @func 0x0036C06C HudObject::FieldPosition
ape::Vec3 HudObject::FieldPosition(uint32_t index) const
{
    if (index < def->textFieldCount) {
        if (const ape::world::ApeObj* scene = textFields[index].sceneObject)
            return scene->GetWorld().translation;
    }
    return {0.0f, 0.0f, 0.0f, 0.0f};
}

// @func 0x0036C0E0 HudObject::RestartHold
void HudObject::RestartHold()
{
    const uint32_t state = animState >> 1;
    if (state == 3 || state == 2)
        holdTime = fadeTime < 0.0f ? defaultFade : fadeTime;
}

// @func 0x0036C124 HudObject::SetStateAnim
void HudObject::SetStateAnim(int state, uint32_t clip, bool loop)
{
    if (state == 3) {
        altIdleAnim = clip;
        stateFlags = loop ? (stateFlags | kState_Bit19) : (stateFlags & ~uint32_t(kState_Bit19));
    } else if (state == 4) {
        altOutroAnim = clip;
    }
}

// @func 0x0036A4C0 HudObject::SetScriptState
void HudObject::SetScriptState(uint32_t state)
{
    if (animScript)
        static_cast<ape::ApeAnimScriptInstance*>(animScript)->SetStateAndUpdate(state);
}

// @func 0x00367530 hud::SetFieldText
void SetFieldText(HudObject* object, const char* text, uint32_t index)
{
    if (object)
        object->SetFieldText(text, index);
}

// @func 0x003675D8 hud::SetFieldTextByName
void SetFieldTextByName(uint32_t name, const char* text, uint32_t index)
{
    if (name == 0)
        return;
    if (HudObject* object = Find(name))
        object->SetFieldText(text, index);
}

namespace {
ape::ApeGuiLabel* FirstLabel(HudObject* object)
{
    if (!object || object->def->textFieldCount == 0)
        return nullptr;
    return static_cast<ape::ApeGuiLabel*>(object->textFields[0].label);
}
} // namespace

// @func 0x003676DC hud::SetFieldAnimMode
void SetFieldAnimMode(HudObject* object, uint32_t modeName)
{
    if (ape::ApeGuiLabel* label = FirstLabel(object))
        label->animMode = uint8_t(ape::ParseGuiAnimPlayMode(modeName) & 0xF);
}

// @func 0x00367758 hud::SetFieldAnimPeriod
void SetFieldAnimPeriod(HudObject* object, float seconds)
{
    ape::ApeGuiLabel* label = FirstLabel(object);
    if (!label)
        return;
    if (seconds < 0.0f)
        seconds = 3.0f;
    // Stored as a rate.
    label->animPeriod = seconds >= 1e-5f ? 1.0f / seconds : 3.4028235e38f;
}

// @func 0x00362BEC HudObject::HideNow
void HudObject::HideNow()
{
    auto& list = Hud().hideList;
    if (*list.Find(RegisteredName()))
        return;
    list.Add(RegisteredName(), this);
}

// @func 0x00365A54 hud::SetAllEnabled
void SetAllEnabled(bool enabled, bool flag)
{
    HudManagerState& state = Hud();
    state.allEnabled = enabled;
    for (uint32_t i = 0; i < state.objects.Count(); ++i)
        state.objects.Data()[i].value->SetEnabled(enabled, flag);
    if (!state.allEnabled)
        ResetTextOverride(TextOverride());
}

HudTextOverride& TextOverride()
{
    static HudTextOverride state;
    return state;
}

// @func 0x0035B470 hud::ResetTextOverride
void ResetTextOverride(HudTextOverride& state)
{
    HudObject* element = state.element;
    const ape::Vec3& zero = ape::world::kWorldZero;
    const bool saved = state.savedScale.x != zero.x || state.savedScale.y != zero.y || state.savedScale.z != zero.z;
    if (element && saved && element->def->textFieldCount != 0) {
        if (ape::ApeGuiObject* label = element->textFields[0].label) {
            label->SetColor({state.savedColor[0], state.savedColor[1], state.savedColor[2], state.savedColor[3]});
            label->SetScale(state.savedScale);
        }
    }
    // Everything but the two element pointers is cleared.
    HudObject* owner = state.owner;
    state = HudTextOverride{};
    state.owner = owner;
    state.element = element;
    for (uint8_t& c : state.savedColor)
        c = 0xFF;   // engine colour table entry 0 (0x01164CA0): opaque white
    state.savedScale = zero;
    if (state.owner)
        state.owner->Refresh();
}

// @func 0x0035B3BC hud::RefreshElement
void RefreshElement(HudObject* object)
{
    if (object)
        object->Refresh();
}

// @func 0x0035B404 hud::SetFieldScale
void SetFieldScale(HudObject* object, const ape::Vec3& scale, uint32_t index)
{
    if (index >= object->def->textFieldCount)
        return;
    if (ape::ApeGuiObject* label = object->textFields[index].label)
        label->SetScale(scale);
}

// @func 0x0035C070 hud::BeginFrameAll
void BeginFrameAll()
{
    HudManagerState& state = Hud();
    for (uint32_t i = 0; i < state.objects.Count(); ++i)
        state.objects.Data()[i].value->BeginFrame();
}

// @func 0x0035C028 hud::DetachAnimScripts
void DetachAnimScripts()
{
    HudManagerState& state = Hud();
    for (uint32_t i = 0; i < state.objects.Count(); ++i)
        state.objects.Data()[i].value->animScript = nullptr;
}

const uint32_t kHudStateNames[5] = {
    ape::NameHash("NONE"),
    ape::NameHash("Intro"),
    ape::NameHash("OnUpdate"),
    ape::NameHash("Idle"),
    ape::NameHash("Outro"),
};

ape::Vec3 g_defaultHudOffset{};

// @func 0x004A5D40 HudClipDone
bool HudClipDone(anim::AnimController* controller, bool countLoops)
{
    anim::AnimLayer* layer = controller ? controller->FindLayer(0) : nullptr;
    return layer ? layer->IsDone(countLoops) : true;
}

// @func 0x004A5C90 PlayHudClip
bool PlayHudClip(anim::AnimController* controller, uint32_t clip, float speed, bool loop)
{
    if (!controller)
        return false;
    void* found = anim::FindAnimClip(clip);
    if (!found)
        return false;
    controller->Play(static_cast<anim::HkaAnimationBinding*>(found), speed, 0.0f, 0.0f, loop, 0);
    return true;
}

// @func 0x004A5DA8 SetHudClipTime
void SetHudClipTime(anim::AnimController* controller, float time, bool normalized)
{
    anim::AnimLayer* layer = controller ? controller->FindLayer(0) : nullptr;
    if (!layer || !layer->control)
        return;
    if (normalized) {
        const float length = layer->Duration();
        time = length > 1e-5f ? length * time : 1.0f;
    }
    layer->control->localTime = time;
}

namespace {

// Moves the default layer's main control to `t` of its length.
void SetClipProgress(anim::AnimController* controller, float t)
{
    SetHudClipTime(controller, t, true);
}

// Shows the text field objects and starts their script `which` (intro or outro).
void StartFieldScripts(HudObject* object, bool intro)
{
    const HudObjectDef* def = object->def;
    for (uint32_t i = 0; i < def->textFieldCount; ++i) {
        HudTextField& field = object->textFields[i];
        if (!field.object)
            continue;
        field.object->SetVisible(field.field_08 != 0);
        const HudObjectDef::TextFieldDef& info = def->textFieldDefs[i];
        const uint32_t script = intro ? info.introScript : info.outroScript;
        if (script) {
            ape::StopGuiScripts("", field.object);
            ape::PlayGuiScript(script, field.object, true, false);
        }
    }
}

} // namespace

// @func 0x00362D28 HudObject::PlayState
void HudObject::PlayState(int state, bool loop)
{
    // Turning round mid-animation starts the new clip where the old one stood.
    float progress = 0.0f;
    if ((stateFlags & kState_AnimOk) && animController &&
        ((state == 1 && (stateFlags & kState_Bit27)) || (state == 4 && (stateFlags & kState_Leaving)))) {
        anim::AnimLayer* layer = animController->FindLayer(0);
        if (layer && !(layer->flags & anim::AnimLayer::kFlag_Looping)) {
            const float time = layer->LocalTime();
            const float length = layer->Duration();
            if (length > 0.0f)
                progress = 1.0f - time / length;
        }
    }
    if (state == 4)
        LeaveStack();
    uint32_t clip = stateAnims[state];
    if (state == 3 && altIdleAnim)
        clip = altIdleAnim;
    else if (state == 4 && altOutroAnim)
        clip = altOutroAnim;
    const bool played = PlayHudClip(animController, clip, animSpeed, loop);
    stateFlags = played ? (stateFlags | kState_AnimOk) : (stateFlags & ~kState_AnimOk);
    if (played && progress != 0.0f)
        SetClipProgress(animController, progress);
    if (animScript) {
        const bool ok = static_cast<ape::ApeAnimScriptInstance*>(animScript)->SetStateAndUpdate(kHudStateNames[state]);
        stateFlags = ok ? (stateFlags | kState_ScriptOk) : (stateFlags & ~kState_ScriptOk);
    }
}

// @func 0x003636EC HudObject::BeginShow
void HudObject::BeginShow()
{
    stateFlags |= kState_Shown;
    animState = (animState & 1u) | (1u << 1);
    if (object)
        object->SetVisible(true, true);
    PlayState(int(animState >> 1), false);
    StartFieldScripts(this, true);
}

// @func 0x00363890 HudObject::ShowTimed
void HudObject::ShowTimed(float fade, const char* newText, bool flag, HudObject* linkedTo, const uint8_t* color)
{
    if ((stateFlags & kState_Suppressed) || !(stateFlags & kState_Shown))
        return;
    if (newText)
        textScript = nullptr;
    if (flag)
        stateFlags |= kState_OutroA;
    for (int i = 0; i < 4; ++i)
        textColor[i] = color ? color[i] : 0;
    fadeTime = fade;
    const uint32_t state = animState >> 1;
    if (state == 3 || state == 2) {
        holdTime = fade < 0.0f ? defaultFade : fade;
        animState = (animState & 1u) | (2u << 1);
        PlayState(2, false);
    } else if (state == 0 || state == 4) {
        linked = linkedTo;
        if (!linkedTo || !linkedTo->object || !linkedTo->object->IsVisible())
            BeginShow();
    }
    if (newText && def->textFieldCount != 0) {
        if (ape::ApeGuiObject* label = textFields[0].label) {
            label->SetText(newText, false);
            label->Invalidate();
        }
    }
}

// @func 0x00363A3C HudObject::ShowText
void HudObject::ShowText(float fade, const char* newText, bool timed, bool flag, HudObject* linkedTo,
                         const uint8_t* color)
{
    if (stateFlags & kState_Suppressed)
        return;
    stateFlags |= kState_Shown;
    if (timed) {
        ShowTimed(fade, newText, flag, linkedTo, color);
    } else if (!(stateFlags & kState_Bit27) && (animState >> 1) != 4) {
        stateFlags = (stateFlags & ~kState_Leaving) | kState_Bit27;
        if (newText && newText[0]) {
            textScript = nullptr;
            std::strncpy(text, newText, sizeof text - 1);
            text[sizeof text - 1] = '\0';
        }
    }
    EnterStack();
}

// @func 0x003671B0 hud::ShowBusyElement
void ShowBusyElement()
{
    // NOTE: the console does not check that the element exists.
    HudObject* object = Find(g_busyElementName);
    if (!object)
        return;
    object->stateFlags |= HudObject::kState_Shown | HudObject::kState_Bit18;
    object->SetActive(true);
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};
    object->ShowTimed(-1.0f, nullptr, false, nullptr, kNoTint);
}

// @func 0x00367290 hud::HideBusyElement
void HideBusyElement()
{
    HudObject* object = Find(g_busyElementName);
    if (!object)
        return;
    object->PlayIntro(false, false);
    object->stateFlags &= ~HudObject::kState_Shown;
    object->SetActive(false);
}

// @func 0x003679C8 hud::ReshowText
void ReshowText(float fade, HudObject* object, const char* text, bool timed)
{
    if (!object || (object->stateFlags & HudObject::kState_Suppressed))
        return;
    object->Refresh();
    object->ShowText(fade, text, timed);
}

void TakeBackScriptTexts(const void* script)
{
    if (!script)
        return;
    auto& objects = Hud().objects;
    for (uint32_t i = 0; i < objects.Count(); ++i) {
        HudObject* object = objects.Data()[i].value;
        if (!object || object->textScript != script)
            continue;
        object->textScript = nullptr;
        const float time = object->fadeTime < 0.0f ? object->defaultFade : object->fadeTime;
        if (time <= 0.0f)
            object->Show(true, false, false);   // like the exit states of the hint scripts
    }
}

// @func 0x0036341C HudObject::EnterStack
void HudObject::EnterStack()
{
    if (!def || def->anchor == kAnchor_None)
        return;
    ape::ApeTArray<HudObject*>& stack = Hud().stacks[def->anchor];
    for (HudObject* other : stack) {
        if (other == this)
            return;
    }
    // Lower priorities stack first.
    uint32_t at = 0;
    while (at < stack.Count() && def->priority >= (stack[at]->def ? stack[at]->def->priority : 0))
        ++at;
    if (at == stack.Count()) {
        stack.PushBack(this);
        float offsetHere[3];
        StackOffset(offsetHere);
        SetStackOffset(offsetHere, true);
        return;
    }
    stack.PushBack(stack[stack.Count() - 1]);
    for (uint32_t j = stack.Count() - 1; j > at; --j)
        stack[j] = stack[j - 1];
    stack[at] = this;
    // The new element jumps into place; the ones after it slide.
    for (uint32_t j = at; j < stack.Count(); ++j) {
        float offsetHere[3];
        stack[j]->StackOffset(offsetHere);
        stack[j]->SetStackOffset(offsetHere, j == at);
    }
}

// @func 0x00362F1C HudObject::PlayIntro
void HudObject::PlayIntro(bool a, bool b)
{
    // NOTE: despite the name this answers a show request of Show() (which
    // calls it with intro set); kept from the earlier port.
    if ((stateFlags & kState_Suppressed) || !(stateFlags & kState_Shown))
        return;
    const uint32_t state = animState >> 1;
    if (state == 4 || state == 0) {
        if ((!(stateFlags & kState_OutroA) && !a) || state != 0) {
            if (((stateFlags & kState_OutroB) || b) && state == 0 && !*Hud().hideList.Find(RegisteredName()))
                Hud().hideList.Add(RegisteredName(), this);
        } else {
            Refresh();
        }
    } else {
        stateFlags = (stateFlags & ~(kState_OutroB | kState_OutroA)) | (b ? kState_OutroB : 0u) |
                     (a ? kState_OutroA : 0u);
        fadeTime = -1.0f;
        animState = (animState & 1u) | (4u << 1);
        PlayState(4, false);
        if (object)
            object->SetVisible(true, true);
        StartFieldScripts(this, false);
    }
    linked = nullptr;
}

// @func 0x00362B40 HudObject::PlayOutro
void HudObject::PlayOutro(bool a, bool b)
{
    if (Suppressed() || !(stateFlags & kState_Shown) || (stateFlags & kState_Leaving))
        return;
    const uint32_t state = animState >> 1;
    if (state == 0 || state == 4) {
        // Idle (or looping): only an idle element with a reason to leave goes.
        const bool reason = (stateFlags & kState_OutroA) || a || (stateFlags & kState_OutroB) || b;
        if (reason && state == 0) {
            text[0] = '\0';
            stateFlags = (stateFlags & ~kState_Bit27) | kState_Leaving;
        }
    } else {
        // Busy: remember the request and leave when the animation allows.
        text[0] = '\0';
        stateFlags &= ~(kState_Bit27 | kState_OutroB | kState_OutroA);
        if (b)
            stateFlags |= kState_OutroB;
        if (a)
            stateFlags |= kState_OutroA;
        stateFlags |= kState_Leaving;
    }
}

// @func 0x0036325C HudObject::Show
void HudObject::Show(bool a, bool intro, bool b)
{
    if (Suppressed())
        return;
    if (intro)
        PlayIntro(a, b);
    else
        PlayOutro(a, b);
}

// @func 0x003626E8 HudObject::SetStackOffset
void HudObject::SetStackOffset(const float target[3], bool immediate)
{
    if (!immediate) {
        // Slide there over half a second.
        offsetTween.target = &offset;
        offsetTween.elapsed = 0.0f;
        offsetTween.SetDuration(0.5f);
        offsetTween.from = offset;
        offsetTween.to = {target[0], target[1], target[2], offsetTween.to.pad};
        return;
    }
    const bool moved = std::fabs(offset.x - target[0]) >= 1e-5f || std::fabs(offset.y - target[1]) >= 1e-5f ||
                       std::fabs(offset.z - target[2]) >= 1e-5f;
    if (moved) {
        ape::Matrix34 local = object->GetLocal();
        local.translation.x = target[0];
        local.translation.y = target[1];
        local.translation.z = target[2];
        object->SetLocal(local);
        object->MarkDirty();
    }
    offset.x = target[0];
    offset.y = target[1];
    offset.z = target[2];
    offsetTween.Clear();
}

// @func 0x00362830 hud::AnchorMirror
void AnchorMirror(float out[3], int32_t anchor, const float in[3])
{
    out[0] = in[0];
    out[1] = in[1];
    out[2] = in[2];
    switch (anchor) {
    case kAnchor_TopLeft:
        out[1] = -out[1];
        break;
    case kAnchor_TopRight:
        out[0] = -out[0];
        out[1] = -out[1];
        break;
    case kAnchor_BottomRight:
        out[0] = -out[0];
        break;
    default:
        break;
    }
}

// @func 0x003628B4 HudObject::StackOffset
void HudObject::StackOffset(float out[3]) const
{
    float sum[3] = {0.0f, 0.0f, 0.0f};
    int32_t anchor = kAnchor_None;
    if (def && def->anchor != kAnchor_None) {
        anchor = def->anchor;
        for (HudObject* other : Hud().stacks[anchor]) {
            if (other == this)
                break;
            if (other->def) {
                sum[0] += other->def->offset[0];
                sum[1] += other->def->offset[1];
                sum[2] += other->def->offset[2];
            }
        }
    }
    AnchorMirror(out, anchor, sum);
}

// @func 0x003629D8 HudObject::LeaveStack
void HudObject::LeaveStack()
{
    if (!def || def->anchor == kAnchor_None)
        return;
    ape::ApeTArray<HudObject*>& stack = Hud().stacks[def->anchor];
    for (uint32_t i = 0; i < stack.Count(); ++i) {
        if (stack[i] != this)
            continue;
        // Keep the order: shift the rest down, then move each of them up.
        for (uint32_t j = i; j + 1 < stack.Count(); ++j)
            stack[j] = stack[j + 1];
        stack.PopBack();
        for (uint32_t j = i; j < stack.Count(); ++j) {
            float offset[3];
            stack[j]->StackOffset(offset);
            stack[j]->SetStackOffset(offset, false);
        }
        return;
    }
}

// @func 0x003568E0 hud::Find
HudObject* Find(uint32_t name) { return FindTyped(name, kHud_Object); }
// @func 0x00365E30 hud::FindScreen
HudObject* FindScreen(uint32_t name) { return FindTyped(name, kHud_Screen); }
// @func 0x00368FA0 hud::FindTracker
HudObject* FindTracker(uint32_t name) { return FindTyped(name, kHud_Tracker); }
// @func 0x00365EAC hud::FindFailPrompt
HudObject* FindFailPrompt(uint32_t name) { return FindTyped(name, kHud_FailPrompt); }
// @func 0x00365BA4 hud::FindWheel
HudObject* FindWheel(uint32_t name) { return FindTyped(name, kHud_Wheel); }
// @func 0x00368E2C hud::FindSelectionMenu
HudObject* FindSelectionMenu(uint32_t name) { return FindTyped(name, kHud_SelectionMenu); }
// @func 0x00368EA8 hud::FindEpisodeMenu
HudObject* FindEpisodeMenu(uint32_t name) { return FindTyped(name, kHud_EpisodeMenu); }
// @func 0x00368F24 hud::FindJobList
HudObject* FindJobList(uint32_t name) { return FindTyped(name, kHud_JobList); }
// @func 0x00368DB0 hud::FindSubtitle
HudObject* FindSubtitle(uint32_t name) { return FindTyped(name, kHud_Subtitle); }
// @func 0x00368A48 hud::FindRadar
HudObject* FindRadar(uint32_t name) { return FindTyped(name, kHud_Radar); }
// @func 0x0035B908 hud::FindMap
HudObject* FindMap(uint32_t name) { return FindTyped(name, kHud_Map); }
// @func 0x00365B28 hud::FindPrompt
HudObject* FindPrompt(uint32_t name) { return FindTyped(name, kHud_Prompt); }

// @func 0x00365C24 hud::FindActiveMenu
HudObject* FindActiveMenu()
{
    HudManagerState& state = Hud();
    if (state.activeMenuName != 0)
        if (HudObject* object = FindTyped(state.activeMenuName, kHud_Menu))
            return object;
    return FindTyped(state.fallbackMenuName, kHud_Menu);
}

// @func 0x00367518 hud::SetSuppressed
void SetSuppressed(HudObject* object, bool suppressed)
{
    if (!object)
        return;
    object->stateFlags = suppressed ? (object->stateFlags | HudObject::kState_Suppressed)
                                    : (object->stateFlags & ~HudObject::kState_Suppressed);
}

// @func 0x0036735C hud::ShowTextByName
void ShowTextByName(float fade, uint32_t name, const char* text, bool timed, bool flag, HudObject* linked,
                    const uint8_t* color)
{
    if (HudObject* object = Find(name))
        object->ShowText(fade, text, timed, flag, linked, color);
}

namespace {
void ShowTyped(uint32_t name, uint32_t type, bool a, bool intro, bool b)
{
    if (HudObject* object = FindTyped(name, type))
        object->Show(a, intro, b);
}
} // namespace

// @func 0x0036742C hud::ShowByName
void ShowByName(uint32_t name, bool a, bool intro, bool b)
{
    ShowTyped(name, kHud_Object, a, intro, b);
}

// @func 0x00367B28 hud::ShowSubtitleByName
void ShowSubtitleByName(uint32_t name, bool a, bool intro, bool b)
{
    ShowTyped(name, kHud_Subtitle, a, intro, b);
}

// @func 0x00367134 hud::CountElementsAtAnchor
int CountElementsAtAnchor(int32_t anchor)
{
    int count = 0;
    for (auto& stack : Hud().stacks)
        for (HudObject* object : stack)
            if (object->def->anchor == anchor)
                ++count;
    return count;
}

// @func 0x00369D00 hud::SetContext
void SetContext(entity::Entity* owner, uint32_t name)
{
    Hud().contextName = name;
    Hud().contextEntity = owner;
}

// @func 0x00369D14 hud::SetContextByString
void SetContextByString(entity::Entity* owner, const char* name)
{
    Hud().contextName = ape::HashNameNoCase(name);
    Hud().contextEntity = owner;
}

// @func 0x0036960C hud::RequestScreen
void RequestScreen(bool skip, const char* name)
{
    if (skip)
        return;
    Hud().pendingScreenName = ape::HashNameNoCase(name);
    Hud().pendingScreen = true;
}

// @func 0x00369CAC hud::SetPowMeterPrefix
void SetPowMeterPrefix(const char* prefix)
{
    char name[0x60];
    std::snprintf(name, sizeof(name), "%sPOW", prefix);
    Hud().powMeterName = ape::HashNameNoCase(name);
}

// @func 0x00369D58 hud::SnapMeterA
void SnapMeterA()
{
    if (HudObject* meter = Hud().meterA)
        meter->meterHoldTimer = meter->meterHoldTime;
}

// @func 0x00369658 hud::SnapMeterB
void SnapMeterB()
{
    if (HudObject* meter = Hud().meterB)
        meter->meterHoldTimer = meter->meterHoldTime;
}

namespace {
void SetVisibleMeterState(HudObject* meter, uint32_t state)
{
    if (meter && meter->object && meter->object->IsVisible() && meter->animScript)
        static_cast<ape::ApeAnimScriptInstance*>(meter->animScript)->SetStateAndUpdate(state);
}
} // namespace

// @func 0x003697E0 hud::SetMeterBState
void SetMeterBState(bool on)
{
    SetVisibleMeterState(Hud().meterB, on ? ape::NameHash("OnSneak") : ape::NameHash("offSneak"));  // NOTE: state names unknown
}

// @func 0x00369874 hud::SetMeterBVariant
void SetMeterBVariant(bool on)
{
    HudObject* meter = Hud().meterB;
    if (!meter)
        return;
    meter->meterFlagsC0 = uint8_t((meter->meterFlagsC0 & ~0x20u) | (on ? 0x20u : 0u));
    SetVisibleMeterState(meter, on ? ape::NameHash("onAlert") : 0x009BD94Du);  // NOTE: state names unknown
}

// @func 0x00369BC8 hud::SnapMeterOf
void SnapMeterOf(const entity::Entity* owner)
{
    for (HudObject* meter : Hud().meters) {
        if (meter->meterOwner == owner) {
            meter->meterHoldTimer = meter->meterHoldTime;
            return;
        }
    }
}

// @func 0x00369500 hud::ResetUpdateFlags
void ResetUpdateFlags()
{
    auto& list = Hud().updateList;
    for (uint32_t i = 0; i < list.Count(); ++i) {
        HudObject* object = list.Data()[i].value;
        object->updateFlags &= 0x7FFFFFFFu;
        object->Refresh();
    }
}

// @func 0x003695A0 hud::AnyUpdatingElementVisible
bool AnyUpdatingElementVisible()
{
    auto& list = Hud().updateList;
    for (uint32_t i = 0; i < list.Count(); ++i) {
        HudObject* object = list.Data()[i].value;
        if (object->object && ObjectVisible(object->object))
            return true;
    }
    return false;
}

// -- per-frame update of the HUD ------------------------------------------------

namespace {

// Elements of the game screens and menus that the frame updates besides
// the update list (console globals 0x00F64CF0..0x00F64D4C). NOTE: their
// names are unknown; see sly/game/SlyGameStates.h.
constexpr uint32_t kElem_SwitchScreen = ape::NameHash("DeathWipe");  // 0x00F64CF0
constexpr uint32_t kElem_PlainLoadingScreen = ape::NameHash("LevelWipe");  // 0x00F64CF4
constexpr uint32_t kElem_CutsceneScreen = ape::NameHash("RestartWipe");  // 0x00F64CF8
constexpr uint32_t kElem_PauseScreen = ape::NameHash("HackingWipe");  // 0x00F64CFC
constexpr uint32_t kElem_LoadingScreen = ape::NameHash("HackingLevelWipe");  // 0x00F64D00
constexpr uint32_t kElem_FailPrompt = ape::NameHash("JobFailScreen");  // 0x00F64D04
constexpr uint32_t kElem_Wheels[4] = {ape::NameHash("WheelMenu_Costume"), ape::NameHash("WheelMenu_Murray"), ape::NameHash("WheelMenu_Bentley"), ape::NameHash("WheelMenu_Carmelita")};  // 0x00F64D2C..
constexpr uint32_t kElem_QuickMenu = ape::NameHash("MapMenu");  // 0x00F64D48
constexpr uint32_t kElem_Prompt = ape::NameHash("HudPrompt_Menu");  // 0x00F64D4C
constexpr uint32_t kElem_SuspendExemptA = ape::NameHash("LeftButton");  // 0x00F64CE4
constexpr uint32_t kElem_SuspendExemptB = ape::NameHash("RightButton");  // 0x00F64CE8

// Updates an element and adds its animation controller to `controllers`.
void UpdateAndCollect(HudObject* element, float dt, ape::ApeTArray<anim::AnimController*>& controllers)
{
    if (!element)
        return;
    element->Update(dt);
    if (element->animController)
        controllers.PushBack(element->animController);
}

// The end of the frame for an element: its object takes its new world
// transform and its animation controller builds and applies the pose.
void FinishElement(HudObject* element, float dt)
{
    if (!element)
        return;
    if (element->object)
        element->object->UpdateWorld(false, false);
    if (anim::AnimController* controller = element->animController) {
        controller->BuildPose(dt);
        controller->ApplyPose();
    }
}

} // namespace

// Out-of-line lookups of the screen and menu elements above.
// @func 0x007721D8 hud::SwitchScreenElement
HudObject* SwitchScreenElement() { return FindTyped(kElem_SwitchScreen, kHud_Screen); }
// @func 0x00772258 hud::PlainLoadingScreenElement
HudObject* PlainLoadingScreenElement() { return FindTyped(kElem_PlainLoadingScreen, kHud_Screen); }
// @func 0x007722D8 hud::PauseScreenElement
HudObject* PauseScreenElement() { return FindTyped(kElem_PauseScreen, kHud_Screen); }
// @func 0x00772358 hud::LoadingScreenElement
HudObject* LoadingScreenElement() { return FindTyped(kElem_LoadingScreen, kHud_Screen); }
// @func 0x007723D8 hud::CutsceneScreenElement
HudObject* CutsceneScreenElement() { return FindTyped(kElem_CutsceneScreen, kHud_Screen); }
// @func 0x00772458 hud::FailPromptElement
HudObject* FailPromptElement() { return FindTyped(kElem_FailPrompt, kHud_FailPrompt); }
// @func 0x007724D8 hud::SlyWheelElement
HudObject* SlyWheelElement() { return FindTyped(kElem_Wheels[0], kHud_Wheel); }
// @func 0x00772558 hud::MurrayWheelElement
HudObject* MurrayWheelElement() { return FindTyped(kElem_Wheels[1], kHud_Wheel); }
// @func 0x007725D8 hud::BentleyWheelElement
HudObject* BentleyWheelElement() { return FindTyped(kElem_Wheels[2], kHud_Wheel); }
// @func 0x00772658 hud::OtherWheelElement
HudObject* OtherWheelElement() { return FindTyped(kElem_Wheels[3], kHud_Wheel); }
// @func 0x007726D8 hud::QuickMenuElement
HudObject* QuickMenuElement() { return FindTyped(kElem_QuickMenu, kHud_Map); }
// @func 0x00772758 hud::PromptElement
HudObject* PromptElement() { return FindTyped(kElem_Prompt, kHud_Prompt); }

// The menu element and the elements showing its "back" and "select"
// prompts (named by its definition).
// @func 0x00365CF4 hud::UpdateMenuElement
void UpdateMenuElement(HudObject* menu, float dt)
{
    menu->Update(dt);
    const HudObjectDef::MenuDef& def = menu->def->menu;
    if (HudObject* back = Find(def.backButton))
        back->Update(dt);
    if (HudObject* select = Find(def.selectButton))
        select->Update(dt);
}

// @func 0x00365F28 hud::BeginFrame
void BeginFrame(float dt)
{
    ape::ApeTArray<anim::AnimController*> controllers(0x20);
    auto& list = Hud().updateList;
    for (uint32_t i = 0; i < list.Count(); ++i)
        UpdateAndCollect(list.Data()[i].value, dt, controllers);

    UpdateAndCollect(SwitchScreenElement(), dt, controllers);
    UpdateAndCollect(PlainLoadingScreenElement(), dt, controllers);
    UpdateAndCollect(PauseScreenElement(), dt, controllers);
    UpdateAndCollect(LoadingScreenElement(), dt, controllers);
    UpdateAndCollect(CutsceneScreenElement(), dt, controllers);
    if (HudObject* failPrompt = FailPromptElement()) {
        failPrompt->Update(dt);
        // NOTE: the console then collects the cutscene screen's controller
        // again instead of the fail prompt's.
        HudObject* cutscene = CutsceneScreenElement();
        if (cutscene && cutscene->animController)
            controllers.PushBack(cutscene->animController);
    }
    if (HudObject* menu = FindActiveMenu()) {
        UpdateMenuElement(menu, dt);
        if (menu->animController)
            controllers.PushBack(menu->animController);
    }
    UpdateAndCollect(SlyWheelElement(), dt, controllers);
    UpdateAndCollect(MurrayWheelElement(), dt, controllers);
    UpdateAndCollect(BentleyWheelElement(), dt, controllers);
    UpdateAndCollect(OtherWheelElement(), dt, controllers);
    UpdateAndCollect(QuickMenuElement(), dt, controllers);
    UpdateAndCollect(PromptElement(), dt, controllers);
    UpdateAndCollect(Find(kElem_SuspendExemptA), dt, controllers);
    UpdateAndCollect(Find(kElem_SuspendExemptB), dt, controllers);
    UpdateAndCollect(Find(g_busyElementName), dt, controllers);

    anim::AnimFrameHook();
    anim::BuildPendingPoses(dt, controllers);
    anim::FinishPendingPoses(controllers);
}

// @func 0x00366710 hud::EndFrame
void EndFrame(float dt)
{
    auto& list = Hud().updateList;
    for (uint32_t i = 0; i < list.Count(); ++i)
        FinishElement(list.Data()[i].value, dt);
    FinishElement(SwitchScreenElement(), dt);
    FinishElement(PlainLoadingScreenElement(), dt);
    FinishElement(CutsceneScreenElement(), dt);
    FinishElement(PauseScreenElement(), dt);
    FinishElement(LoadingScreenElement(), dt);
    FinishElement(FailPromptElement(), dt);
    FinishElement(PromptElement(), dt);
}

} // namespace hud
} // namespace sly
