// NavPower graph loading: placing a loaded navigation graph resource in a plan layer.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::spatial { struct SpaceGraphs; }

namespace navpower::area {

// Where a graph resource goes: position and rotation in its space, and the shift applied to
// the plan layer of every area.
struct GraphPlacement {
    small::Vec3 position_0;
    small3::QuatWxyz rotation_C;
    uint32_t layerOffset_1C;
};

// Creates a graph for the resource `data` in the first free slot of `layer`, placed in the
// layer's space, registers it with the layer's graph index and connects it to its
// neighbours. Null (with an error report) when the layer is full or the graph could not be
// set up.
Graph* AddNavGraph(spatial::SpaceGraphs& layer, uint8_t* data, const GraphPlacement& placement);

// Adds every graph of a nav graph resource to the planner's plan layers (creating layers as
// needed). `resource`: order mark word, version (0x25 or 0x26), graph count, then one block
// per graph (GraphHeader, static areas, area tree; GraphHeader::blockBytes_C apart). A block
// in the other byte order is converted in place first. Returns the number of bytes the
// resource spans, 0 when its version is not supported.
uint32_t AddNavGraphResource(PlanLayerTable& planner, uint8_t* resource, const GraphPlacement& placement);

// Resource handler (r22::ResourceHandlerTable::Handler) for nav graph blocks: `space` is the
// target Space, `reader` the r23::BlockReader positioned at the block, `placement` the
// GraphPlacement (replay::ResourceOffset) given to AddResource.
bool NavGraphResourceHandler(void* space, uint32_t key, void* reader, void* placement);

// Removal (NavGraphRemove.cpp).
// Takes `graph` out of `layer`: releases its dynamic and seam areas, destroys the links of
// the link types touching it, unhooks it from its neighbours and the graph index, frees it.
void RemoveNavGraph(spatial::SpaceGraphs& layer, Graph* graph);
// Removes every graph of a resource added with AddNavGraphResource.
void RemoveNavGraphResource(PlanLayerTable& planner, uint8_t* resource);
// Remove handler for nav graph blocks (`reader`: the r23::BlockReader at the block).
bool NavGraphRemoveHandler(void* space, uint32_t key, void* reader);

// Joins the edges of a newly added graph to the graphs overlapping its box (within the
// planner's connection distance).
void ConnectToNeighbourGraphs(Graph& graph);

// Drops the native static area records ConvertStaticAreas made for the resource `areaBase`.
void ReleaseStaticAreas(const uint8_t* areaBase);

}  // namespace navpower::area
