// openTIT - Wind sources and the wind on/off system.
#include "sly/game/Wind.h"

#include "ape/core/ApeString.h"
#include "sly/entity/EntityDef.h"
#include "sly/game/EconomyTuning.h"
#include "sly/game/WorldInterface.h"
#include "sly/entity/Entity.h"
#include "sly/components/PhysicsComponent.h"

#include <cmath>
#include <map>

namespace sly {

namespace {


// Cached wind globals cleared by ResetWindGlobals (0x00F65F74..0x00F65F80,
// 0x010C2488). The two resources are looked up lazily by name hash
// (0x42361175 and 0x02D45643).
void* g_windResourceA = nullptr;
void* g_windResourceB = nullptr;
uint32_t g_windGlobal74 = 0;
uint32_t g_windGlobal80 = 0;
uint32_t g_windGlobal2488 = 0;

void WarnInvalidState(WindState state)
{
    ape::TempFormat("invalid wind state %h", (int)state);
}

void StartFade(FloatTween& fade, float from, float to, float duration)
{
    fade.from = from;
    fade.to = to;
    fade.elapsed = 0.0f;
    fade.SetDuration(duration);
}

} // namespace

WindInstance::WindInstance()
{
    fade.target = &weight;
}

// @func 0x004A9130 WindInstance::SetState
void WindInstance::SetState(WindState newState)
{
    state = newState;
    switch (newState) {
    case kWind_Off:
        weight = 0.0f;
        break;
    case kWind_FadingIn:
        if (!def || def->fadeInTime == 0.0f) {
            SetState(kWind_On);
            return;
        }
        StartFade(fade, weight, 1.0f, def->fadeInTime * (1.0f - weight));
        break;
    case kWind_On:
        weight = 1.0f;
        break;
    case kWind_FadingOut:
        if (!def || def->fadeOutTime == 0.0f) {
            SetState(kWind_Off);
            return;
        }
        StartFade(fade, weight, 0.0f, def->fadeOutTime * weight);
        break;
    default:
        break;
    }
}

// @func 0x004AC820 WindInstance::Update
void WindInstance::Update(float dt)
{
    // NOTE: class bit 0 of the owner (+0xB8) is required for gusts; its
    // meaning is not known.
    if (owner && (owner->flags & entity::kEnt_Alive) && (owner->classBits & 1u) && owner->GetComponent00() &&
        gustEnabled) {
        const bool rampingUp = gust.to == 1.0f;
        const auto* body = static_cast<const components::PhysicsComponent*>(owner->GetComponent00());
        const bool airborne = body->MovementMode() == components::kPhysMode_Air;
        if (airborne && !rampingUp)
            StartFade(gust, gust.value, 1.0f, gustTime * (1.0f - gust.value));
        else if (!airborne && rampingUp)
            StartFade(gust, gust.value, 0.0f, gustTime * gust.value);
        gust.Update(dt);
    }
    position = owner->Position();
    if (state == kWind_FadingIn || state == kWind_FadingOut) {
        fade.Update(dt);
        if (fade.IsFinished())
            SetState(state == kWind_FadingIn ? kWind_On : kWind_Off);
    }
}

namespace {

// Fields by name (the console's sorted map 0x010C1D50).
std::map<uint32_t, WindGroup*>& WindGroups()
{
    static std::map<uint32_t, WindGroup*> s_groups;
    return s_groups;
}

// Takes an instance out of the physics world. On the console the action is
// removed from its rigid body's world (hkpWorld::removeAction, 0x00933120),
// which drops the world's reference to it and frees it.
void RemoveInstance(WindInstance* wind)
{
    delete wind;
}

// Unordered removal: the last element takes the slot of element `index`.
void RemoveAt(std::vector<WindInstance*>& list, size_t index)
{
    list[index] = list.back();
    list.pop_back();
}

} // namespace

// @func 0x004ACD68 WindSystem::WindSystem
WindSystem::WindSystem(const WindFieldDesc& desc)
    : name(desc.name), kind(desc.kind), transform(desc.frame), strength(desc.strength), rampUp(desc.rampUp),
      rampDown(desc.rampDown), field_6C(desc.field_5C), airDampeningTime(desc.airDampeningTime),
      airDampeningPercent(desc.airDampeningPercent), field_78(desc.field_68)
{
    active.reserve(4);
    fading.reserve(4);
    WindGroup*& entry = WindGroups()[name];
    if (!entry && name) {
        entry = new WindGroup;
        entry->name = name;
    }
    if (entry) {
        entry->fields.push_back(this);
        group = entry;
    } else {
        WindGroups().erase(name);
    }
}

// @func 0x004AD154 WindSystem::~WindSystem
// @func 0x004AD298 WindSystem::~WindSystem (deleting)
WindSystem::~WindSystem()
{
    RemoveAllInstances();
    if (group) {
        RemoveFromPointerArray(group->fields, this);
        if (group->fields.empty()) {
            WindGroups().erase(group->name);
            delete group;
        }
        group = nullptr;
    }
}

// @func 0x004AD088 WindSystem::RemoveAllInstances
void WindSystem::RemoveAllInstances()
{
    for (WindInstance* wind : active)
        RemoveInstance(wind);
    active.clear();
    for (WindInstance* wind : fading)
        RemoveInstance(wind);
    fading.clear();
}

// @func 0x004ACCD0 WindSystem::SetTransform
void WindSystem::SetTransform(const ape::Matrix34& newTransform)
{
    transform = newTransform;
}

// @func 0x004AD7C8 WindSystem::Update
void WindSystem::Update(float dt)
{
    for (size_t i = 0; i < fading.size();) {
        WindInstance* wind = fading[i];
        if (!(wind->owner->flags & entity::kEnt_Alive)) {
            RemoveAt(fading, i);
            RemoveInstance(wind);
            continue;
        }
        const float lastHeight = wind->position.y;
        wind->Update(dt);
        if (wind->state == kWind_Off) {
            // Faded out: kept while the owner still rises or falls.
            if (!(wind->position.y > lastHeight) && !(wind->owner->GetVelocity().y < 0.0f)) {
                RemoveAt(fading, i);
                RemoveInstance(wind);
                continue;
            }
        } else if (wind->state != kWind_FadingOut) {
            WarnInvalidState(wind->state);
        }
        ++i;
    }
    for (size_t i = 0; i < active.size();) {
        WindInstance* wind = active[i];
        if (!(wind->owner->flags & entity::kEnt_Alive)) {
            RemoveAt(active, i);
            RemoveInstance(wind);
            continue;
        }
        wind->Update(dt);
        if (wind->state != kWind_FadingIn && wind->state != kWind_On)
            WarnInvalidState(wind->state);
        ++i;
    }
}

// @func 0x004AD340 WindSystem::DirectionAt
// NOTE: kind 1 pulls towards the origin and kind 2 pushes away from it.
void WindSystem::DirectionAt(const ape::Vec3& point, ape::Vec3& out) const
{
    if (kind == 0) {
        out = {transform.zAxis.x, transform.zAxis.y, transform.zAxis.z, 0.0f};
        return;
    }
    if (kind != 1 && kind != 2)
        return;
    ape::Vec3 toOrigin = {transform.translation.x - point.x, transform.translation.y - point.y,
                          transform.translation.z - point.z, 0.0f};
    const float lengthSq = toOrigin.x * toOrigin.x + toOrigin.y * toOrigin.y + toOrigin.z * toOrigin.z;
    if (lengthSq <= 0.5f)
        return;
    const float inverse = 1.0f / std::sqrt(lengthSq);
    const float sign = kind == 1 ? inverse : -inverse;
    out = {toOrigin.x * sign, toOrigin.y * sign, toOrigin.z * sign, 0.0f};
}

// @func 0x004AD580 WindSystem::SetEnabled
void WindSystem::SetEnabled(bool enable)
{
    if (!enable) {
        for (WindInstance* w : active) {
            if (w->state != kWind_FadingIn && w->state != kWind_On)
                WarnInvalidState(w->state);
            w->SetState(kWind_FadingOut);
            fading.push_back(w);
        }
        active.clear();
    } else {
        for (WindInstance* w : fading) {
            if (w->state != kWind_FadingOut)
                WarnInvalidState(w->state);
            w->SetState(kWind_FadingIn);
            active.push_back(w);
        }
        fading.clear();
    }
    enabled = enable;
}

// @func 0x004ACC34 WindSystem::HasSourceFor
bool WindSystem::HasSourceFor(const entity::Entity* owner) const
{
    for (const WindInstance* w : active) {
        if (w->owner == owner)
            return true;
    }
    for (const WindInstance* w : fading) {
        if (w->owner == owner)
            return true;
    }
    return false;
}

// @func 0x004ACB90 RemoveFromPointerArray
void RemoveFromPointerArray(std::vector<WindSystem*>& array, WindSystem* value)
{
    const size_t originalCount = array.size();
    size_t count = originalCount;
    for (size_t i = 0; i < originalCount && i < count; ++i) {
        if (array[i] == value) {
            array[i] = array[originalCount - 1];
            --count;
        }
    }
    array.resize(count);
}

// @func 0x004AE360 InitThrowCollectibleParams
void InitThrowCollectibleParams(ThrowCollectibleParams& params)
{
    const float* offset = g_throwFromSpawnerOffset.Get();
    params = ThrowCollectibleParams{};
    params.offset.x = offset[0];
    params.offset.y = offset[1];
    params.offset.z = offset[2];
}

// TODO(0x004AED50 ThrowCollectibles): picks the count, then spawns and
// launches the collectible entities around the spawner.
void ThrowCollectibles(const ThrowCollectibleParams& params)
{
    (void)params;
}

void SetDefaultWindDirection(const ape::Vec3& direction)
{
    const float value[3] = { direction.x, direction.y, direction.z };
    g_throwFromSpawnerOffset.SetVec3(value);
}

// @func 0x004AFCA4 GlobalWindStrength
// NOTE: 0x010C2478 is the value of Game.Economy.ThrowCollectible.BoltIncreasePercent.
float GlobalWindStrength()
{
    return g_throwBoltIncreasePercent.Get();
}

void SetGlobalWindStrength(float strength)
{
    g_throwBoltIncreasePercent.SetFloat(strength);
}

// The two cached entity definitions are looked up on first use.
// @func 0x004AE3D0 CacheWindResourceA
entity::EntityDef* CacheWindResourceA()
{
    if (!g_windResourceA)
        g_windResourceA = entity::FindEntityDef(0x42361175u);
    return static_cast<entity::EntityDef*>(g_windResourceA);
}

// @func 0x004AE414 CacheWindResourceB
entity::EntityDef* CacheWindResourceB()
{
    if (!g_windResourceB)
        g_windResourceB = entity::FindEntityDef(0x02D45643u);
    return static_cast<entity::EntityDef*>(g_windResourceB);
}

// @func 0x004AE458 ResetWindGlobals
void ResetWindGlobals()
{
    g_windGlobal74 = 0;
    g_windGlobal2488 = 0;
    g_windResourceA = nullptr;
    g_windResourceB = nullptr;
    g_windGlobal80 = 0;
}

} // namespace sly
