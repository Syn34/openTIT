// Region labelling of the edge mesh built while carving obstacles into a graph.
// NOTE: views of the carving mesh (spatial::HalfEdgeMesh): "MeshFace" is a vertex
// (spatial::PointNode: edge_14, flags_18) and "MeshEdge" a half-edge (spatial::TrackingRecord:
// head vertex +8, twin +0xC, cycle link +0x14, flags +0x48), so a region is a connected set
// of vertices (see HalfEdgeMesh::SeparatePinnedStitches).
#include <cstdint>
#include <vector>

namespace navpower::mesh {

struct MeshFace;
struct MeshEdge {
    uint8_t pad_0[8];
    MeshFace* face_8;   // face on this side of the edge
    MeshEdge* sym_C;    // the same edge seen from the other side
    uint8_t pad_10[4];
    MeshEdge* next_14;  // next edge of the ring
    uint8_t pad_18[0x48 - 0x18];
    uint32_t flags_48;  // bit 3: the edge blocks (regions do not spread across it)
};
struct MeshFace {
    uint8_t pad_0[0x14];
    MeshEdge* edge_14;
    uint32_t bits_18;  // bits 16..25: region id (0x3FF = none yet)
};

void FloodFillRegion(MeshFace* seed, uint32_t region);

namespace {
constexpr uint32_t kRegionMask = 0x03FF0000u;
void SetRegion(MeshFace* face, uint32_t region) {
    face->bits_18 = (face->bits_18 & ~kRegionMask) | ((region & 0x3FF) << 16);
}
bool HasRegion(const MeshFace* face) { return (face->bits_18 & kRegionMask) != kRegionMask; }
}  // namespace

// Gives `seed` and every face reachable from it without crossing a blocking edge the
// region id `region` (only faces without a region yet are entered).
// @func 0x00654960 FloodFillRegion
void FloodFillRegion(MeshFace* seed, uint32_t region) {
    std::vector<MeshFace*> pending{seed};
    SetRegion(seed, region);
    while (!pending.empty()) {
        MeshFace* face = pending.back();
        pending.pop_back();
        MeshEdge* const start = face->edge_14;
        if (!start) continue;
        // Walk the face's ring alternating sym and next steps; every other edge is a
        // boundary edge of the face whose far side is examined.
        MeshEdge* edge = start;
        bool boundary = true;
        for (;;) {
            if (boundary && !(edge->flags_48 & 8)) {
                MeshFace* neighbour = edge->sym_C->face_8;
                if (!HasRegion(neighbour)) {
                    SetRegion(neighbour, region);
                    pending.push_back(neighbour);
                }
            }
            edge = boundary ? edge->sym_C : edge->next_14;
            if (edge == start) break;
            boundary = !boundary;
        }
    }
}

}  // namespace navpower::mesh
