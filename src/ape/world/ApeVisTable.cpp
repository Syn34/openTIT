// openTIT - Instance draw records (0x0057A1D8-0x0057A770, 0x00582F3C).
#include "ape/world/ApeVisTable.h"

#include "ape/core/ApeSystem.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeRenderNode.h"
#include "ape/world/ApeScene.h"
#include "ape/world/ApeSkeleton.h"

#include "agl/AglParticleProps.h"
#include "ape/math/ApeBounds.h"
#include "ape/math/ApeMatrixOps.h"

#include <algorithm>
#include <vector>

namespace ape::world {

namespace {

constexpr uint32_t kDefaultVisRecords = 0x1000;

void ResetRecord(ApeVisRecord& record, ApeRenderObj* owner)
{
    record = ApeVisRecord();
    record.world.xAxis = { 1.0f, 0.0f, 0.0f, 0.0f };
    record.world.yAxis = { 0.0f, 1.0f, 0.0f, 0.0f };
    record.world.zAxis = { 0.0f, 0.0f, 1.0f, 0.0f };
    record.world.translation = { 0.0f, 0.0f, 0.0f, 0.0f };
    record.owner = owner;
}

bool HasVisRecordType(const ApeObj& obj)
{
    return obj.GetType() == kObjType_GeomInstance || obj.GetType() == kObjType_EmitterInstance;
}

} // namespace

ApeVisTable& GetVisTable()
{
    static ApeVisTable s_table;
    if (s_table.records.empty()) {
        const uint32_t count = g_engineConfig.field_154 ? g_engineConfig.field_154 : kDefaultVisRecords;
        s_table.records.resize(count);
        s_table.geomCount = 0;
        s_table.emitterNext = static_cast<uint16_t>(count - 1);
    }
    return s_table;
}

// @func 0x0057A46C LinkVisRecord
void LinkVisRecord(uint16_t index)
{
    ApeVisTable& table = GetVisTable();
    ApeRenderObj* owner = table.records[index].owner;
    ApeRenderNode* node = owner ? GetRenderNodeOf(*owner) : nullptr;
    if (!node)
        return;
    ApeVisRecord* record = nullptr;
    if (HasVisRecordType(*owner) && owner->m_visSlot != 0xFFFF)
        record = &table.records[owner->m_visSlot];
    node->visRecord = record;
}

// @func 0x0057A53C AllocVisRecord
void AllocVisRecord(ApeRenderObj& obj)
{
    ApeVisTable& table = GetVisTable();
    // NOTE: the console lets the two kinds run into each other when the table is full; here the object is not drawn.
    if (table.geomCount >= table.emitterNext)
        return;
    uint16_t index;
    if (obj.GetType() == kObjType_GeomInstance)
        index = table.geomCount++;
    else if (obj.GetType() == kObjType_EmitterInstance)
        index = table.emitterNext--;
    else
        return;
    obj.m_visSlot = index;
    ResetRecord(table.records[index], &obj);
    LinkVisRecord(index);
}

// @func 0x0057A1D8 MoveVisRecord
void MoveVisRecord(uint16_t index, uint16_t from)
{
    ApeVisTable& table = GetVisTable();
    ApeVisRecord& record = table.records[index];
    if (record.owner)
        record.owner->m_visSlot = 0xFFFF;
    if (index == from) {
        ResetRecord(record, nullptr);
        return;
    }
    record = table.records[from];
    if (record.owner)
        record.owner->m_visSlot = index;
}

void ReleaseVisRecord(ApeRenderObj& obj)
{
    const uint16_t slot = obj.m_visSlot;
    if (slot == 0xFFFF)
        return;
    ApeVisTable& table = GetVisTable();
    if (obj.GetType() == kObjType_GeomInstance) {
        // The last geometry record fills the hole.
        const uint16_t last = static_cast<uint16_t>(table.geomCount - 1);
        MoveVisRecord(slot, last);
        if (slot != last)
            LinkVisRecord(slot);
        --table.geomCount;
    } else if (obj.GetType() == kObjType_EmitterInstance) {
        // Emitters grow downwards: the lowest emitter record fills the hole.
        const uint16_t first = static_cast<uint16_t>(table.emitterNext + 1);
        MoveVisRecord(slot, first);
        if (slot != first)
            LinkVisRecord(slot);
        ++table.emitterNext;
    }
}

// @func 0x00582F3C ApeRenderObj::SyncVisRecord
void ApeRenderObj::SyncVisRecord()
{
    if (m_visSlot == 0xFFFF)
        return;
    Matrix34& world = GetVisTable().records[m_visSlot].world;
    world.xAxis = { m_world.xAxis.x, m_world.xAxis.y, m_world.xAxis.z, world.xAxis.pad };
    world.yAxis = { m_world.yAxis.x, m_world.yAxis.y, m_world.yAxis.z, world.yAxis.pad };
    world.zAxis = { m_world.zAxis.x, m_world.zAxis.y, m_world.zAxis.z, world.zAxis.pad };
    world.translation = { m_world.translation.x, m_world.translation.y, m_world.translation.z,
                          world.translation.pad };
}

// @func 0x00579C50 FillVisRecord
void FillVisRecord(ApeVisRecord& record, ApeRenderObj& obj)
{
    const ApeDef* def = obj.GetDef();
    const bool visible = obj.IsVisible();
    const bool shadow = visible && (obj.m_flags142 & 0x80) && (obj.m_flags142 & 0x40);
    const bool custom = (obj.m_flags & kObjFlag_C0) == kObjFlag_C0 || obj.m_renderCallback;

    const Matrix34& world = obj.GetWorld();
    record.world.xAxis = { world.xAxis.x, world.xAxis.y, world.xAxis.z, record.world.xAxis.pad };
    record.world.yAxis = { world.yAxis.x, world.yAxis.y, world.yAxis.z, record.world.yAxis.pad };
    record.world.zAxis = { world.zAxis.x, world.zAxis.y, world.zAxis.z, record.world.zAxis.pad };
    record.world.translation = { world.translation.x, world.translation.y, world.translation.z,
                                 record.world.translation.pad };
    record.bounds = obj.m_worldBounds;
    record.regionMask = obj.m_regionMask;
    record.drawDistSq = obj.m_drawDistSq;

    uint16_t flags = 0;
    if (visible)
        flags |= kVisRecord_Visible;
    if (def)
        flags |= kVisRecord_HasDef;
    if (obj.IsDynamic())
        flags |= kVisRecord_Dynamic;
    if (obj.GetSkeleton())
        flags |= kVisRecord_Skeleton;
    if (obj.m_lightGroupMask)
        flags |= kVisRecord_LightGroup;
    if (shadow)
        flags |= kVisRecord_Shadow;
    if (custom)
        flags |= kVisRecord_Custom;
    record.flags = flags;
    record.lightGroupMask = obj.m_lightGroupMask;
    record.lightLink = obj.m_lightLink;

    // Half size of the definition's box (of the bounding sphere's box
    // without one); a skeleton can reach further by its root offset.
    Aabb box;
    if (def)
        box = def->GetBounds();
    else
        AabbFromSphere(box, obj.m_worldBounds);
    float half[3] = { (box.max.x - box.min.x) * 0.5f, (box.max.y - box.min.y) * 0.5f,
                      (box.max.z - box.min.z) * 0.5f };
    if (flags & kVisRecord_Skeleton) {
        const ApeSkeleton* skeleton = obj.GetSkeleton();
        Vec3 offset = skeleton->bones[0].local->translation;
        Matrix34RotateVectorInPlace(offset, world);
        const float grow = std::max(offset.z, std::max(offset.x, offset.y));
        for (float& h : half)
            h += grow;
    }
    record.halfExtents[0] = half[0];
    record.halfExtents[1] = half[1];
    record.halfExtents[2] = half[2];

    record.lodDist[1] = 0.0f;
    record.opacity = obj.m_opacity;
    record.lodDist[2] = 0.0f;
    if (!def) {
        record.nearFadeDist = 0.0f;
        record.nearFadeRange = 0;
        record.minNearFadeAlpha = 0;
        record.lodCount = 1;
        record.lodDist[0] = 1.0f;
    } else if (def->GetType() == kObjType_GeomDef) {
        const auto* geom = static_cast<const ApeGeomDef*>(def);
        record.lodDist[0] = 0.0f;
        record.nearFadeDist = geom->m_nearZFadeDist;
        record.nearFadeRange = uint16_t(int64_t(geom->m_nearZFadeRange / 100.0f * 65535.0f));
        record.minNearFadeAlpha = uint16_t(int64_t(geom->m_minNearFadeAlpha * 65535.0f));
        record.lodCount = geom->m_lodCount;
        for (int i = 0; i < 3 && i < geom->m_lodCount; ++i)
            record.lodDist[i] = geom->m_lods[i].switchDist;
    } else {
        // Emitters: one "LOD" up to the far cull distance of their properties.
        const auto* emitter = static_cast<const ApeEmitterDef*>(def);
        record.nearFadeDist = 0.0f;
        record.nearFadeRange = 0;
        record.minNearFadeAlpha = 0;
        record.lodCount = 1;
        record.lodDist[0] = emitter->m_particleDef ? -emitter->m_particleDef->emitterFarCull : 0.0f;
    }

    record.shadowMesh = nullptr;
    if (shadow && def) {
        const auto* geom = static_cast<const ApeGeomDef*>(def);
        record.shadowMesh = geom->m_lods[geom->m_shadowLod].mesh;
        record.shadowZCullDist = geom->m_shadowZCullDist;
    }
}

void RefreshVisRecord(ApeRenderObj& obj)
{
    if (obj.m_visSlot == 0xFFFF && obj.IsVisible())
        AllocVisRecord(obj);
    if (obj.m_visSlot != 0xFFFF)
        FillVisRecord(GetVisTable().records[obj.m_visSlot], obj);
}

namespace {
// NOTE: the console's queue has a fixed capacity (objects past it are not
// queued); this one grows.
std::vector<ApeRenderObj*> g_visUpdateQueue;   // 0x0116BD08
} // namespace

void QueueVisRecordUpdate(ApeRenderObj& obj)
{
    g_visUpdateQueue.push_back(&obj);
    obj.m_flags |= kObjFlag_VisQueued;
}

// PC: an object destroyed before the end of the frame leaves the queue (its
// entry would be read after the object is gone).
static void ForgetVisRecordUpdate(ApeRenderObj& obj)
{
    if (!(obj.m_flags & kObjFlag_VisQueued))
        return;
    g_visUpdateQueue.erase(std::remove(g_visUpdateQueue.begin(), g_visUpdateQueue.end(), &obj),
                           g_visUpdateQueue.end());
    obj.m_flags &= ~kObjFlag_VisQueued;
}

void FlushVisRecordUpdates()
{
    for (ApeRenderObj* obj : g_visUpdateQueue) {
        RefreshVisRecord(*obj);
        obj->m_flags &= ~kObjFlag_VisQueued;
    }
    g_visUpdateQueue.clear();
}

// Objects changed while a scene loads refresh their record at once; later
// changes are queued for the end of the frame (once per object). Then the
// bounds go to the render node as for every object.
void RefreshVisRecordOnBoundsChange(ApeRenderObj& obj)
{
    if (IsSceneLoading())
        RefreshVisRecord(obj);
    else if (!(obj.m_flags & kObjFlag_VisQueued))
        QueueVisRecordUpdate(obj);
    obj.ApeObj::OnBoundsChanged();
}

// @func 0x005A0CD4 ApeGeomInstance::OnBoundsChanged
void ApeGeomInstance::OnBoundsChanged()
{
    RefreshVisRecordOnBoundsChange(*this);
}

// @func 0x005A46FC ApeEmitterInstance::OnBoundsChanged
void ApeEmitterInstance::OnBoundsChanged()
{
    RefreshVisRecordOnBoundsChange(*this);
}

// @func 0x005A0158 ApeGeomInstance::~ApeGeomInstance
// @func 0x005A0268 ApeGeomInstance::~ApeGeomInstance (deleting)
ApeGeomInstance::~ApeGeomInstance()
{
    ForgetVisRecordUpdate(*this);
    ReleaseVisRecord(*this);
}

uint32_t g_lightChangeStamp = 0;
uint32_t g_localLightsChanged = 0;
uint32_t g_allLightsChanged = 0;

// @func 0x005913E0 MarkAllLightsChanged
void MarkAllLightsChanged()
{
    g_allLightsChanged = g_lightChangeStamp;
}
uint32_t g_globalLightsChanged = 0;

ApeLightTable& GetLightTable()
{
    static ApeLightTable s_table;
    if (s_table.records.empty()) {
        // NOTE: the console sizes this table outside the ported code; the
        // record count of the draw record table is used here.
        const uint32_t count = g_engineConfig.field_154 ? g_engineConfig.field_154 : kDefaultVisRecords;
        s_table.records.resize(count);
        s_table.localCount = 0;
        s_table.globalNext = static_cast<uint16_t>(count - 1);
    }
    return s_table;
}

// @func 0x005A2024 MoveLightRecord
void MoveLightRecord(uint16_t index, uint16_t from)
{
    ApeLightTable& table = GetLightTable();
    ApeLightRecord& record = table.records[index];
    if (record.owner)
        record.owner->m_visSlot = 0xFFFF;
    if (index == from) {
        record.bounds = {};
        record.lightGroupMask = 0;
        record.owner = nullptr;
        return;
    }
    const uint8_t keptFlags = record.flags3E & 0x7F;
    record = table.records[from];
    record.flags3E = static_cast<uint8_t>((record.flags3E & 0x80) | keptFlags);
    if (record.owner)
        record.owner->m_visSlot = index;
}

// @func 0x005A31C8 SyncLightRecord
void SyncLightRecord(ApeLightInstance& light)
{
    ApeLightTable& table = GetLightTable();
    if (light.m_visSlot == 0xFFFF && light.IsVisible() && table.localCount < table.globalNext) {
        uint16_t slot;
        if (light.m_lightType == 2)
            slot = table.localCount++;
        else if (light.m_lightType == 0 || light.m_lightType == 1)
            slot = table.globalNext--;
        else
            slot = 0xFFFF;
        if (slot != 0xFFFF) {
            light.m_visSlot = slot;
            ApeLightRecord& record = table.records[slot];
            record.bounds = kWorldEmptySphere;
            record.lightGroupMask = 0;
            record.owner = &light;
        }
    }
    if (light.m_visSlot == 0xFFFF)
        return;

    ApeLightRecord& record = table.records[light.m_visSlot];
    const bool visible = light.IsVisible();
    record.bounds = light.m_worldBounds;
    // Hidden lights reach no object.
    record.lightGroupMask = visible ? light.m_lightGroupMask : 0;
    record.priority = light.m_priority;
    const bool active = visible && light.GetRefCount() > 0;
    record.flags3E = uint8_t((record.flags3E & ~kLightRecord_Active) | (active ? kLightRecord_Active : 0));
    record.type = uint8_t(light.m_lightType);
    record.color[0] = light.m_color.x;
    record.color[1] = light.m_color.y;
    record.color[2] = light.m_color.z;
    if (light.m_lightModel == 0) {
        record.attenuation = {light.m_atten[0], light.m_atten[1], light.m_atten[2], light.m_intensity};
    } else {
        record.attenuation = {light.m_atten[1], light.m_intensity / (light.m_atten[1] - light.m_atten[0]), 0.0f,
                              light.m_intensity};
    }
    if (const auto* def = static_cast<const ApeLightDef*>(light.GetDef())) {
        record.fadeDistSq = def->m_fadeDist * def->m_fadeDist;
        record.fadeScale = 1.0f / ((def->m_fadeDist * 2.0f - def->m_fadeRange) * def->m_fadeRange);
    }
}

// @func 0x005A21B4 ApeLightInstance::~ApeLightInstance
// @func 0x005A22AC ApeLightInstance::~ApeLightInstance (deleting)
ApeLightInstance::~ApeLightInstance()
{
    if (m_visSlot != 0xFFFF) {
        ApeLightTable& table = GetLightTable();
        if (m_lightType == 2) {
            MoveLightRecord(m_visSlot, static_cast<uint16_t>(table.localCount - 1));
            --table.localCount;
        } else if (m_lightType == 0 || m_lightType == 1) {
            MoveLightRecord(m_visSlot, static_cast<uint16_t>(table.globalNext + 1));
            ++table.globalNext;
        }
    }
    const auto* def = static_cast<const ApeLightDef*>(GetDef());
    if (def && def->m_lightType < 2)
        g_globalLightsChanged = g_lightChangeStamp;
    else
        g_localLightsChanged = g_lightChangeStamp;
}

// @func 0x005A3DC0 ApeEmitterInstance::~ApeEmitterInstance
// @func 0x005A3ED0 ApeEmitterInstance::~ApeEmitterInstance (deleting)
ApeEmitterInstance::~ApeEmitterInstance()
{
    ForgetVisRecordUpdate(*this);
    ReleaseVisRecord(*this);
}

} // namespace ape::world
