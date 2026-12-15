// Small polymorphic helper interfaces of the collision code (query collectors and the
// shape interfaces of the GSK / convex-overlap algorithms, the contact-point saver's
// entity selectors). They own nothing; their destructors only exist because the classes
// are polymorphic. Objects of the heap-allocated ones come from the Havok heap
// (hkMemoryRouter::heap), the others from the game's global operator new.
#pragma once

#include <cstddef>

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

} // namespace hk
