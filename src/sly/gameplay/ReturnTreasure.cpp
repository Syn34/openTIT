// openTIT - Return-treasure microgame.
#include "sly/gameplay/ReturnTreasure.h"
#include "sly/entity/PropEntities.h"
#include "agl/AglColors.h"
#include "sly/components/RadarComponent.h"

#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityHooks.h"
#include "sly/game/GameScripts.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/gameplay/GameplayWorld.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/tuning/ReturnTreasureTuning.h"
#include "agl/AglDisplay.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMath.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace gameplay {

namespace {

constexpr uint32_t kScript_ReturnTreasure = 0x9F90E54Fu;
constexpr uint32_t kVar_Treasure = ape::NameHash("Treasure");
constexpr uint32_t kVar_Carrier = ape::NameHash("TreasureCollector");  // NOTE: name not recovered
constexpr uint32_t kState_End = 0x00010CBBu;
constexpr uint32_t kState_Returned = ape::NameHash("OnTreasureSuccess");
constexpr uint32_t kState_Lost = ape::NameHash("OnTreasureKill");
constexpr uint32_t kHud_TreasureStatus = ape::NameHash("Ticker");  // HUD element (0x00F64CCC), name not recovered
constexpr uint32_t kHud_Message = 0x0001447Bu;

// The radar's refresh (0x0029D838; `on` forces it even while it runs).
void SetTargetingCarryFlag(entity::EntityComponent* targeting, bool on)
{
    if (targeting)
        static_cast<components::RadarComponent*>(targeting)->RequestRefresh(on);
}
// The radar brings its job text up again when the treasure is lost.
void SetTargetingLostFlag(entity::EntityComponent* targeting)
{
    if (targeting)
        static_cast<components::RadarComponent*>(targeting)->jobTextPending = true;
}
// The treasure entity's "returned" bit.
void MarkTreasureReturned(entity::Entity* treasure)
{
    constexpr uint32_t kLinked_Returned = 1u << 30;
    static_cast<entity::TargetableCLinked*>(treasure)->linkedFlags |= kLinked_Returned;
}

bool HudShown(const hud::HudObject* element)
{
    return element && (element->stateFlags & hud::HudObject::kState_Shown) != 0;
}

} // namespace

// @func 0x00424D78 ReturnTreasureMicrogame::ReturnTreasureMicrogame
ReturnTreasureMicrogame::ReturnTreasureMicrogame()
{
    ape::ApeAnimScript* source = ape::ApeAnimScriptLibrary::FindScriptAnywhere(kScript_ReturnTreasure, 0, true);
    if (!source)
        return;
    script = new ape::ApeAnimScriptInstance(source);
    script->SetRemoveWhenFinished(false);
    ape::ApeAnimScriptInstance::Register(script);
    script->Update(1.0f / 60.0f);
}

// @func 0x00424F24 ReturnTreasureMicrogame::Shutdown
void ReturnTreasureMicrogame::Shutdown()
{
    if (!script)
        return;
    script->SetState(kState_End);
    script->SetRemoveWhenFinished(true);
    script = nullptr;
}

// @func 0x00425980 ReturnTreasureMicrogame::Reset
void ReturnTreasureMicrogame::Reset()
{
    for (ape::Vec3& point : path)
        point = {0.0f, 0.0f, 0.0f, 0.0f};
    startRotation = {0.0f, 0.0f, 0.0f, 1.0f};
    targetRotation = {0.0f, 0.0f, 0.0f, 1.0f};
    startScale = {0.0f, 0.0f, 0.0f, 0.0f};
    targetScale = {0.0f, 0.0f, 0.0f, 0.0f};
    carrierPart = 0;
    carrier = nullptr;
    treasure = nullptr;
    timeLimit = 0.0f;
    timeLeft = 0.0f;
    phaseTime = 0.0f;
    timerHud = nullptr;
    phase = 0;
    active = false;
    paused = false;
    if (script) {
        SetScriptObjectVar(script, kVar_Treasure, nullptr);
        SetScriptObjectVar(script, kVar_Carrier, nullptr);
    }
}

namespace {

constexpr uint32_t kHud_Timer = ape::NameHash("Timer");  // "Timer" (0x00F64CD0)
constexpr uint32_t kState_Grabbed = ape::NameHash("treasureCollectStart");  // NOTE: treasure script state, name not recovered
constexpr uint32_t kState_Started = 0x21D1472Fu;      // NOTE: name not recovered

// The treasure remembers who took it (a counted reference), unless it already
// has someone.
void TreasureSetThief(entity::Entity* treasure, entity::Entity* thief)
{
    auto* item = static_cast<entity::TargetableCLinked*>(treasure);
    if (item->linked)
        return;
    item->linked = thief;
    ++thief->interactionCount;
}
// It goes to the "carried" target state, stops colliding and cannot be
// interacted with.
void TreasureEnterCarried(entity::Entity* treasure)
{
    constexpr int32_t kTargetState_Carried = 10;
    constexpr uint32_t kInteract_Bit21 = 1u << 21;   // NOTE: meaning unknown
    static_cast<entity::TargetableCLinked*>(treasure)->SetTargetState(kTargetState_Carried, 0);
    if (auto* interaction = static_cast<entity::InteractionComponent*>(entity::EntityInteraction(treasure))) {
        interaction->interactFlags |= kInteract_Bit21;
        interaction->SetState(entity::InteractionComponent::kState_Disabled);
    }
    treasure->SetFlag80(true, -1);
}

// `frame` seen from `reference` (both rigid): rotation rows and position in
// the reference's axes.
ape::Matrix34 RelativeFrame(const ape::Matrix34& frame, const ape::Matrix34& reference)
{
    const ape::Vec3* axes[3] = {&reference.xAxis, &reference.yAxis, &reference.zAxis};
    auto toLocal = [&](const ape::Vec3& v) {
        return ape::Vec3{v.x * axes[0]->x + v.y * axes[0]->y + v.z * axes[0]->z,
                         v.x * axes[1]->x + v.y * axes[1]->y + v.z * axes[1]->z,
                         v.x * axes[2]->x + v.y * axes[2]->y + v.z * axes[2]->z, 0.0f};
    };
    ape::Matrix34 out;
    out.xAxis = toLocal(frame.xAxis);
    out.yAxis = toLocal(frame.yAxis);
    out.zAxis = toLocal(frame.zAxis);
    const ape::Vec3 delta{frame.translation.x - reference.translation.x, frame.translation.y - reference.translation.y,
                          frame.translation.z - reference.translation.z, 0.0f};
    out.translation = toLocal(delta);
    return out;
}

const ape::Matrix34& WorldFrame(const entity::Entity* entity)
{
    return entity->object ? entity->object->GetWorld() : entity->transform;
}

} // namespace

// @func 0x00424FB8 ReturnTreasureMicrogame::Start
void ReturnTreasureMicrogame::Start(float limit, entity::Entity* newCarrier, entity::Entity* newTreasure,
                                    uint32_t part, const ape::Vec3& offset, const ape::Vec4& rotation,
                                    const ape::Vec3& scale)
{
    if (active)
        return;
    active = true;

    if (newCarrier) {
        carrier = newCarrier;
        ++carrier->interactionCount;   // NOTE: the entity's hold count (+0xB2)
        if (script) {
            ape::ApeAnimScriptVar* var = script->FindVar(kVar_Carrier);
            if (var && var->GetType() == ape::AnimScriptVarType::Object)
                static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetSceneObject(carrier->object);
        }
        if (entity::EntityComponent* targeting = entity::EntityTargeting(carrier)) {
            static_cast<components::RadarComponent*>(targeting)->flag922_1 = true;
            SetTargetingCarryFlag(targeting, true);
        }
    }

    if (newTreasure) {
        treasure = newTreasure;
        if (newCarrier)
            TreasureSetThief(treasure, newCarrier);
        ++treasure->interactionCount;
        startScale = treasure->object ? treasure->object->GetScale() : ape::world::kWorldUnitScale;
        targetScale = scale;
        if (auto* treasureScript = static_cast<ape::ApeAnimScriptInstance*>(treasure->GetAnimScript()))
            treasureScript->SetStateAndUpdate(kState_Grabbed);
        if (script) {
            ape::ApeAnimScriptVar* var = script->FindVar(kVar_Treasure);
            if (var && var->GetType() == ape::AnimScriptVarType::Object)
                static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetSceneObject(treasure->object);
        }
        TreasureEnterCarried(treasure);

        if (newCarrier) {
            // The carrier's frame: the part's bone, else the sub object of
            // that name, else the carrier itself.
            ape::Matrix34 carrierFrame = WorldFrame(carrier);
            if (part) {
                const int bone = carrier->FindBone(part);
                if (bone != -1)
                    carrierFrame = carrier->BoneTransform(bone, true, true);
                else if (ape::world::ApeObj* sub = entity::EntityFindObject(carrier, part))
                    carrierFrame = sub->GetWorld();
            }
            // The treasure stays where it is: attached at its current place
            // relative to the carrier.
            const ape::Matrix34 local = RelativeFrame(WorldFrame(treasure), carrierFrame);
            carrierPart = part;
            entity::EntityChildLink link;
            link.child = treasure;
            link.partName = part;
            ape::Quat start;
            ape::QuatFromMatrix34(start, local);
            link.rotation = {start.x, start.y, start.z, start.w};
            link.offset = local.translation;
            link.flags |= entity::kChild_KeepScale | (1u << 27);   // NOTE: bit 27's meaning is unknown
            entity::EntityAttachChild(carrier, link);

            startRotation = link.rotation;
            targetRotation = rotation;
            // The path rises PosMoveYOffset above both ends.
            const float lift = g_returnTreasurePosMoveYOffset.Get();
            path[0] = link.offset;
            path[3] = offset;
            path[1] = path[0];
            path[1].y += lift;
            path[2] = path[3];
            path[2].y += lift;
        }
    }

    if (script)
        script->SetStateAndUpdate(kState_Started);
    timeLimit = limit;
    timeLeft = limit;
    phase = 0;
    phaseTime = 0.0f;
    if (limit > 0.0f) {
        timerHud = hud::Find(kHud_Timer);
        if (timerHud) {
            timerHud->ShowText(-1.0f, ape::TempFormat("%2.2f", timeLeft), true, false, nullptr,
                               agl::kColorClear);
        }
    }
}

// @func 0x00425BA8 ReturnTreasureMicrogame::Stop
void ReturnTreasureMicrogame::Stop(bool lost)
{
    if (!active)
        return;
    active = false;

    if (treasure) {
        if (lost) {
            if (script)
                script->SetStateAndUpdate(kState_Lost);
            WorldObject* object = reinterpret_cast<WorldObject*>(treasure);
            ActorDamage(object, ActorMaxHealth(object), 0);
        }
        if (carrier)
            carrier->DetachChild(treasure);
        if (treasure) {
            treasure->Release(false);
            treasure = nullptr;
        }
    }

    entity::EntityComponent* targeting = carrier ? entity::EntityTargeting(carrier) : nullptr;
    if (carrier) {
        if (targeting)
            SetTargetingCarryFlag(targeting, false);
        carrier->Release(false);
        carrier = nullptr;
    }

    if (timeLimit > 0.0f && HudShown(timerHud))
        timerHud->Show(true, true, false);

    if (hud::HudObject* status = hud::Find(kHud_TreasureStatus)) {
        if (lost)
            hud::ShowTextByName(3.0f, kHud_Message, "$STR_TREASURE_LOST", true);
        if (HudShown(status)) {
            status->SetFieldText("", 0);
            status->Show(true, true, false);
        }
        if (targeting)
            SetTargetingLostFlag(targeting);
    }
    Reset();
}

// @func 0x00425E54 ReturnTreasureMicrogame::Complete
void ReturnTreasureMicrogame::Complete()
{
    if (!active)
        return;
    if (script)
        script->SetStateAndUpdate(kState_Returned);
    if (treasure) {
        if (game::JobManager* jobs = game::GetJobManager())
            jobs->CollectTreasure(treasure, carrier);
        MarkTreasureReturned(treasure);
    }
    Stop(false);
}

// @func 0x0042681C ReturnTreasureMicrogame::OnEntityRemoved
void ReturnTreasureMicrogame::OnEntityRemoved(entity::Entity* entity)
{
    if (active && entity == carrier)
        Stop(true);
}

namespace {

constexpr uint32_t kState_Carried = ape::NameHash("MoveToBackEnd");  // NOTE: state name not recovered
constexpr float kPi = 3.14159265f;

// Ease in and out: 0..1 over 0..duration (cosine).
float EaseProgress(float time, float duration)
{
    const float t = duration > 0.0f ? std::clamp(time / duration, 0.0f, 1.0f) : 1.0f;
    return (ape::FastCos(-(t * kPi - kPi)) + 1.0f) * 0.5f;
}

} // namespace

// @func 0x00425F18 ReturnTreasureMicrogame::ComputeCarry
void ReturnTreasureMicrogame::ComputeCarry(ape::Vec4& rotation, ape::Vec3& offset) const
{
    if (phase != 0) {
        rotation = targetRotation;
        offset = path[3];
        return;
    }
    const float s = EaseProgress(phaseTime, g_returnTreasurePosInterpTime.Get());

    // Rotation: linear when the two are close, else spherical.
    const ape::Vec4& a = startRotation;
    ape::Vec4 b = targetRotation;
    float cosine = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (cosine > 0.99f) {
        rotation = {a.x + (b.x - a.x) * s, a.y + (b.y - a.y) * s, a.z + (b.z - a.z) * s, a.w + (b.w - a.w) * s};
    } else {
        if (cosine < 0.0f) {
            cosine = -cosine;
            b = {-b.x, -b.y, -b.z, -b.w};
        }
        const float angle = std::acos(std::clamp(cosine, -1.0f, 1.0f));
        // The part of b orthogonal to a, normalised.
        ape::Vec4 perp = {b.x - a.x * cosine, b.y - a.y * cosine, b.z - a.z * cosine, b.w - a.w * cosine};
        const float inv = 1.0f / std::sqrt(perp.x * perp.x + perp.y * perp.y + perp.z * perp.z + perp.w * perp.w);
        const float theta = s * angle;
        const float c = ape::FastCos(theta);
        const float sn = ape::FastSin(theta);
        rotation = {a.x * c + perp.x * inv * sn, a.y * c + perp.y * inv * sn, a.z * c + perp.z * inv * sn,
                    a.w * c + perp.w * inv * sn};
    }

    // Offset: the cubic Bezier through the four control points.
    const float u = 1.0f - s;
    const float w0 = u * u * u;
    const float w1 = 3.0f * u * u * s;
    const float w2 = 3.0f * u * s * s;
    const float w3 = s * s * s;
    offset.x = w0 * path[0].x + w1 * path[1].x + w2 * path[2].x + w3 * path[3].x;
    offset.y = w0 * path[0].y + w1 * path[1].y + w2 * path[2].y + w3 * path[3].y;
    offset.z = w0 * path[0].z + w1 * path[1].z + w2 * path[2].z + w3 * path[3].z;
}

// @func 0x0042685C ReturnTreasureMicrogame::UpdatePlacement
// Both entities in the world: the treasure is (re)attached to the carrier
// at the current point of its path, keeping its own scale.
void ReturnTreasureMicrogame::UpdatePlacement()
{
    constexpr uint32_t kEnt_InWorld = 1u << 18;   // NOTE: entity flag 0x40000
    if (!carrier || !(carrier->flags & kEnt_InWorld) || !treasure || !(treasure->flags & kEnt_InWorld))
        return;
    entity::EntityChildLink link;
    link.child = treasure;
    link.partName = carrierPart;
    ComputeCarry(link.rotation, link.offset);
    link.flags |= entity::kChild_KeepScale | (1u << 27);   // NOTE: bit 27's meaning is unknown
    entity::EntityAttachChild(carrier, link);
}

// @func 0x00426380 ReturnTreasureMicrogame::Update
void ReturnTreasureMicrogame::Update(float dt)
{
    if (!active || paused)
        return;
    if (phase == 0) {
        phaseTime += dt;
        if (carrier) {
            if (entity::EntityChildLink* link = carrier->FindChildLink(treasure))
                ComputeCarry(link->rotation, link->offset);
        }
        if (phaseTime >= g_returnTreasurePosInterpTime.Get()) {
            if (script)
                script->SetStateAndUpdate(kState_Carried);
            phaseTime = 0.0f;
            phase = 1;
        }
    } else if (phase == 1) {
        phaseTime += dt;
        const float duration = g_returnTreasureScaleInterpTime.Get();
        if (treasure) {
            const float e = EaseProgress(phaseTime, duration);
            const ape::Vec3 scale = {startScale.x + (targetScale.x - startScale.x) * e,
                                     startScale.y + (targetScale.y - startScale.y) * e,
                                     startScale.z + (targetScale.z - startScale.z) * e, 0.0f};
            treasure->SetScale(scale, true);
        }
        if (phaseTime >= duration) {
            phaseTime = 0.0f;
            phase = 2;
        }
    }

    if (timeLimit <= 0.0f)
        return;
    const float secondsBefore = std::floor(timeLeft);
    timeLeft = std::max(timeLeft - dt, 0.0f);
    if (timerHud) {
        const char* text = ape::TempFormat("%2.2f", timeLeft);
        const uint8_t* tint = agl::kColorClear;
        const bool visible = HudShown(timerHud) && timerHud->object && hud::ObjectVisible(timerHud->object);
        // Below the count-down start time every new second replays the intro.
        if (!visible || (secondsBefore <= g_returnTreasureCountDownStartTime.Get() &&
                         std::fabs(secondsBefore - std::floor(timeLeft)) >= 1e-5f))
            timerHud->ShowText(-1.0f, text, true, false, nullptr, tint);
        else
            hud::SetFieldText(timerHud, text, 0);
    }
    if (timeLeft <= 0.0f)
        Stop(true);
}

// @func 0x004269E4 ReturnTreasureMicrogame::SetPaused
void ReturnTreasureMicrogame::SetPaused(bool on)
{
    paused = on;
    if (on && HudShown(timerHud))
        timerHud->Show(true, true, false);
    if (treasure)
        treasure->SetBusyFlag(on);
}

// @func 0x00426A90 ReturnTreasureMicrogame::RefreshHud
void ReturnTreasureMicrogame::RefreshHud()
{
    if (timerHud)
        timerHud->Refresh();
}

// @func 0x00426AD8 ReturnTreasureMicrogame::SetHudActive
void ReturnTreasureMicrogame::SetHudActive(bool on)
{
    if (timerHud)
        timerHud->SetActive(on);
}

} // namespace gameplay
} // namespace sly
