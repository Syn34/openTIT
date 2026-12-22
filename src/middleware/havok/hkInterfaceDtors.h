// Small polymorphic helper interfaces of the collision code (query collectors and the
// shape interfaces of the GSK / convex-overlap algorithms, the contact-point saver's
// entity selectors). They own nothing; their destructors only exist because the classes
// are polymorphic. Objects of the heap-allocated ones come from the Havok heap
// (hkMemoryRouter::heap), the others from the game's global operator new.
#pragma once

#include <cstddef>
#include <cstdint>

#include "middleware/havok/hkConvexShape.h"

namespace hk {

// Allocation through the Havok heap, sized on release (HK_DECLARE_CLASS_ALLOCATOR).
struct HeapAllocated {
    static void* operator new(std::size_t size);
    static void operator delete(void* p, std::size_t size);
};

// hkpAabbCastCollector and the two collectors derived from it.
class AabbCastCollector : public HeapAllocated {
public:
    virtual ~AabbCastCollector() = default;
    static void destroyAndFree(AabbCastCollector* collector);
    // A leaf (shape key) whose bounding volume the cast box sweeps through.
    virtual void addLeaf(std::uint32_t key) { (void)key; }
};

class BvTreeLinearCastAabbCastCollector : public AabbCastCollector {
public:
    ~BvTreeLinearCastAabbCastCollector() override;
    static void destroyAndFree(BvTreeLinearCastAabbCastCollector* collector);
};

class StaticCompoundAabbCastCollectorWrapper : public AabbCastCollector {
public:
    ~StaticCompoundAabbCastCollectorWrapper() override;
    static void destroyAndFree(StaticCompoundAabbCastCollectorWrapper* collector);
};

// hkcdGskBase::ShapeInterface and its ray-cast specialisation.
class GskShapeInterface : public HeapAllocated {
public:
    virtual ~GskShapeInterface();
    static void destroyAndFree(GskShapeInterface* shape);
};

class GskRayCastShapeInterface : public GskShapeInterface {
public:
    ~GskRayCastShapeInterface() override;
    static void destroyAndFree(GskRayCastShapeInterface* shape);
};

// IConvexOverlapImpl::ShapeInterface
class ConvexOverlapShapeInterface : public HeapAllocated {
public:
    virtual ~ConvexOverlapShapeInterface();
    static void destroyAndFree(ConvexOverlapShapeInterface* shape);
};

// hkgpMesh::IConvexOverlap (global heap).
class MeshConvexOverlap {
public:
    virtual ~MeshConvexOverlap();
    static void destroyAndFree(MeshConvexOverlap* overlap);
};

// hkpSaveContactPointsUtil::EntitySelector and its select-everything default (global heap).
class SaveContactPointsEntitySelector {
public:
    virtual ~SaveContactPointsEntitySelector();
    static void destroyAndFree(SaveContactPointsEntitySelector* selector);
};

class SaveContactPointsSelectAll : public SaveContactPointsEntitySelector {
public:
    ~SaveContactPointsSelectAll() override;
    static void destroyAndFree(SaveContactPointsSelectAll* selector);
};

// hkaRaycastInterface (the foot-placement solver's ground query); its complete
// destructor is hk::trivial::hkaRaycastInterface's.
class AnimRaycastInterface : public HeapAllocated {
public:
    virtual ~AnimRaycastInterface() = default;
    static void destroyAndFree(AnimRaycastInterface* raycast);
};

// IConvexOverlapImpl: hkgpMesh's convex overlap implementation (global heap).
class ConvexOverlapImpl : public MeshConvexOverlap {
public:
    ~ConvexOverlapImpl() override;
    static void destroyAndFree(ConvexOverlapImpl* overlap);
};

// Ray-hit collectors used inside shape queries: the sampled height field's two private
// collectors (global heap) and the static compound shape's forwarding wrapper (Havok heap).
class HeightFieldRotateNormalHitCollector {
public:
    virtual ~HeightFieldRotateNormalHitCollector();
    static void destroyAndFree(HeightFieldRotateNormalHitCollector* collector);
};

struct CdBody;
struct ShapeRayCastCollectorOutput;
struct ShapeRayCastOutput;
// hkpSampledHeightFieldShape's NearestHitCollector: keeps the nearest hit of a
// castRayWithCollector query in the caller's ray-cast output.
class HeightFieldNearestHitCollector : public RayHitCollector {
public:
    ~HeightFieldNearestHitCollector() override;
    static void destroyAndFree(HeightFieldNearestHitCollector* collector);
    // A hit nearer than the best so far replaces it (its key slot is left open).
    void addRayHit(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo) override;

    bool m_hasHit = false;                  // +0x08
    ShapeRayCastOutput* m_output = nullptr; // +0x0C
};

class StaticCompoundRayHitCollectorWrapper : public HeapAllocated {
public:
    virtual ~StaticCompoundRayHitCollectorWrapper();
    static void destroyAndFree(StaticCompoundRayHitCollectorWrapper* collector);
};

// Deleting destructors of collectors whose complete destructors are the shared
// destroyQueryCollector (hkDeletingDtors.cpp): rewind and return their bytes to the heap.
void destroyAndFreeSymmetricAgentFlipBodyCollector(void* collector);
void destroyAndFreeSymmetricAgentFlipCastCollector(void* collector);
void destroyAndFreeSymmetricAgentFlipCollector(void* collector);
void destroyAndFreeClosestRayHitCollector(void* collector);
// hkpShapeContainer's own deleting destructor (an interface of 4 bytes).
void destroyAndFreeShapeContainer(void* container);

} // namespace hk
