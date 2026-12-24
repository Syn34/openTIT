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
#include "sly/components/RadarComponent.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/PlayerAbilities.h"
#include "sly/game/SlyGameStates.h"
#include "sly/game/SpawnManager.h"
#include "sly/entity/GameCamera.h"
#include "ape/world/ApeInstances.h"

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

// Name of the follow element (0x00F64D3C), the radar.
constexpr uint32_t g_followElementName = ape::NameHash("Radar");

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
        float scale = info.worldRadius;
        if (std::sqrt(dx * dx + dz * dz) > scale)
            scale = std::sqrt(px * px + py * py + pz * pz);
        px /= scale;
        pz /= scale;
        frame.translation.x -= info.displayRadius * px;
        frame.translation.y += info.displayRadius * pz;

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

namespace {

// Blips are drawn back to front from this order down, five apart.
constexpr uint32_t kFirstBlipOrder = 500;
constexpr uint32_t kBlipOrderStep = 5;
// Radar marker kind of the followed entity (GoalMarker::kind).
constexpr uint32_t kMarker_Follow = 7;
// Goal marker flag (+0x78 bit 24): not shown on the radar. NOTE: name from use.
constexpr uint32_t kMarkerFlag_NoRadar = 0x01000000u;
// Entity class bits that keep an entity off the radar (the top 27 of the
// console's 64-bit word). NOTE: names unknown.
constexpr uint64_t kClass_NoRadar = 0xFFFFFFE000000000ull;
// Entity flags bits 22-23: the AI awareness the radar colours by (2:
// hidden from it); top byte 0xFF: an unaware character shown with a
// player blip. NOTE: names from use.
uint32_t RadarAwareness(const entity::Entity* e) { return (e->flags >> 22) & 3u; }
bool RadarShowsAsPlayer(const entity::Entity* e) { return (e->flags >> 24) == 0xFFu; }
// The clue bottle spawn group and the safehouse exit point.
constexpr uint32_t kBottleGroup = ape::NameHash("SSpawnerGroup_Bottle");
constexpr uint32_t kHideoutExitPoint = ape::NameHash("Spawn_Safehouse");
constexpr uint32_t kHideoutColorName = ape::NameHash("SafeHouse");  // NOTE: the pause menu's safehouse button hash
constexpr uint32_t kAbility_SafeRadar = 2;            // NOTE: name from use
constexpr int kMaxBottleSlots = 12;

const ape::xml::Color8 kWhite{0xFF, 0xFF, 0xFF, 0xFF};   // NOTE: console 0x01164CA0, assumed white
const ape::Vec3 kAxisX = {1.0f, 0.0f, 0.0f, 0.0f};       // NOTE: console 0x01164B50/60/70 (filled at
const ape::Vec3 kAxisY = {0.0f, 1.0f, 0.0f, 0.0f};       // start up), taken to be the unit axes
const ape::Vec3 kAxisZ = {0.0f, 0.0f, 1.0f, 0.0f};

ape::world::ApeRenderObj* AsRenderObj(ape::world::ApeObj* blip)
{
    return static_cast<ape::world::ApeRenderObj*>(blip);
}

void SetBlipColor(ape::world::ApeObj* blip, ape::xml::Color8 color)
{
    uint8_t* out = AsRenderObj(blip)->m_color;
    out[0] = color.r;
    out[1] = color.g;
    out[2] = color.b;
    out[3] = color.a;
}

void SetBlipAlpha(ape::world::ApeObj* blip, float alpha)
{
    blip->VirtualSlot13(uint8_t(int(alpha * 255.0f)), true);
}

void HideBlip(ape::world::ApeObj* blip)
{
    if (blip)
        blip->SetVisible(false, true);
}

uint32_t DefNameOf(const entity::Entity* e)
{
    return e->def ? e->def->DefSlot4() : 0;
}

// A blip's turn about the radar's axis: the angle between `forward` and
// `direction`, negative when `direction` leans along `side`.
void TurnBlip(ape::Matrix34& blip, const ape::Vec3& forward, const ape::Vec3& side, const ape::Vec3& direction)
{
    float cosine = ape::Vec3Dot(forward, direction);
    const float lean = ape::Vec3Dot(side, direction);
    float angle = ape::SafeACos(ape::Clamp(cosine, -1.0f, 1.0f));
    if (lean > 0.0f)
        angle = -angle;
    ape::Matrix34 turn;
    ape::MatrixAxisAngleTranslation(angle, turn, kAxisZ, ape::Vec3{});
    ape::Matrix34PreMultiply(blip, turn);
}

} // namespace

// The offset of `position` from the player in radar space: flattened,
// turned into the camera's heading and scaled by the radar's world
// radius. Beyond the radius it is normalised (the blip rides the rim);
// returns whether it was. `distance` gets the flat distance.
bool HudType8000::RadarOffset(const ape::Vec3& position, const ape::Vec3& player, const ape::Matrix34& toRadar,
                              ape::Vec3& offset, float& distance) const
{
    const HudObjectDef::RadarDef& info = def->radar;
    ape::Vec3Sub(offset, position, player);
    offset.y = 0.0f;
    distance = ape::Vec3Length(offset);
    ape::Matrix34RotateVectorInPlace(offset, toRadar);
    if (distance > info.worldRadius) {
        ape::Vec3Normalize(offset);
        return true;
    }
    ape::Vec3ScaleInPlace(1.0f / info.worldRadius, offset);
    return false;
}

// The radar background's frame moved by a radar offset (x to the left,
// z up the screen, scaled by the radar's scale).
ape::Matrix34 HudType8000::RadarBlipFrame(const ape::Vec3& offset) const
{
    const float scale = def->radar.displayRadius;
    ape::Matrix34 frame = background->GetWorld();
    frame.translation.x -= scale * offset.x;
    frame.translation.y += scale * offset.z;
    return frame;
}

// Places a fixed blip (hideout, bottle, safe) for a world position.
void HudType8000::PlaceFixedBlip(ape::world::ApeObj* blip, const ape::Vec3& position, const ape::Vec3& player,
                                 const ape::Matrix34& toRadar, ape::xml::Color8 color, uint32_t order) const
{
    ape::Vec3 offset;
    float distance;
    RadarOffset(position, player, toRadar, offset, distance);
    const ape::Matrix34 frame = RadarBlipFrame(offset);
    blip->SetLocalTransform(frame);
    blip->SetVisible(true, true);
    SetBlipColor(blip, color);
    blip->VirtualSlot12(order, true);
}

// @func 0x00382308 HudType8000::Update
// The radar's frame: show / hide requests, then (while the player, the
// camera and the radar component are there and the element is visible)
// the blips: the players, the radar component's goal markers (at the rim
// when out of range, the followed entity turned to its heading), the
// hideout exit, the clue bottles still to find and the safe (with the
// "safe radar" ability), and the AI characters in range coloured by their
// awareness. Then the element's own show / hide state machine.
void HudType8000::Update(float dt)
{
    if (Blocked() || !(stateWord & kF_Shown))
        return;
    if (AnimStateOf(animState) == 0 && !(stateWord & kF_Bit27) && !(stateWord & kF_Bit26) && !linked8000)
        return;
    if (stateWord & kF_Bit27) {
        ShowTimed8000(-1.0f, false, nullptr);
        stateWord &= ~kF_Bit27;
    } else if (stateWord & kF_Bit26) {
        Hide8000((stateWord & kF_LeaveA) != 0, (stateWord & kF_LeaveB) != 0);
        stateWord &= ~kF_Bit26;
    }

    SlyGame& game = *g_game;
    entity::Entity* player = game.players[0].character;
    auto* radar = player ? static_cast<components::RadarComponent*>(entity::EntityTargeting(player)) : nullptr;
    if (player && game.camera && states::HudObjectVisible(this) && radar)
        UpdateBlips(game, player, radar);

    switch (AnimStateOf(animState)) {
    case 4: {
        // Outro: once its clip and script are done the element resets
        // and starts again when it is linked.
        if ((stateWord & kF_AnimOk) && !HudClipDone(animController))
            break;
        auto* script = static_cast<ape::ApeAnimScriptInstance*>(animScript);
        if ((stateWord & kF_ScriptOk) && !(script && script->IsFinished(false)))
            break;
        HudObject* linked = linked8000;
        Refresh();
        if (linked)
            BeginShow8000();
        break;
    }
    case 3:
        UpdateHold(dt);
        break;
    case 2:
        FinishIntro();
        break;
    case 1: {
        if ((stateWord & kF_AnimOk) && !HudClipDone(animController))
            break;
        auto* script = static_cast<ape::ApeAnimScriptInstance*>(animScript);
        if ((stateWord & kF_ScriptOk) && !(script && script->IsFinished(false)))
            break;
        animState = WithAnimState(animState, 3);
        holdTime8000 = fadeTime8000 >= 0.0f ? fadeTime8000 : defaultFade8000;
        PlayState8000(3, true);
        if (stateWord & kF_Alert)
            PlayAlert(true);
        break;
    }
    case 0:
        // Waiting for the linked element to go away.
        if (linked8000 && !(linked8000->object && ObjectVisible(linked8000->object)))
            BeginShow8000();
        break;
    default:
        break;
    }
    HudObject::Update(dt);
}

// Part of 0x00382308: the blips.
void HudType8000::UpdateBlips(SlyGame& game, entity::Entity* player, components::RadarComponent* radar)
{
    const HudObjectDef::RadarDef& info = def->radar;
    if (part18C)
        part18C->SetVisible(false, true);
    const ape::Vec3 playerPos = player->transform.translation;

    // The camera's flat heading frame and its inverse.
    ape::Matrix34 frame;
    frame.xAxis = kAxisX;
    frame.yAxis = kAxisY;
    frame.zAxis = game.camera->transform.zAxis;
    frame.translation = ape::Vec3{};
    frame.zAxis.y = 0.0f;
    ape::Vec3Normalize(frame.zAxis);
    ape::Vec3Cross(frame.xAxis, frame.yAxis, frame.zAxis);
    ape::Vec3Cross(frame.zAxis, frame.xAxis, frame.yAxis);
    ape::Matrix34NormalizeAxes(frame);
    ape::Matrix34 toRadar = frame;
    ape::Matrix34InvertRigid(toRadar);

    uint32_t order = kFirstBlipOrder;
    uint32_t playerBlips = 0;
    uint32_t playerOrder = order;

    // Players (only with a background to place them on).
    if (background) {
        for (int i = 0; i < int(sizeof(markers) / sizeof(markers[0])); ++i) {
            entity::Entity* character = game.pausedEntities[i];
            if (!character || (character->classBits & kClass_NoRadar)) {
                HideBlip(markers[i]);
                continue;
            }
            float alpha = 1.0f;
            ape::Matrix34 blip = character->transform;
            PlaceBlip(blip, &alpha, frame, toRadar, i != 0);
            ape::world::ApeObj* marker = markers[playerBlips];
            marker->SetLocalTransform(blip);
            marker->SetVisible(states::HudObjectVisible(this), true);
            SetBlipColor(marker, CharacterHudColor(DefNameOf(character), kWhite));
            SetBlipAlpha(marker, alpha);
            marker->VirtualSlot12(order, true);
            order -= kBlipOrderStep;
            playerOrder = order;
            ++playerBlips;
        }
    }

    // The radar component's markers.
    goals::GoalMarkerList found;
    ape::ApeTArray<goals::GoalMarker>& list = found.markers;
    const ape::xml::Color8 playerColor = CharacterHudColor(DefNameOf(player), kWhite);
    radar->CollectGoalMarkers(&found);
    radar->CollectTriggerMarkers(&found);
    radar->CollectMarkers(&found);
    uint32_t goalBlips = 0;
    uint32_t edgeBlips = 0;
    for (uint32_t m = 0; m < uint32_t(list.Count()) && goalBlips < 12 && edgeBlips < 12; ++m) {
        const goals::GoalMarker& marker = list[m];
        auto* target = static_cast<entity::Entity*>(marker.entity);
        if ((marker.flags78 & kMarkerFlag_NoRadar) || !target)
            continue;
        ape::Vec3 offset;
        float distance;
        const bool atRim = RadarOffset(target->Position(), playerPos, toRadar, offset, distance);
        ape::Matrix34 blipFrame = RadarBlipFrame(offset);
        const ape::xml::Color8 color =
            marker.color[3] != 0 ? ape::xml::Color8{marker.color[0], marker.color[1], marker.color[2], marker.color[3]}
                                 : playerColor;

        if (marker.kind == kMarker_Follow && part18C) {
            // The followed entity's blip points where it faces.
            ape::Vec3 left;
            ape::Vec3Negate(left, frame.xAxis);
            TurnBlip(blipFrame, frame.zAxis, left, target->transform.zAxis);
            part18C->SetLocalTransform(blipFrame);
            part18C->SetVisible(true, true);
            SetBlipColor(part18C, CharacterHudColor(DefNameOf(target), playerColor));
            part18C->VirtualSlot12(order, true);
            order -= kBlipOrderStep;
        } else if (atRim) {
            // At the rim the blip points away from the radar's centre.
            ape::Vec3 outward;
            ape::Vec3Sub(outward, blipFrame.translation, background->GetWorldPosition());
            ape::Vec3Normalize(outward);
            TurnBlip(blipFrame, kAxisY, kAxisX, outward);
            ape::world::ApeObj* blip = rowC[edgeBlips];
            blip->SetLocalTransform(blipFrame);
            blip->SetVisible(true, true);
            SetBlipColor(blip, color);
            blip->VirtualSlot12(order, true);
            order -= kBlipOrderStep;
            ++edgeBlips;
        } else {
            ape::world::ApeObj* blip = rowB[goalBlips];
            blip->SetLocalTransform(blipFrame);
            blip->SetVisible(true, true);
            SetBlipColor(blip, color);
            blip->VirtualSlot12(order, true);
            order -= kBlipOrderStep;
            ++goalBlips;
        }
    }
    for (uint32_t i = edgeBlips; i < 12; ++i)
        HideBlip(rowC[i]);
    for (uint32_t i = goalBlips; i < 12; ++i)
        HideBlip(rowB[i]);

    // The safehouse exit.
    if (auto* exitPoint = ape::world::ApeTInstanceList<ape::world::ApePointInstance>::Find(kHideoutExitPoint)) {
        if (part188) {
            PlaceFixedBlip(part188, exitPoint->GetWorldPosition(), playerPos, toRadar,
                           CharacterHudColor(kHideoutColorName, kWhite), order);
            order -= kBlipOrderStep;
        }
    } else {
        HideBlip(part188);
    }

    // Clue bottles and the safe, for a player with the ability.
    if (game::PlayerProfileRef{game.players[0].index}.HasAbility(kAbility_SafeRadar)) {
        UpdateBottleBlips(game, playerPos, toRadar, order);
        order -= kBlipOrderStep;
        game::JobManager* jobs = game::GetJobManager();
        auto* safe = static_cast<entity::EntityComponent*>(jobs->safeSource);
        if (safe && game::SafeSourceState(safe) <= 1 && safe->owner) {
            const ape::xml::Color8 safeColor{info.colors[2][0], info.colors[2][1], info.colors[2][2],
                                             info.colors[2][3]};
            PlaceFixedBlip(part210, safe->owner->transform.translation, playerPos, toRadar, safeColor, order);
            order -= kBlipOrderStep;
        } else {
            HideBlip(part210);
        }
    } else {
        HideBlip(part210);
    }

    // AI characters in range, unless the radar ignores entities.
    if (!radar->IgnoresEntities()) {
        uint32_t enemyBlips = 0;
        const uint32_t entityCount = entity::EntityCount(entity::kList_All);
        for (uint32_t n = 0; n < entityCount && enemyBlips < 12; ++n) {
            entity::Entity* e = entity::EntityAt(entity::kList_All, n);
            if (e->classBits & kClass_NoRadar)
                continue;
            const uint32_t awareness = RadarAwareness(e);
            if (awareness == 2)
                continue;
            ape::Vec3 flat;
            ape::Vec3Sub(flat, e->transform.translation, playerPos);
            flat.y = 0.0f;
            if (ape::Vec3Length(flat) > info.worldRadius)
                continue;
            // Entities with a goal marker already have their blip.
            bool marked = false;
            for (uint32_t m = 0; m < uint32_t(list.Count()) && !marked; ++m)
                marked = list[m].entity == e;
            if (marked)
                continue;
            ape::world::ApeObj* blip = rowA[enemyBlips];
            if (!blip)
                continue;

            ape::Matrix34RotateVectorInPlace(flat, toRadar);
            ape::Vec3ScaleInPlace(1.0f / info.worldRadius, flat);
            const ape::Matrix34 blipFrame = RadarBlipFrame(flat);
            // Fainter the further above or below the player.
            const float yMin = g_radarAlphaWorldYMin, yMax = g_radarAlphaWorldYMax;
            const float height = ape::Clamp(std::fabs(e->transform.translation.y - playerPos.y), yMin, yMax);
            const float alpha =
                (yMax - height) / (yMax - yMin) * (g_radarAlphaMax - g_radarAlphaMin) + g_radarAlphaMin;
            ape::xml::Color8 color = CharacterHudColor(
                DefNameOf(e), ape::xml::Color8{info.colors[0][0], info.colors[0][1], info.colors[0][2],
                                               info.colors[0][3]});
            color.a = uint8_t(int(ape::Clamp(alpha, 0.0f, 255.0f) * 255.0f));

            if (awareness == 0) {
                if (!RadarShowsAsPlayer(e))
                    continue;
                float blipAlpha = 1.0f;
                ape::Matrix34 placed = e->transform;
                PlaceBlip(placed, &blipAlpha, frame, toRadar, true);
                ape::world::ApeObj* marker = markers[playerBlips];
                marker->SetLocalTransform(placed);
                marker->SetVisible(object && ObjectVisible(object), true);
                SetBlipColor(marker, color);
                SetBlipAlpha(marker, blipAlpha);
                marker->VirtualSlot12(playerOrder, true);
                ++playerBlips;
            } else if (awareness == 1 || awareness == 3) {
                blip->SetLocalTransform(blipFrame);
                blip->SetVisible(true, true);
                SetBlipColor(blip, color);
                SetBlipAlpha(blip, alpha);
                if (radar->ignoreEntities)
                    blip->SetVisible(false, true);
                blip->VirtualSlot12(order, true);
                ++enemyBlips;
            }
        }
        for (uint32_t i = enemyBlips; i < 12; ++i)
            HideBlip(rowA[i]);
        order -= kBlipOrderStep;
    }
    if (object)
        object->VirtualSlot12(order, true);
}

// Part of 0x00382308: one blip per clue bottle of the current episode not
// found yet and in range (spawn points of the bottle spawn group).
void HudType8000::UpdateBottleBlips(SlyGame& game, const ape::Vec3& playerPos, const ape::Matrix34& toRadar,
                                    uint32_t order)
{
    SpawnGroup* group = g_spawnManager ? g_spawnManager->FindGroup(kBottleGroup) : nullptr;
    uint32_t used = 0;
    if (group) {
        game::JobManager* jobs = game::GetJobManager();
        const game::Job* episode = jobs->CurrentEpisode();
        const uint8_t slot = episode ? episode->bottleSlot : 0xFF;
        if (slot != 0xFF && slot < kMaxBottleSlots) {
            const uint32_t found = game::ProfileProgress(game.players[0].index).bottleBits[slot];
            const HudObjectDef::RadarDef& info = def->radar;
            const ape::xml::Color8 color{info.colors[1][0], info.colors[1][1], info.colors[1][2], info.colors[1][3]};
            for (int32_t i = 0; i < group->spawnerCount && i < 32; ++i) {
                if (found & (1u << i))
                    continue;
                Spawner* spawner = group->FindSpawner(i);
                const auto* spawn = static_cast<const ape::Matrix34*>(spawner->SpawnTransform());
                ape::Vec3 offset;
                float distance;
                RadarOffset(spawn->translation, playerPos, toRadar, offset, distance);
                if (distance > info.worldRadius)
                    continue;
                PlaceFixedBlip(slots[used], spawn->translation, playerPos, toRadar, color, order);
                ++used;
            }
        }
    }
    for (uint32_t i = used; i < 32; ++i)
        HideBlip(slots[i]);
}

} // namespace hud
} // namespace sly
