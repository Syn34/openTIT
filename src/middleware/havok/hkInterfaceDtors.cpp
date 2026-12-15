// Destructors of the helper interfaces; see hkInterfaceDtors.h.
#include "middleware/havok/hkInterfaceDtors.h"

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

} // namespace hk
