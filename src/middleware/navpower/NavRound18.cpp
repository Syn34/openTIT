#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavMover.h"

#include <vector>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include "middleware/navpower/NavEdgeWalk.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavAStar.h"
#include "middleware/navpower/NavRound23.h"

namespace navpower::r18 {


// @func 0x0065EEF8 GetOrCreateList
ListHeader* GetOrCreateList(ListHeader** table, int32_t index) {
    if (!table[index]) {
        auto* list = static_cast<ListHeader*>(r8::Memory().Allocate(sizeof(ListHeader), 2));
        *list = ListHeader{nullptr, 0, 0, 2};
        table[index] = list;
    }
    return table[index];
}

// @func 0x0065F1B8 FreeLists
void FreeLists(ListHeader** table) {
    for (int i = 0; i < 32; ++i) {
        ListHeader* list = table[i];
        if (!list) continue;
        list->count = 0;
        if (list->data) {
            r8::Memory().Free(list->data);
            list->data = nullptr;
        }
        list->capacity = 0;
        r8::Memory().Free(list);
        table[i] = nullptr;
    }
}

namespace {
void FreeArray(ListHeader& a) {
    a.count = 0;
    if (a.data) {
        r8::Memory().Free(a.data);
        a.data = nullptr;
    }
    a.capacity = 0;
}
}  // namespace

// @func 0x006804B8 ListTableOwner::Clear
void ListTableOwner::Clear() {
    auto** lists = static_cast<ListHeader**>(lists_10.data);
    for (int32_t i = 0; i < lists_10.count; ++i) {
        if (!lists[i]) continue;
        FreeArray(*lists[i]);
        r8::Memory().Free(lists[i]);
    }
    r8::Memory().Free(lists_10.data);
    lists_10.data = nullptr;
    lists_10.count = 0;
    lists_10.capacity = 0;
    FreeArray(array_0);
}

// NOTE: the code after this function (0x0069DA50) is a static initialiser of a default table.
// @func 0x0069D9EC InitFollowerTune
void InitFollowerTune(replay::FollowerTune* t) {
    t->circulateEnable = true;
    t->circulateMinTime = 1.0f;
    t->circulateMaxTime = 2.0f;
    t->startupSlowness = 0.75f;
    t->startupBulk = 0.2f;
    t->packingPadding = small2::GetCurrentContextValue() * 0.25f;
}


// @func 0x006C09B4 InitNavigatorTune
void InitNavigatorTune(replay::NavigatorTune* t) {
    const float unit = small2::GetCurrentContextValue();
    t->radius = unit * 0.3f;
    t->radiusCushion = t->radius * 0.4f;
    t->planLayer = 0;
    t->pathSpec = replay::PathSpec{};
    t->pathSpec.obstacleMode = 0;
    t->pathSpec.obstacleBlockageFlags = 0xFFFF;
    t->pathSpec.areaUsageFlags = 0xFFFFFFFFu;
    t->pathSpec.linkUsageFlags = 0xFFFFFFFFu;
    t->bulk = 1.0f;
    t->repulsorBlockageFlags = 0xFFFFFFFFu;
    t->repulsorIdentityFlags = 0xFFFFFFFFu;
    t->detectionRadius = unit * 10.0f;
    t->detectionHeight = unit * 3.0f;
    t->field_40 = 60.0f;
    t->field_44 = true;
    t->ignoreUpsideDownNeighbors = false;
}

// @func 0x006BDD24 InitLockedDefaults
void InitLockedDefaults(LockedDefaults* d) {
    api::NavLock lock;
    d->distance_0 = small2::GetCurrentContextValue() * 5.0f;
    d->factor_4 = 0.25f;
    d->angle_8 = 45.0f;
    d->flag_C = false;
    d->flag_D = false;
}

// @func 0x006A559C InitMoverTune
void InitMoverTune(replay::MoverTune* t) {
    float unit = small2::GetCurrentContextValue();
    t->autoCreateObstacle_50 = false;
    t->pathCreation_84 = {true, false, false};
    t->radius_8 = {unit * 0.25f, unit * 0.05f, unit * 0.05f};
    t->obstacle_58.affectedLayers = 0xFFFFFFFFu;
    t->obstacle_58.penalty = 15.0f;
    t->obstacle_58.blockageFlags = 0xFFFF;
    t->pad_70[0] = 0;
    t->cautionSpeedX_30 = 1.0f;
    t->tightTurnDegrees_34 = 90.0f;
    t->autoObstacleDelay_54 = 0.5f;

    LockedDefaults jumper;  // JumperTune
    InitLockedDefaults(&jumper);
    t->jumpSpeed_88 = jumper.distance_0;
    t->arcFraction_8C = jumper.factor_4;
    t->turnBeforeJumpAngle_90 = jumper.angle_8;
    t->keepSpeedWhenSwapToDefault_94 = jumper.flag_C;
    t->onlyJumpToEndPoint_95 = jumper.flag_D;

    t->exitPuppetInObstacles_98 = false;
    t->repulsionConstraintMode_9C = 0;
    t->probeForGround_A0 = true;
    t->probeInterval_A4 = 0.25f;
    t->useCircularApproach_B4 = false;
    t->preferredTurningRadius_B8 = 0.0f;
    t->tetherDist_BC = small2::GetCurrentContextValue() * 2.0f;
    t->returnDelay_C0 = 2.0f;
    {
        api::NavLock lock;
        t->whenMovingAngle_C4 = 110.0f;
        t->whenStoppedAngle_C8 = 45.0f;
        t->turnSpeed_CC = 360.0f;
        t->accelAngle_D0 = 0.0f;
        t->slideSpinThreshold_D4 = 0.25f;
        t->enableUTurn_D8 = false;
    }
    t->surfaceOrientThreshold_E8 = 60.0f;
    t->alwaysVerticalOnAutoGen_EC = true;
    t->surfaceOrientSlerpTime_F0 = 0.5f;
    InitFollowerTune(&t->follower_100);

    api::NavLock lock;
    unit = small2::GetCurrentContextValue();
    t->maxSpeedFraction_4 = 2.0f;
    t->speed_0 = unit * 2.0f;
    t->radius_8 = {unit * 0.25f, unit * 0.05f, unit * 0.05f};
    t->bulk_14 = 1.0f;
    t->cruiseAcc_18 = unit * 2.0f;
    t->initialAcc_DC = 0.0f;
    t->startStopAcc_1C = unit * 5.0f;
    t->outerCushionAcc_E0 = unit * 3.0f;
    t->repulsorType_20 = 0;
    t->innerCushionAcc_E4 = unit * 10.0f;
    t->flockAcc_24 = unit * 0.2f;
    t->maxFlockAccDist_28 = unit * 5.0f;
    t->pathAcc_2C = unit;
    t->sidestepFraction_F4 = 0.2f;
    t->ignoreUpsideDownMovers_118 = false;
    t->backpedalFraction_38 = 1.2f;
    t->planLayer_3C = 0;
    t->pathSharingPenalty_40 = 0.0f;
    t->maxPathSharingPenalty_44 = 0.0f;
    t->obstacleMode_48 = 0;
    t->obstacleBlockageFlags_4C = 0xFFFF;
    t->repulsorBlockageFlags_78 = 0xFFFFFFFFu;
    t->repulsorIdentityFlags_7C = 0xFFFFFFFFu;
    t->linkUsageFlags_80 = 0xFFFFFFFFu;
    t->allowDetour_B0 = false;
    t->areaUsageFlags_F8 = 0xFFFFFFFFu;
    t->clientMotion_FC = false;
}

// @func 0x006A8F6C MoveRequest::Init
void MoveRequest::Init() {
    vector_4 = small::g_defaultVector;
    field_10 = 0;
    field_0 = 0;
    flag_14 = 0;
    field_18 = 0;
    range_1C.Init();
    flagsA_38.Clear();
    flagsB_3B.SetSecondOnly();
    speed_40.Init();
    vector_50 = small::g_defaultVector;
    flag_5E = flag_5C = flag_5D = 0;
    field_4C = 0;
}

// @func 0x0066E720 BuildFrameFromForward
void BuildFrameFromForward(small3::Mat44& out, const small::Vec3& forward, const small::Vec3& pos) {
    auto normalize = [](small::Vec3 v) {
        const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        const float inv = len >= 1.0842022e-19f ? 1.0f / len : 0.0f;
        return small::Vec3{v.x * inv, v.y * inv, v.z * inv};
    };
    auto cross = [](const small::Vec3& a, const small::Vec3& b) {
        return small::Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    };
    const small::Vec3 z = normalize(forward);
    const small::Vec3 helper = std::fabs(z.x) > std::fabs(z.y) ? small::Vec3{0.0f, -1.0f, 0.0f}
                                                               : small::Vec3{-1.0f, 0.0f, 0.0f};
    const small::Vec3 x = normalize(cross(helper, z));
    const small::Vec3 y = cross(z, x);
    out.m[0][0] = x.x; out.m[0][1] = x.y; out.m[0][2] = x.z; out.m[0][3] = 0.0f;
    out.m[1][0] = y.x; out.m[1][1] = y.y; out.m[1][2] = y.z; out.m[1][3] = 0.0f;
    out.m[2][0] = z.x; out.m[2][1] = z.y; out.m[2][2] = z.z; out.m[2][3] = 0.0f;
    out.m[3][0] = pos.x; out.m[3][1] = pos.y; out.m[3][2] = pos.z; out.m[3][3] = 1.0f;
}

// NOTE: the code after this function (0x006575B8) is a static initialiser of a default table.
// @func 0x0065758C SmallTolerance
float SmallTolerance() { return small2::GetCurrentContextValue() * 1.0e-4f; }

// @func 0x00667D38 ClipRayToHalfSpace
bool ClipRayToHalfSpace(const small::Vec4& plane, const small::Vec3& origin, const small::Vec3& dir,
                        float* tMin, float* tMax) {
    const float denom = plane.x * dir.x + plane.y * dir.y + plane.z * dir.z;
    const float height = plane.x * origin.x + plane.y * origin.y + plane.z * origin.z;
    constexpr float kEpsilon = 1.0842022e-19f;
    if (denom < -kEpsilon) {
        *tMax = std::min((plane.w - height) / denom, *tMax);  // leaving the half-space
    } else if (denom > kEpsilon) {
        *tMin = std::max((plane.w - height) / denom, *tMin);  // entering it
    } else if (height < plane.w) {
        return false;  // parallel and outside
    }
    return *tMin <= *tMax;
}

// @func 0x00670540 PooledList::Init
void PooledList::Init() {
    count_C = 0;
    sentinel_8 = nullptr;
    pool_0 = poolAlias_4 = nullptr;
    auto* pool = static_cast<spatial::NodePool*>(r8::Memory().Allocate(sizeof(spatial::NodePool), 0));
    pool->Init(sizeof(Node), 100, r8::g_rangeCategory);
    pool_0 = poolAlias_4 = pool;
    Node* sentinel = static_cast<Node*>(pool->Take());
    count_C = 0;
    sentinel->prev_4 = sentinel;
    sentinel->next_8 = sentinel;
    sentinel_8 = sentinel;
}

// @func 0x00670414 PooledList::PushFront
void PooledList::PushFront(PooledItem* value) {
    api::NavLock lock;
    Node* node = static_cast<Node*>(pool_0->Take());
    ++count_C;
    node->value_0 = value;
    node->prev_4 = sentinel_8;
    node->next_8 = sentinel_8->next_8;
    sentinel_8->next_8->prev_4 = node;
    sentinel_8->next_8 = node;
}

void PooledList::Unlink(Node* node) {
    node->next_8->prev_4 = node->prev_4;
    node->prev_4->next_8 = node->next_8;
    --count_C;
    *reinterpret_cast<void**>(node) = pool_0->freeList_10;  // free-list link in the node's first word
    pool_0->freeList_10 = node;
}

// @func 0x00670148 PooledList::DestroyAll
void PooledList::DestroyAll() {
    for (;;) {
        api::NavLock lock;
        Node* node = sentinel_8->prev_4;
        if (node == sentinel_8) return;
        PooledItem* item = node->value_0;
        Unlink(node);
        if (!item) return;
        item->Shutdown();
        item->Destroy();
    }
}

// @func 0x0066FF90 PooledList::Release
void PooledList::Release() {
    {
        api::NavLock lock;
        for (Node* node = sentinel_8->prev_4; node != sentinel_8; node = sentinel_8->prev_4) {
            PooledItem* item = node->value_0;
            Unlink(node);
            if (item) item->Destroy();
        }
    }
    // NOTE: the storage words are the same as r22::NodeStorage (pool, owned chain, nodes).
    reinterpret_cast<r22::NodeStorage*>(this)->Release();
}

// @func 0x006702C4 PooledList::RemoveByKey
void PooledList::RemoveByKey(uint32_t key) {
    api::NavLock lock;
    for (Node* node = sentinel_8->prev_4; node != sentinel_8; node = node->prev_4) {
        if (node->value_0->key_4 != key) continue;
        PooledItem* item = node->value_0;
        Unlink(node);
        item->Destroy();
        return;
    }
}

uint32_t g_nameCategory = 0;
uint32_t g_searchCategory = 0;

// @func 0x0064ED6C SearchWorkspace::Init
void SearchWorkspace::Init(void* owner) {
    owner_4 = owner;
    table_C = HeapArray<TransitionRecord*>{nullptr, 0, 0, g_searchCategory};
    chunks_20 = HeapArray<uint8_t*>{nullptr, 0, 0, g_searchCategory};
    cacheDisabled_8 = 1;
    linkNodes_1C = nullptr;
    chunkCursor_30 = chunkEnd_34 = nullptr;
    garbageBytes_38 = 0;
    searchSerial_3C = 0;
    costScale_40 = 1.0f;
    static constexpr uint32_t kNodeSizes[3] = {sizeof(LinkNode), sizeof(CacheEnd), sizeof(CacheEntry)};
    static constexpr uint32_t kPerChunk[3] = {200, 500, 1000};
    for (int i = 0; i < 3; ++i) {
        auto* pool = static_cast<spatial::NodePool*>(r8::Memory().Allocate(sizeof(spatial::NodePool), 0));
        pool->Init(kNodeSizes[i], kPerChunk[i], g_searchCategory);
        pools_44[i] = pool;
    }
}

// @func 0x0064EF18 SearchWorkspace::~SearchWorkspace
// @func 0x0064F090 SearchWorkspace::~SearchWorkspace  (deleting destructor)
SearchWorkspace::~SearchWorkspace() {
    ClearCache();
    for (spatial::NodePool*& pool : pools_44) {
        if (pool) {
            pool->FreeChunks();
            r8::Memory().Free(pool);
        }
        pool = nullptr;
    }
    r8::Memory().Free(chunks_20.data);
    chunks_20 = HeapArray<uint8_t*>{nullptr, 0, 0, chunks_20.category};
    r8::Memory().Free(table_C.data);
    table_C = HeapArray<TransitionRecord*>{nullptr, 0, 0, table_C.category};
}

void SearchWorkspace::operator delete(void* p) { r8::Memory().Free(p); }

// @func 0x0064E1AC SearchWorkspace::ReleaseLinkNode
void SearchWorkspace::ReleaseLinkNode(LinkNode* node) {
    node->half_20->registered_38 = nullptr;
    for (int32_t i = 0; i < node->entries_10.count; ++i) {
        CacheEntry* entry = node->entries_10.data[i];
        TransitionHeader* end = entry->end_0;
        if (end->entries_14 == entry) {
            end->entries_14 = entry->next_8;
        } else {
            for (CacheEntry* e = end->entries_14; e; e = e->next_8)
                if (e->next_8 == entry) {
                    e->next_8 = entry->next_8;
                    break;
                }
        }
        entry->next_8 = nullptr;
        pools_44[2]->Give(entry);
    }
    r8::Memory().Free(node->entries_10.data);
    node->entries_10 = HeapArray<CacheEntry*>{};
    pools_44[1]->Give(node->ends_8[0]);
    pools_44[1]->Give(node->ends_8[1]);
    pools_44[0]->Give(node);
}

// @func 0x0064E36C SearchWorkspace::ClearCache
void SearchWorkspace::ClearCache() {
    while (LinkNode* node = linkNodes_1C) {
        linkNodes_1C = node->next_0;
        ReleaseLinkNode(node);
    }
    r8::Memory().Free(table_C.data);
    table_C.data = nullptr;
    table_C.count = table_C.capacity = 0;
    garbageBytes_38 = 0;
    chunkCursor_30 = chunkEnd_34 = nullptr;
    for (int32_t i = 0; i < chunks_20.count; ++i) r8::Memory().Free(chunks_20.data[i]);
    r8::Memory().Free(chunks_20.data);
    chunks_20.data = nullptr;
    chunks_20.count = chunks_20.capacity = 0;
}

// @func 0x0064E880 SearchWorkspace::OnLinkHalfRemoved
void SearchWorkspace::OnLinkHalfRemoved(r23::LinkHalf* half) {
    LinkNode* node = half->registered_38;
    if (!node) return;
    if (linkNodes_1C == node) linkNodes_1C = node->next_0;
    if (node->prev_4) node->prev_4->next_0 = node->next_0;
    if (node->next_0) node->next_0->prev_4 = node->prev_4;
    ReleaseLinkNode(node);
}

// @func 0x00651FA4 SearchWorkspace::OnLinkHalfAdded
void SearchWorkspace::OnLinkHalfAdded(r23::LinkHalf* half) {
    if (!cacheDisabled_8 && !half->registered_38) AddLinkNode(half);
}


// @func 0x0064E7FC SearchWorkspace::OnLinkTypeBitsChanged
void SearchWorkspace::OnLinkTypeBitsChanged(r23::LinkHalf* half, uint32_t bits) {
    if (!api::System().parts_8->Planner()->lazyEdgeCosts_14) {
        InvalidateCache();
        return;
    }
    if (half->registered_38) half->registered_38->typeBits_24 = bits;
}

namespace {
// Calls `fn` with each record slot an edge's cost word addresses (in the stored order).
template <typename Fn>
void ForEachEdgeRecordSlot(uint32_t word, TransitionRecord** table, Fn fn) {
    const int32_t count = int32_t((word >> 24) & 7);
    const uint32_t first = word & 0xFFFFFF;
    const bool forward = (word & 0x10000000u) != 0;
    for (int32_t k = 0; k < count; ++k) fn(table[first + uint32_t(forward ? k : count - 1 - k)]);
}
}  // namespace

// @func 0x0064E8E8 SearchWorkspace::OnAreasReplaced
void SearchWorkspace::OnAreasReplaced(const spatial::PodArray<area::Area*>& areas,
                                      const spatial::PodArray<area::Area*>& neighbours) {
    if (cacheDisabled_8) return;
    if (chunks_20.count != 0) {
        const float garbage = float(int32_t(garbageBytes_38)) / float(int32_t(chunks_20.count * 25000)) * 100.0f;
        if (garbage > 20.0f) {
            cacheDisabled_8 = 1;
            return;
        }
    }
    edgewalk::StampRegistry* registry = nullptr;
    edgewalk::AcquireVisitStamp(&registry);
    const auto stamp = static_cast<uint16_t>(registry->stamp_18);
    for (int32_t i = 0; i < areas.count; ++i) edgewalk::SetVisitStamp(*areas.data[i], stamp);

    TransitionRecord** table = Table();
    // Neighbours: forget the transitions into or out of a replaced area.
    for (int32_t i = 0; i < neighbours.count; ++i) {
        area::Area& area = *neighbours.data[i];
        area::Area::Edge* edges = area.MutableEdges();
        for (uint32_t e = 0; e < area.EdgeCount(); ++e) {
            area::Area::Edge& edge = edges[e];
            if (!edge.link_0) continue;
            ForEachEdgeRecordSlot(edge.pad_10[1], table, [&](TransitionRecord* record) {
                for (int32_t p = 0; p < record->SlotCount(); ++p) {
                    TransitionRecord::Slot& slot = record->slots_20[p];
                    if (!slot.target) continue;
                    if (edgewalk::VisitStamp(*slot.target->area_0) == stamp ||
                        edgewalk::VisitStamp(*slot.target->neighbour_4) == stamp)
                        slot.target = nullptr;
                }
            });
            if (edgewalk::VisitStamp(*edge.link_0) == stamp) edge.pad_10[1] = kUnknownEdgeCost;
        }
    }
    // The replaced areas' own records become garbage.
    for (int32_t i = 0; i < areas.count; ++i) {
        area::Area& area = *areas.data[i];
        area::Area::Edge* edges = area.MutableEdges();
        for (uint32_t e = 0; e < area.EdgeCount(); ++e) {
            area::Area::Edge& edge = edges[e];
            if (!edge.link_0) continue;
            const int32_t count = int32_t((edge.pad_10[1] >> 24) & 7);
            const uint32_t first = edge.pad_10[1] & 0xFFFFFF;
            const bool forward = (edge.pad_10[1] & 0x10000000u) != 0;
            for (int32_t k = 0; k < count; ++k) {
                TransitionRecord*& slot = table[first + uint32_t(forward ? k : count - 1 - k)];
                if (!slot) continue;
                garbageBytes_38 += slot->Bytes();
                slot = nullptr;
            }
            edge.pad_10[1] = kUnknownEdgeCost;
        }
    }
    registry->stampTaken_1C = 0;
}

namespace {
constexpr uint32_t kCrossingsAssigned = 0x08000000u;
constexpr uint32_t kCrossingsForward = 0x10000000u;
constexpr uint32_t kRecordsBuilt = 0x20000000u;
constexpr uint32_t kChunkBytes = 25000;

uint32_t CrossingCount(uint32_t word) { return (word >> 24) & 7; }

// Index of the edge of `area` that leads to `neighbour` (-1: none).
int32_t EdgeLeadingTo(const area::Area& area, const area::Area* neighbour) {
    const area::Area::Edge* edges = area.Edges();
    for (uint32_t e = 0; e < area.EdgeCount(); ++e)
        if (edges[e].link_0 == neighbour) return int32_t(e);
    return -1;
}

// Crossing point `index` (table order) of edge `e`: spread over the middle 90% of the
// edge, or its midpoint when the edge has a single crossing.
small::Vec3 CrossingPoint(const area::Area& area, uint32_t e, uint32_t index) {
    const small::Vec3& a = area.Corner(e);
    const small::Vec3& b = area.Corner((e + 1) % area.EdgeCount());
    const uint32_t word = area.Edges()[e].pad_10[1];
    const uint32_t n = CrossingCount(word);
    if (n == 1) return {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f};
    const uint32_t along = (word & kCrossingsForward) ? index : n - 1 - index;
    const float t = float(int32_t(along)) / float(int32_t(n - 1)) * 0.9f + 0.05f;
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

// Gives every edge of `area` that has a neighbour and no crossings yet 1, 2 or 3
// crossings by its length (shorter than limits[0], limits[1], or longer), on both sides
// of the edge, and reserves their table slots from `nextSlot`.
// @func 0x0064E4A0 AssignEdgeCrossings
void AssignEdgeCrossings(area::Area& area, const float (&squaredLimits)[2], uint32_t& nextSlot) {
    area::Area::Edge* edges = area.MutableEdges();
    for (uint32_t e = 0; e < area.EdgeCount(); ++e) {
        area::Area::Edge& edge = edges[e];
        if (!edge.link_0 || (edge.pad_10[1] & kCrossingsAssigned)) continue;
        auto& neighbour = const_cast<area::Area&>(*edge.link_0);
        const int32_t back = EdgeLeadingTo(neighbour, &area);
        if (back < 0) continue;
        area::Area::Edge& twin = neighbour.MutableEdges()[back];

        const small::Vec3& a = area.Corner(e);
        const small::Vec3& b = area.Corner((e + 1) % area.EdgeCount());
        const float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
        const float length2 = dx * dx + dy * dy + dz * dz;
        const uint32_t count = squaredLimits[0] > length2 ? 1 : squaredLimits[1] > length2 ? 2 : 3;

        const uint32_t slot = nextSlot & 0xFFFFFF;
        edge.pad_10[1] = (edge.pad_10[1] & 0xE0000000u) | kCrossingsForward | kCrossingsAssigned |
                         (count << 24) | slot;
        twin.pad_10[1] = (twin.pad_10[1] & 0xF0000000u) | kCrossingsAssigned | (count << 24) | slot;
        nextSlot += count;
    }
}
}  // namespace

// Appends to `record` one slot per crossing point of `area` other than those of the entry
// edge: the target record and the cost of walking straight from the entry crossing to it.
// @func 0x0064F708 SearchWorkspace::AddCrossingSlots
void SearchWorkspace::AddCrossingSlots(const area::Area& area, int32_t entryEdge, int32_t crossing,
                                       TransitionRecord& record) {
    const small::Vec3 from = CrossingPoint(area, uint32_t(entryEdge), uint32_t(crossing));
    const uint32_t areaClass = (area.shape_2C >> 16) & 0xF;
    const area::Area::Edge* edges = area.Edges();
    for (uint32_t e = 0; e < area.EdgeCount(); ++e) {
        if (int32_t(e) == entryEdge || !edges[e].link_0) continue;
        const uint32_t word = edges[e].pad_10[1];
        const uint32_t count = CrossingCount(word);
        for (uint32_t m = 0; m < count; ++m) {
            const small::Vec3 to = CrossingPoint(area, e, m);
            const float dx = from.x - to.x, dy = from.y - to.y, dz = from.z - to.z;
            const auto cost = uint32_t(int64_t(std::sqrt(dx * dx + dy * dy + dz * dz) * costScale_40)) + 1;
            TransitionRecord::Slot& slot = record.slots_20[record.SlotCount()];
            slot.target = nullptr;
            slot.targetIndex = (word & 0xFFFFFF) + m;
            slot.extra = (areaClass << 8) | (cost << 12);
            record.bits_8 += 1u << 20;
        }
    }
    chunkCursor_30 = reinterpret_cast<uint8_t*>(&record) + record.Bytes();
}

// Builds the records of every crossing of the area's edges that have none yet (both sides
// of the edge share them).
// @func 0x0064FB44 SearchWorkspace::BuildEdgeRecords
void SearchWorkspace::BuildEdgeRecords(area::Area& area) {
    area::Area::Edge* edges = area.MutableEdges();
    for (uint32_t e = 0; e < area.EdgeCount(); ++e) {
        area::Area::Edge& edge = edges[e];
        if (!edge.link_0 || (edge.pad_10[1] & kRecordsBuilt)) continue;
        auto& neighbour = const_cast<area::Area&>(*edge.link_0);
        const int32_t back = EdgeLeadingTo(neighbour, &area);
        if (back < 0) continue;
        const uint32_t count = CrossingCount(edge.pad_10[1]);

        // Room for `count` records, each with up to three crossings per edge of both areas.
        const uint32_t worst =
            TransitionRecord::BytesFor(int32_t((area.EdgeCount() + neighbour.EdgeCount()) * 3)) * count;
        if (!chunkCursor_30 || uint32_t(chunkEnd_34 - chunkCursor_30) < worst) {
            const uint32_t bytes = worst > kChunkBytes ? worst : kChunkBytes;
            auto* chunk = static_cast<uint8_t*>(r8::Memory().Allocate(bytes, g_searchCategory));
            chunks_20.PushBack(chunk);
            chunkCursor_30 = chunk;
            chunkEnd_34 = chunk + bytes;
        }

        const bool dynamic = area.IsDynamic() || neighbour.IsDynamic();
        for (uint32_t k = 0; k < count; ++k) {
            auto* record = reinterpret_cast<TransitionRecord*>(chunkCursor_30);
            record->area_0 = &area;
            record->neighbour_4 = &neighbour;
            record->bits_8 = 0;
            record->cost_C = 0;
            record->parent_10 = nullptr;
            record->entries_14 = nullptr;
            record->edges_18 = (e << 25) | (uint32_t(back) << 18) | (k << 15) | (dynamic ? 1u << 14 : 0u);
            record->areaFlags_1C = static_cast<uint16_t>(area.ExcludeBits() | neighbour.ExcludeBits());
            table_C.PushBack(record);
            AddCrossingSlots(area, int32_t(e), int32_t(k), *record);
            AddCrossingSlots(neighbour, back, int32_t(k), *record);
        }
        edge.pad_10[1] |= kRecordsBuilt;
        neighbour.MutableEdges()[back].pad_10[1] |= kRecordsBuilt;
    }
}

small::Vec3 TransitionHeader::Point() const {
    if (edges_18 & kRecordIsLinkEnd) return static_cast<const CacheEnd*>(this)->point_20;
    const uint32_t e = edges_18 >> 25, back = (edges_18 >> 18) & 0x7F, k = (edges_18 >> 15) & 7;
    // The edge runs from area_0's corner e to the neighbour's corner `back` (the shared end).
    const small::Vec3& a = area_0->Corner(e);
    const small::Vec3& b = neighbour_4->Corner(back);
    const uint32_t n = CrossingCount(area_0->Edges()[e].pad_10[1]);
    if (n == 1) return {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f};
    const float t = float(int32_t(k)) / float(int32_t(n - 1)) * 0.9f + 0.05f;
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

namespace {
float DistSq(const small::Vec3& a, const small::Vec3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}
// Cost word of a transition `distance` long (cost + 1; 0xFFFFFFFF when it does not fit).
uint32_t TransitionCost(float scaledDistance) {
    if (scaledDistance >= 4294967296.0f) return 0xFFFFFFFFu;
    return uint32_t(int64_t(scaledDistance)) + 1;
}
}  // namespace

CacheEnd* SearchWorkspace::NewCacheEnd(const area::Area* from, const area::Area* to, const small::Vec3& point) {
    auto* end = static_cast<CacheEnd*>(pools_44[1]->Take());
    end->area_0 = from;
    end->neighbour_4 = to;
    end->bits_8 = end->cost_C = 0;
    end->parent_10 = nullptr;
    end->entries_14 = nullptr;
    const bool dynamic = from->IsDynamic() || (to && to->IsDynamic());
    end->edges_18 = (dynamic ? 1u << 14 : 0u) | kRecordIsLinkEnd;
    end->areaFlags_1C = static_cast<uint16_t>(from->ExcludeBits() | (to ? to->ExcludeBits() : 0));
    end->point_20 = point;
    return end;
}

// @func 0x00650BEC SearchWorkspace::ConnectToNearestCrossings
void SearchWorkspace::ConnectToNearestCrossings(CacheEnd& end, const area::Area& area, bool leaving,
                                                LinkNode& node) {
    const small::Vec3 point = end.Point();
    // The three crossing records of the area closest to the point.
    struct Candidate {
        TransitionRecord* record;
        float distSq;
    };
    constexpr size_t kNearest = 3;
    std::vector<Candidate> nearest;
    const area::Area::Edge* edges = area.Edges();
    const uint32_t edgeCount = area.EdgeCount();
    for (uint32_t e = 0; e < edgeCount; ++e) {
        if (!edges[e].link_0) continue;
        const uint32_t word = edges[e].pad_10[1];
        const uint32_t n = CrossingCount(word);
        const small::Vec3& a = area.Corner(e);
        const small::Vec3& b = area.Corner((e + 1) % edgeCount);
        for (uint32_t i = 0; i < n; ++i) {
            const float t = n == 1 ? 0.5f : float(int32_t(i)) / float(int32_t(n - 1)) * 0.9f + 0.05f;
            const small::Vec3 p{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
            const uint32_t index = (word & 0xFFFFFF) + ((word & kCrossingsForward) ? i : n - 1 - i);
            const Candidate c{Table()[index], DistSq(p, point)};
            if (nearest.size() < kNearest) {
                nearest.push_back(c);
                continue;
            }
            auto worst = std::max_element(nearest.begin(), nearest.end(),
                                          [](const Candidate& x, const Candidate& y) { return x.distSq < y.distSq; });
            if (c.distSq < worst->distSq) *worst = c;
        }
    }

    for (const Candidate& c : nearest) {
        TransitionRecord& record = *c.record;
        const float distance = std::sqrt(DistSq(point, record.Point()));
        auto* entry = static_cast<CacheEntry*>(pools_44[2]->Take());
        TransitionHeader& start = leaving ? static_cast<TransitionHeader&>(end) : record;
        entry->end_0 = &start;
        entry->to_4 = leaving ? static_cast<TransitionHeader*>(&record) : &end;
        entry->next_8 = start.entries_14;
        entry->cost_C = TransitionCost(distance * costScale_40);
        entry->node_10 = &node;
        start.entries_14 = entry;
        node.entries_10.PushBack(entry);
    }
}

// @func 0x0064F228 SearchWorkspace::CollectAreaRecords
void SearchWorkspace::CollectAreaRecords(const area::Area& area, HeapArray<TransitionHeader*>& out) {
    const area::Area::Edge* edges = area.Edges();
    for (uint32_t e = 0; e < area.EdgeCount(); ++e) {
        if (!edges[e].link_0) continue;
        const uint32_t word = edges[e].pad_10[1];
        const uint32_t n = CrossingCount(word);
        for (uint32_t i = 0; i < n; ++i) {
            TransitionRecord* record = Table()[(word & 0xFFFFFF) + ((word & kCrossingsForward) ? i : n - 1 - i)];
            record->edges_18 |= kRecordCollected;
            out.PushBack(record);
        }
    }
    constexpr uint32_t kEnabled = 0x80000000u, kOneWayBlocked = 0x40000000u, kSameArea = 0x20000000u;
    for (const r23::LinkHalf* half = area.links_8; half; half = half->next_28) {
        const r23::LinkHalf* arriving = half->partner_24;
        if (!(arriving->flags_2C & kEnabled) || (arriving->flags_2C & (kOneWayBlocked | kSameArea))) continue;
        if (!arriving->registered_38) continue;
        CacheEnd* exit = arriving->registered_38->ends_8[1];
        exit->edges_18 |= kRecordCollected;
        out.PushBack(exit);
    }
}

// @func 0x006518A4 SearchWorkspace::AddLinkNode
void SearchWorkspace::AddLinkNode(r23::LinkHalf* half) {
    // Only enabled halves that may be taken in their direction and join two areas.
    constexpr uint32_t kEnabled = 0x80000000u, kOneWayBlocked = 0x40000000u, kSameArea = 0x20000000u;
    if (!(half->flags_2C & kEnabled) || (half->flags_2C & (kOneWayBlocked | kSameArea))) return;
    const r23::LinkHalf* partner = half->partner_24;
    const area::Area* from = half->owner_20;
    const area::Area* to = partner ? partner->owner_20 : nullptr;
    auto mid = [](const small3::Segment& s) {
        return small::Vec3{(s.p0.x + s.p1.x) * 0.5f, (s.p0.y + s.p1.y) * 0.5f, (s.p0.z + s.p1.z) * 0.5f};
    };
    const small::Vec3 entryPoint = mid(half->entry_8);
    const small::Vec3 exitPoint = mid(partner->entry_8);

    auto* node = static_cast<LinkNode*>(pools_44[0]->Take());
    node->next_0 = node->prev_4 = nullptr;
    node->entries_10 = HeapArray<CacheEntry*>{};
    node->entries_10.category = g_searchCategory;
    node->half_20 = half;
    node->typeBits_24 = half->type_30->typeBits_2C;
    CacheEnd* entryEnd = NewCacheEnd(from, to, entryPoint);
    CacheEnd* exitEnd = NewCacheEnd(from, to, exitPoint);
    node->ends_8[0] = entryEnd;
    node->ends_8[1] = exitEnd;

    // The link itself: entry end to exit end, costed by length times the type's cost factor.
    const float length = std::sqrt(DistSq(entryPoint, exitPoint));
    auto* link = static_cast<CacheEntry*>(pools_44[2]->Take());
    link->end_0 = entryEnd;
    link->to_4 = exitEnd;
    link->next_8 = entryEnd->entries_14;
    link->cost_C = TransitionCost(length * half->type_30->cost_30 * costScale_40);
    link->node_10 = node;
    entryEnd->entries_14 = link;
    node->entries_10.PushBack(link);

    ConnectToNearestCrossings(*entryEnd, *from, false, *node);
    ConnectToNearestCrossings(*exitEnd, *to, true, *node);

    half->registered_38 = node;
    node->next_0 = linkNodes_1C;
    if (linkNodes_1C) linkNodes_1C->prev_4 = node;
    linkNodes_1C = node;
}

// @func 0x0065005C SearchWorkspace::OnAreasAdded
void SearchWorkspace::OnAreasAdded(const spatial::PodArray<area::Area*>& areas) {
    if (cacheDisabled_8) return;
    for (int32_t i = 0; i < areas.count; ++i) {
        area::Area& area = *areas.data[i];
        area::Area::Edge* edges = area.MutableEdges();
        for (uint32_t e = 0; e < area.EdgeCount(); ++e)
            if (edges[e].link_0) edges[e].pad_10[1] = kUnknownEdgeCost;
    }

    // Crossing counts by edge length, relative to the layer's agent radius.
    const float radius = static_cast<const spatial::SpaceGraphs*>(owner_4)->radius_8;
    const float limits[2] = {(radius * 10.0f) * (radius * 10.0f), (radius * 100.0f) * (radius * 100.0f)};
    const int32_t firstNew = table_C.count;
    uint32_t nextSlot = uint32_t(firstNew);
    for (int32_t i = 0; i < areas.count; ++i) AssignEdgeCrossings(*areas.data[i], limits, nextSlot);
    for (int32_t i = 0; i < areas.count; ++i) BuildEdgeRecords(*areas.data[i]);
    const int32_t end = int32_t(nextSlot);
    if (firstNew >= end) return;

    // Resolve the new records' slot indices.
    TransitionRecord** table = Table();
    for (int32_t r = firstNew; r < end; ++r) {
        TransitionRecord& record = *table[r];
        for (int32_t s = 0; s < record.SlotCount(); ++s)
            record.slots_20[s].target = table[record.slots_20[s].targetIndex];
    }
    // Make every link two-way: a target that has no slot back to the new record takes it
    // in its first free (dropped) slot, with the same cost and class.
    for (int32_t r = firstNew; r < end; ++r) {
        TransitionRecord* record = table[r];
        for (int32_t s = 0; s < record->SlotCount(); ++s) {
            const TransitionRecord::Slot& link = record->slots_20[s];
            auto* target = const_cast<TransitionRecord*>(link.target);
            if (!target) continue;
            TransitionRecord::Slot* free = nullptr;
            bool linked = false;
            for (int32_t t = 0; t < target->SlotCount() && !linked; ++t) {
                TransitionRecord::Slot& back = target->slots_20[t];
                if (back.target == record) linked = true;
                else if (!back.target && !free) free = &back;
            }
            if (linked || !free) continue;
            uint32_t cost = link.extra >> 12;
            if (cost > 0xFFFFE) cost = 0xFFFFF;
            free->target = record;
            free->extra = (free->extra & 0xFF) | (link.extra & 0xF00) | (cost << 12);
        }
    }
}

void AssignHeapString(char** slot, const char* name) {
    // The new name is copied first, so `name` may be the current one.
    char* copy = nullptr;
    if (name) {
        copy = static_cast<char*>(r8::Memory().Allocate(static_cast<uint32_t>(std::strlen(name) + 1), g_nameCategory));
        std::strcpy(copy, name);
    }
    r8::Memory().Free(*slot);
    *slot = nullptr;
    if (copy) {
        *slot = static_cast<char*>(r8::Memory().Allocate(static_cast<uint32_t>(std::strlen(copy) + 1), 0));
        std::strcpy(*slot, copy);
    }
    r8::Memory().Free(copy);
}

}  // namespace navpower::r18

namespace navpower {
// @func 0x006A6D64 Mover::SetName
void Mover::SetName(const char* name) { r18::AssignHeapString(&debugName_310, name); }
}  // namespace navpower

namespace navpower::r18 {
// @func 0x006102DC MinDistanceToAreaAt
float MinDistanceToAreaAt(const small3::Segment& segment, const area::Area& area, float t1, float t2) {
    auto at = [&](float t) {
        return small::Vec3{segment.p0.x + (segment.p1.x - segment.p0.x) * t,
                           segment.p0.y + (segment.p1.y - segment.p0.y) * t,
                           segment.p0.z + (segment.p1.z - segment.p0.z) * t};
    };
    auto dist = [](const small::Vec3& a, const small::Vec3& b) {
        return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
    };
    const small::Vec3 a = at(t1), b = at(t2);
    const float da = dist(spatial::ClosestPointOnArea(area, a, nullptr), a);
    const float db = dist(spatial::ClosestPointOnArea(area, b, nullptr), b);
    return std::min(da, db);
}

// @func 0x0062A170 MovesAlongArea
bool MovesAlongArea(const small::Vec3& from, const small::Vec3& to, const area::Area& area) {
    const small::Vec3 n = spatial::AreaNormal(area);
    const small::Vec3 d{to.x - from.x, to.y - from.y, to.z - from.z};
    const float along = n.x * d.x + n.y * d.y + n.z * d.z;
    const small::Vec3 t{d.x - n.x * along, d.y - n.y * along, d.z - n.z * along};
    return std::sqrt(t.x * t.x + t.y * t.y + t.z * t.z) > small2::GetCurrentContextValue() / 10.0f;
}

// @func 0x00A7A9D8 DisjointSets::Union
void DisjointSets::Union(int32_t a, int32_t b) {
    auto* parent = static_cast<int32_t*>(parents_0->data);
    auto findAndCompress = [parent](int32_t x) {
        int32_t root = x;
        while (parent[root] >= 0) root = parent[root];
        while (parent[x] >= 0) {
            const int32_t next = parent[x];
            parent[x] = root;
            x = next;
        }
        return root;
    };
    const int32_t ra = findAndCompress(a);
    const int32_t rb = findAndCompress(b);
    if (ra == rb) return;
    if (ra < rb) {
        parent[ra] += parent[rb];
        parent[rb] = ra;
    } else {
        parent[rb] += parent[ra];
        parent[ra] = rb;
    }
}

// @func 0x0068B460 RequestedHeading
small::Vec3 RequestedHeading(const HeadingRequest& request, const small::Vec3& from, const small::Vec3& goal) {
    auto normalize = [](small::Vec3 v) {
        const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        const float inv = len >= 1.0842022e-19f ? 1.0f / len : 0.0f;
        return small::Vec3{v.x * inv, v.y * inv, v.z * inv};
    };
    switch (request.mode_0) {
    case 0:
    case 1:
        return normalize({goal.x - from.x, goal.y - from.y, goal.z - from.z});
    case 2:
        return normalize({request.vector_4.x - from.x, request.vector_4.y - from.y, request.vector_4.z - from.z});
    case 3:
        return normalize(request.vector_4);
    default:
        return small::g_defaultVector;
    }
}

float g_rayMissDistance = std::numeric_limits<float>::max();

// @func 0x006685BC RayCircleEntry
float RayCircleEntry(const small::Vec3& origin, const small::Vec3& dir, const small::Vec3& center,
                     float radius) {
    const float along = (center.x - origin.x) * dir.x + (center.y - origin.y) * dir.y;
    const float dx = origin.x + dir.x * along - center.x;
    const float dy = origin.y + dir.y * along - center.y;
    const float offLine = std::sqrt(dx * dx + dy * dy);
    if (offLine > radius) return g_rayMissDistance;
    return along - std::sqrt(radius * radius - offLine * offLine);
}

// ---- cache search (hierarchical area planner) ---------------------------------------------

namespace {
constexpr uint32_t kSerialMask = 0xFFFFF;          // bits_8: number of the last search that reached it
constexpr uint32_t kTouchesDynamic = 0x4000u;      // edges_18: either area is a dynamic area

// Whether the search's area flags select an area with exclusion bits `bits`: mode 0 (w[0])
// any of the flags w[1], otherwise all of them.
bool FlagsSelect(uint16_t bits, const small3::SampleIn& sample) {
    return sample.w[0] == 0 ? (bits & sample.w[1]) != 0 : (sample.w[1] & ~uint32_t(bits)) == 0;
}

float Distance(const small::Vec3& a, const small::Vec3& b) { return std::sqrt(DistSq(a, b)); }

void MarkReached(TransitionHeader& r, uint32_t serial, uint32_t cost, TransitionHeader* parent) {
    r.bits_8 = (r.bits_8 & ~kSerialMask) | (serial & kSerialMask);
    r.cost_C = cost;
    r.parent_10 = parent;
}
}  // namespace

void CacheOpenList::Push(TransitionHeader* record, uint32_t key) {
    entries.push_back({record, key});
    for (size_t i = entries.size() - 1; i / 2 != 0 && entries[i].key < entries[i / 2].key; i /= 2)
        std::swap(entries[i], entries[i / 2]);
}

TransitionHeader* CacheOpenList::PopMin() {
    TransitionHeader* top = entries[1].record;
    entries[1] = entries.back();
    entries.pop_back();
    const size_t n = entries.size();
    for (size_t i = 1;;) {
        size_t child = 2 * i;
        if (child >= n) break;
        if (child + 1 < n && entries[child + 1].key <= entries[child].key) ++child;
        if (entries[i].key <= entries[child].key) break;
        std::swap(entries[i], entries[child]);
        i = child;
    }
    return top;
}

CacheOpenList::Entry* CacheOpenList::Find(const TransitionHeader* record) {
    for (size_t i = 1; i < entries.size(); ++i)
        if (entries[i].record == record) return &entries[i];
    return nullptr;
}

void CacheOpenList::Lower(Entry& entry, uint32_t key) {
    entry.key = key;
    for (size_t i = size_t(&entry - entries.data()); i / 2 != 0 && entries[i].key < entries[i / 2].key; i /= 2)
        std::swap(entries[i], entries[i / 2]);
}

// @func 0x00651FCC SearchWorkspace::RebuildCache
void SearchWorkspace::RebuildCache() {
    costScale_40 = 100.0f / small2::GetCurrentContextValue();
    ClearCache();
    auto& layer = *static_cast<spatial::SpaceGraphs*>(owner_4);
    auto forEachArea = [&](auto&& fn) {
        for (int32_t g = 0; g < layer.slotCount_1C; ++g) {
            const area::Graph* graph = layer.slots_20[g];
            if (!graph) continue;
            spatial::GraphAreaCursor cursor{};
            cursor.static_0 = graph->staticAreas_14;
            cursor.staticEnd_4 = graph->StaticAreasEnd();
            cursor.dynamic_C = &graph->dynamicAreas_64;
            cursor.EnterSubAreas();
            for (;;) {
                const area::Area* owner = nullptr;
                if (cursor.static_0 < cursor.staticEnd_4)
                    owner = cursor.static_0;
                else if (cursor.dynamicIndex_10 < cursor.dynamic_C->count_68)
                    owner = static_cast<const area::Area*>(cursor.dynamic_C->data_64[cursor.dynamicIndex_10]);
                else
                    break;
                const bool hasSubAreas = owner->subAreas_4 && owner->subAreas_4->count_0 != 0;
                fn(*const_cast<area::Area*>(hasSubAreas ? cursor.sub_14 : owner));
                cursor.Advance();
            }
        }
    };

    forEachArea([](area::Area& a) {
        area::Area::Edge* edges = a.MutableEdges();
        for (uint32_t e = 0; e < a.EdgeCount(); ++e)
            if (edges[e].link_0) edges[e].pad_10[1] = kUnknownEdgeCost;
    });
    const float radius = layer.radius_8;
    const float limits[2] = {(radius * 10.0f) * (radius * 10.0f), (radius * 100.0f) * (radius * 100.0f)};
    uint32_t nextSlot = 0;
    forEachArea([&](area::Area& a) { AssignEdgeCrossings(a, limits, nextSlot); });

    std::vector<area::Area*> linked;
    forEachArea([&](area::Area& a) {
        BuildEdgeRecords(a);
        if (a.links_8) linked.push_back(&a);
    });
    TransitionRecord** table = Table();
    for (int32_t r = 0; r < table_C.count; ++r) {
        TransitionRecord& record = *table[r];
        for (int32_t s = 0; s < record.SlotCount(); ++s)
            record.slots_20[s].target = table[record.slots_20[s].targetIndex];
    }
    for (area::Area* a : linked)
        for (r23::LinkHalf* half = a->links_8; half; half = half->next_28) AddLinkNode(half);
    cacheDisabled_8 = 0;
}

// @func 0x00650470 SearchWorkspace::SeedSearch
void SearchWorkspace::SeedSearch(const small::Vec3& from, const area::Area& start, const small::Vec3& to,
                                 const r23::PathCostSample& cost, CacheOpenList& open) {
    auto open1 = [&](TransitionHeader& record, float distance) {
        const auto c = uint32_t(int64_t(distance * costScale_40));
        MarkReached(record, searchSerial_3C, c, nullptr);
        open.Push(&record, c);
    };
    const area::Area::Edge* edges = start.Edges();
    for (uint32_t e = 0; e < start.EdgeCount(); ++e) {
        if (!edges[e].link_0) continue;
        const uint32_t word = edges[e].pad_10[1];
        const uint32_t n = CrossingCount(word);
        for (uint32_t i = 0; i < n; ++i) {
            TransitionRecord& record = *Table()[(word & 0xFFFFFF) + ((word & kCrossingsForward) ? i : n - 1 - i)];
            if ((record.edges_18 & kTouchesDynamic) && FlagsSelect(record.areaFlags_1C, cost.sample)) continue;
            const small::Vec3 p = record.Point();
            float d = Distance(p, from);
            if (record.edges_18 & kRecordCollected) d += Distance(p, to);  // already a goal
            open1(record, d);
        }
    }
    for (const r23::LinkHalf* half = start.links_8; half; half = half->next_28) {
        if (!half->registered_38) continue;
        CacheEnd& entry = *half->registered_38->ends_8[0];
        open1(entry, Distance(entry.Point(), from));
    }
}

// @func 0x00652744 SearchWorkspace::ExpandRecord
void SearchWorkspace::ExpandRecord(TransitionHeader& record, const small::Vec3& to, const r23::PathCostSample& cost,
                                   uint32_t maxCost, CacheOpenList& open) {
    // A record in a dynamic area selected by the flags may still continue into others.
    const bool hereSelected = (record.edges_18 & kTouchesDynamic) && FlagsSelect(record.areaFlags_1C, cost.sample);

    auto relax = [&](TransitionHeader& target, uint32_t step, uint32_t areaClass) {
        const bool selected = FlagsSelect(target.areaFlags_1C, cost.sample);
        if (selected && (target.edges_18 & kTouchesDynamic) && !hereSelected) return;
        if (selected && !(target.edges_18 & kTouchesDynamic)) step *= areaClass;  // penalised
        uint32_t g = record.cost_C + step;
        const small::Vec3 p = target.Point();
        if (target.edges_18 & kRecordCollected) g += uint32_t(int64_t(Distance(p, to) * costScale_40));
        if (g > maxCost) return;
        const uint32_t h = uint32_t(int64_t(Distance(p, to) * 0.999f * costScale_40));
        if ((target.bits_8 & kSerialMask) != (searchSerial_3C & kSerialMask)) {
            MarkReached(target, searchSerial_3C, g, &record);
            open.Push(&target, g + h);
            return;
        }
        if (target.cost_C <= g) return;
        target.cost_C = g;
        target.parent_10 = &record;
        // Only still-open records are re-keyed (closed ones keep their place).
        if (CacheOpenList::Entry* entry = open.Find(&target)) open.Lower(*entry, g + h);
    };

    if (!(record.edges_18 & kRecordIsLinkEnd)) {
        auto& crossing = static_cast<TransitionRecord&>(record);
        for (int32_t s = 0; s < crossing.SlotCount(); ++s) {
            const TransitionRecord::Slot& slot = crossing.slots_20[s];
            if (!slot.target) continue;
            relax(*const_cast<TransitionRecord*>(slot.target), slot.extra >> 12, (slot.extra >> 8) & 0xF);
        }
    }
    for (CacheEntry* entry = record.entries_14; entry; entry = entry->next_8) {
        if (!(entry->node_10->typeBits_24 & cost.sample.w[3])) continue;  // link type not allowed
        relax(*entry->to_4, entry->cost_C, 1);
    }
}

// @func 0x0065304C SearchWorkspace::SearchCache
TransitionHeader* SearchWorkspace::SearchCache(const small::Vec3& from, const area::Area* start, const small::Vec3& to,
                                               const area::Area* goal, const r23::PathCostSample& cost) {
    // New search number; when the 20 bits run out every record's number is reset.
    if (++searchSerial_3C == 0x100000) {
        for (int32_t i = 0; i < table_C.count; ++i)
            if (table_C.data[i]) table_C.data[i]->bits_8 &= ~kSerialMask;
        searchSerial_3C = 1;
    }
    uint32_t maxCost = 0xFFFFFFFFu;
    if (cost.maxDistance_1C > 0.0f && cost.maxDistance_1C * costScale_40 < 4294967296.0f)
        maxCost = uint32_t(int64_t(cost.maxDistance_1C * costScale_40));

    HeapArray<TransitionHeader*> goals;
    goals.category = g_searchCategory;
    CollectAreaRecords(*goal, goals);  // marks them kRecordCollected

    CacheOpenList open;
    open.entries.reserve(100);
    SeedSearch(from, *start, to, cost, open);
    if (start->IsDynamic() && open.Empty()) {
        // Nothing leaves a dynamic start area under the flags: try again ignoring them.
        r23::PathCostSample relaxed = cost;
        relaxed.sample.w[1] = 0;
        SeedSearch(from, *start, to, relaxed, open);
    }

    TransitionHeader* reached = nullptr;
    while (!open.Empty()) {
        TransitionHeader* record = open.PopMin();
        if (record->edges_18 & kRecordCollected) {
            reached = record;
            break;
        }
        ExpandRecord(*record, to, cost, maxCost, open);
    }
    for (int32_t i = 0; i < goals.count; ++i) goals.data[i]->edges_18 &= ~kRecordCollected;
    r8::Memory().Free(goals.data);
    return reached;
}

// @func 0x0064F440 BuildCachePath
r13::CopiedWordArray* BuildCachePath(const area::Area* start, const area::Area* goal,
                                     const TransitionHeader* goalRecord) {
    std::vector<const area::Area*> path;
    path.reserve(20);
    path.push_back(goal);
    // Consecutive records share one area: the one the agent crosses between them.
    for (const TransitionHeader* node = goalRecord; node && node->parent_10; node = node->parent_10) {
        const TransitionHeader& parent = *node->parent_10;
        const area::Area* shared = nullptr;
        if (node->area_0 == parent.area_0 || node->area_0 == parent.neighbour_4)
            shared = node->area_0;
        else if (node->neighbour_4 == parent.area_0 || node->neighbour_4 == parent.neighbour_4)
            shared = node->neighbour_4;
        if (path.back() != shared) path.push_back(shared);
        if (shared == start) break;
    }
    if (path.back() != start) path.push_back(start);
    std::reverse(path.begin(), path.end());
    void* block = r8::Memory().Allocate(sizeof(r13::CopiedWordArray), r23::g_corridorRecordCategory);
    return new (block) r13::CopiedWordArray(r13::WordArray{path.data(), int32_t(path.size())});
}

// @func 0x006598C0 ProxiedAreaPath::ProxiedAreaPath
ProxiedAreaPath::ProxiedAreaPath(const r13::WordArray& areas) : r13::CopiedWordArray(areas) {
    proxies_18.category = r13::g_wordArrayCategory;
    proxies_18.Reserve(areas.count);
    for (int32_t i = 0; i < areas.count; ++i) {
        // NOTE: the area record's first word is its weak proxy slot.
        auto* target = reinterpret_cast<r23::WeakTarget*>(const_cast<area::Area*>(areas.areas[i]));
        r23::WeakProxy* proxy = target ? r23::AcquireWeakProxy(target) : nullptr;
        proxies_18.PushBack(proxy);  // the hold taken above moves into the list
    }
}

ProxiedAreaPath::~ProxiedAreaPath() {
    for (int32_t i = proxies_18.count - 1; i >= 0; --i)
        if (proxies_18.data[i]) r23::ReleaseWeakProxy(proxies_18.data[i]);
    proxies_18.Release();
}

// @func 0x006535F0 SearchWorkspace::PlanAreaPath
r13::CopiedWordArray* SearchWorkspace::PlanAreaPath(const small::Vec3& from, const area::Area* start,
                                                    const small::Vec3& to, const area::Area* goal,
                                                    const r23::PathCostSample& cost) {
    if (!start || !goal) return nullptr;
    if (start == goal) {
        const area::Area* only[1] = {start};
        void* block = r8::Memory().Allocate(sizeof(ProxiedAreaPath), r23::g_corridorRecordCategory);
        return new (block) ProxiedAreaPath(r13::WordArray{only, 1});
    }
    if (cacheDisabled_8) RebuildCache();
    TransitionHeader* reached = SearchCache(from, start, to, goal, cost);
    if (!reached || (reached->bits_8 & kSerialMask) != (searchSerial_3C & kSerialMask)) return nullptr;
    return BuildCachePath(start, goal, reached);
}

// @func 0x006537A0 SearchWorkspace::DebugDraw
void SearchWorkspace::DebugDraw(const debugdraw::Colour& colour) const {
    if (cacheDisabled_8) return;
    const small3::Mat44& frame = static_cast<const spatial::SpaceGraphs*>(owner_4)->space_0->toWorld_3C;
    auto line = [&](const small::Vec3& a, const small::Vec3& b) {
        const small::Vec3 points[2] = {a, b};
        debugdraw::DrawLines(frame, points, 2, colour);
    };
    for (int32_t r = 0; r < table_C.count; ++r) {
        const TransitionRecord* record = table_C.data[r];
        if (!record) continue;
        const small::Vec3 from = record->Point();
        for (int32_t s = 0; s < record->SlotCount(); ++s)
            if (record->slots_20[s].target) line(from, record->slots_20[s].target->Point());
    }
    for (const LinkNode* node = linkNodes_1C; node; node = node->next_0)
        for (int32_t i = 0; i < node->entries_10.count; ++i)
            line(node->entries_10.data[i]->end_0->Point(), node->entries_10.data[i]->to_4->Point());
}

}  // namespace navpower::r18
