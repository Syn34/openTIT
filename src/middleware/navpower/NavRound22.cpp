#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavMover.h"

#include <algorithm>

#include "middleware/navpower/NavDebugDraw.h"
#include <new>
#include <vector>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "middleware/havok/hkMemory.h"
#include "middleware/navpower/BfxDebug.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavReplayRead.h"
#include "middleware/navpower/NavPlayback.h"
#include "middleware/navpower/NavSpaces.h"
#include "middleware/navpower/NavTune.h"
#include "middleware/navpower/NavRound26.h"

namespace navpower::r22 {


// @func 0x00A78B98 StoredPose::ToMatrix
void StoredPose::ToMatrix(small3::Mat44& out) const { small3::BuildTransform(out, rotation_18, position_C); }

uint32_t g_systemTick = 0;

// @func 0x0067FFE4 NotifyTick
void NotifyTick(TickReceiver* receiver) { receiver->OnTick(g_systemTick); }

// @func 0x0064EEB4 CreateSearchWorkspace
r18::SearchWorkspace* CreateSearchWorkspace(void* owner) {
    auto* ws = new (r8::Memory().Allocate(sizeof(r18::SearchWorkspace), r18::g_searchCategory)) r18::SearchWorkspace();
    ws->Init(owner);
    return ws;
}

Vec3 g_systemReferenceVector{};

// @func 0x0067A784 GetSystemReferenceVector
Vec3* GetSystemReferenceVector(Vec3* out) {
    *out = g_systemReferenceVector;
    return out;
}


// @func 0x0068765C StayTimer::Update
void StayTimer::Update(const Vec3& pos, float speed, float maxRadius, float dt) {
    const float dx = pos.x - anchor_4.x, dy = pos.y - anchor_4.y, dz = pos.z - anchor_4.z;
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (speed <= 1.0842022e-19f) {  // effectively standing still
        time_0 = 0.0f;
        return;
    }
    const float radius = std::min(speed * 2.0f * 0.0625f, maxRadius);
    if (radius >= dist) {
        time_0 += dt;
        return;
    }
    time_0 = 0.0f;
    anchor_4 = pos;
}

// @func 0x006708F8 CreateAsyncSimThread
async::AsyncSimThread* CreateAsyncSimThread(const async::AsyncSimThread::Config& config) {
    auto* thread = new async::AsyncSimThread(config);
    if (!thread->Started()) {
        delete thread;
        return nullptr;
    }
    return thread;
}

// @func 0x00686D8C ProjectOntoTrackedArea
Vec3 ProjectOntoTrackedArea(const AreaTracker& tracker, const Vec3& q, bool snapOnly) {
    const Vec3 onSegment = small3::ClosestPointOnSegment(tracker.segment_8, q);
    const Vec3 onArea = ClosestPointOnTrackedArea(tracker, onSegment);
    if (snapOnly) return onArea;
    return {onArea.x + (q.x - onSegment.x), onArea.y + (q.y - onSegment.y), onArea.z + (q.z - onSegment.z)};
}

// @func 0x0060EA04 ClosestPointOnTrackedArea
Vec3 ClosestPointOnTrackedArea(const AreaTracker& tracker, const Vec3& entry) {
    const Vec3 pos = tracker.source_30->ExitPoint(entry);
    const area::Area* area = tracker.areaRef_24 ? tracker.areaRef_24->area_20 : nullptr;
    // NOTE: the original passes a null area straight on; the port keeps the position then.
    if (!area) return pos;
    return spatial::ClosestPointOnArea(*area, pos, nullptr);
}

void NodeStorage::Release() {
    if (chain_4) {
        chain_4->FreeChunks();
        r8::Memory().Free(chain_4);
        return;
    }
    PooledNode* node = nodes_8;
    if (!node) return;
    node->owner_8->node_4 = nullptr;
    while (node) {
        PooledNode* next = node->next_4;  // read before Give overwrites the first word
        pool_0->Give(node);
        node = next;
    }
}

// @func 0x0065F3CC RecordNodeOwner::Release
void RecordNodeOwner::Release() {
    records_14.Clear();
    nodes_4.Release();
}

// @func 0x006689C0 ChainAndNodesOwner::Release
void ChainAndNodesOwner::Release() {
    if (chain_C) {
        chain_C->FreeChunks();
        r8::Memory().Free(chain_C);
    }
    chain_C = nullptr;
    if (nodes_10) {
        nodes_10->Release();
        r8::Memory().Free(nodes_10);
    }
    nodes_10 = nullptr;
}

}  // namespace navpower::r22

namespace navpower::r22 {


DebugOutput* g_debugOutput = nullptr;
uint32_t g_debugChannel = 0;

// @func 0x00670FF4 DebugPrintf
void DebugPrintf(const char* fmt, ...) {
    DebugOutput* out = g_debugOutput;
    if (!out || !out->sink_0 || !out->enabled_70) return;
    char buffer[0x450];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof buffer, fmt, args);
    va_end(args);
    out->sink_0->Write(&g_debugChannel, buffer);
}

// @func 0x006BA5D0 RepulsionAccumulator::Add
void RepulsionAccumulator::Add(const Vec3& direction, float scale) {
    const uint32_t mode = owner_4->tune_4->repulsionConstraintMode_9C;
    if (mode == 0) return;
    Vec3 v{direction.x * scale, direction.y * scale, direction.z * scale};
    const Vec3 n = mode == 1 ? r13::AxisDirection(small2::GetCurrentContextWord()) : normal_28;
    if (n.x != 0.0f || n.y != 0.0f || n.z != 0.0f) {
        const float d = v.x * n.x + v.y * n.y + v.z * n.z;
        v = Vec3{v.x - n.x * d, v.y - n.y * d, v.z - n.z * d};
    }
    sum_C = Vec3{sum_C.x + v.x, sum_C.y + v.y, sum_C.z + v.z};
}

// @func 0x00A7B0BC SmallArrayBase::Reserve
// NOTE: the original allocates through the thread's memory router (+0x2C); the port uses
// the router's heap allocator.
void SmallArrayBase::Reserve(int32_t numElements, int32_t elemSize) {
    hk::MemoryAllocator& heap = hk::MemoryRouter::getInstance().heap();
    void* fresh = heap.blockAlloc(numElements * elemSize);
    std::memcpy(fresh, data_0, size_t(size_4) * size_t(elemSize));
    if (!(capacityAndFlags_6 & kDontDeallocate))
        heap.blockFree(data_0, (capacityAndFlags_6 & kCapacityMask) * elemSize);
    data_0 = fresh;
    capacityAndFlags_6 = uint16_t((capacityAndFlags_6 & kUserFlag) | numElements);
}

// @func 0x00A7AF98 SmallArrayBase::Grow
void SmallArrayBase::Grow(int32_t elemSize) { Reserve(size_4 ? size_4 * 2 : 1, elemSize); }

uint32_t g_nextLinkReservationId = 0;

namespace {
// The custom link as the reservation sees it: replay id at +0x5C, usage record at +0x60.
struct ReservedLinkView : refs::ObjectWithBlock {
    uint8_t pad_8[0x5C - 0x8];
    uint32_t replayId_5C;
    LinkUsage* usage_60;
};
}  // namespace

// @func 0x006C07EC LinkReservation::LinkReservation
LinkReservation::LinkReservation(refs::ObjectWithBlock* link, bool silent) {
    refs::RefPtr ref{nullptr};
    ref.InitFromObject(link);
    link_8 = ref.block;
    released_C = silent;
    replayId_10 = g_nextLinkReservationId++;
    if (!link) return;
    auto* view = reinterpret_cast<ReservedLinkView*>(link);
    if (!silent) replay::LogCreateLinkReservation(view->replayId_5C, replayId_10);
    // The usage record (vtable 0x00F2C950) is created on first use.
    r13::EnsureLazyPair(reinterpret_cast<r13::LazyPairOwner*>(link));
    ++view->usage_60->reservations_8;
}

// @func 0x006A97D8 UseCustomLink
void UseCustomLink(refs::RefPtr& slot, refs::ObjectWithBlock* link) {
    if (!link) return;
    if (slot.block && slot.block->object_0) {
        auto* previous = reinterpret_cast<ReservedLinkView*>(slot.block->object_0);
        if (previous->usage_60 && previous->usage_60->users_4 > 0) --previous->usage_60->users_4;
    }
    r13::EnsureLazyPair(reinterpret_cast<r13::LazyPairOwner*>(link));
    slot.SetObject(link);  // NOTE: inline in the original, without the lock
    ++reinterpret_cast<ReservedLinkView*>(link)->usage_60->users_4;
}

// @func 0x006C23D8 LinkReservation::~LinkReservation
// @func 0x006C2248 LinkReservation::~LinkReservation  (deleting destructor)
LinkReservation::~LinkReservation() {
    if (!released_C) replay::LogDestroyLinkReservation(replayId_10);
    refs::RefBlock* block = link_8;
    // NOTE: the referenced object is a custom link; its usage record sits at +0x60.
    auto* link = block ? static_cast<ReservableLink*>(block->object_0) : nullptr;
    if (link && link->usage_60) --link->usage_60->reservations_8;
    if (block) refs::DropReference(block);
    link_8 = nullptr;
}

const int32_t* g_componentSlots = nullptr;

// @func 0x00676C64 ResourceHandlerTable::Register
bool ResourceHandlerTable::Register(uint32_t key, Handler handler, const void* versionCheck, const void* remove) {
    for (int32_t i = 0; i < count_4; ++i)
        if (entries_0[i].key == key) return false;
    if (count_4 == capacity_8) {
        const int32_t capacity = capacity_8 ? capacity_8 * 2 : 1;
        auto* grown = static_cast<Entry*>(r8::Memory().Allocate(sizeof(Entry) * capacity, category_C));
        for (int32_t i = 0; i < count_4; ++i) grown[i] = entries_0[i];
        r8::Memory().Free(entries_0);
        entries_0 = grown;
        capacity_8 = capacity;
    }
    entries_0[count_4++] = {key, handler, versionCheck, remove};
    return true;
}

// @func 0x00676A30 ResourceHandlerTable::AddResource
bool ResourceHandlerTable::AddResource(void* resource, uint32_t key, void* arg0, void* arg1) const {
    for (int32_t i = 0; i < count_4; ++i)
        if (entries_0[i].key == key) return entries_0[i].handler(resource, key, arg0, arg1);
    const uint32_t component = key >> 16;
    const char* name = ComponentName(static_cast<BfxComponent>(component));
    if (g_componentSlots && small::IsSlotUsed(g_componentSlots, int(component)))
        async::ReportError("AddResource(): component \"%s\" has no resource type 0x%04X registered!\n", name,
                           key & 0xFFFF);
    else
        async::ReportError("AddResource(): component \"%s\" has not been registered!\n", name);
    return false;
}

// @func 0x006752E0 OwnedObjectList::RemoveFirstUnkept
void OwnedObjectList::RemoveFirstUnkept() {
    Entry* const end = entries_4 + count_8;
    Entry* hit = entries_4;
    while (hit != end && hit->kept) ++hit;
    if (hit == end) return;
    delete hit->object;
    for (Entry* e = hit; e + 1 < end; ++e) *e = e[1];
    --count_8;
}

// @func 0x00A78ED0 PoseWithRotation78::ToMatrix
void PoseWithRotation78::ToMatrix(small3::Mat44& out) const {
    small3::BuildTransform(out, rotation_78, Vec3{0.0f, 0.0f, 0.0f});
    out.m[3][0] = position_60.x;
    out.m[3][1] = position_60.y;
    out.m[3][2] = position_60.z;
}

ProfileSlotRegistry g_profileSlots;

// @func 0x0068034C FrameProfiler::FrameProfiler
FrameProfiler::FrameProfiler() {
    count_8 = g_profileSlots.count_30;
    entries_4 = static_cast<Entry*>(r8::Memory().Allocate(sizeof(Entry) * count_8, small2::g_defaultTag));
    for (const ProfileSlot* slot = g_profileSlots.head_34; slot; slot = slot->next_0) {
        Entry& e = entries_4[slot->index_C];
        e = {};
        e.name_0 = slot->name_8;
    }
    auto* table = static_cast<r18::ListTableOwner*>(r8::Memory().Allocate(sizeof(r18::ListTableOwner), small2::g_defaultTag));  // NOTE: 0x38 bytes (one more flag) in the original
    *table = {};
    table->array_0.category = table->lists_10.category = small2::g_defaultTag;
    table_10 = table;
}

// @func 0x006806B4 FrameProfiler::~FrameProfiler
// @func 0x006805F8 FrameProfiler::~FrameProfiler  (deleting destructor)
FrameProfiler::~FrameProfiler() {
    r8::Memory().Free(entries_4);
    entries_4 = nullptr;
    count_8 = 0;
    if (table_10) {
        table_10->Clear();
        r8::Memory().Free(table_10);
    }
    table_10 = nullptr;
}

// @func 0x00A77BD0 FrameProfiler::Table
r18::ListTableOwner* FrameProfiler::Table() const { return table_10; }

// @func 0x00680030 FrameProfiler::Reset
void FrameProfiler::Reset() {
    for (int32_t i = 0; i < count_8; ++i) {
        Entry& e = entries_4[i];
        e.frameCalls_20 = e.frameTime_24 = e.totalCalls_28 = e.totalTime_2C = 0;
        e.maxCalls_30 = e.maxTime_34 = e.maxCallTime_38 = 0;
    }
    frames_C = 1;
}

// @func 0x0068018C FrameProfiler::Report
void FrameProfiler::Report(small3::TextSink& out) {
    out.WriteString("\n");
    out.WriteString("     system name      avg     max     avg     max    avg    max\n");
    out.WriteString("                    frame   frame   frame   frame   call   call\n");
    out.WriteString("                     time    time   count   count   time   time\n");
    out.WriteString("     -----------    -----   -----   -----   -----   ----   ----\n");
    char line[256];
    for (int32_t i = 0; i < count_8; ++i) {
        Entry& e = entries_4[i];
        e.totalCalls_28 += e.frameCalls_20;
        e.totalTime_2C += e.frameTime_24;
        e.maxCalls_30 = std::max(e.maxCalls_30, e.frameCalls_20);
        e.maxTime_34 = std::max(e.maxTime_34, e.frameTime_24);
        const uint32_t frames = frames_C ? frames_C : 1;  // NOTE: the original divides unguarded
        const uint32_t timePerCall = e.totalCalls_28 ? e.totalTime_2C / e.totalCalls_28 : 0;
        std::snprintf(line, sizeof line, "%16s   %6u  %6u  %6u  %6u %6u %6u\n", e.name_0, e.totalTime_2C / frames,
                      e.maxTime_34, (e.totalCalls_28 + frames - 1) / frames, e.maxCalls_30, timePerCall, e.maxCallTime_38);
        out.WriteString(line);
        e.frameTime_24 = 0;
        e.frameCalls_20 = 0;
    }
    ++frames_C;
}

// @func 0x0068E0A0 VelocityFilter::SetDesired
void VelocityFilter::SetDesired(const Vec3& velocity) {
    Vec3 v = velocity;
    const r18::EdgeContact& c = owner_4->contact_10;
    if (c.proxy_10 && c.proxy_10->target) {
        const Vec3& up = c.up_14;
        const float along = v.x * up.x + v.y * up.y + v.z * up.z;
        v = Vec3{v.x - up.x * along, v.y - up.y * along, v.z - up.z * along};
        if (c.kind_28 == 1) {
            const Vec3 n = c.OutwardNormal();
            const float out = n.x * v.x + n.y * v.y + n.z * v.z;
            if (out > 0.0f) v = Vec3{v.x - n.x * out, v.y - n.y * out, v.z - n.z * out};
        }
    }
    desired_158 = v;
    hasHistory_16C = true;
    history_170[historyIndex_168] = v;
    if (++historyIndex_168 > 1) historyIndex_168 = 0;
}

// @func 0x006C2B1C PositionTrail::Add
// @func 0x006C263C PositionTrail::Draw
void PositionTrail::Draw(const small3::Mat44& frame, const debugdraw::Colour& colour) const {
    if (head_2EE0 == -1) return;
    for (int32_t i = tail_2EE4; i != head_2EE0;) {
        const int32_t next = (i + 1) % kSize;
        const Vec3 line[2] = {points_0[i], points_0[next]};
        debugdraw::DrawLines(frame, line, 2, colour);
        i = next;
    }
}

void PositionTrail::Add(const Vec3& p) {
    int32_t slot;
    if (head_2EE0 == -1) {
        slot = 0;
        head_2EE0 = slot;
    } else if (tail_2EE4 == head_2EE0) {
        slot = 1;
        head_2EE0 = slot;
    } else {
        const Vec3& before = points_0[(head_2EE0 + kSize - 1) % kSize];
        const float dx = p.x - before.x, dy = p.y - before.y, dz = p.z - before.z;
        const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (small2::GetCurrentContextValue() / 10.0f < dist) {
            head_2EE0 = (head_2EE0 + 1) % kSize;
            if (tail_2EE4 == head_2EE0) tail_2EE4 = (head_2EE0 + 1) % kSize;
        }
        slot = head_2EE0;
    }
    points_0[slot] = p;
}

spatial::AreaFilter g_snapFilter{};

// @func 0x0061013C SnapIntoClosestArea
void SnapIntoClosestArea(spatial::SpaceGraphs& layer, Vec3* point, float radius) {
    const area::Area* a = spatial::FindClosestArea(layer, *point, &g_snapFilter, radius);
    if (!a) return;
    const Vec3 onArea = spatial::ClosestPointOnArea(*a, *point, nullptr);
    const float dx = onArea.x - point->x, dy = onArea.y - point->y, dz = onArea.z - point->z;
    if (radius < std::sqrt(dx * dx + dy * dy + dz * dz)) return;
    const Vec3 toCentre{a->center_10.x - onArea.x, a->center_10.y - onArea.y, a->center_10.z - onArea.z};
    const float len = std::sqrt(toCentre.x * toCentre.x + toCentre.y * toCentre.y + toCentre.z * toCentre.z);
    if (len <= 1.0842022e-19f) return;
    const float step = std::min(small2::GetCurrentContextValue() * 0.001f, len) / len;
    *point = Vec3{onArea.x + toCentre.x * step, onArea.y + toCentre.y * step, onArea.z + toCentre.z * step};
}

// @func 0x00A76C60 DebugPrint
void DebugPrint(const char* text) { DebugPrintf("%s", text); }

bool g_printStats = false;

}  // namespace navpower::r22

namespace navpower::api {

// @func 0x006CAD10 RegisterNavigatorModule
void RegisterNavigatorModule() {
    NavLock lock;
    auto* module = new (r8::Memory().Allocate(sizeof(NavigatorSettings), r8::g_listCategory)) NavigatorSettings();
    SystemParts& parts = InitSystemComponents();
    if (!parts.slots_0[3])
        parts.slots_0[3] = module;
    else
        module->Destroy();
}

// @func 0x00685A9C RegisterMoverModule
void RegisterMoverModule() {
    NavLock lock;
    auto* module = new (r8::Memory().Allocate(sizeof(MoverSettings), r8::g_listCategory)) MoverSettings();
    module->registries_4.category = r8::g_listCategory;
    r8::ScaledContextValue(&module->maxSnapOnCreationDist_30);
    SystemParts& parts = InitSystemComponents();
    if (!parts.slots_0[4])
        parts.slots_0[4] = module;
    else
        module->Destroy();
}


// @func 0x006C7704 NavigatorSettings::DestroyAll
void NavigatorSettings::DestroyAll() {
    for (int32_t i = 0; i < navigators_34.count; ++i)
        spaces::DestroyNavigator(static_cast<spaces::NavigatorObject*>(navigators_34.data[i].object));
    navigators_34.Clear();
    for (int32_t i = 0; i < repulsors_44.count; ++i) DestroyRepulsor(static_cast<Repulsor*>(repulsors_44.data[i].object));
    repulsors_44.Clear();
    for (int32_t i = 0; i < ownedObjects_54.count; ++i) delete static_cast<refs::RefTarget*>(ownedObjects_54.data[i].object);
    ownedObjects_54.Clear();
}

// @func 0x0068421C MoverSettings::PrintStats
void MoverSettings::PrintStats() const {
    if (!r22::g_printStats) return;
    r22::DebugPrintf(" \n");
    r22::DebugPrintf("--- Mover Module ---\n");
    r22::DebugPrintf("num movers = %d\n", moverCount_24);
}

// @func 0x006CA224 NavigatorSettings::PrintStats
void NavigatorSettings::PrintStats() const {
    if (!r22::g_printStats) return;
    r22::DebugPrintf(" \n");
    r22::DebugPrintf("--- Navigator Module ---\n");
    r22::DebugPrintf("constraint solver = %d\n", constraintSolver_2C ? 1 : 0);
    r22::DebugPrintf("num navigators = %d\n", navigatorCount_24);
    r22::DebugPrintf("num repulsors = %d\n", repulsorCount_28);
}

}  // namespace navpower::api

namespace navpower::replay {

// @func 0x006B2ABC PlayMoverSystemParams
bool PlayMoverSystemParams(RecordReader& r) {
    MoverSystemParams params;
    r8::ScaledContextValue(&params.maxSnapOnCreationDist);
    r.BeginStruct("MoverSystemParams");
    r.ReadFloat("m_maxSnapOnCreationDist", &params.maxSnapOnCreationDist);
    r.EndStruct();
    api::SetMoverSystemParams(&params);
    return true;
}

void* ReplayIdMap::Find(uint32_t replayId) const {
    for (int32_t i = 0; i < count; ++i)
        if (data[i].replayId == replayId) return data[i].object;
    return nullptr;
}

void ReplayIdMap::Set(uint32_t replayId, void* object) {
    for (int32_t i = 0; i < count; ++i)
        if (data[i].replayId == replayId) {
            data[i].object = object;
            return;
        }
    if (count == capacity) {
        const int32_t grown = capacity ? capacity * 2 : 1;
        auto* bigger = static_cast<Entry*>(r8::Memory().Allocate(uint32_t(grown * sizeof(Entry)), category));
        for (int32_t i = 0; i < count; ++i) bigger[i] = data[i];
        if (data) r8::Memory().Free(data);
        data = bigger;
        capacity = grown;
    }
    data[count++] = Entry{replayId, object};
}

void ReplayIdMap::Remove(uint32_t replayId) {
    for (int32_t i = 0; i < count; ++i) {
        if (data[i].replayId != replayId) continue;
        for (int32_t j = i + 1; j < count; ++j) data[j - 1] = data[j];
        --count;
        return;
    }
}

void ReplayIdMap::Clear() {
    count = 0;
    if (data) r8::Memory().Free(data);
    capacity = 0;
    data = nullptr;
}

ReplayIdMap* g_moverReplayIds = nullptr;
ReplayIdMap* g_navigatorReplayIds = nullptr;
ReplayIdMap* g_repulsorReplayIds = nullptr;
ReplayIdMap* g_linkReservationReplayIds = nullptr;

namespace {
template <typename T>
T* FindObject(const ReplayIdMap* map, uint32_t replayId) {
    return map ? static_cast<T*>(map->Find(replayId)) : nullptr;
}
uint32_t ReadReplayId(RecordReader& r, const char* field = "replayID") {
    uint32_t id = 0;
    r.ReadU32(field, &id, 0);
    return id;
}
}  // namespace

// @func 0x006B4A88 PlayMoverSetDebugName
bool PlayMoverSetDebugName(RecordReader& r) {
    const uint32_t id = ReadReplayId(r);
    char name[256] = {};  // NOTE: the original reader hands back a heap string, freed after the call
    r.ReadString("debugName", name, nullptr);
    if (Mover* mover = FindObject<Mover>(g_moverReplayIds, id)) mover->SetDebugName(name);
    return true;
}

// @func 0x006C5504 PlayNavigatorSetDebugName
bool PlayNavigatorSetDebugName(RecordReader& r) {
    const uint32_t id = ReadReplayId(r);
    char name[256] = {};
    r.ReadString("debugName", name, nullptr);
    if (auto* nav = FindObject<tune::Navigator>(g_navigatorReplayIds, id)) nav->SetDebugName(name);
    return true;
}

// @func 0x006B28C4 PlayMoverApplyClientMotion
bool PlayMoverApplyClientMotion(RecordReader& r) {
    const uint32_t id = ReadReplayId(r);
    Vec3 vel{};
    float rotSpeed = 0.0f;
    r.ReadVec3("vel", &vel);
    r.ReadFloat("rotSpeed", &rotSpeed);
    if (Mover* mover = FindObject<Mover>(g_moverReplayIds, id)) mover->ApplyClientMotion(vel, rotSpeed);
    return true;
}

// @func 0x006B2738 PlayMoverGetDesiredMotion
// The logged result is read (to keep the stream in step) and then recomputed.
bool PlayMoverGetDesiredMotion(RecordReader& r) {
    const uint32_t id = ReadReplayId(r);
    DesiredMotion motion{};
    r.ReadVec3("m_desiredVel", &motion.desiredVel);
    r.ReadFloat("m_desiredRotSpeed", &motion.desiredRotSpeed);
    if (Mover* mover = FindObject<Mover>(g_moverReplayIds, id)) mover->GetDesiredMotion(&motion);
    return true;
}

// @func 0x006B2594 PlayMoverTurnToEnd
bool PlayMoverTurnToEnd(RecordReader& r) {
    const uint32_t id = ReadReplayId(r);
    bool useForward = false;
    Vec3 forward{};
    r.ReadBool("useForwardVec", &useForward);
    if (useForward) r.ReadVec3("ForwardVec", &forward);
    if (Mover* mover = FindObject<Mover>(g_moverReplayIds, id)) mover->TurnToEnd(useForward ? &forward : nullptr);
    return true;
}

// @func 0x006B1954 PlayMoverFollowMover
bool PlayMoverFollowMover(RecordReader& r) {
    const uint32_t id = ReadReplayId(r);
    const uint32_t targetId = ReadReplayId(r, "targetMoverReplayID");
    Mover* leader = FindObject<Mover>(g_moverReplayIds, targetId);
    FollowMoverSpec spec{0, small2::GetCurrentContextValue() * 4.0f, 135.0f};
    r.BeginStruct("FollowMoverSpec");
    int32_t formation = 0;
    r.ReadInt("m_formation", &formation);
    spec.formation = static_cast<uint32_t>(formation);
    r.ReadFloat("m_followDistance", &spec.followDistance);
    r.ReadFloat("m_arcSpread", &spec.arcSpread);
    r.EndStruct();
    // NOTE: the original calls the mover API even when the id is unknown (null mover).
    if (Mover* mover = FindObject<Mover>(g_moverReplayIds, id)) mover->FollowMover(leader, spec);
    return true;
}

// @func 0x006B154C PlayMoverStop
bool PlayMoverStop(RecordReader& r) {
    const uint32_t id = ReadReplayId(r);
    StopSpec spec{};
    r.BeginStruct("StopSpec");
    r.ReadBool("m_stopImmediately", &spec.stopImmediately);
    r.EndStruct();
    // NOTE: the original calls the mover API even when the id is unknown (null mover).
    if (Mover* mover = FindObject<Mover>(g_moverReplayIds, id)) mover->Stop(spec);
    return true;
}

// @func 0x006B16E4 PlayMoverMoveInDirection
bool PlayMoverMoveInDirection(RecordReader& r) {
    const uint32_t id = ReadReplayId(r);
    Vec3 dir{};
    float speed = 0.0f;
    MoveInDirectionSpec spec{};
    r.ReadVec3("dir", &dir);
    r.ReadFloat("speed", &speed);
    r.BeginStruct("MoveInDirectionSpec");
    r.ReadBool("m_stopWhenBlocked", &spec.stopWhenBlocked);
    r.ReadBool("m_blockedIgnoresCushions", &spec.blockedIgnoresCushions);
    r.ReadBool("m_pushableByConstraintSolver", &spec.pushableByConstraintSolver);
    r.EndStruct();
    if (Mover* mover = FindObject<Mover>(g_moverReplayIds, id)) mover->MoveInDirection(dir, speed, spec);
    return true;
}

// @func 0x006B1DD4 PlayMoverGetClosestReachablePos
bool PlayMoverGetClosestReachablePos(RecordReader& r) {
    const uint32_t id = ReadReplayId(r);
    Vec3 pos{};
    r.ReadVec3("pos", &pos);
    spaces::AreaRef start;
    ReadAreaHandle(r, start);
    if (Mover* mover = FindObject<Mover>(g_moverReplayIds, id)) mover->GetClosestReachablePosFrom(pos, &start);
    start.Clear();
    return true;
}

// @func 0x006B2198 PlayMoverTeleport
bool PlayMoverTeleport(RecordReader& r) {
    const uint32_t id = ReadReplayId(r);
    Vec3 pos{}, vel{};
    Rotation rot{};
    r.ReadVec3("newPos", &pos);
    r.ReadRotation("newRot", &rot);
    r.ReadVec3("newVel", &vel);
    spaces::AreaRef area;
    ReadAreaHandle(r, area);
    if (Mover* mover = FindObject<Mover>(g_moverReplayIds, id)) MoverTeleport(mover, pos, rot, vel, &area);
    area.Clear();
    return true;
}

// @func 0x006B3B08 PlayMoverSetTune
bool PlayMoverSetTune(RecordReader& r) {
    const uint32_t id = ReadReplayId(r);
    MoverTune tune;
    r18::InitMoverTune(&tune);
    ReadMoverTune(r, tune);
    // NOTE: the original calls MoverSetTune with a null mover when the id is unknown.
    if (Mover* mover = FindObject<Mover>(g_moverReplayIds, id)) MoverSetTune(mover, &tune);
    return true;
}

// @func 0x006B2374 PlayMoverTeleportToSpace
bool PlayMoverTeleportToSpace(RecordReader& r) {
    const uint32_t id = ReadReplayId(r);
    int32_t spaceId = 0;
    r.ReadInt("spaceID", &spaceId);
    Vec3 pos{}, vel{};
    Rotation rot{};
    r.ReadVec3("newPos", &pos);
    r.ReadRotation("newRot", &rot);
    r.ReadVec3("newVel", &vel);
    spaces::AreaRef area;
    ReadAreaHandle(r, area);
    const auto& space = spaces::FindSpaceRef(spaceId);
    // NOTE: the original calls MoverTeleportToSpace with a null mover when the id is unknown.
    if (Mover* mover = FindObject<Mover>(g_moverReplayIds, id)) MoverTeleportToSpace(mover, space, pos, rot, vel, &area);
    area.Clear();
    return true;
}

// @func 0x006B4E20 PlayCreateMover
bool PlayCreateMover(RecordReader& r) {
    uint32_t spaceId = 0;
    r.ReadU32("spaceID", &spaceId, 0);
    uint32_t id = 0;
    r.ReadU32("replayID", &id, 0);
    Vec3 pos{};
    Rotation rot{};
    r.ReadVec3("pos", &pos);
    r.ReadRotation("rot", &rot);
    MoverTune tune;
    r18::InitMoverTune(&tune);
    ReadMoverTune(r, tune);
    uint32_t flockId = 0;
    r.ReadU32("flockID", &flockId, 0);
    Mover* mover = CreateMover(spaces::FindSpaceRef(int32_t(spaceId)), pos, rot, tune, flockId);
    if (g_moverReplayIds) g_moverReplayIds->Set(id, mover);
    return true;
}

// @func 0x006B51BC PlayMoverReplayPosRecords
// Recorded mover positions: the space's mover module measures how far its movers have
// drifted from them (replay divergence).
bool PlayMoverReplayPosRecords(RecordReader& r) {
    uint32_t spaceId = 0;
    r.ReadU32("spaceID", &spaceId, 0);
    uint32_t count = 0;
    r.ReadU32("numRecords", &count, 0);
    std::vector<r23::MoverPositionRecord> records;
    records.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        r23::MoverPositionRecord record{};
        r.ReadU32("replayID", &record.replayId_0, 0);
        r.ReadVec3("pos", &record.position_4);
        records.push_back(record);
    }
    // NOTE: the original reads the space's mover module without checking the space.
    if (const auto* space = spaces::SpaceOf(spaces::FindSpaceRef(int32_t(spaceId)))) {
        const r23::MoverPositionList list{records.data(), static_cast<int32_t>(records.size())};
        static_cast<r23::MoverRegistry*>(space->Module(kMoverModule))->MeasureDeviation(list);
    }
    return true;
}

// @func 0x006B1F3C PlayMoverCalculateNextNCorners
bool PlayMoverCalculateNextNCorners(RecordReader& r) {
    const uint32_t id = ReadReplayId(r);
    int32_t maxNumCorners = 0;
    r.ReadInt("maxNumCorners", &maxNumCorners);
    std::vector<r26::WorldCorner> corners(size_t(std::max(maxNumCorners, 0)));
    // NOTE: the original runs the query with a null mover when the id is unknown.
    if (Mover* mover = FindObject<Mover>(g_moverReplayIds, id))
        MoverCalculateNextNCorners(mover, maxNumCorners, corners.data());
    for (r26::WorldCorner& c : corners) {
        c.link_14.Release();
        c.area_18.Clear();
    }
    return true;
}

// @func 0x006B1C30 PlayMoverSwapToDefaultJump
bool PlayMoverSwapToDefaultJump(RecordReader& r) {
    const uint32_t id = ReadReplayId(r);
    bool useSpeed = false;
    float speed = 0.0f;
    r.ReadBool("useInitialSpeed", &useSpeed);
    if (useSpeed) r.ReadFloat("InitialSpeed", &speed);
    if (Mover* mover = FindObject<Mover>(g_moverReplayIds, id)) mover->SwapToDefaultJump(useSpeed ? &speed : nullptr);
    return true;
}

// @func 0x006C7D7C PlayRepulsorSetRadiusData
bool PlayRepulsorSetRadiusData(RecordReader& r) {
    const uint32_t id = ReadReplayId(r, "repulsorID");
    RadiusData data;
    data.radius = small2::GetCurrentContextValue() * 0.25f;
    data.outerCushion = data.radius / 5.0f;
    data.innerCushion = data.outerCushion;
    ReadRadiusData(r, data);
    if (auto* rep = FindObject<api::Repulsor>(g_repulsorReplayIds, id)) rep->SetRadiusData(&data);
    return true;
}

// @func 0x006C57D0 PlayNavigatorSetGoalPos
bool PlayNavigatorSetGoalPos(RecordReader& r) {
    int32_t id = -1;
    r.ReadInt("replayID", &id);
    Vec3 goal{};
    r.ReadVec3("goalPos", &goal);
    spaces::AreaRef area;
    ReadAreaHandle(r, area);
    if (auto* nav = FindObject<tune::Navigator>(g_navigatorReplayIds, uint32_t(id)))
        r23::NavigatorSetGoalPos(reinterpret_cast<r23::NavigatorGoal*>(nav), goal, &area);
    area.Clear();
    return true;
}

// @func 0x006C5934 PlayNavigatorSetPos
bool PlayNavigatorSetPos(RecordReader& r) {
    int32_t id = -1;
    r.ReadInt("replayID", &id);
    Vec3 pos{};
    r.ReadVec3("pos", &pos);
    spaces::AreaRef area;
    ReadAreaHandle(r, area);
    // NOTE: the original calls on with a null navigator when the id is unknown.
    if (auto* nav = FindObject<tune::Navigator>(g_navigatorReplayIds, uint32_t(id)))
        r23::NavigatorSetPos(reinterpret_cast<r23::NavigatorGoal*>(nav), pos, &area);
    area.Clear();
    return true;
}

// @func 0x006C7EC4 PlayCreateNavigator
bool PlayCreateNavigator(RecordReader& r) {
    uint32_t spaceId = 0;
    r.ReadU32("spaceID", &spaceId, 0);
    int32_t id = -1;
    r.ReadInt("replayID", &id);
    Vec3 pos{};
    r.ReadVec3("pos", &pos);
    NavigatorTune tune;
    r18::InitNavigatorTune(&tune);
    ReadNavigatorTune(r, tune);
    r23::NavigatorGoal* nav = r23::CreateNavigator(spaces::FindSpaceRef(int32_t(spaceId)), pos, &tune);
    if (g_navigatorReplayIds) g_navigatorReplayIds->Set(uint32_t(id), nav);
    return true;
}

// @func 0x006C563C PlayNavigatorGetPosInDirection
bool PlayNavigatorGetPosInDirection(RecordReader& r) {
    int32_t id = -1;
    r.ReadInt("replayID", &id);
    Vec3 direction{};
    r.ReadVec3("direction", &direction);
    float distance = 0;
    r.ReadFloat("distance", &distance);
    r23::PosInDirectionResult result{};
    if (auto* nav = FindObject<r23::NavigatorGoal>(g_navigatorReplayIds, uint32_t(id)))
        r23::NavigatorGetPosInDirection(nav, direction, distance, &result);
    result.area_10.Clear();
    return true;
}

// @func 0x006C7A4C PlayNavigatorCalculateWedges
bool PlayNavigatorCalculateWedges(RecordReader& r) {
    int32_t id = -1;
    r.ReadInt("replayID", &id);
    float speed = 0;
    r.ReadFloat("speed", &speed);
    Vec3 dirOfZeroAngle{};
    r.ReadVec3("dirOfZeroAngle", &dirOfZeroAngle);
    int32_t maxNumWedges = 0;
    r.ReadInt("maxNumWedges", &maxNumWedges);
    replay::NavWedgeSpec spec{false};
    r.BeginStruct("NavWedgeSpec");
    r.ReadBool("m_ignoreGoalCampers", &spec.ignoreGoalCampers);
    r.EndStruct();
    std::vector<r23::FreeWedge> wedges(size_t(std::max(maxNumWedges, 0)));
    // NOTE: the original runs the query with a null navigator when the id is unknown.
    if (auto* nav = FindObject<r23::NavigatorGoal>(g_navigatorReplayIds, uint32_t(id)))
        r23::NavigatorCalculateCollisionFreeWedges(nav, speed, dirOfZeroAngle, maxNumWedges, wedges.data(), &spec);
    return true;
}

// @func 0x006C81EC PlayCreateRepulsor
bool PlayCreateRepulsor(RecordReader& r) {
    uint32_t spaceId = 0;
    r.ReadU32("spaceID", &spaceId, 0);
    int32_t id = -1;
    r.ReadInt("repulsorID", &id);
    Vec3 pos{}, vel{};
    r.ReadVec3("pos", &pos);
    r.ReadVec3("vel", &vel);
    // Defaults before reading: a quarter of the world scale, cushions a fifth of that.
    replay::RadiusData radius;
    radius.radius = small2::GetCurrentContextValue() * 0.25f;
    radius.outerCushion = radius.innerCushion = radius.radius / 5.0f;
    ReadRadiusData(r, radius);
    uint32_t type = 0;
    r.ReadU32("type", &type, 0);
    float multiplier = 0;
    r.ReadFloat("multiplier", &multiplier);
    uint32_t identityFlags = 0;
    r.ReadU32("identityFlags", &identityFlags, 0);
    api::Repulsor* repulsor = api::CreateRepulsor(spaces::FindSpaceRef(int32_t(spaceId)),
                                                  pos, vel, radius, int32_t(type), multiplier, identityFlags);
    if (g_repulsorReplayIds) g_repulsorReplayIds->Set(uint32_t(id), repulsor);
    return true;
}

// @func 0x006C8A94 PlayNavigatorCalculateNextNCorners
bool PlayNavigatorCalculateNextNCorners(RecordReader& r) {
    int32_t id = -1;
    r.ReadInt("replayID", &id);
    replay::CalculateCornersSpec spec{false, small::g_defaultValue};
    r.BeginStruct("CalculateCornersSpec");
    r.ReadBool("m_addCornersAtEveryAreaBoundary", &spec.addCornersAtEveryAreaBoundary);
    r.ReadFloat("m_pathDistThreshold", &spec.pathDistThreshold);
    r.EndStruct();
    int32_t maxNumCorners = 0;
    r.ReadInt("maxNumCorners", &maxNumCorners);
    std::vector<r26::WorldCorner> corners(size_t(std::max(maxNumCorners, 0)));
    // NOTE: the original runs the query with a null navigator when the id is unknown.
    if (auto* nav = FindObject<tune::Navigator>(g_navigatorReplayIds, uint32_t(id)))
        r23::NavigatorCalculateNextNCorners(reinterpret_cast<r23::NavigatorGoal*>(nav), &spec, maxNumCorners,
                                            corners.data());
    for (r26::WorldCorner& c : corners) {
        c.link_14.Release();
        c.area_18.Clear();
    }
    return true;
}

// @func 0x006C8600 PlayCreateLinkReservation
bool PlayCreateLinkReservation(RecordReader& r) {
    int32_t linkId = -1, reservationId = -1;
    r.ReadInt("linkID", &linkId);
    r.ReadInt("linkReservationID", &reservationId);
    refs::RefTarget* link = r23::FindReplayObject(linkId);
    if (!link) return true;
    void* storage = r8::Memory().Allocate(sizeof(r22::LinkReservation), r8::g_quadCategory);
    auto* reservation = new (storage) r22::LinkReservation(reinterpret_cast<refs::ObjectWithBlock*>(link), true);
    if (g_linkReservationReplayIds) g_linkReservationReplayIds->Set(uint32_t(reservationId), reservation);
    return true;
}

// @func 0x006C8FCC PlayNavigatorGetPosAlongPath
bool PlayNavigatorGetPosAlongPath(RecordReader& r) {
    int32_t id = -1;
    r.ReadInt("replayID", &id);
    replay::PosAlongPathSpec spec{};
    r.BeginStruct("PosAlongPathSpec");
    r.ReadFloat("m_distAlongPath", &spec.distAlongPath);
    r.ReadBool("m_stopAtLink", &spec.stopAtLink);
    r.EndStruct();
    r23::PosAlongPathResult result{};
    // NOTE: the original runs the query with a null navigator when the id is unknown.
    if (auto* nav = FindObject<tune::Navigator>(g_navigatorReplayIds, uint32_t(id)))
        r23::NavigatorGetPosAlongPath(reinterpret_cast<r23::NavigatorGoal*>(nav), &spec, &result);
    result.link_1C.Release();
    result.area_10.Clear();
    return true;
}

// @func 0x006C5D38 PlayNavigatorSetTune
bool PlayNavigatorSetTune(RecordReader& r) {
    int32_t id = -1;
    r.ReadInt("replayID", &id);
    NavigatorTune tune;
    r18::InitNavigatorTune(&tune);
    ReadNavigatorTune(r, tune);
    if (auto* nav = FindObject<tune::Navigator>(g_navigatorReplayIds, uint32_t(id))) tune::NavigatorSetTune(nav, &tune);
    return true;
}

}  // namespace navpower::replay

namespace navpower::replay {
namespace {
// ---- navigator record handlers not ported yet ----------------------------------------

int32_t ReadIntId(RecordReader& r, const char* field) {
    int32_t id = -1;
    r.ReadInt(field, &id);
    return id;
}
r23::NavigatorGoal* FindNavigator(int32_t id) {
    return static_cast<r23::NavigatorGoal*>(g_navigatorReplayIds ? g_navigatorReplayIds->Find(uint32_t(id)) : nullptr);
}
api::Repulsor* FindRepulsor(int32_t id) {
    return static_cast<api::Repulsor*>(g_repulsorReplayIds ? g_repulsorReplayIds->Find(uint32_t(id)) : nullptr);
}
}  // namespace
}  // namespace navpower::replay

namespace navpower::r23 {

// Replays one navigator-category record: navigator creation, queries and settings,
// repulsors and link reservations. NOTE: the original makes each call even when the replay id
// is unknown (with a null object); the port skips it.
// @func 0x006C91F4 DecodeNavigatorRecord
bool DecodeNavigatorRecord(uint16_t type, uint32_t, replay::ReplaySource* source, void*) {
    using namespace navpower::replay;
    RecordReader& r = *source;
    switch (type) {
    case 0: return PlayCreateNavigator(r);
    case 1: {
        const int32_t id = ReadIntId(r, "replayID");
        if (NavigatorGoal* nav = FindNavigator(id)) spaces::DestroyNavigator(reinterpret_cast<spaces::NavigatorObject*>(nav));
        if (g_navigatorReplayIds) g_navigatorReplayIds->Remove(uint32_t(id));
        return true;
    }
    case 2: return PlayNavigatorSetPos(r);
    case 3:
    case 4:
        if (NavigatorGoal* nav = FindNavigator(ReadIntId(r, "replayID"))) NavigatorGetPos(nav);
        return true;
    case 5: return PlayNavigatorSetGoalPos(r);
    case 6: return PlayNavigatorSetTune(r);
    case 7: return PlayNavigatorCalculateNextNCorners(r);
    case 8:
        if (NavigatorGoal* nav = FindNavigator(ReadIntId(r, "replayID"))) NavigatorCalculatePathDistanceToGoal(nav);
        return true;
    case 9: return PlayNavigatorGetPosAlongPath(r);
    case 10: return PlayNavigatorGetPosInDirection(r);
    case 11:
        if (NavigatorGoal* nav = FindNavigator(ReadIntId(r, "replayID")))
            tune::NavigatorClearCachedData(reinterpret_cast<tune::Navigator*>(nav));
        return true;
    case 12: return PlayNavigatorCalculateWedges(r);
    case 13: return PlayNavigatorSetDebugName(r);
    case 14: {
        uint32_t id = 0;
        r.ReadU32("replayID", &id, 0);
        bool enable = false;
        r.ReadBool("enable", &enable);
        if (NavigatorGoal* nav = FindNavigator(int32_t(id))) NavigatorEnableRepulsor(nav, enable);
        return true;
    }
    case 15: return PlayCreateRepulsor(r);
    case 16: {
        const int32_t id = ReadIntId(r, "repulsorID");
        if (api::Repulsor* rep = FindRepulsor(id)) api::DestroyRepulsor(rep);
        if (g_repulsorReplayIds) g_repulsorReplayIds->Remove(uint32_t(id));
        return true;
    }
    case 17: {
        const int32_t id = ReadIntId(r, "repulsorID");
        Vec3 pos{};
        r.ReadVec3("pos", &pos);
        if (api::Repulsor* rep = FindRepulsor(id)) rep->SetPos(pos);
        return true;
    }
    case 18: {
        const int32_t id = ReadIntId(r, "repulsorID");
        Vec3 vel{};
        r.ReadVec3("vel", &vel);
        if (api::Repulsor* rep = FindRepulsor(id)) rep->SetVel(vel);
        return true;
    }
    case 19: return PlayRepulsorSetRadiusData(r);
    case 20: {
        const int32_t id = ReadIntId(r, "repulsorID");
        float bulk = 0;
        r.ReadFloat("bulk", &bulk);
        if (api::Repulsor* rep = FindRepulsor(id)) rep->SetBulk(bulk);
        return true;
    }
    case 21: {
        const int32_t id = ReadIntId(r, "repulsorID");
        uint32_t repulsorType = 0;
        r.ReadU32("repulsorType", &repulsorType, 0);
        if (api::Repulsor* rep = FindRepulsor(id)) rep->SetRepulsorType(int32_t(repulsorType));
        return true;
    }
    case 22: {
        const int32_t id = ReadIntId(r, "repulsorID");
        float multiplier = 0;
        r.ReadFloat("multiplier", &multiplier);
        if (api::Repulsor* rep = FindRepulsor(id)) rep->SetMultiplier(multiplier);
        return true;
    }
    case 23: {
        const int32_t id = ReadIntId(r, "repulsorID");
        uint32_t flags = 0;
        r.ReadU32("identityFlags", &flags, 0);
        if (api::Repulsor* rep = FindRepulsor(id)) rep->SetIdentityFlags(flags);
        return true;
    }
    case 24: return PlayCreateLinkReservation(r);
    case 25: {
        const int32_t id = ReadIntId(r, "linkReservationID");
        if (g_linkReservationReplayIds) {
            delete static_cast<r22::LinkReservation*>(g_linkReservationReplayIds->Find(uint32_t(id)));
            g_linkReservationReplayIds->Remove(uint32_t(id));
        }
        return true;
    }
    case 26: {
        bool enable = false;
        r.ReadBool("enable", &enable);
        api::NavigatorEnableConstraintSolver(enable);
        return true;
    }
    default: return false;
    }
}

}  // namespace navpower::r23
