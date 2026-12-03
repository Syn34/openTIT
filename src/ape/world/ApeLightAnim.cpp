// openTIT - Animated lights (see ApeLightAnim.h).
#include "ape/world/ApeLightAnim.h"

#include "agl/AglRenderTarget.h"
#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTFreeList.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSceneSetup.h"
#include "ape/world/ApeTags.h"
#include "ape/world/ApeVisTable.h"

#include <cmath>
#include <cstring>

namespace ape::world {

namespace {

// Tag set holding the light animation (the console keeps the id in a
// global, 0x00F88954). NOTE: the set's name is unknown.
constexpr uint32_t kTagSet_LightAnim = 0x83A25112u;

// Keys of the set (upper-case name hashes). NOTE: the names of the mode
// and radius keys are unknown.
constexpr uint32_t kTag_AnimMode             = 0x35D6D9D4u;   // int, ApeLightAnimMode
constexpr uint32_t kTag_IntensityOffset      = 0xA4BDE666u;
constexpr uint32_t kTag_IntensityAmplitude   = 0xEF8EE9B0u;   // the top level, offset included
constexpr uint32_t kTag_IntensityPeriod      = 0xA669F794u;
constexpr uint32_t kTag_IntensityVariance    = 0x4F725384u;
constexpr uint32_t kTag_IntensityRandomStart = 0x8106136Cu;   // bool
constexpr uint32_t kTag_LinkRadius           = 0xA350B65Fu;   // local lights only

constexpr float kDefaultLinkRadius = 25.0f;
// Width of the band at the edge of the link radius in which a static
// light's animation slows down.
constexpr float kLinkFadeBand = 5.0f;
// Link radius of ambient and directional lights.
constexpr float kGlobalLinkRadius = 10000.0f;
constexpr float kTwoPi = 6.2831855f;
constexpr float kPi = 3.1415927f;

ApeLightAnimManager s_manager;   // 0x01194ED0

const ApeTagData* FindLightAnimTags(const ApeObj& object)
{
    const ApeTagBlock* tags = object.GetTags();
    if (!tags)
        return nullptr;
    for (int i = 0; i < ApeTagBlock::kMaxEntries && tags->entries[i]; ++i) {
        if (tags->entries[i]->id == kTagSet_LightAnim)
            return tags->entries[i];
    }
    return nullptr;
}

// Value of `key` in a packed tag table (keys ascending), or null.
const uint8_t* FindTagValue(const ApeTagData& table, uint32_t key)
{
    for (uint16_t i = 0; i < table.count; ++i) {
        if (table.keys[i] == key)
            return table.values + table.valueOffsets[i];
        if (table.keys[i] > key)
            break;
    }
    return nullptr;
}

template <class T>
bool ReadTag(const ApeTagData& table, uint32_t key, T& out)
{
    const uint8_t* value = FindTagValue(table, key);
    if (!value)
        return false;
    std::memcpy(&out, value, sizeof(T));
    return true;
}

// Cosine with the engine's parabolic sine approximation, any angle.
float ParabolicCos(float angle)
{
    const float half = angle >= 0.0f ? kPi : -kPi;
    const float shifted = angle + half;
    float x = shifted - float(int64_t(shifted / kTwoPi)) * kTwoPi - half;
    x += kPi * 0.5f;
    if (x > kPi)
        x -= kTwoPi;
    const float y = x * 1.2732395f + x * -0.40528473f * std::fabs(x);
    return (y * std::fabs(y) - y) * 0.225f + y;
}

// Reads the animation parameters and the link radius from the light's tag
// set; global lights (types 0 and 1) link over the whole world.
// @func 0x00591410 ReadLightAnimTags
void ReadLightAnimTags(ApeLightAnim& anim, const ApeTagData* tags, int32_t lightType)
{
    if (tags) {
        ReadTag(*tags, kTag_AnimMode, anim.mode);
        ReadTag(*tags, kTag_IntensityOffset, anim.offset);
        float top;
        if (ReadTag(*tags, kTag_IntensityAmplitude, top))
            anim.amplitude = top - anim.offset;
        if (ReadTag(*tags, kTag_IntensityPeriod, anim.period) && anim.period == 0.0f)
            anim.offset = 0.0f;   // NOTE: a zero period also clears the offset (console behaviour)
        ReadTag(*tags, kTag_IntensityVariance, anim.variance);
        uint8_t randomStart;
        if (ReadTag(*tags, kTag_IntensityRandomStart, randomStart) && randomStart)
            anim.time = RandomUnit(g_gameRandom) * anim.period;
    }

    if (lightType == 0 || lightType == 1) {
        anim.linkRadius = kGlobalLinkRadius;
        anim.linkRadiusSq = kGlobalLinkRadius * kGlobalLinkRadius;
        anim.fullRateRadiusSq = anim.linkRadiusSq - 1.0f;
        return;
    }
    float radius = kDefaultLinkRadius;
    if (tags)
        ReadTag(*tags, kTag_LinkRadius, radius);
    anim.linkRadius = radius;
    anim.linkRadiusSq = radius * radius;
    anim.fullRateRadiusSq = (radius - kLinkFadeBand) * (radius - kLinkFadeBand);
}

// Binds a record to its light: owner, definition, dynamic flag, bounds and
// the tag parameters.
// @func 0x00591820 InitLightAnim
void InitLightAnim(ApeLightAnim& anim, ApeLightInstance& light)
{
    anim.light = &light;
    anim.def = light.GetDef();
    anim.dynamic = light.IsDynamic();
    if (light.m_lightType == 0 || light.m_lightType == 1)
        anim.bounds = {0.0f, 0.0f, 0.0f, kGlobalLinkRadius};
    else
        anim.bounds = light.m_worldBounds;
    ReadLightAnimTags(anim, FindLightAnimTags(light), light.m_lightType);
}

// Brings the light's hierarchy up to date, appends a record for it and
// gives the light its starting intensity (the inline body shared by
// SetupLightList and AddLightToAnimList).
void AppendLightAnim(std::vector<ApeLightAnim>& list, ApeLightInstance& light)
{
    ApeObj* root = light.GetRoot();
    root->MarkDirty();
    root->UpdateWorld(false, false);

    light.m_animSlot = static_cast<uint16_t>(list.size());
    ApeLightAnim& anim = list.emplace_back();
    anim.randomFrom = RandomUnit(g_gameRandom);
    anim.randomTo = RandomUnit(g_gameRandom);
    InitLightAnim(anim, light);
    anim.Apply(0.0f);
}

} // namespace

ApeLightAnimManager& GetLightAnimManager()
{
    return s_manager;
}

void ApeLightAnim::Advance(float dt)
{
    switch (mode) {
    case kLightAnim_Once:
        if (period > 0.0f) {
            time += dt;
            if (time > period)
                time = period;
        }
        break;
    case kLightAnim_Loop:
        time += dt;
        if (period > 0.0f) {
            while (time > period)
                time -= period;
        }
        break;
    case kLightAnim_PingPong:
        if (period <= 0.0f)
            break;
        if (reversing) {
            time -= dt;
            if (time < 0.0f) {
                time = -time;
                reversing = false;
            }
        } else {
            time += dt;
            if (time > period) {
                while (time > period)
                    time -= period;
                time = period - time;
                reversing = true;
            }
        }
        break;
    case kLightAnim_Random:
        time += dt;
        if (period > 0.0f) {
            if (time > period) {
                randomFrom = randomTo;
                randomTo = RandomUnit(g_gameRandom);
            }
            while (time > period)
                time -= period;
        }
        break;
    default:
        break;
    }
}

float ApeLightAnim::Evaluate()
{
    const float r = RandomUnit(g_gameRandom);
    const float noise = (r * r - 0.5f) * 2.0f * variance;
    if (period <= 0.0f)
        return offset;

    const float t = std::fmin(std::fmax(time, 0.0f), period);
    float level;
    switch (mode) {
    case kLightAnim_PingPong:
        level = offset + amplitude * (ParabolicCos(t * kTwoPi / period) + 1.0f) * 0.5f + noise;
        break;
    case kLightAnim_Random: {
        const float u = t / period;
        level = offset + ((1.0f - u) * randomFrom + u * randomTo) * amplitude;
        break;
    }
    default:
        level = offset + amplitude * t / period + noise;
        break;
    }
    return level < 0.0f ? 0.0f : level;
}

void ApeLightAnim::Apply(float dt)
{
    Advance(dt);
    const float intensity = std::sqrt(Evaluate());
    if (light->m_intensity == intensity)
        return;
    light->m_intensity = intensity;
    if (light->m_lightType != 2)
        MarkAllLightsChanged();
    light->OnBoundsChanged();
}

// @func 0x00591948 IsAnimatedLight
bool IsAnimatedLight(const ApeLightInstance& light, bool requireVisible)
{
    if (light.GetDrawMode() == 1)
        return false;
    if (requireVisible && !light.IsVisible())
        return false;
    return FindLightAnimTags(light) != nullptr;
}

// @func 0x00591A30 SetupLightList
void SetupLightList()
{
    // Animated lights in pool order (the console collects at most 1024).
    std::vector<ApeLightInstance*> animated;
    ApeTListAllocator<ApeLightInstance>::GetAllocator().ForEach([&](ApeLightInstance* light) {
        if (IsAnimatedLight(*light, true))
            animated.push_back(light);
    });

    auto* list = new std::vector<ApeLightAnim>();
    list->reserve(animated.size() + 256);   // room for lights cloned later
    s_manager.list = list;
    for (ApeLightInstance* light : animated)
        AppendLightAnim(*list, *light);
}

// @func 0x005965BC ReleaseLightList
void ReleaseLightList()
{
    std::vector<ApeLightAnim>* list = s_manager.list;
    if (!list)
        return;
    while (!list->empty())
        RemoveLightFromAnimList(*list->back().light);
    delete list;
    s_manager.list = nullptr;
}

// @func 0x00597158 UpdateLightAnimations
void UpdateLightAnimations(float dt)
{
    std::vector<ApeLightAnim>* list = s_manager.list;
    if (!list || list->empty())
        return;
    if (!(GetUpdateMasks().render & (1u << s_manager.updateMaskBit)))
        return;

    const agl::AglRenderTarget* view = agl::GetCurrentView();
    const Vec3& eye = view->camera.translation;
    const Vec4& nearPlane = view->frustum.planes[4];
    for (ApeLightAnim& anim : *list) {
        float step = dt;
        if (!anim.dynamic) {
            // Static lights rest while the camera is out of reach or the
            // light is behind the near plane.
            const float dx = anim.bounds.x - eye.x;
            const float dy = anim.bounds.y - eye.y;
            const float dz = anim.bounds.z - eye.z;
            const float distSq = dx * dx + dy * dy + dz * dz;
            if (distSq > anim.linkRadiusSq)
                continue;
            const float side = nearPlane.x * anim.bounds.x + nearPlane.y * anim.bounds.y +
                               nearPlane.z * anim.bounds.z + nearPlane.w + anim.bounds.w;
            if (side < 0.0f)
                continue;
            if (distSq > anim.fullRateRadiusSq)
                step *= std::fmin((anim.linkRadius - std::sqrt(distSq)) / kLinkFadeBand, 1.0f);
        }
        anim.Apply(step);
    }
}

// @func 0x005A2528 AddLightToAnimList
void AddLightToAnimList(ApeLightInstance& light)
{
    if (!IsAnimatedLight(light, false) || !s_manager.list)
        return;
    AppendLightAnim(*s_manager.list, light);
}

void RemoveLightFromAnimList(ApeLightInstance& light)
{
    std::vector<ApeLightAnim>* list = s_manager.list;
    const uint16_t slot = light.m_animSlot;
    if (!list || slot == 0xFFFF)
        return;
    light.m_animSlot = 0xFFFF;
    list->erase(list->begin() + slot);
    for (size_t i = slot; i < list->size(); ++i)
        (*list)[i].light->m_animSlot = static_cast<uint16_t>(i);
}

} // namespace ape::world
