// hkpBoxBoxAgent3: box against box with a contact manifold of up to eight points, each the
// meeting of a corner with a face or of two edges.
#pragma once
#include <cstdint>

#include "middleware/havok/hkCollisionInput.h"
#include "middleware/havok/hkFeaturePairCache.h"
#include "middleware/havok/hkMath.h"

namespace hk {

// hkpBoxBoxManifold.
// Feature ids: a face of A is 0-2 (its axis), a face of B 4-6; the other id is then the
// corner of the other box (bits 4-6: negative along x, y, z) with bit 3 set when the face
// is the negative one. For two edges both ids hold a corner and the edge's axis (bits
// 0-1), and A's has bit 7 set.
struct BoxBoxManifold : FeaturePairCache {
    bool m_hasNormals = false;   // +0x23 the two normals below are set
    // The contact normal (B to A) when the points were last searched for: in A's frame,
    // and what it was in B's then. They come apart as the boxes turn against each other.
    // NOTE: the console packs the second one into 32 bits.
    Vector4 m_normalInB;         // +0x24
    Vector4 m_normalInA;         // +0x30
};

namespace BoxBoxAgent3 {

struct Data {
    BoxBoxManifold manifold;
};

void* create(const Agent3Input& input, AgentEntry* entry, void* data);
void destroy(AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner,
             const CollisionDispatcher* dispatcher);
// Refreshes the manifold, looks for new points and appends all of them to the output.
void* process(const Agent3ProcessInput& input, AgentEntry* entry, void* data, Vector4* separatingNormal,
              ProcessCollisionOutput& output);
// Registers the agent for a pair of box shapes; returns the agent3 type.
int registerAgent3(CollisionDispatcher& dispatcher, int typeA, int typeB);

} // namespace BoxBoxAgent3

} // namespace hk
