// Destructors of the helper interfaces; see hkInterfaceDtors.h.
#include "middleware/havok/hkInterfaceDtors.h"

#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkMemory.h"

namespace hk {

void* HeapAllocated::operator new(std::size_t size)
{
    return MemoryRouter::getInstance().heap().blockAlloc(static_cast<int>(size));
}

void HeapAllocated::operator delete(void* p, std::size_t size)
{
    MemoryRouter::getInstance().heap().blockFree(p, static_cast<int>(size));
}

// @func 0x008B5998 hkpAabbCastCollector::~hkpAabbCastCollector (deleting)
void AabbCastCollector::destroyAndFree(AabbCastCollector* collector) { delete collector; }

// @func 0x008B7570 hkpBvTreeAgent::LinearCastAabbCastCollector::~LinearCastAabbCastCollector
BvTreeLinearCastAabbCastCollector::~BvTreeLinearCastAabbCastCollector() = default;
// @func 0x008B7510 hkpBvTreeAgent::LinearCastAabbCastCollector::~LinearCastAabbCastCollector (deleting)
void BvTreeLinearCastAabbCastCollector::destroyAndFree(BvTreeLinearCastAabbCastCollector* collector) { delete collector; }

// @func 0x009BF834 hkpStaticCompoundShape_Internals::AabbCastQuery::AabbCastCollectorWrapper::~AabbCastCollectorWrapper
StaticCompoundAabbCastCollectorWrapper::~StaticCompoundAabbCastCollectorWrapper() = default;
// @func 0x009BF774 hkpStaticCompoundShape_Internals::AabbCastQuery::AabbCastCollectorWrapper::~AabbCastCollectorWrapper (deleting)
void StaticCompoundAabbCastCollectorWrapper::destroyAndFree(StaticCompoundAabbCastCollectorWrapper* collector) { delete collector; }

// @func 0x008F29AC hkcdGskBase::ShapeInterface::~ShapeInterface
GskShapeInterface::~GskShapeInterface() = default;
// @func 0x008F294C hkcdGskBase::ShapeInterface::~ShapeInterface (deleting)
void GskShapeInterface::destroyAndFree(GskShapeInterface* shape) { delete shape; }

// @func 0x008F29B8 hkcdGskBase::RayCastShapeInterface<Vector4Shape>::~RayCastShapeInterface
GskRayCastShapeInterface::~GskRayCastShapeInterface() = default;
// @func 0x008F28EC hkcdGskBase::RayCastShapeInterface<Vector4Shape>::~RayCastShapeInterface (deleting)
void GskRayCastShapeInterface::destroyAndFree(GskRayCastShapeInterface* shape) { delete shape; }

// @func 0x00A36A80 IConvexOverlapImpl::ShapeInterface::~ShapeInterface
ConvexOverlapShapeInterface::~ConvexOverlapShapeInterface() = default;
// @func 0x00A36A20 IConvexOverlapImpl::ShapeInterface::~ShapeInterface (deleting)
void ConvexOverlapShapeInterface::destroyAndFree(ConvexOverlapShapeInterface* shape) { delete shape; }

// @func 0x00A369B0 hkgpMesh::IConvexOverlap::~IConvexOverlap
MeshConvexOverlap::~MeshConvexOverlap() = default;
// @func 0x00A36980 hkgpMesh::IConvexOverlap::~IConvexOverlap (deleting)
void MeshConvexOverlap::destroyAndFree(MeshConvexOverlap* overlap) { delete overlap; }

// @func 0x009E8630 hkpSaveContactPointsUtil::EntitySelector::~EntitySelector
SaveContactPointsEntitySelector::~SaveContactPointsEntitySelector() = default;
// @func 0x009E8600 hkpSaveContactPointsUtil::EntitySelector::~EntitySelector (deleting)
void SaveContactPointsEntitySelector::destroyAndFree(SaveContactPointsEntitySelector* selector) { delete selector; }

// @func 0x009E863C hkEntitySelectorAll::~hkEntitySelectorAll
SaveContactPointsSelectAll::~SaveContactPointsSelectAll() = default;
// @func 0x009E8648 hkEntitySelectorAll::~hkEntitySelectorAll (deleting)
void SaveContactPointsSelectAll::destroyAndFree(SaveContactPointsSelectAll* selector) { delete selector; }

// @func 0x00A3D410 hkaRaycastInterface::~hkaRaycastInterface (deleting)
void AnimRaycastInterface::destroyAndFree(AnimRaycastInterface* raycast) { delete raycast; }

// @func 0x00A369BC IConvexOverlapImpl::~IConvexOverlapImpl
ConvexOverlapImpl::~ConvexOverlapImpl() = default;
// @func 0x00A369E8 IConvexOverlapImpl::~IConvexOverlapImpl (deleting)
void ConvexOverlapImpl::destroyAndFree(ConvexOverlapImpl* overlap) { delete overlap; }

// @func 0x008A8BBC hkpSampledHeightFieldShape RotateNormalHitCollector::~RotateNormalHitCollector
HeightFieldRotateNormalHitCollector::~HeightFieldRotateNormalHitCollector() = default;
// @func 0x008A8B8C hkpSampledHeightFieldShape RotateNormalHitCollector::~RotateNormalHitCollector (deleting)
void HeightFieldRotateNormalHitCollector::destroyAndFree(HeightFieldRotateNormalHitCollector* collector) { delete collector; }

// @func 0x008A8A34 hkpSampledHeightFieldShape NearestHitCollector::~NearestHitCollector
HeightFieldNearestHitCollector::~HeightFieldNearestHitCollector() = default;
// @func 0x008A8BC8 hkpSampledHeightFieldShape NearestHitCollector::~NearestHitCollector (deleting)
void HeightFieldNearestHitCollector::destroyAndFree(HeightFieldNearestHitCollector* collector) { delete collector; }

// @func 0x008A8AB0 hkpSampledHeightFieldShape NearestHitCollector::addRayHit
void HeightFieldNearestHitCollector::addRayHit(const CdBody&, const ShapeRayCastCollectorOutput& hitInfo)
{
    if (hitInfo.hitFraction >= m_earlyOutHitFraction)
        return;
    m_earlyOutHitFraction = hitInfo.hitFraction;
    static_cast<ShapeRayCastCollectorOutput&>(*m_output) = hitInfo;
    m_output->setKey(kInvalidShapeKey);
    m_hasHit = true;
}

// @func 0x009BF768 hkpStaticCompoundShape RayHitCollectorWrapper::~RayHitCollectorWrapper
StaticCompoundRayHitCollectorWrapper::~StaticCompoundRayHitCollectorWrapper() = default;
// @func 0x009BF7D4 hkpStaticCompoundShape RayHitCollectorWrapper::~RayHitCollectorWrapper (deleting)
void StaticCompoundRayHitCollectorWrapper::destroyAndFree(StaticCompoundRayHitCollectorWrapper* collector) { delete collector; }

namespace {
// Collector objects own nothing: releasing one is returning its bytes.
void freeCollector(void* collector, int size) { MemoryRouter::getInstance().heap().blockFree(collector, size); }
} // namespace

// @func 0x00866F08 hkpSymmetricAgentFlipBodyCollector::~hkpSymmetricAgentFlipBodyCollector (deleting)
void destroyAndFreeSymmetricAgentFlipBodyCollector(void* collector) { freeCollector(collector, 0xC); }
// @func 0x00866F68 hkpSymmetricAgentFlipCastCollector::~hkpSymmetricAgentFlipCastCollector (deleting)
void destroyAndFreeSymmetricAgentFlipCastCollector(void* collector) { freeCollector(collector, 0x30); }
// @func 0x00866FE0 hkpSymmetricAgentFlipCollector::~hkpSymmetricAgentFlipCollector (deleting)
void destroyAndFreeSymmetricAgentFlipCollector(void* collector) { freeCollector(collector, 0x8); }
// @func 0x00A86F90 hkpClosestRayHitCollector::~hkpClosestRayHitCollector (deleting)
void destroyAndFreeClosestRayHitCollector(void* collector) { freeCollector(collector, 0x60); }
// @func 0x0088CBF0 hkpShapeContainer::~hkpShapeContainer (deleting)
void destroyAndFreeShapeContainer(void* container) { freeCollector(container, 0x4); }
// @func 0x009022F0 hkpConstraintListener::~hkpConstraintListener (deleting)
void destroyAndFreeConstraintListener(void* listener) { freeCollector(listener, 0x4); }

} // namespace hk

namespace hk {
// hkgpMesh's convex overlap source file keeps one IConvexOverlapImpl instance (the
// shared implementation the IConvexOverlap entry points use); it is built and torn down
// with the program.
// @func 0x00A36AFC _GLOBAL__I_hkgpConvexOverlap (static init: the shared IConvexOverlapImpl)
// @func 0x00A36AEC _GLOBAL__D_hkgpConvexOverlap (static destruction: the shared IConvexOverlapImpl)
ConvexOverlapImpl g_convexOverlapImpl;
} // namespace hk
