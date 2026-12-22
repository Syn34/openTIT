// Region labelling of the edge mesh built while carving obstacles into a graph: a region is a
// connected set of vertices (see HalfEdgeMesh::SeparatePinnedStitches).
#include <cstdint>
#include <vector>

#include "middleware/navpower/NavSpatial.h"

namespace navpower::spatial {

namespace {
constexpr uint32_t kRegionMask = 0x03FF0000u;  // PointNode::flags_18; all set: no region yet
constexpr uint32_t kBlocking = 8u;             // TrackingRecord::flags_48
void SetRegion(PointNode* vertex, uint32_t region) {
    vertex->flags_18 = (vertex->flags_18 & ~kRegionMask) | ((region & 0x3FF) << 16);
}
bool HasRegion(const PointNode* vertex) { return (vertex->flags_18 & kRegionMask) != kRegionMask; }
}  // namespace

// @func 0x00654960 FloodFillRegion
void FloodFillRegion(PointNode* seed, uint32_t region) {
    std::vector<PointNode*> pending{seed};
    SetRegion(seed, region);
    while (!pending.empty()) {
        PointNode* vertex = pending.back();
        pending.pop_back();
        TrackingRecord* const first = vertex->edge_14;
        if (!first) continue;
        // Turn around the vertex through its incoming half-edges; each comes from a neighbour.
        TrackingRecord* incoming = first;
        do {
            TrackingRecord* const outgoing = incoming->twin_C;
            if (!(incoming->flags_48 & kBlocking)) {
                auto* neighbour = static_cast<PointNode*>(outgoing->head_8);
                if (!HasRegion(neighbour)) {
                    SetRegion(neighbour, region);
                    pending.push_back(neighbour);
                }
            }
            if (outgoing == first) break;
            incoming = outgoing->prev_14;
        } while (incoming != first);
    }
}

}  // namespace navpower::spatial
