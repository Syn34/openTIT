// Query collectors that keep every hit: hkpAllCdBodyPairCollector (pairs whose
// bounding volumes / shapes overlap), hkpAllCdPointCollector (closest points and
// contacts) and hkpAllRayHitCollector (every ray hit). Each stores, per hit, the
// root collidables involved and the shape keys that led to the hit.
#pragma once
#include <cstdint>

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkShapeContainer.h"

namespace hk {

// hkpRayHitCollector::shapeKeysFromCdBody: the shape keys from just below the
// root down to `body`, at most maxKeys - 1 of them, followed by the invalid key.
// Returns the number of entries written (terminator included).
int shapeKeysFromCdBody(ShapeKey* keys, int maxKeys, const CdBody& body);

struct RootCdBodyPair {
    const Collidable* rootCollidableA;
    ShapeKey shapeKeyA;
    const Collidable* rootCollidableB;
    ShapeKey shapeKeyB;
};

// hkContactPoint
struct ContactPoint {
    Vector4 position;
    Vector4 separatingNormal;   // w: distance
};

// hkpCdPoint: what a closest-point / contact query reports.
struct CdPoint {
    ContactPoint contact;
    Vector4 unweldedNormal;
    const CdBody* cdBodyA;
    const CdBody* cdBodyB;
};

struct RootCdPoint {
    ContactPoint contact;
    const Collidable* rootCollidableA;
    ShapeKey shapeKeyA;
    const Collidable* rootCollidableB;
    ShapeKey shapeKeyB;
};

// hkpShapeRayCastCollectorOutput: one ray hit as a shape reports it.
struct ShapeRayCastCollectorOutput {
    Vector4 normal;
    float hitFraction = 1.0f;
    std::int32_t extraInfo = -1;
    std::int32_t pad[2] = {0, 0};
};

// hkpWorldRayCastOutput: a hit with the shape-key path and the root collidable.
struct WorldRayCastOutput : ShapeRayCastCollectorOutput {
    static constexpr int kMaxHierarchyDepth = 8;
    ShapeKey shapeKeys[kMaxHierarchyDepth] = {kInvalidShapeKey};
    std::int32_t shapeKeyIndex = 0;
    const Collidable* rootCollidable = nullptr;
};

class AllCdBodyPairCollector {
public:
    virtual ~AllCdBodyPairCollector();
    // Called by the deleting destructor: tear down and return the object's bytes.
    static void destroyAndFree(AllCdBodyPairCollector* collector);
    virtual void addCdBodyPair(const CdBody& bodyA, const CdBody& bodyB);

    bool m_earlyOut = false;
    Array<RootCdBodyPair> m_hits;   // +0x08 (inline storage follows, 0x114 bytes in all)
};

class AllCdPointCollector {
public:
    virtual ~AllCdPointCollector();
    static void destroyAndFree(AllCdPointCollector* collector);
    virtual void addCdPoint(const CdPoint& point);
    // Orders the points deepest first (ascending separation, the normal's w).
    void sortHits();

    float m_earlyOutDistance = 0.0f;
    Array<RootCdPoint> m_hits;      // +0x10
};

class AllRayHitCollector {
public:
    virtual ~AllRayHitCollector();
    static void destroyAndFree(AllRayHitCollector* collector);
    virtual void addRayHit(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo);
    // Orders the hits nearest first (ascending hit fraction).
    void sortHits();

    float m_earlyOutHitFraction = 1.0f;
    Array<WorldRayCastOutput> m_hits;   // +0x10
};

} // namespace hk
