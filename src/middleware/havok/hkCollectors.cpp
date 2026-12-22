#include "middleware/havok/hkCollectors.h"

#include "middleware/havok/hkMemory.h"

namespace hk {

namespace {
// Object sizes the deleting destructors hand back to the heap (with inline storage).
constexpr int kAllCdBodyPairCollectorBytes = 0x114;
constexpr int kAllCdPointCollectorBytes = 0x1A0;
constexpr int kAllRayHitCollectorBytes = 0x2A0;
} // namespace

// @func 0x008B52A0 hkpRayHitCollector::shapeKeysFromCdBody
int shapeKeysFromCdBody(ShapeKey* keys, int maxKeys, const CdBody& body)
{
    // Bodies below the root, leaf first.
    const CdBody* chain[32];
    int depth = 0;
    for (const CdBody* b = &body; b->m_parent && depth < 32; b = b->m_parent)
        chain[depth++] = b;

    int count = 0;
    while (depth > 0 && count < maxKeys - 1)
        keys[count++] = chain[--depth]->m_shapeKey;
    keys[count] = kInvalidShapeKey;
    return count + 1;
}

// @func 0x008867B8 hkpAllCdBodyPairCollector::~hkpAllCdBodyPairCollector
AllCdBodyPairCollector::~AllCdBodyPairCollector() { m_hits.clearAndDeallocate(); }

// @func 0x008866D0 hkpAllCdBodyPairCollector::~hkpAllCdBodyPairCollector (deleting)
void AllCdBodyPairCollector::destroyAndFree(AllCdBodyPairCollector* collector)
{
    collector->~AllCdBodyPairCollector();
    MemoryRouter::getInstance().heap().blockFree(collector, kAllCdBodyPairCollectorBytes);
}

// @func 0x008865E0 hkpAllCdBodyPairCollector::addCdBodyPair
void AllCdBodyPairCollector::addCdBodyPair(const CdBody& bodyA, const CdBody& bodyB)
{
    m_hits.pushBack(RootCdBodyPair{&rootCollidable(bodyA), bodyA.m_shapeKey, &rootCollidable(bodyB), bodyB.m_shapeKey});
}

// @func 0x00886A44 hkpAllCdPointCollector::~hkpAllCdPointCollector
AllCdPointCollector::~AllCdPointCollector() { m_hits.clearAndDeallocate(); }

// @func 0x00886950 hkpAllCdPointCollector::~hkpAllCdPointCollector (deleting)
void AllCdPointCollector::destroyAndFree(AllCdPointCollector* collector)
{
    collector->~AllCdPointCollector();
    MemoryRouter::getInstance().heap().blockFree(collector, kAllCdPointCollectorBytes);
}

// @func 0x00886858 hkpAllCdPointCollector::addCdPoint
void AllCdPointCollector::addCdPoint(const CdPoint& point)
{
    RootCdPoint hit;
    hit.contact = point.contact;
    hit.rootCollidableA = &rootCollidable(*point.cdBodyA);
    hit.shapeKeyA = point.cdBodyA->m_shapeKey;
    hit.rootCollidableB = &rootCollidable(*point.cdBodyB);
    hit.shapeKeyB = point.cdBodyB->m_shapeKey;
    m_hits.pushBack(hit);
}

// @func 0x00887408 hkpAllRayHitCollector::~hkpAllRayHitCollector
AllRayHitCollector::~AllRayHitCollector() { m_hits.clearAndDeallocate(); }

// @func 0x008875E0 hkpAllRayHitCollector::~hkpAllRayHitCollector (deleting)
void AllRayHitCollector::destroyAndFree(AllRayHitCollector* collector)
{
    collector->~AllRayHitCollector();
    MemoryRouter::getInstance().heap().blockFree(collector, kAllRayHitCollectorBytes);
}

// @func 0x008874B8 hkpAllRayHitCollector::addRayHit
void AllRayHitCollector::addRayHit(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo)
{
    WorldRayCastOutput hit;
    static_cast<ShapeRayCastCollectorOutput&>(hit) = hitInfo;
    shapeKeysFromCdBody(hit.shapeKeys, WorldRayCastOutput::kMaxHierarchyDepth, cdBody);
    hit.rootCollidable = &rootCollidable(cdBody);
    m_hits.pushBack(hit);
}

namespace {
// Hoare-partition quick sort on a float key, recursing into the smaller side. Equal keys
// may trade places, exactly as in the console sort.
// @func 0x008876D8 hkAlgorithm::quickSortRecursive<hkpWorldRayCastOutput>
// @func 0x00886AF0 hkAlgorithm::quickSortRecursive<hkpRootCdPoint>
template <typename Hit, typename KeyOf>
void quickSortByKey(Hit* hits, int lo, int hi, KeyOf keyOf)
{
    while (lo < hi) {
        const float pivot = keyOf(hits[(lo + hi) / 2]);
        int i = lo;
        int j = hi;
        while (i <= j) {
            while (keyOf(hits[i]) < pivot) ++i;
            while (pivot < keyOf(hits[j])) --j;
            if (i <= j) {
                if (i != j) {
                    Hit tmp = hits[i];
                    hits[i] = hits[j];
                    hits[j] = tmp;
                }
                ++i;
                --j;
            }
        }
        if (j - lo < hi - i) {
            quickSortByKey(hits, lo, j, keyOf);
            lo = i;
        } else {
            quickSortByKey(hits, i, hi, keyOf);
            hi = j;
        }
    }
}
} // namespace

// @func 0x008871E8 hkpAllCdPointCollector::sortHits
void AllCdPointCollector::sortHits()
{
    if (m_hits.size() > 1)
        quickSortByKey(m_hits.begin(), 0, m_hits.size() - 1,
                       [](const RootCdPoint& hit) { return hit.contact.separatingNormal.w; });
}

// @func 0x00887E28 hkpAllRayHitCollector::sortHits
void AllRayHitCollector::sortHits()
{
    if (m_hits.size() > 1)
        quickSortByKey(m_hits.begin(), 0, m_hits.size() - 1,
                       [](const WorldRayCastOutput& hit) { return hit.hitFraction; });
}

} // namespace hk
