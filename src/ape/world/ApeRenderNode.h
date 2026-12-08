// openTIT - Render node table shared by the world objects and the renderer.
//
// Every renderable world object (geometry, light, emitter and camera
// instances) owns one entry of a dense table; the object stores the entry
// index (ApeObj::m_renderNode) and the entry points back at its owner. A
// second array, parallel to the nodes, holds each node's world bounding
// sphere for culling. The renderer fills the rest of a node; only the parts
// the world code touches are named here.
#pragma once

#include "ape/math/ApeBounds.h"

#include <cstdint>

namespace ape::world {

class ApeObj;
struct ApeProcAnimChannels;
struct ApeSplineAnim;

// Bits of ApeRenderNode::procFlags (console byte 0x9C).
enum ApeRenderNodeFlags : uint8_t {
    kRenderNode_InlineChannels = 0x10,   // the first channel block lives in the node (inlineChannels)
    kRenderNode_GroupStart     = 0x20,   // first node of an animated hierarchy
    kRenderNode_UpdateBounds   = 0x40,   // animating moves the bounds: refresh them afterwards
    kRenderNode_Hierarchy      = 0x80,   // the target is a local transform: refresh the root's hierarchy
};

// A node is also the record of its owner's procedural animation
// (ApeProcAnim.h): the frame the animation is applied in, the animated
// parts and the transform the result is written to. The nodes are owned by
// the procedural animation manager (ApeProceduralMatrixAnimMgr).
struct alignas(16) ApeRenderNode {
    Matrix34 localFrame;        // 0x00 the owner's local transform when the animation was bound
    // 0x40: storage for the first channel block (rotation, or translation
    // when the node has no rotation), see kRenderNode_InlineChannels.
    alignas(4) uint8_t inlineChannels[0x40];
    // 0x80 / 0x84: rotation (degrees) and translation channels of the
    // procedural animation; ClearRenderNodeRefs restarts them. A node with
    // a rotation part owns the block of both through field_84.
    ApeProcAnimChannels* field_80;
    ApeProcAnimChannels* field_84;
    // 0x88: the spline following part (a manager pool block).
    ApeSplineAnim* field_88;
    Matrix34* field_8C;         // 0x8C the transform the animation drives (the owner's local or world)
    struct ApeVisRecord* visRecord; // 0x90 draw record of geometry/emitter instances (ApeVisTable.h)
    ApeObj* owner;              // 0x94
    ApeObj* root;               // 0x98 root of the owner's hierarchy (group starts)
    uint8_t procFlags;          // 0x9C ApeRenderNodeFlags
    uint8_t field_9D[3];
};

// Bits of ApeRenderNodeBounds::flags1C.
enum ApeRenderNodeBoundsFlags : uint8_t {
    kRenderNodeBounds_Complex        = 0x04,   // the group has a spline or a rotation with a translation
    kRenderNodeBounds_Simple         = 0x08,   // the group has neither
    kRenderNodeBounds_UpdateOffscreen = 0x10,  // animates wherever the camera is
    kRenderNodeBounds_ProcAnimOff    = 0x20,   // paused (tag "Disabled", anim script EnableProcAnim)
    kRenderNodeBounds_UpdateBounds   = 0x40,   // copy of kRenderNode_UpdateBounds
    kRenderNodeBounds_Hierarchy      = 0x80,   // copy of kRenderNode_Hierarchy
};

struct alignas(16) ApeRenderNodeBounds {
    Sphere sphere;              // world bounding sphere of the owner
    // 0x10: camera distance within which the animation runs, its square, and
    // the square of the distance inside which it runs at full speed.
    float linkRadius;
    float linkRadiusSq;
    float fullRateRadiusSq;
    uint8_t flags1C;            // ApeRenderNodeBoundsFlags
    uint8_t groupExtra;         // 0x1D group starts: number of further nodes in the group
    uint8_t field_1E[2];
};

// The table (pointer at 0x01194598 on the console).
struct ApeRenderNodeTable {
    ApeRenderNode* nodes = nullptr;
    ApeRenderNodeBounds* bounds = nullptr;
    uint16_t count = 0;
    uint16_t capacity = 0;
    // NOTE: the console keeps capacity - 1 at +0x0A and the capacity at +0x0C.
    // Frees the per-node blocks (console: virtual slot 4 of the manager's
    // block pool). Null leaves them alone.
    void (*freeBlock)(void* block) = nullptr;
};

// The active table; null until the renderer creates one.
extern ApeRenderNodeTable* g_renderNodeTable;

// Node owned by `obj`, or null.
ApeRenderNode* GetRenderNodeOf(const ApeObj& obj);
// Bounds entry that belongs to a node.
ApeRenderNodeBounds* GetRenderNodeBounds(const ApeRenderNode* node);
// Removes a node from the table, compacting the table and renumbering the
// owners of the nodes that moved.
void ReleaseRenderNode(uint16_t index);
// Clears the vectors / pointers a node borrows from its owner.
void ClearRenderNodeRefs(ApeRenderNode* node);

} // namespace ape::world
