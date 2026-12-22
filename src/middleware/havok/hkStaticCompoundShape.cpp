// hkpStaticCompoundShape; see hkStaticCompoundShape.h.
#include "middleware/havok/hkStaticCompoundShape.h"

#include <algorithm>
#include <limits>

#include <algorithm>
#include <cmath>
#include <new>
#include <unordered_set>

#include "middleware/havok/hkBvCompressedMesh.h"
#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkCollectors.h"
#include "middleware/havok/hkPairCollisionFilter.h"
#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkInterfaceDtors.h"
#include "middleware/havok/hkMeshShapes.h"

namespace hk {

ShapeKey StaticCompoundShape::firstKeyFrom(int index) const
{
    for (int i = index; i < int(m_instances.size()); ++i) {
        const ShapeContainer* container = m_instances[size_t(i)].shape->getContainer();
        if (!container)
            return instanceKey(i);   // a leaf instance is one key
        const ShapeKey child = container->getFirstKey();
        if (child != kInvalidShapeKey)
            return child | instanceKey(i);
    }
    return kInvalidShapeKey;
}

// Lets go of the instanced shapes (the console drops a reference on each and clears
// its shape-key tables; the port's instances do not own their shapes).
// @func 0x009BF9E8 hkpStaticCompoundShape::~hkpStaticCompoundShape
// @func 0x009BF9E0 hkpStaticCompoundShape::~hkpStaticCompoundShape (container thunk)
StaticCompoundShape::~StaticCompoundShape()
{
    for (Instance& instance : m_instances)
        instance.shape = nullptr;
    m_instances.clear();
}

// @func 0x009BFBF0 hkpStaticCompoundShape::~hkpStaticCompoundShape (deleting)
// @func 0x009BFBE8 hkpStaticCompoundShape::~hkpStaticCompoundShape (deleting, container thunk)
void StaticCompoundShape::destroyAndFree(StaticCompoundShape* shape) { delete shape; }

// @func 0x009BF308 hkpStaticCompoundShape::getFirstKey
// @func 0x009BF300 hkpStaticCompoundShape::getFirstKey (container thunk)
ShapeKey StaticCompoundShape::getFirstKey() const
{
    return firstKeyFrom(0);
}

// @func 0x009BF118 hkpStaticCompoundShape::getNextKey
// @func 0x009BF10C hkpStaticCompoundShape::getNextKey (container thunk)
ShapeKey StaticCompoundShape::getNextKey(ShapeKey key) const
{
    const int index = instanceOf(key);
    if (const ShapeContainer* container = m_instances[size_t(index)].shape->getContainer()) {
        const ShapeKey child = container->getNextKey(key & m_childShapeKeyMask);
        if (child != kInvalidShapeKey)
            return child | instanceKey(index);
    }
    return firstKeyFrom(index + 1);
}

// The instance's filter info, combined with the child's (through the instance's
// child mask) for instances of container shapes.
// @func 0x009BF554 hkpStaticCompoundShape::getCollisionFilterInfo
// @func 0x009BF54C hkpStaticCompoundShape::getCollisionFilterInfo (container thunk)
std::uint32_t StaticCompoundShape::getCollisionFilterInfo(ShapeKey key) const
{
    const Instance& instance = m_instances[size_t(instanceOf(key))];
    std::uint32_t childInfo = 0;
    if (instance.childFilterInfoMask != 0 && !(instance.flags & kFlagUseInstanceFilterOnly))
        childInfo = instance.shape->getContainer()->getCollisionFilterInfo(key & m_childShapeKeyMask);
    return (childInfo & instance.childFilterInfoMask) | instance.filterInfo;
}

// Each distinct instanced shape counts once: its children, or 1 for a leaf.
// @func 0x009BF848 hkpStaticCompoundShape::getNumChildShapes
// @func 0x009BF840 hkpStaticCompoundShape::getNumChildShapes (container thunk)
int StaticCompoundShape::getNumChildShapes() const
{
    std::unordered_set<const Shape*> seen;
    int count = 0;
    for (const Instance& instance : m_instances) {
        if (!seen.insert(instance.shape).second)
            continue;
        const ShapeContainer* container = instance.shape->getContainer();
        count += container ? container->getNumChildShapes() : 1;
    }
    return count;
}

// The instance's (or its container's) child, placed by the instance transform. Convex
// children of a moved instance are handed out wrapped in an hkpConvexTransformShape
// built in `buffer`; the child itself is then built in a per-thread side buffer.
// NOTE: the console reports "Unhandled child shape" for moved non-convex children and
// keys the wrap off instance flag bits; the port tests the transform itself and returns
// such children unwrapped.
// @func 0x009C41D0 hkpStaticCompoundShape::getChildShape
// @func 0x009C41C8 hkpStaticCompoundShape::getChildShape (container thunk)
const Shape* StaticCompoundShape::getChildShape(ShapeKey key, ShapeBuffer& buffer) const
{
    constexpr std::uint8_t kLastConvexType = 0x0E;
    const Instance& instance = m_instances[size_t(instanceOf(key))];
    const ShapeContainer* container = instance.shape->getContainer();

    const QsTransform& t = instance.transform;
    const bool moved = t.translation.x != 0.0f || t.translation.y != 0.0f || t.translation.z != 0.0f ||
                       t.rotation.vec.x != 0.0f || t.rotation.vec.y != 0.0f || t.rotation.vec.z != 0.0f;
    if (!moved)
        return container ? container->getChildShape(key & m_childShapeKeyMask, buffer) : instance.shape;

    thread_local ShapeBuffer childBuffer;
    const Shape* child = container ? container->getChildShape(key & m_childShapeKeyMask, childBuffer) : instance.shape;
    if (!child || child->m_type > kLastConvexType)
        return child;

    Transform placement;
    t.copyToTransformNoScale(placement);
    static_assert(sizeof(ConvexTransformShape) <= sizeof(ShapeBuffer), "wrapper must fit the shape buffer");
    return new (buffer.data) ConvexTransformShape(static_cast<const ConvexShape*>(child), placement);
}

namespace {

Vector4 toVector(const RayVector& r) { return {r.v[0], r.v[1], r.v[2], 0.0f}; }

// A point in the instance's (unscaled-child) frame: undo translation, rotation, scale.
Vector4 toInstance(const QsTransform& t, const Vector4& p)
{
    const Vector4 r = rotatedInverseDir(t.rotation, p - t.translation);
    return {r.x / t.scale.x, r.y / t.scale.y, r.z / t.scale.z, 0.0f};
}

Vector4 normalized3(const Vector4& v)
{
    const float lengthSq = v.lengthSquared3();
    if (lengthSq <= 0.0f)
        return {0.0f, 0.0f, 0.0f, 0.0f};
    const float inv = 1.0f / std::sqrt(lengthSq);
    return {v.x * inv, v.y * inv, v.z * inv, 0.0f};
}

Transform identityTransform()
{
    Transform t{};
    t.rotation.col[0] = {1.0f, 0.0f, 0.0f, 0.0f};
    t.rotation.col[1] = {0.0f, 1.0f, 0.0f, 0.0f};
    t.rotation.col[2] = {0.0f, 0.0f, 1.0f, 0.0f};
    t.translation = {0.0f, 0.0f, 0.0f, 0.0f};
    return t;
}

// See BvCompressedMeshShape: the swept box's centre segment against the grown box.
bool sweptBoxTouches(const Vector4& center, const Vector4& halfExtents, const Vector4& path, const Aabb& box)
{
    const float c[3] = {center.x, center.y, center.z};
    const float h[3] = {halfExtents.x, halfExtents.y, halfExtents.z};
    const float d[3] = {path.x, path.y, path.z};
    const float lo[3] = {box.min.x, box.min.y, box.min.z};
    const float hi[3] = {box.max.x, box.max.y, box.max.z};
    float tEnter = 0.0f;
    float tExit = 1.0f;
    for (int i = 0; i < 3; ++i) {
        const float slabLo = lo[i] - h[i];
        const float slabHi = hi[i] + h[i];
        if (d[i] == 0.0f) {
            if (c[i] < slabLo || c[i] > slabHi)
                return false;
            continue;
        }
        float t0 = (slabLo - c[i]) / d[i];
        float t1 = (slabHi - c[i]) / d[i];
        if (t0 > t1)
            std::swap(t0, t1);
        tEnter = std::max(tEnter, t0);
        tExit = std::min(tExit, t1);
        if (tEnter > tExit)
            return false;
    }
    return true;
}

} // namespace

// The console transforms the root box of its instance tree; the port bounds each
// instance (its shape's box, scaled, then placed by the instance) and takes the union.
// @func 0x009BF448 hkpStaticCompoundShape::getAabb
void StaticCompoundShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    const Transform identity = identityTransform();
    bool first = true;
    Aabb local{};
    for (const Instance& instance : m_instances) {
        Aabb child;
        instance.shape->getAabb(identity, 0.0f, child);
        const Vector4& s = instance.transform.scale;
        const Vector4 a{child.min.x * s.x, child.min.y * s.y, child.min.z * s.z, 0.0f};
        const Vector4 b{child.max.x * s.x, child.max.y * s.y, child.max.z * s.z, 0.0f};
        Aabb scaled{{std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z), 0.0f},
                    {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z), 0.0f}};
        Transform placement = identity;
        instance.transform.copyToTransformNoScale(placement);
        const Aabb placed = transformAabb(placement, scaled);
        if (first) {
            local = placed;
            first = false;
            continue;
        }
        local.min = {std::min(local.min.x, placed.min.x), std::min(local.min.y, placed.min.y),
                     std::min(local.min.z, placed.min.z), 0.0f};
        local.max = {std::max(local.max.x, placed.max.x), std::max(local.max.y, placed.max.y),
                     std::max(local.max.z, placed.max.z), 0.0f};
    }
    out = transformAabb(localToWorld, local);
    const Vector4 grow{tolerance, tolerance, tolerance, 0.0f};
    out.min = out.min - grow;
    out.max = out.max + grow;
}

// The instance traversal: the ray goes into each instance's frame (the hit fraction is
// unchanged by the affine map) and the instance's shape is cast with one more key
// level; a closer hit takes the instance key combined with the child's key and brings
// its normal back through the inverse-transpose.
// NOTE: the console walks the instance AABB tree; the port visits every instance.
// @func 0x009BFE20 hkpStaticCompoundShape_Internals RayCastQuery tree walk
bool StaticCompoundShape::castRayAgainstInstances(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    bool hit = false;
    const int level = output.shapeKeyIndex;
    for (int i = 0; i < int(m_instances.size()); ++i) {
        const Instance& instance = m_instances[size_t(i)];
        if ((instance.flags & kFlagInstanceDisabled) || (!instance.shape->getContainer() && !isShapeKeyEnabled(i, 0)))
            continue;
        const QsTransform& t = instance.transform;
        ShapeRayCastInput local = input;
        const Vector4 from = toInstance(t, toVector(input.m_from));
        const Vector4 to = toInstance(t, toVector(input.m_to));
        local.m_from = {{from.x, from.y, from.z, input.m_from.v[3]}};
        local.m_to = {{to.x, to.y, to.z, input.m_to.v[3]}};

        output.changeLevel(+1);
        if (level + 1 < ShapeRayCastOutput::kMaxHierarchyDepth)
            output.setKey(kInvalidShapeKey);
        const bool instanceHit = instance.shape->castRay(local, output);
        const ShapeKey childKey =
            level + 1 < ShapeRayCastOutput::kMaxHierarchyDepth ? output.shapeKeys[level + 1] : kInvalidShapeKey;
        output.changeLevel(-1);
        if (!instanceHit)
            continue;

        hit = true;
        const Vector4 n{output.normal.x / t.scale.x, output.normal.y / t.scale.y, output.normal.z / t.scale.z, 0.0f};
        output.normal = normalized3(rotatedDir(t.rotation, n));
        const ShapeKey key = instance.shape->getContainer() && childKey != kInvalidShapeKey
                                 ? (childKey & m_childShapeKeyMask) | instanceKey(i)
                                 : instanceKey(i);
        output.setKey(key);
    }
    if (level + 1 < ShapeRayCastOutput::kMaxHierarchyDepth)
        output.shapeKeys[level + 1] = kInvalidShapeKey;
    return hit;
}

// @func 0x009C4970 hkpStaticCompoundShape::castRay
bool StaticCompoundShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    return castRayAgainstInstances(input, output);
}

namespace {

// Hands the hits of one instance on: finds the collidable node right under the instance, gives it the
// compound key and the compound's own parent, and corrects the normal for the instance's scale.
// @func 0x009C3CF0 hkpStaticCompoundShape_Internals::RayCastCollectorWrapper::addRayHit (NOTE: name guessed)
class InstanceRayHitCollector final : public RayHitCollector {
public:
    InstanceRayHitCollector(const StaticCompoundShape& compound, int instance, const ShapeRayCastInput& input,
                            const CdBody& instanceBody, RayHitCollector& wrapped)
        : m_compound(compound), m_instance(instance), m_input(input), m_instanceBody(instanceBody), m_wrapped(wrapped)
    {
        m_earlyOutHitFraction = wrapped.m_earlyOutHitFraction;
    }

    void addRayHit(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo) override
    {
        // The nodes from the hit shape up to (not including) the instance; none for a leaf instance.
        CdBody nodes[ShapeRayCastOutput::kMaxHierarchyDepth];
        int count = 0;
        for (const CdBody* node = &cdBody; node != &m_instanceBody; node = node->m_parent)
            nodes[count++] = *node;
        const ShapeKey childKey = count > 0 ? nodes[count - 1].m_shapeKey : 0;
        if (count == 0)
            nodes[count++] = m_instanceBody;
        CdBody& top = nodes[count - 1];
        top.m_shapeKey = (ShapeKey(m_instance) << m_compound.m_numBitsForChildShapeKey) | childKey;
        top.m_parent = m_instanceBody.m_parent;
        for (int i = 0; i + 1 < count; ++i)
            nodes[i].m_parent = &nodes[i + 1];

        const CollisionFilter* filter = m_input.m_rayShapeCollectionFilter;
        if (filter && !filter->isCollisionEnabled(m_input, m_compound, top.m_shapeKey))
            return;
        if (!m_compound.isShapeKeyEnabled(m_instance, childKey))
            return;

        ShapeRayCastCollectorOutput hit = hitInfo;
        const Vector4& scale = m_compound.m_instances[size_t(m_instance)].transform.scale;
        if (scale.x != 1.0f || scale.y != 1.0f || scale.z != 1.0f) {
            const Rotation& rotation = static_cast<const Transform*>(m_instanceBody.m_motion)->rotation;
            const Vector4 local = rotation.multiplyTransposed(hit.normal);
            hit.normal = rotatedDir(rotation, normalized3({local.x / scale.x, local.y / scale.y, local.z / scale.z, 0.0f}));
        }
        m_wrapped.addRayHit(nodes[0], hit);
        m_earlyOutHitFraction = m_wrapped.m_earlyOutHitFraction;
    }

private:
    const StaticCompoundShape& m_compound;
    int m_instance;
    const ShapeRayCastInput& m_input;
    const CdBody& m_instanceBody;
    RayHitCollector& m_wrapped;
};

} // namespace

// NOTE: the console walks the instance tree and passes over the instances whose boxes the ray misses.
// @func 0x009C0B18 hkpStaticCompoundShape::castRayWithCollector
void StaticCompoundShape::castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                               RayHitCollector& collector) const
{
    const Transform& compoundToWorld = *static_cast<const Transform*>(cdBody.m_motion);
    for (int i = 0; i < int(m_instances.size()); ++i) {
        const Instance& instance = m_instances[size_t(i)];
        if (instance.flags & kFlagInstanceDisabled)
            continue;
        ShapeRayCastInput local = input;
        const Vector4 from = toInstance(instance.transform, toVector(input.m_from));
        const Vector4 to = toInstance(instance.transform, toVector(input.m_to));
        local.m_from = {{from.x, from.y, from.z, input.m_from.v[3]}};
        local.m_to = {{to.x, to.y, to.z, input.m_to.v[3]}};
        local.m_rayShapeCollectionFilter = nullptr;   // asked with the compound's own keys

        Transform placement;
        instance.transform.copyToTransformNoScale(placement);
        Transform instanceToWorld;
        instanceToWorld.setMul(compoundToWorld, placement);
        const CdBody instanceBody{instance.shape, kInvalidShapeKey, &instanceToWorld, &cdBody};
        InstanceRayHitCollector wrapper(*this, i, input, instanceBody, collector);
        instance.shape->castRayWithCollector(local, instanceBody, wrapper);
    }
}

// NOTE: the console finds the instances through its instance tree.
template <class Visit>
void StaticCompoundShape::visitLeaves(const Aabb& aabb, Visit visit) const
{
    std::vector<ShapeKey> childKeys;
    for (int i = 0; i < int(m_instances.size()); ++i) {
        const Instance& instance = m_instances[size_t(i)];
        if (instance.flags & kFlagInstanceDisabled)
            continue;
        // The box as the instance sees it: around its corners in the unplaced, unscaled frame.
        Transform placement, toLocal;
        instance.transform.copyToTransformNoScale(placement);
        toLocal.setInverse(placement);
        const Aabb turned = transformAabb(toLocal, aabb);
        const Vector4& s = instance.transform.scale;
        const Vector4 a{turned.min.x / s.x, turned.min.y / s.y, turned.min.z / s.z, 0.0f};
        const Vector4 b{turned.max.x / s.x, turned.max.y / s.y, turned.max.z / s.z, 0.0f};
        const Aabb local{{std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z), 0.0f},
                         {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z), 0.0f}};
        Aabb box;
        instance.shape->getAabb(identityTransform(), 0.0f, box);
        if (box.min.x > local.max.x || box.max.x < local.min.x || box.min.y > local.max.y || box.max.y < local.min.y ||
            box.min.z > local.max.z || box.max.z < local.min.z)
            continue;

        childKeys.clear();
        const ShapeContainer* container = instance.shape->getContainer();
        if (!container)
            childKeys.push_back(0);
        else if (const auto* tree = dynamic_cast<const BvTreeShape*>(instance.shape))
            tree->queryAabb(local, childKeys);
        else
            for (ShapeKey key = container->getFirstKey(); key != kInvalidShapeKey; key = container->getNextKey(key))
                childKeys.push_back(key);
        for (ShapeKey childKey : childKeys)
            if (isShapeKeyEnabled(i, childKey) && !visit(childKey | instanceKey(i)))
                return;
    }
}

// @func 0x009C3A88 hkpStaticCompoundShape::queryAabb
// @func 0x009C2EC8 hkpStaticCompoundShape_Internals AabbQuery tree walk (into an array)
void StaticCompoundShape::queryAabb(const Aabb& aabb, std::vector<ShapeKey>& hits) const
{
    visitLeaves(aabb, [&hits](ShapeKey key) {
        hits.push_back(key);
        return true;
    });
}

// @func 0x009C2C50 hkpStaticCompoundShape::queryAabbImpl
// @func 0x009C20C8 hkpStaticCompoundShape_Internals AabbQuery tree walk (fixed-size output)
int StaticCompoundShape::queryAabb(const Aabb& aabb, ShapeKey* hits, int maxNumKeys) const
{
    int count = 0;
    visitLeaves(aabb, [&](ShapeKey key) {
        if (count < maxNumKeys)
            hits[count++] = key;
        return count < maxNumKeys;
    });
    return count;
}

// One instance of an AABB cast: the cast is taken into the instance's frame (its box
// stays axis aligned by bounding the rotated extents) and each leaf of the instance -
// the instance itself, or every child of a container instance - whose bounding box the
// swept box touches is reported with its compound key.
// @func 0x009C0F40 hkpStaticCompoundShape_Internals AabbCastQuery::processLeaf
void StaticCompoundShape::castAabbAgainstInstance(int index, const Vector4& center, const Vector4& halfExtents,
                                                  const Vector4& path, AabbCastCollector& collector) const
{
    const Instance& instance = m_instances[size_t(index)];
    const QsTransform& t = instance.transform;
    const Vector4 localCenter = toInstance(t, center);
    const Vector4 localEnd = toInstance(t, center + path);

    Transform rotationOnly = identityTransform();
    t.copyToTransformNoScale(rotationOnly);
    Vector4 localHalf{0.0f, 0.0f, 0.0f, 0.0f};
    const Matrix3& r = rotationOnly.rotation;   // columns: instance axes in the parent frame
    const float he[3] = {halfExtents.x, halfExtents.y, halfExtents.z};
    const Vector4* cols = r.col;
    for (int a = 0; a < 3; ++a) {
        const float axis[3] = {cols[a].x, cols[a].y, cols[a].z};
        float extent = 0.0f;
        for (int k = 0; k < 3; ++k)
            extent += std::fabs(axis[k]) * he[k];
        (&localHalf.x)[a] = extent;
    }
    localHalf = {localHalf.x / std::fabs(t.scale.x), localHalf.y / std::fabs(t.scale.y),
                 localHalf.z / std::fabs(t.scale.z), 0.0f};
    const Vector4 localPath = localEnd - localCenter;

    const Transform identity = identityTransform();
    const ShapeContainer* container = instance.shape->getContainer();
    if (!container) {
        Aabb box;
        instance.shape->getAabb(identity, 0.0f, box);
        if (sweptBoxTouches(localCenter, localHalf, localPath, box))
            collector.addLeaf(instanceKey(index));
        return;
    }
    ShapeBuffer buffer;
    for (ShapeKey key = container->getFirstKey(); key != kInvalidShapeKey; key = container->getNextKey(key)) {
        const Shape* child = container->getChildShape(key, buffer);
        if (!child)
            continue;
        Aabb box;
        child->getAabb(identity, 0.0f, box);
        if (sweptBoxTouches(localCenter, localHalf, localPath, box))
            collector.addLeaf((key & m_childShapeKeyMask) | instanceKey(index));
    }
}

// @func 0x009C4E38 hkpStaticCompoundShape::castAabbImpl
// @func 0x009C1DD0 hkpStaticCompoundShape::castAabb (with its own copy of the setup)
void StaticCompoundShape::castAabb(const Aabb& from, const Vector4& to, AabbCastCollector& collector) const
{
    // Leaves are passed on through a wrapper that drops switched-off keys.
    class EnabledKeysCollector final : public AabbCastCollector {
    public:
        EnabledKeysCollector(const StaticCompoundShape& shape, AabbCastCollector& wrapped)
            : m_shape(shape), m_wrapped(wrapped) {}

        // @func 0x009C0DF8 hkpStaticCompoundShape_Internals::AabbCastQuery::AabbCastCollectorWrapper::addLeaf
        void addLeaf(std::uint32_t key) override
        {
            const int instance = m_shape.instanceOf(key);
            if (m_shape.isShapeKeyEnabled(instance, key & m_shape.m_childShapeKeyMask))
                m_wrapped.addLeaf(key);
        }

    private:
        const StaticCompoundShape& m_shape;
        AabbCastCollector& m_wrapped;
    } filtered(*this, collector);

    const Vector4 center = (from.min + from.max) * 0.5f;
    const Vector4 halfExtents = (from.max - from.min) * 0.5f;
    for (int i = 0; i < int(m_instances.size()); ++i)
        castAabbAgainstInstance(i, center, halfExtents, to - center, filtered);
}

bool StaticCompoundShape::isShapeKeyEnabled(int instanceIndex, ShapeKey childKey) const
{
    const Instance& instance = m_instances[size_t(instanceIndex)];
    if (instance.flags & kFlagInstanceDisabled)
        return false;
    if (childKey <= kMaxSmallDisabledKey) {
        if ((instance.flags & kFlagHasDisabledSmallKeys) && ((instance.disabledSmallKeys >> childKey) & 1u))
            return false;
        return true;
    }
    if (instance.flags & kFlagHasDisabledLargeKeys)
        return !m_disabledLargeShapeKeys.contains(childKey | instanceKey(instanceIndex));
    return true;
}

// @func 0x009BE998 hkpShapeKeyTable::exists
bool StaticCompoundShape::ShapeKeySet::contains(ShapeKey key) const
{
    return std::binary_search(m_keys.begin(), m_keys.end(), key);
}

void StaticCompoundShape::ShapeKeySet::insert(ShapeKey key)
{
    const auto it = std::lower_bound(m_keys.begin(), m_keys.end(), key);
    if (it == m_keys.end() || *it != key)
        m_keys.insert(it, key);
}

void StaticCompoundShape::ShapeKeySet::erase(ShapeKey key)
{
    const auto it = std::lower_bound(m_keys.begin(), m_keys.end(), key);
    if (it != m_keys.end() && *it == key)
        m_keys.erase(it);
}

// The direction is taken into the child's frame (inverse rotation, then scaled, since
// a scaled shape's support grows with the scale along each axis), and the instance's
// offset along the direction is added back.
// @func 0x009C5148 hkpStaticCompoundShape instance getMaximumProjection
float StaticCompoundShape::getInstanceMaximumProjection(const Shape* shape, const QsTransform& transform,
                                                        const Vector4& direction)
{
    const Vector4 local = rotatedInverseDir(transform.rotation, direction);
    const Vector4 scaled{local.x * transform.scale.x, local.y * transform.scale.y,
                         local.z * transform.scale.z, 0.0f};
    return shape->getMaximumProjection(scaled) + direction.dot3(transform.translation);
}

// @func 0x009BEEB8 hkpStaticCompoundShape::getMaximumProjection
float StaticCompoundShape::getMaximumProjection(const Vector4& direction) const
{
    float best = -std::numeric_limits<float>::max();
    for (const Instance& instance : m_instances)
        best = std::max(best, getInstanceMaximumProjection(instance.shape, instance.transform, direction));
    return best;
}

} // namespace hk
