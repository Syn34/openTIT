// openTIT - HUD element of type 0x8000, see HudType8000.h.
#include "sly/game/hud/HudType8000.h"

#include "sly/game/hud/HudHooks.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/core/ApeString.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSceneSetup.h"
#include "ape/math/ApeMath.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "sly/entity/Entity.h"
#include "sly/game/SlyGame.h"
#include "sly/tuning/HudTuning.h"

#include <cmath>
#include <cstdio>

namespace sly {
namespace hud {

namespace {
uint32_t AnimStateOf(uint32_t animState) { return animState >> 1; }
uint32_t WithAnimState(uint32_t animState, uint32_t state) { return (animState & 1u) | (state << 1); }
uint32_t SetBit(uint32_t word, uint32_t bit, bool on) { return on ? (word | bit) : (word & ~bit); }

uint32_t ClipName(const char* prefix, const char* suffix)
{
    char clip[0x60];
    std::snprintf(clip, sizeof clip, "%s_%s", prefix, suffix);
    return ape::HashNameNoCase(clip);
}

// The geometry instance named `name` (hidden: the radar shows copies).
ape::world::ApeObj* FindBlipTemplate(uint32_t name)
{
    if (name == 0)
        return nullptr;
    ape::world::ApeObj* found = ape::world::FindInstance(name, 0);
    if (!found || found->GetType() != ape::world::kObjType_GeomInstance)
        return nullptr;
    found->SetVisible(false, true);
    return found;
}

// A copy of a blip template (clone flags `flags`), lit and renamed.
ape::world::ApeObj* MakeBlip(ape::world::ApeObj* source, uint32_t flags, const char* name)
{
    ape::world::ApeObj* blip = source->Clone(flags);
    if (!blip)
        return nullptr;
    ape::world::AddToDynamicObjects(blip, true);
    blip->SetName(name, true);
    return blip;
}

void MakeBlips(uint32_t templateName, ape::world::ApeObj** out, int count, const char* format, uint32_t flags,
               bool lod)
{
    ape::world::ApeObj* source = FindBlipTemplate(templateName);
    if (!source)
        return;
    for (int i = 0; i < count; ++i) {
        char name[0x40];
        std::snprintf(name, sizeof name, format, i + 1);
        out[i] = MakeBlip(source, flags, name);
        if (lod && out[i])
            HudSetObjectLod(out[i], 13);
    }
}

} // namespace

// @func 0x00357DC4 HudType8000::HudType8000
HudType8000::HudType8000(HudObjectDef* def_) : HudObject(0, def_)
{
    const HudObjectDef::RadarDef& info = def->radar;
    const bool persistent = (info.flags & 1) != 0;
    stateWord = (stateWord & 0x0007FFFFu) | (persistent ? (kF_Persistent | kF_Shown) : 0u);
    defaultFade8000 = info.defaultFade;
    fadeTime8000 = -1.0f;
    holdTime8000 = 0.0f;
    linked8000 = nullptr;
    background = nullptr;
    part188 = nullptr;
    part18C = nullptr;
    typeFlags |= kHud_Type8000;
    for (uint32_t& clip : clips)
        clip = 0;
    const char* prefix = def->animPrefix[0] ? def->animPrefix : def->defName;
    if (prefix[0]) {
        clips[1] = ClipName(prefix, "Intro");
        clips[2] = ClipName(prefix, "OnUpdate");
        clips[3] = ClipName(prefix, "Idle");
        clips[4] = ClipName(prefix, "Outro");
        alertClips[0] = ClipName(prefix, "AlertIntro");
        alertClips[1] = ClipName(prefix, "AlertOutro");
    }
    MakeBlips(info.playerBlip, markers, 9, "RadarBlipPlayer_%02d", 7, false);
    if (info.background) {
        ape::world::ApeObj* found = ape::world::FindInstance(info.background, 0);
        if (found && found->GetType() == ape::world::kObjType_GeomInstance)
            background = found;
    }
    MakeBlips(info.enemyBlip, rowA, 12, "RadarBlipEnemy_%02d", 7, false);
    MakeBlips(info.goalBlip, rowB, 12, "RadarBlipGoal_%02d", 7, false);
    MakeBlips(info.goalEdgeBlip, rowC, 12, "RadarBlipGoalEdge_%02d", 7, false);
    if (ape::world::ApeObj* source = FindBlipTemplate(info.hideoutBlip))
        part188 = MakeBlip(source, 7, "RadarBlipHideout");
    if (ape::world::ApeObj* source = FindBlipTemplate(info.followBlip))
        part18C = MakeBlip(source, 7, "RadarBlipFollow");
    MakeBlips(info.bottleBlip, slots, 32, "RadarBlipBottle_%02d", 5, true);
    part210 = nullptr;
    if (ape::world::ApeObj* source = FindBlipTemplate(info.safeBlip)) {
        part210 = MakeBlip(source, 5, "RadarBlipSafe_01");
        if (part210)
            HudSetObjectLod(part210, 13);
    }
}

// @func 0x00381AA8 HudType8000::~HudType8000
// @func 0x00381DF8 HudType8000::~HudType8000 (deleting)
HudType8000::~HudType8000()
{
    HudType8000::SetActive(false);
    auto release = [](ape::world::ApeObj*& part) {
        if (part)
            part->Release();
    };
    for (ape::world::ApeObj*& part : markers)
        release(part);
    for (int i = 0; i < 12; ++i) {
        release(rowA[i]);
        release(rowB[i]);
        release(rowC[i]);
    }
    release(part188);
    part188 = nullptr;
    release(part18C);
    part18C = nullptr;
    for (ape::world::ApeObj*& part : slots)
        release(part);
    release(part210);
    part210 = nullptr;
}

// @func 0x003686D0 HudType8000::PlayState8000
void HudType8000::PlayState8000(int state, bool loop)
{
    stateWord = SetBit(stateWord, kF_AnimOk, PlayHudClip(animController, clips[state], 1.0f, loop));
    if (animScript) {
        auto* script = static_cast<ape::ApeAnimScriptInstance*>(animScript);
        stateWord = SetBit(stateWord, kF_ScriptOk, script->SetStateAndUpdate(kHudStateNames[state]));
    }
}

// @func 0x00368770 HudType8000::BeginShow8000
void HudType8000::BeginShow8000()
{
    stateWord |= kF_Shown;
    animState = WithAnimState(animState, 1);
    if (object)
        object->SetVisible(true, true);
    PlayState8000(int(AnimStateOf(animState)), false);
}

// @func 0x00368870 HudType8000::ShowTimed8000
void HudType8000::ShowTimed8000(float fade, bool flag, HudObject* linkedTo)
{
    if (Blocked() || !(stateWord & kF_Shown))
        return;
    if (flag)
        stateWord |= kF_LeaveA;
    const uint32_t state = AnimStateOf(animState);
    fadeTime8000 = fade;
    if (state == 3 || state == 2) {
        // Already up: restart the update animation and the hold time.
        holdTime8000 = fade < 0.0f ? defaultFade8000 : fade;
        animState = WithAnimState(animState, 2);
        PlayState8000(2, false);
    } else if (state == 0 || state == 4) {
        linked8000 = linkedTo;
        if (!linkedTo || !linkedTo->object || !linkedTo->object->IsVisible())
            BeginShow8000();
    }
}

// @func 0x003689D8 HudType8000::ShowElement
void HudType8000::ShowElement(HudType8000* element)
{
    if (!element || element->Blocked())
        return;
    element->stateWord |= kF_Shown;
    element->ShowTimed8000(-1.0f, false, nullptr);
}

// @func 0x00368AC8 HudType8000::Hide8000
void HudType8000::Hide8000(bool a, bool b)
{
    if (Blocked() || !(stateWord & kF_Shown))
        return;
    const uint32_t state = AnimStateOf(animState);
    if (state == 4 || state == 0) {
        if ((!(stateWord & kF_LeaveA) && !a) || state != 0) {
            if (((stateWord & kF_LeaveB) || b) && state == 0 && !*Hud().hideList.Find(RegisteredName()))
                Hud().hideList.Add(RegisteredName(), this);
        } else {
            Refresh();
        }
    } else {
        stateWord = (stateWord & ~(kF_LeaveB | kF_LeaveA)) | (b ? kF_LeaveB : 0u) | (a ? kF_LeaveA : 0u);
        animState = WithAnimState(animState, 4);
        fadeTime8000 = -1.0f;
        PlayState8000(4, false);
        if (object)
            object->SetVisible(true, true);
    }
    linked8000 = nullptr;
}

// @func 0x00368D78 HudType8000::HideElement
void HudType8000::HideElement(HudType8000* element)
{
    if (element)
        element->Hide8000(false, false);
}

// @func 0x003846E8 HudType8000::SetEnabled
void HudType8000::SetEnabled(bool enabled, bool flag)
{
    if (!enabled)
        Hide8000(flag, false);
    else if (!(stateWord & kF_Shown))
        ShowTimed8000(-1.0f, false, nullptr);
}

// @func 0x00384088 HudType8000::UpdateHold
void HudType8000::UpdateHold(float dt)
{
    if (!offsetTween.IsFinished()) {
        offsetTween.Update(dt);
        if (object) {
            ape::Matrix34 local = object->GetLocal();
            local.translation = {offset.x, offset.y, offset.z, local.translation.pad};
            object->SetLocal(local);
            object->MarkDirty();
        }
    }
    if (holdTime8000 > 0.0f) {
        // The hold time only runs once the element has stopped sliding.
        if (offsetTween.IsFinished())
            holdTime8000 -= dt;
        if (holdTime8000 <= 0.0f)
            Hide8000((stateWord & kF_OutroA) != 0, (stateWord & kF_OutroB) != 0);
    }
}

// @func 0x003841B0 HudType8000::FinishIntro
void HudType8000::FinishIntro()
{
    if ((stateWord & kF_AnimOk) && !HudClipDone(animController))
        return;
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(animScript);
    if ((stateWord & kF_ScriptOk) && !(script && script->IsFinished(false)))
        return;
    animState = WithAnimState(animState, 3);
    holdTime8000 = fadeTime8000 < 0.0f ? defaultFade8000 : fadeTime8000;
    PlayState8000(3, true);
}

void HudType8000::HideParts()
{
    auto hide = [](ape::world::ApeObj* part) {
        if (part)
            part->SetVisible(false, true);
    };
    for (int i = 0; i < 12; ++i) {
        hide(rowA[i]);
        hide(rowB[i]);
        hide(rowC[i]);
    }
    hide(part188);
    hide(part18C);
    for (ape::world::ApeObj* part : markers)
        hide(part);
    for (ape::world::ApeObj* part : slots)
        hide(part);
    hide(part210);
}

// @func 0x00381E48 HudType8000::PlayAlert
void HudType8000::PlayAlert(bool intro)
{
    PlayHudClip(animController, alertClips[intro ? 0 : 1], 1.0f, false);
}

// @func 0x00384750 HudType8000::SetAlert
void HudType8000::SetAlert(bool on)
{
    if (on == ((stateWord & kF_Alert) != 0))
        return;
    const uint32_t state = AnimStateOf(animState);
    if (state == 2 || state == 3)
        PlayHudClip(animController, alertClips[on ? 0 : 1], 1.0f, false);
    stateWord = on ? (stateWord | kF_Alert) : (stateWord & ~uint32_t(kF_Alert));
}

// Name of the follow element (0x00F64D3C). NOTE: name and value unknown;
// set by the game world (not ported).
uint32_t g_followElementName = 0;

HudType8000* HudType8000::FollowElement()
{
    return static_cast<HudType8000*>(FindType8000(g_followElementName));
}

// @func 0x0029F428 HudType8000::SetFollowElementBlocked
void HudType8000::SetFollowElementBlocked(bool blocked)
{
    HudType8000* element = FollowElement();
    if (!element)
        return;
    const bool visible = element->object && ObjectVisible(element->object);
    if (blocked && visible)
        element->Hide8000(false, false);
    else if (!blocked && !visible)
        element->ShowTimed8000(-1.0f, false, nullptr);
    element->stateWord = blocked ? (element->stateWord | kF_Blocked) : (element->stateWord & ~uint32_t(kF_Blocked));
}

// @func 0x003817E0 HudType8000::SetActive
void HudType8000::SetActive(bool active)
{
    if (object)
        object->SetVisible(active, true);
    if (!active)
        HideParts();
}

// @func 0x003842D0 HudType8000::Refresh
void HudType8000::Refresh()
{
    SetActive(false);
    const float origin[3] = {0.0f, 0.0f, 0.0f};
    SetStackOffset(origin, true);
    linked8000 = nullptr;
    holdTime8000 = 0.0f;
    animState &= 1u;
    fadeTime8000 = -1.0f;
    // A persistent element stays shown unless it was asked to leave.
    const bool keepShown = !(stateWord & kF_LeaveA) && (stateWord & kF_Persistent);
    stateWord &= ~(kF_Shown | kF_LeaveA | kF_Bit27 | kF_Bit26 | kF_AnimOk | kF_ScriptOk);
    if (keepShown)
        stateWord |= kF_Shown;
    if ((stateWord & kF_LeaveB) && !*Hud().hideList.Find(RegisteredName()))
        Hud().hideList.Add(RegisteredName(), this);
    HideParts();
}

// @func 0x00381ED0 HudType8000::PlaceBlip
void HudType8000::PlaceBlip(ape::Matrix34& blip, float* alpha, const ape::Matrix34& camera,
                            const ape::Matrix34& toRadar, bool project) const
{
    // NOTE: the turn axis is the console global 0x01164B70 (filled at start
    // up), taken to be +Z as elsewhere.
    static const ape::Vec3 kTurnAxis = {0.0f, 0.0f, 1.0f, 0.0f};
    if (!background)
        return;

    float cosine = ape::Vec3Dot(camera.zAxis, blip.zAxis);
    cosine = cosine > 1.0f ? 1.0f : (cosine < -1.0f ? -1.0f : cosine);
    const float side = -ape::Vec3Dot(camera.xAxis, blip.zAxis);
    float angle = ape::SafeACos(cosine);
    if (side > 0.0f)
        angle = -angle;
    ape::Matrix34 turn;
    ape::MatrixAxisAngle(angle, turn, kTurnAxis);

    ape::Matrix34 frame = background->GetWorld();
    // NOTE: the player is the first of the game's character slots (+0x1280F0).
    const entity::Entity* player = g_game ? g_game->pausedEntities[0] : nullptr;
    if (project && player) {
        const HudObjectDef::RadarDef& info = def->radar;
        const ape::Vec3& from = player->transform.translation;
        const float dx = blip.translation.x - from.x;
        const float dz = blip.translation.z - from.z;
        float px = toRadar.xAxis.x * dx + toRadar.zAxis.x * dz;
        float py = toRadar.xAxis.y * dx + toRadar.zAxis.y * dz;
        float pz = toRadar.xAxis.z * dx + toRadar.zAxis.z * dz;
        // Inside the world radius the blip scales with distance; beyond it
        // the offset is normalised so the blip rides the rim.
        float scale = info.field_C4;
        if (std::sqrt(dx * dx + dz * dz) > scale)
            scale = std::sqrt(px * px + py * py + pz * pz);
        px /= scale;
        pz /= scale;
        frame.translation.x -= info.field_C0 * px;
        frame.translation.y += info.field_C0 * pz;

        const float yMin = g_radarAlphaWorldYMin, yMax = g_radarAlphaWorldYMax;
        float height = std::fabs(blip.translation.y - from.y);
        height = height > yMax ? yMax : (height < yMin ? yMin : height);
        const float aMin = g_radarAlphaMin, aMax = g_radarAlphaMax;
        if (alpha)
            *alpha = (yMax - height) / (yMax - yMin) * (aMax - aMin) + aMin;
    }
    ape::Matrix34PreMultiply(frame, turn);
    blip.xAxis = frame.xAxis;
    blip.yAxis = frame.yAxis;
    blip.zAxis = frame.zAxis;
    blip.translation.x = frame.translation.x;
    blip.translation.y = frame.translation.y;
    blip.translation.z = frame.translation.z;
}

} // namespace hud
} // namespace sly
