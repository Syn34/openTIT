// Listener a plan layer notifies about its custom links (the layer's search workspace
// implements it; vtable 0x00F2C248).
#pragma once

#include "middleware/navpower/NavSmall.h"

namespace navpower::area { struct Area; }
namespace navpower::r13 { struct CopiedWordArray; }
namespace navpower::spatial { template <typename T> struct PodArray; }
namespace navpower::r23 {

struct LinkHalf;
struct PathCostSample;

struct LinkListener {
    virtual ~LinkListener() = default;  // NOTE: slots 0/1 in the original
    // Slot 2: drop any cached search state (edge costs changed).
    virtual void InvalidateCache() {}
    // Slot 3: `areas` are about to be replaced by re-carved sub-areas (`neighbours`: the areas
    // around them, when collected).
    virtual void OnAreasReplaced(const spatial::PodArray<area::Area*>& areas,
                                 const spatial::PodArray<area::Area*>& neighbours) {
        (void)areas, (void)neighbours;
    }
    // Slot 4: `areas` were created by re-carving.
    virtual void OnAreasAdded(const spatial::PodArray<area::Area*>& areas) { (void)areas; }
    // Slot 5: `half` became usable (only called while edge costs are kept lazily).
    virtual void OnLinkHalfAdded(LinkHalf* half) { (void)half; }
    virtual void OnLinkHalfRemoved(LinkHalf* half) = 0;
    // Slot 7: the type bits of the link `half` belongs to changed to `bits`.
    virtual void OnLinkTypeBitsChanged(LinkHalf* half, uint32_t bits) { (void)half, (void)bits; }
    // Slot 8: optional custom area planner consulted by PlanAreaPath when the stamp registry
    // asks for it; returns its own area path or null to fall back to the A* search.
    virtual r13::CopiedWordArray* PlanAreaPath(const small::Vec3& from, const area::Area* start,
                                               const small::Vec3& to, const area::Area* goal,
                                               const PathCostSample& cost) {
        (void)from, (void)start, (void)to, (void)goal, (void)cost;
        return nullptr;
    }
};

}  // namespace navpower::r23
