// openTIT - Light linking (see ApeLightLink.h).
#include "ape/world/ApeLightLink.h"

#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "ape/core/ApeSystem.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeVisTable.h"
#include "ape/world/ApeWorldHooks.h"
#include "ape/world/ApeWorldMath.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <vector>

namespace ape::world {

namespace {

using agl::AglLight;

// Light flag: the global lights of the link have been chosen.
constexpr uint8_t kLinkFlag_GlobalsChosen = 0x80;
// Light data type of an unused entry.
constexpr uint8_t kLightSlot_Unused = 3;
// Light types (ApeLightInstance::m_lightType / ApeLightRecord::type).
constexpr int32_t kLightType_Ambient = 0;
constexpr int32_t kLightType_Directional = 1;
constexpr uint8_t kLightType_Point = 2;
// Directional lights kept per object (the selection itself has room for
// three; NOTE: the console keeps only the brightest one).
constexpr int kMaxDirectionalCandidates = 3;
constexpr int kMaxDirectionalLights = 1;
// Local light candidates gathered per object.
constexpr int kMaxLocalCandidates = 12;

const Vec3 kUnusedLightPosition = {1.0f, 0.0f, 0.0f, 0.0f};   // 0x01164B50 (x axis)

AglLight* LinkOf(const ApeRenderObj& obj)
{
    return reinterpret_cast<AglLight*>(obj.m_lightLink);
}

void SetXYZ(float out[4], float x, float y, float z)
{
    out[0] = x;
    out[1] = y;
    out[2] = z;
}

// Perceived strength of a directional light, used to rank them.
float DirectionalStrength(const ApeLightInstance& light)
{
    const Vec3& c = light.m_color;
    return light.m_intensity * light.m_intensity * std::sqrt(c.x * c.x + c.y * c.y + c.z * c.z);
}

// Chooses the ambient light and the brightest directional light that
// share a light group with the object (once, until the selection is
// invalidated).
// @func 0x00581D48 SelectGlobalLights
void SelectGlobalLights(ApeRenderObj& obj)
{
    AglLight& link = *LinkOf(obj);
    if (link.flags & kLinkFlag_GlobalsChosen)
        return;
    link.flags |= kLinkFlag_GlobalsChosen;
    link.ambientLight = nullptr;

    // Directional candidates, brightest first.
    const ApeLightInstance* directional[kMaxDirectionalCandidates] = {};
    int count = 0;
    ApeLightTable& table = GetLightTable();
    for (size_t i = size_t(table.globalNext) + 1; i < table.records.size(); ++i) {
        const auto* light = static_cast<const ApeLightInstance*>(table.records[i].owner);
        if (!light || !(obj.m_lightGroupMask & light->m_lightGroupMask) || !light->IsVisible())
            continue;
        if (light->m_lightType == kLightType_Ambient) {
            link.ambientLight = light;   // the last one found wins
        } else if (light->m_lightType == kLightType_Directional && count < kMaxDirectionalCandidates) {
            const float strength = DirectionalStrength(*light);
            int at = count;
            while (at > 0 && strength >= DirectionalStrength(*directional[at - 1])) {
                directional[at] = directional[at - 1];
                --at;
            }
            directional[at] = light;
            ++count;
        }
        if (link.ambientLight && count == kMaxDirectionalCandidates)
            break;
    }

    count = std::min(count, kMaxDirectionalLights);
    link.lightCount = uint8_t(count);
    for (int i = 0; i < AglLight::kMaxLights; ++i) {
        link.globalLights[i] = i < count ? directional[i] : nullptr;
        link.localLights[i] = 0;
    }
    // The directional slot is reserved even when it stays empty.
    link.globalCount = kMaxDirectionalLights;
}

// Chooses the local lights for the free entries: the grid cells under the
// object give the candidates, which must share a light group with it and
// reach its bounds; the strongest (priority, then nearest) win.
// @func 0x00582290 SelectLocalLights
void SelectLocalLights(ApeRenderObj& obj)
{
    AglLight& link = *LinkOf(obj);
    ApeLightTable& table = GetLightTable();
    link.lightCount = link.globalCount;
    if (link.globalCount == AglLight::kMaxLights || table.localCount == 0)
        return;

    Aabb box;
    AabbTransform(box, obj.GetDef()->GetBounds(), obj.GetWorld());
    const Sphere& sphere = obj.m_worldBounds;
    int minX, maxX, minZ, maxZ;
    ComputeLightGridCells(sphere, minX, maxX, minZ, maxZ);

    struct Candidate {
        uint16_t record;
        uint32_t key;   // lower is better: (255 - priority) << 24 | distance squared
    };
    Candidate candidates[kMaxLocalCandidates];
    int candidateCount = 0;
    std::vector<uint8_t> visited(table.localCount, 0);

    auto outside = [](float v, float lo, float hi) {
        const float below = v - lo;
        const float above = v - hi;
        return (below >= 0.0f ? 0.0f : below * below) + (above >= 0.0f ? above * above : 0.0f);
    };

    const ApeLightGridCells& grid = table.grid;
    for (int x = minX; x <= maxX && candidateCount < kMaxLocalCandidates; ++x) {
        for (int z = minZ; z <= maxZ && candidateCount < kMaxLocalCandidates; ++z) {
            const ApeLightGridCells::Cell& cell = grid.cells[x][z];
            for (int n = 0; n < cell.count && candidateCount < kMaxLocalCandidates; ++n) {
                const uint16_t index = grid.lights[cell.first + n];
                if (index >= visited.size() || visited[index])
                    continue;
                visited[index] = 1;
                const ApeLightRecord& record = table.records[index];
                if (!(record.lightGroupMask & obj.m_lightGroupMask))
                    continue;
                // The light's range must reach the object's sphere...
                const float dx = sphere.x - record.bounds.x;
                const float dy = sphere.y - record.bounds.y;
                const float dz = sphere.z - record.bounds.z;
                const float distSq = dx * dx + dy * dy + dz * dz;
                const float reach = record.bounds.w + sphere.w;
                if (!(distSq < reach * reach))
                    continue;
                // ...and its box.
                const float boxDistSq = outside(record.bounds.x, box.min.x, box.max.x) +
                                        outside(record.bounds.y, box.min.y, box.max.y) +
                                        outside(record.bounds.z, box.min.z, box.max.z);
                if (!(boxDistSq <= record.bounds.w * record.bounds.w))
                    continue;
                Candidate& c = candidates[candidateCount++];
                c.record = index;
                c.key = (uint32_t(0xFF - record.priority) << 24) | uint32_t(int32_t(distSq));
            }
        }
    }

    int slot = link.lightCount;
    const int freeSlots = AglLight::kMaxLights - slot;
    if (candidateCount > freeSlots) {
        // Take the best keys one by one (ties go to the later candidate).
        for (int pick = 0; pick < freeSlots; ++pick) {
            int best = candidateCount - 1;
            for (int j = candidateCount - 2; j >= 0; --j) {
                if (candidates[j].key < candidates[best].key)
                    best = j;
            }
            link.localLights[slot++] = uint16_t(candidates[best].record + 1);
            candidates[best] = candidates[candidateCount - 1];
            --candidateCount;
        }
    } else {
        for (int j = candidateCount - 1; j >= 0; --j)
            link.localLights[slot++] = uint16_t(candidates[j].record + 1);
    }
    link.lightCount = uint8_t(slot);
    for (int i = slot; i < AglLight::kMaxLights; ++i)
        link.localLights[i] = 0;
}

// Fills the ambient colour and the global entries of the light data.
// @func 0x00582848 FillGlobalLightData
void FillGlobalLightData(ApeRenderObj& obj)
{
    AglLight& link = *LinkOf(obj);
    SetXYZ(link.ambient, kWorldZero.x, kWorldZero.y, kWorldZero.z);
    if (const ApeLightInstance* ambient = link.ambientLight) {
        const float scale = std::fmin(ambient->m_intensity, 1.0f);
        SetXYZ(link.ambient, ambient->m_color.x * scale, ambient->m_color.y * scale,
               ambient->m_color.z * scale);
    }

    for (int i = 0; i < link.globalCount; ++i) {
        const ApeLightInstance* light = link.globalLights[i];
        if (!light) {
            link.type[i] = kLightSlot_Unused;
            SetXYZ(link.color[i], kWorldZero.x, kWorldZero.y, kWorldZero.z);
            SetXYZ(link.position[i], kUnusedLightPosition.x, kUnusedLightPosition.y, kUnusedLightPosition.z);
            continue;
        }
        link.type[i] = uint8_t(light->m_lightType);
        if (light->m_lightType != kLightType_Directional)
            continue;
        // Directional lights shine along their -Z axis.
        const Vec3& axis = light->GetWorld().zAxis;
        SetXYZ(link.position[i], -axis.x, -axis.y, -axis.z);
        SetXYZ(link.color[i], light->m_color.x, light->m_color.y, light->m_color.z);
        float* atten = link.attenuation[i];
        if (light->m_lightModel == 0) {
            atten[0] = light->m_atten[0];
            atten[1] = light->m_atten[1];
            atten[2] = light->m_atten[2];
        } else {
            atten[0] = light->m_atten[1];
            atten[1] = light->m_intensity / (light->m_atten[1] - light->m_atten[0]);
            atten[2] = 0.0f;
        }
        atten[3] = light->m_intensity;
    }
}

} // namespace

// Fills the local entries of the light data from the light records.
// @func 0x00582A84 FillLocalLightData
void FillLocalLightData(ApeRenderObj& obj)
{
    AglLight& link = *LinkOf(obj);
    const ApeLightTable& table = GetLightTable();
    for (int i = link.globalCount; i < AglLight::kMaxLights; ++i) {
        if (link.localLights[i] == 0) {
            link.type[i] = kLightSlot_Unused;
            SetXYZ(link.color[i], kWorldZero.x, kWorldZero.y, kWorldZero.z);
            SetXYZ(link.position[i], kUnusedLightPosition.x, kUnusedLightPosition.y, kUnusedLightPosition.z);
            continue;
        }
        const ApeLightRecord& record = table.records[link.localLights[i] - 1];
        link.type[i] = record.type;
        if (record.type != kLightType_Point)
            continue;
        SetXYZ(link.position[i], record.bounds.x, record.bounds.y, record.bounds.z);
        SetXYZ(link.color[i], record.color[0], record.color[1], record.color[2]);
        link.attenuation[i][0] = record.attenuation.x;
        link.attenuation[i][1] = record.attenuation.y;
        link.attenuation[i][2] = record.attenuation.z;
        link.attenuation[i][3] = record.attenuation.w;
    }
}

namespace {

// Full re-evaluation: new selection and fresh light data.
void RelinkObject(ApeRenderObj& obj)
{
    LinkOf(obj)->linkStamp = g_lightChangeStamp;
    SelectGlobalLights(obj);
    SelectLocalLights(obj);
    FillGlobalLightData(obj);
    FillLocalLightData(obj);
}

void RefreshLightData(ApeRenderObj& obj)
{
    FillGlobalLightData(obj);
    FillLocalLightData(obj);
    LinkOf(obj)->linkStamp = g_lightChangeStamp;
}

} // namespace

// @func 0x00583518 UpdateLightLinks
void UpdateLightLinks()
{
    ApeLightTable& table = GetLightTable();
    ApeLightGridCells& grid = table.grid;
    if (grid.stamp == g_lightChangeStamp)
        return;
    grid.stamp = g_lightChangeStamp;

    constexpr int kSize = ApeLightGridCells::kSize;
    // Per cell list of the active local lights touching it.
    std::vector<uint16_t> cellLights[kSize][kSize];
    for (uint16_t index = 0; index < table.localCount; ++index) {
        const ApeLightRecord& record = table.records[index];
        if (!(record.flags3E & kLightRecord_Active))
            continue;
        int minX, maxX, minZ, maxZ;
        ComputeLightGridCells(record.bounds, minX, maxX, minZ, maxZ);
        for (int x = minX; x <= maxX; ++x) {
            for (int z = minZ; z <= maxZ; ++z)
                cellLights[x][z].push_back(index);
        }
    }

    // Packs the lists into the shared index array (as many as fit).
    int used = 0;
    for (int x = 0; x < kSize; ++x) {
        for (int z = 0; z < kSize; ++z) {
            const std::vector<uint16_t>& lights = cellLights[x][z];
            ApeLightGridCells::Cell& cell = grid.cells[x][z];
            cell.first = uint16_t(used);
            cell.count = uint16_t(lights.size());
            // NOTE: like the console, the count is kept even when the array
            // fills up (later cells then read the last entries).
            for (uint16_t index : lights) {
                if (used < ApeLightGridCells::kMaxEntries)
                    grid.lights[used++] = index;
            }
        }
    }
}

// @func 0x005832FC UpdateObjectLightLink
void UpdateObjectLightLink(ApeRenderObj* obj)
{
    if (obj->m_lightGroupMask == 0)
        return;
    if (!obj->m_lightLink) {
        if (!g_worldRenderHooks.createLightLink)
            return;
        obj->m_lightLink = g_worldRenderHooks.createLightLink();
        obj->OnBoundsChanged();
        RelinkObject(*obj);
        return;
    }

    AglLight& link = *LinkOf(*obj);
    if (link.linkStamp == g_lightChangeStamp) {
        FillLocalLightData(*obj);
        return;
    }
    if (!(link.flags & kLinkFlag_GlobalsChosen)) {
        RelinkObject(*obj);
        return;
    }
    if (link.linkStamp < g_globalLightsChanged) {
        link.flags &= uint8_t(~kLinkFlag_GlobalsChosen);
        RelinkObject(*obj);
        return;
    }
    if (link.linkStamp < g_localLightsChanged) {
        RelinkObject(*obj);
        return;
    }

    // Objects are spread over the update phases: the light data is
    // refreshed when the object's phase comes round.
    const uint8_t phases = g_engineConfig.field_099;
    if (phases != 0) {
        const int elapsed = uint8_t(g_lightChangeStamp - link.linkStamp);
        const int phase = int(link.updatePhase) - std::min<int>(elapsed, phases);
        if (phase >= 0) {
            link.updatePhase = uint8_t(phase);
            RefreshLightData(*obj);
            return;
        }
        link.updatePhase = uint8_t(phase + phases);
    }

    // Otherwise by camera distance: near objects choose their lights
    // again, mid-range ones refresh the light data, far ones only follow
    // requests to re-evaluate all lights.
    const Vec3& eye = agl::GetRenderingView()->camera.translation;
    const Vec3& pos = obj->GetWorld().translation;
    const float dx = eye.x - pos.x;
    const float dy = eye.y - pos.y;
    const float dz = eye.z - pos.z;
    const float distSq = dx * dx + dy * dy + dz * dz;
    if (!(distSq > g_lightNoRescanDistSq)) {
        RelinkObject(*obj);
        return;
    }
    if (distSq < g_lightNoUpdateDistSq) {
        RefreshLightData(*obj);
        return;
    }
    if (link.linkStamp < g_allLightsChanged)
        FillGlobalLightData(*obj);
    link.linkStamp = g_lightChangeStamp;
}

void InvalidateLightSelection(AglLightLink* link)
{
    if (link)
        reinterpret_cast<AglLight*>(link)->flags &= uint8_t(~kLinkFlag_GlobalsChosen);
}

} // namespace ape::world
