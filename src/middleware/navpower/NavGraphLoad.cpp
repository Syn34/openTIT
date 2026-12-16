// NavPower graph loading: the graph constructor/destructor, edge cost rescaling, the area
// tree setup and AddNavGraph.
#include "middleware/navpower/NavGraphLoad.h"

#include <cmath>
#include <new>

#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavIslands.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::spatial {

// @func 0x0066BFF4 AreaTree::Init
void AreaTree::Init(const uint8_t* data, bool ownsData, const small3::Mat44& placement) {
    data_0 = data;
    root_4 = reinterpret_cast<const AreaTreeNode*>(data + 0x1C);  // nodes follow the block header
    ownsData_8 = ownsData;
    toLocal_C = placement;
    r23::InvertRigidTransform(toLocal_C);
}

}  // namespace navpower::spatial

namespace navpower::area {

namespace {

constexpr uint32_t kUnknownEdgeCost = 0xFFFFFF;
constexpr uint32_t kOldNoRegion = 0x1FFFF;  // "no region" in graphs of version <= 0x25

uint32_t CostClass(const Area& a) { return (a.shape_2C >> 20) & 0xF; }

bool IsZero(const small::Vec3& v) { return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f; }
bool IsIdentity(const small3::QuatWxyz& q) { return q.w == 1.0f && q.x == 0.0f && q.y == 0.0f && q.z == 0.0f; }

// Calls `fn(Area&)` for every static area of the graph.
template <typename Fn>
void ForEachStaticArea(Graph& graph, Fn fn) {
    const Area* end = graph.StaticAreasEnd();
    for (const Area* a = graph.staticAreas_14; a && a < end; a = a->NextStatic()) fn(*const_cast<Area*>(a));
}

template <typename T>
void FreeArray(HeapArray<T>& array) {
    r8::Memory().Free(array.data);
    array = HeapArray<T>{};
}

}  // namespace

// @func 0x006196AC Graph::Graph
Graph::Graph(const Space* space, spatial::SpaceGraphs* layer, uint8_t* data, uint32_t index,
             const small::Vec3& position, const float rotation[4], uint32_t layerOffset,
             const small::Vec3* agentDims)
    : space_0(space), layer_4(layer), areaBase_8(data), index_C(index),
      header_10(reinterpret_cast<GraphHeader*>(data)),
      staticAreas_14(reinterpret_cast<const Area*>(data + kGraphAreasOffset)),
      dynamicAreas_64{nullptr, 0}, dynamicCapacity_6C(0), dynamicCategory_70(r13::g_wordArrayCategory),
      bounds_A4{}, leaf_BC(nullptr), status_C0(2) {
    tree_18.data_0 = nullptr;
    tree_18.root_4 = nullptr;
    tree_18.ownsData_8 = false;
    tree_18.toLocal_C = small3::Mat44{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
    seamAreas_74.category = neighbours_84.category = flaggedAreas_94.category = r13::g_wordArrayCategory;

    // The area tree block follows the PS3 static area records; the records themselves are
    // replaced by native ones (neighbour offsets become pointers).
    const uint8_t* treeData = data + kGraphAreasOffset + header_10->staticAreaBytes_8;
    ConvertStaticAreas(*this);

    // Place the graph: its box and every area move into the space frame.
    const small3::QuatWxyz q{rotation[0], rotation[1], rotation[2], rotation[3]};
    small3::Mat44 placement;
    small3::BuildTransform(placement, q, position);
    if (!IsZero(position) || !IsIdentity(q)) {
        small3::Aabb box{header_10->boundsMin_24, header_10->boundsMax_30};
        box = small3::TransformAabb(box, placement);
        header_10->boundsMin_24 = box.min;
        header_10->boundsMax_30 = box.max;
        const bool translateOnly = IsIdentity(q);
        ForEachStaticArea(*this, [&](Area& a) {
            if (translateOnly)
                reinterpret_cast<small3::Polygon&>(a).Translate(position);
            else
                reinterpret_cast<r13::AreaPolygon&>(a).Transform(placement);
        });
    }
    bounds_A4 = {header_10->boundsMin_24, header_10->boundsMax_30};

    // Old graphs numbered "no region" 0x1FFFF; it is 0x3FFFF (kMaxRegion + 1) now.
    if (header_10->version_0 <= 0x25) {
        ForEachStaticArea(*this, [](Area& a) {
            if (((a.flags_28 >> 7) & 0x1FFFF) == kOldNoRegion) a.flags_28 |= 0x3FFFFu << 7;
        });
    }

    // Stamp the graph slot (and the shifted plan layer) into every area; keep the flagged ones.
    ForEachStaticArea(*this, [&](Area& a) {
        a.ids_30 = (a.ids_30 & ~0x0FFF0000u) | ((index & 0xFFF) << 16);
        if (layerOffset != 0) a.layer_34 = (a.layer_34 & 0x07FFFFFFu) | (((a.layer_34 >> 27) + layerOffset) << 27);
        if (a.shape_2C & 0x80000000u) flaggedAreas_94.PushBack(&a);
    });

    // Edge costs were built for one world scale.
    bool rescale = false;
    const float runtimeScale = small2::GetCurrentContextValue();
    if (header_10->buildScale_10 != runtimeScale) {
        async::ReportError(
            "runtime scale of %f does not match build scale of %f.  Rebuilding selected NavGraph elements.\n",
            double(runtimeScale), double(header_10->buildScale_10));
        rescale = true;
    }
    const bool invalidate = api::System().parts_8->Planner()->lazyEdgeCosts_14;
    if (invalidate || rescale) RescaleEdgeCosts(invalidate);

    header_10->planLayer_4 += layerOffset;
    if (agentDims) {
        // The layer's agent dimensions win over the ones the graph was built with.
        if (agentDims->x != header_10->radius_18)
            async::ReportError("Radius of %3.1f for new NavGraph differs from previous value of %3.1f.  Ignoring.\n",
                               double(header_10->radius_18), double(agentDims->x));
        if (agentDims->y != header_10->stepHeight_1C)
            async::ReportError(
                "Step height of %3.1f for new NavGraph differs from previous value of %3.1f.  Ignoring.\n",
                double(header_10->stepHeight_1C), double(agentDims->y));
        if (agentDims->z != header_10->agentHeight_20)
            async::ReportError("Height of %3.1f for new NavGraph differs from previous value of %3.1f.  Ignoring.\n",
                               double(header_10->agentHeight_20), double(agentDims->z));
        header_10->radius_18 = agentDims->x;
        header_10->stepHeight_1C = agentDims->y;
        header_10->agentHeight_20 = agentDims->z;
    }

    tree_18.Init(treeData, false, placement);
    status_C0 = islands::BuildGraphIslands(*layer_4->regions_14, *this) ? 0 : 1;
}

// @func 0x00618364 Graph::AppendDynamicAreas
void Graph::AppendDynamicAreas(HeapArray<const Area*>& out) const {
    out.Reserve(out.count + dynamicAreas_64.count_68);
    for (int32_t i = 0; i < dynamicAreas_64.count_68; ++i) out.PushBack(static_cast<const Area*>(dynamicAreas_64.data_64[i]));
    out.Reserve(out.count + seamAreas_74.count);
    for (int32_t i = 0; i < seamAreas_74.count; ++i) out.PushBack(seamAreas_74.data[i]);
}

// @func 0x0061AE88 Graph::~Graph
Graph::~Graph() {
    islands::RemoveGraphIslands(*layer_4->regions_14, *this);
    ForEachStaticArea(*this, [](Area& a) { ReleaseArea(&a); });
    for (int32_t i = 0; i < dynamicAreas_64.count_68; ++i) ReleaseArea(static_cast<Area*>(dynamicAreas_64.data_64[i]));
    ReleaseStaticAreas(areaBase_8);
    staticAreas_14 = nullptr;
    areaBase_8 = nullptr;
    FreeArray(flaggedAreas_94);
    FreeArray(neighbours_84);
    FreeArray(seamAreas_74);
    r8::Memory().Free(dynamicAreas_64.data_64);
    dynamicAreas_64 = {nullptr, 0};
    dynamicCapacity_6C = 0;
    // The tree block belongs to the resource unless the tree owns it (as OwnedBlock::Release).
    if (tree_18.ownsData_8) r8::Memory().Free(const_cast<uint8_t*>(tree_18.data_0));
    tree_18.data_0 = nullptr;
    tree_18.root_4 = nullptr;
    tree_18.ownsData_8 = false;
}

// @func 0x006191E0 Graph::RescaleEdgeCosts
void Graph::RescaleEdgeCosts(bool invalidate) {
    const float costPerUnit = 1000.0f / small2::GetCurrentContextValue();
    spatial::GraphAreaCursor cursor{};
    cursor.static_0 = staticAreas_14;
    cursor.staticEnd_4 = StaticAreasEnd();
    cursor.dynamic_C = &dynamicAreas_64;
    cursor.EnterSubAreas();
    for (;;) {
        const Area* owner = nullptr;
        if (cursor.static_0 < cursor.staticEnd_4)
            owner = cursor.static_0;
        else if (cursor.dynamicIndex_10 < dynamicAreas_64.count_68)
            owner = static_cast<const Area*>(dynamicAreas_64.data_64[cursor.dynamicIndex_10]);
        else
            break;
        const bool hasSubAreas = owner->subAreas_4 && owner->subAreas_4->count_0 != 0;
        Area& area = *const_cast<Area*>(hasSubAreas ? cursor.sub_14 : owner);
        Area::Edge* edges = area.MutableEdges();
        for (uint32_t i = 0; i < area.EdgeCount(); ++i) {
            // Edge word 1 holds the integer cost of crossing into the neighbour.
            if (invalidate) {
                edges[i].pad_10[1] = kUnknownEdgeCost;
                continue;
            }
            const Area* next = edges[i].link_0;
            if (!next) {
                edges[i].pad_10[1] = 0;
                continue;
            }
            const float dx = area.center_10.x - next->center_10.x;
            const float dy = area.center_10.y - next->center_10.y;
            const float dz = area.center_10.z - next->center_10.z;
            const float classes = float(CostClass(area) + CostClass(*next));
            edges[i].pad_10[1] =
                uint32_t(int64_t(std::sqrt(dx * dx + dy * dy + dz * dz) * costPerUnit * 0.5f * classes + 1.0f));
        }
        cursor.Advance();
    }
}

// @func 0x00623C3C AddNavGraph
Graph* AddNavGraph(spatial::SpaceGraphs& layer, uint8_t* data, const GraphPlacement& placement) {
    layer.indexFrozen_4048 = true;
    struct Unfreeze {
        spatial::SpaceGraphs& layer;
        ~Unfreeze() { layer.indexFrozen_4048 = false; }
    } unfreeze{layer};

    // First free slot (or a new one at the end).
    int32_t index = -1;
    if (layer.graphCount_18 == layer.slotCount_1C) {
        if (layer.slotCount_1C <= 0xFFF) index = layer.slotCount_1C;
    } else {
        for (int32_t i = 0; i < layer.slotCount_1C; ++i)
            if (!layer.slots_20[i]) {
                index = i;
                break;
            }
    }
    if (index < 0) {
        async::ReportError("Layer %d is full (max %d graphs per layer). AddNavGraph aborted.\n", int(layer.field_4),
                           0x1000);
        return nullptr;
    }

    // Graphs after the first must match the layer's agent dimensions.
    const small::Vec3 layerDims{layer.radius_8, layer.stepHeight_C, layer.height_10};
    const small::Vec3* agentDims = layer.graphCount_18 > 0 ? &layerDims : nullptr;

    // The placement is relative to the space.
    const Space& space = *layer.space_0;
    const small::Vec3 position = small3::TransformPoint(space.transform_7C, placement.position_0);
    small3::QuatWxyz local = placement.rotation_C;
    small3::QuatNormalize(local);
    const small3::QuatWxyz rotation = small3::QuatMultiply(space.rotation_28, local);
    const float rotationWords[4] = {rotation.w, rotation.x, rotation.y, rotation.z};

    void* memory = r8::Memory().Allocate(sizeof(Graph), r13::g_wordArrayCategory);
    auto* graph = new (memory) Graph(&space, &layer, data, uint32_t(index), position, rotationWords,
                                     placement.layerOffset_1C, agentDims);
    if (graph->status_C0 != 0) {
        const int32_t status = graph->status_C0;
        graph->~Graph();
        r8::Memory().Free(graph);
        if (status == 1)
            async::ReportError("Failed to create NavGraph on layer %d due to insufficient islands.\n", int(layer.field_4));
        else
            async::ReportError("Failed to create NavGraph. AddNavGraph aborted.\n");
        return nullptr;
    }

    ++layer.graphCount_18;
    if (index >= layer.slotCount_1C) layer.slotCount_1C = index + 1;
    layer.slots_20[index] = graph;
    if (layer.graphCount_18 == 1) {
        layer.radius_8 = graph->header_10->radius_18;
        layer.stepHeight_C = graph->header_10->stepHeight_1C;
        layer.height_10 = graph->header_10->agentHeight_20;
    }

    // Index the graph: few new graphs are kept in the unindexed list, past 24 the tree is rebuilt.
    spatial::GraphIndex& graphIndex = layer.index_4024;
    if (graphIndex.unindexed_8.count > 0x18) {
        graphIndex.unindexed_8.count = 0;
        graphIndex.pending_18 = 0;
        graphIndex.Rebuild();
    } else {
        graphIndex.unindexed_8.PushBack(graph);
    }
    if (layer.searchWorkspace_4020) layer.searchWorkspace_4020->InvalidateCache();

    ConnectToNeighbourGraphs(*graph);
    return graph;
}

}  // namespace navpower::area

namespace navpower::spatial {

// @func 0x0061A0C8 SpaceGraphs::RescaleEdgeCosts
void SpaceGraphs::RescaleEdgeCosts(bool invalidate) {
    for (int32_t i = 0; i < slotCount_1C; ++i)
        if (slots_20[i]) slots_20[i]->RescaleEdgeCosts(invalidate);
    if (invalidate) searchWorkspace_4020->InvalidateCache();
}

}  // namespace navpower::spatial

namespace navpower::area {

// @func 0x00627E64 NavGraphResourceHandler
// Resource loader for nav graph blocks: adds the graphs at the reader's cursor to the space's
// planner and moves the cursor past them.
bool NavGraphResourceHandler(void* space, uint32_t key, void* reader, void* placement) {
    (void)key;
    auto& blocks = *static_cast<r23::BlockReader*>(reader);
    auto& planner = *static_cast<PlanLayerTable*>(static_cast<Space*>(space)->Module(kPlannerModule));
    blocks.cursor_C += AddNavGraphResource(planner, blocks.cursor_C, *static_cast<const GraphPlacement*>(placement));
    return true;
}

// @func 0x00623FC8 AddNavGraphResource
uint32_t AddNavGraphResource(PlanLayerTable& planner, uint8_t* resource, const GraphPlacement& placement) {
    auto* words = reinterpret_cast<uint32_t*>(resource);
    // NOTE: as in the original, a non-zero first byte of the order mark means host order.
    const bool hostOrder = resource[0] != 0;
    uint32_t version = words[1];
    if (!hostOrder) small2::ByteSwapWordInPlace(&version);
    if (version != 0x25 && version != 0x26) {
        async::ReportError("NavGraph version is out of date. AddResource aborted.\n");
        return 0;
    }

    uint8_t* const firstBlock = resource + 0xC;
    if (!hostOrder) {
        words[0] = words[0] != 0 ? 0 : 0xFFFFFFFFu;  // flip the order mark
        small2::ByteSwapWordInPlace(&words[1]);
        small2::ByteSwapWordInPlace(&words[2]);
        uint8_t* block = firstBlock;
        for (int32_t g = 0; g < int32_t(words[2]); ++g) {
            auto* header = reinterpret_cast<GraphHeader*>(block);
            header->SwapByteOrder();
            uint8_t* p = block + kGraphAreasOffset;
            uint8_t* const areasEnd = p + header->staticAreaBytes_8;
            while (p < areasEnd) {
                auto* area = reinterpret_cast<DiskArea*>(p);
                r23::SwapAreaByteOrder(area);
                p += sizeof(DiskArea) + area->EdgeCount() * sizeof(DiskEdge);
            }
            r23::SwapTreeBlockByteOrder(p);
            block += header->blockBytes_C;
        }
    }

    uint32_t addedLayers = 0;
    uint8_t* block = firstBlock;
    for (int32_t g = 0; g < int32_t(words[2]); ++g) {
        auto* header = reinterpret_cast<GraphHeader*>(block);
        const uint32_t layerIndex = header->planLayer_4 + placement.layerOffset_1C;
        if (layerIndex > 31) {
            async::ReportError("attempt to add layer with layerIndex=%d, which is outside the allowed 0-31 range\n",
                               int(layerIndex));
        } else {
            PlanLayer*& layer = planner.layers_8[layerIndex];
            if (!layer) {
                void* memory = r8::Memory().Allocate(sizeof(PlanLayer), r13::g_wordArrayCategory);
                layer = new (memory) PlanLayer();
                spatial::InitLayerGraphs(layer, planner.space_4, layerIndex);
            }
            if (AddNavGraph(*layer, block, placement)) addedLayers |= 1u << layerIndex;
        }
        block += header->blockBytes_C;
    }
    islands::RegenerateTypeLinks(planner, planner.linkTypes_88, addedLayers);
    // NOTE: the original then calls an empty planner hook (0x00627A1C).
    return uint32_t(block - resource);
}

}  // namespace navpower::area
