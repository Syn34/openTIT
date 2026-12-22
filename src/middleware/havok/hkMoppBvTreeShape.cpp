// hkpMoppBvTreeShape's queries: the MOPP code (hkMoppCode.h) finds the candidate
// children, which then answer the query themselves. Also the tree shapes' default swept
// box and the shapes' default ray bundle.
#include <algorithm>

#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkInterfaceDtors.h"
#include "middleware/havok/hkMeshShapes.h"
#include "middleware/havok/hkPairCollisionFilter.h"

namespace hk {

namespace {

Vector4 toVector(const RayVector& r) { return {r.v[0], r.v[1], r.v[2], 0.0f}; }

RayVector toRayVector(const Vector4& v) { return {{v.x, v.y, v.z, 0.0f}}; }

ShapeRayCastInput rayOfBundle(const ShapeRayBundleCastInput& input, int ray)
{
    ShapeRayCastInput single;
    single.m_from = toRayVector(input.from[ray]);
    single.m_to = toRayVector(input.to[ray]);
    single.m_filterInfo = input.filterInfo;
    single.m_rayShapeCollectionFilter = input.rayShapeCollectionFilter;
    return single;
}

bool childEnabled(const ShapeRayCastInput& input, const ShapeContainer& container, ShapeKey key)
{
    const CollisionFilter* filter = input.m_rayShapeCollectionFilter;
    return !filter || filter->isCollisionEnabled(input, container, key);
}

} // namespace

// @func 0x0088C404 hkpShape::castRayBundleImpl
int Shape::castRayBundle(const ShapeRayBundleCastInput& input, ShapeRayBundleCastOutput& output, int activeMask) const
{
    int hits = 0;
    for (int ray = 0; ray < 4; ++ray) {
        if ((activeMask & (1 << ray)) && castRay(rayOfBundle(input, ray), output.outputs[ray]))
            hits |= 1 << ray;
    }
    return hits;
}

// @func 0x00897C40 hkpBvTreeShape::castAabbImpl
void BvTreeShape::castAabb(const Aabb& from, const Vector4& to, AabbCastCollector& collector) const
{
    constexpr std::size_t kMaxKeys = 1024;   // the console's stack buffer; more are dropped
    const Vector4 path = to - (from.min + from.max) * 0.5f;
    Aabb swept = from;
    swept.min = swept.min + Vector4{std::min(path.x, 0.0f), std::min(path.y, 0.0f), std::min(path.z, 0.0f), 0.0f};
    swept.max = swept.max + Vector4{std::max(path.x, 0.0f), std::max(path.y, 0.0f), std::max(path.z, 0.0f), 0.0f};

    std::vector<ShapeKey> hits;
    queryAabb(swept, hits);
    hits.resize(std::min(hits.size(), kMaxKeys));
    for (ShapeKey key : hits)
        collector.addLeaf(key);
}

void SingleChildBvTreeShape::queryAabb(const Aabb&, std::vector<ShapeKey>& hits) const
{
    const ShapeContainer& container = *getContainer();
    for (ShapeKey key = container.getFirstKey(); key != kInvalidShapeKey; key = container.getNextKey(key))
        hits.push_back(key);
}

// The box is first cut to the space the code describes, so that far away corners stay
// inside its 24-bit coordinates.
// @func 0x00898400 hkpMoppBvTreeShape::queryAabb
void MoppBvTreeShape::queryAabb(const Aabb& aabb, std::vector<ShapeKey>& hits) const
{
    if (!m_code) {   // nothing was built for this mesh
        SingleChildBvTreeShape::queryAabb(aabb, hits);
        return;
    }
    constexpr float kCodeSpaceSize = 16777216.0f;
    const Vector4& lo = m_code->offset;
    const float size = kCodeSpaceSize / m_code->scale;
    Aabb clipped;
    clipped.min = {std::max(aabb.min.x, lo.x), std::max(aabb.min.y, lo.y), std::max(aabb.min.z, lo.z), 0.0f};
    clipped.max = {std::min(aabb.max.x, lo.x + size), std::min(aabb.max.y, lo.y + size),
                   std::min(aabb.max.z, lo.z + size), 0.0f};
    mopp::queryAabb(*m_code, clipped, hits);
}

// @func 0x00898240 hkpMoppBvTreeShape::queryAabbImpl
int MoppBvTreeShape::queryAabb(const Aabb& aabb, ShapeKey* hits, int maxNumKeys) const
{
    std::vector<ShapeKey> found;
    queryAabb(aabb, found);
    std::copy_n(found.begin(), std::min(int(found.size()), maxNumKeys), hits);
    return int(found.size());
}

// @func 0x00897F40 hkpMoppBvTreeShape::queryObb
void MoppBvTreeShape::queryObb(const Transform& obbToMopp, const Vector4& halfExtents, float tolerance,
                               std::vector<ShapeKey>& hits) const
{
    mopp::queryObb(*m_code, obbToMopp, halfExtents, tolerance, hits);
}

// @func 0x00898104 hkpMoppBvTreeShape::castRay
bool MoppBvTreeShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    class ClosestHit : public mopp::CastVisitor {
    public:
        ClosestHit(const ShapeContainer& container, const ShapeRayCastInput& input, ShapeRayCastOutput& output)
            : m_container(container), m_input(input), m_output(output) {}
        void visitLeaf(ShapeKey key, int, float* earlyOut) override
        {
            const Shape* child = m_container.getChildShape(key, m_buffer);
            if (!childEnabled(m_input, m_container, key))
                return;
            m_output.changeLevel(+1);
            const bool childHit = child->castRay(m_input, m_output);
            m_output.changeLevel(-1);
            if (childHit) {
                hit = true;
                earlyOut[0] = m_output.hitFraction;
                m_output.setKey(key);
            }
        }
        bool hit = false;

    private:
        const ShapeContainer& m_container;
        const ShapeRayCastInput& m_input;
        ShapeRayCastOutput& m_output;
        ShapeBuffer m_buffer;
    };

    if (!m_code)
        return m_child->castRay(input, output);
    ClosestHit visitor(*getContainer(), input, output);
    mopp::castRay(*m_code, toVector(input.m_from), toVector(input.m_to), 1.0f, visitor);
    return visitor.hit;
}

// @func 0x00898480 hkpMoppBvTreeShape::castRayWithCollector
void MoppBvTreeShape::castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                           RayHitCollector& collector) const
{
    class CollectedHits : public mopp::CastVisitor {
    public:
        CollectedHits(const ShapeContainer& container, const ShapeRayCastInput& input, const CdBody& cdBody,
                      RayHitCollector& collector)
            : m_container(container), m_input(input), m_body(cdBody), m_collector(collector) {}
        void visitLeaf(ShapeKey key, int, float* earlyOut) override
        {
            const Shape* child = m_container.getChildShape(key, m_buffer);
            if (!childEnabled(m_input, m_container, key))
                return;
            const CdBody childBody{child, key, m_body.m_motion, &m_body};
            child->castRayWithCollector(m_input, childBody, m_collector);
            earlyOut[0] = m_collector.m_earlyOutHitFraction;
        }

    private:
        const ShapeContainer& m_container;
        const ShapeRayCastInput& m_input;
        const CdBody& m_body;
        RayHitCollector& m_collector;
        ShapeBuffer m_buffer;
    };

    if (!m_code) {
        m_child->castRayWithCollector(input, cdBody, collector);
        return;
    }
    CollectedHits visitor(*getContainer(), input, cdBody, collector);
    mopp::castRay(*m_code, toVector(input.m_from), toVector(input.m_to), collector.m_earlyOutHitFraction, visitor);
}

// @func 0x00897FC4 hkpMoppBvTreeShape::castRayBundle
int MoppBvTreeShape::castRayBundle(const ShapeRayBundleCastInput& input, ShapeRayBundleCastOutput& output,
                                   int activeMask) const
{
    // The rays share one filter decision per child, made for the first of them.
    class ClosestHits : public mopp::CastVisitor {
    public:
        ClosestHits(const ShapeContainer& container, const ShapeRayBundleCastInput& input,
                    ShapeRayBundleCastOutput& output)
            : m_container(container), m_input(input), m_firstRay(rayOfBundle(input, 0)), m_output(output) {}
        void visitLeaf(ShapeKey key, int rays, float* earlyOut) override
        {
            const Shape* child = m_container.getChildShape(key, m_buffer);
            if (!childEnabled(m_firstRay, m_container, key))
                return;
            for (ShapeRayCastOutput& out : m_output.outputs)
                out.changeLevel(+1);
            const int childHits = child->castRayBundle(m_input, m_output, rays);
            for (int ray = 0; ray < 4; ++ray) {
                ShapeRayCastOutput& out = m_output.outputs[ray];
                out.changeLevel(-1);
                if (childHits & (1 << ray)) {
                    earlyOut[ray] = out.hitFraction;
                    out.setKey(key);
                }
            }
            hits |= childHits;
        }
        int hits = 0;

    private:
        const ShapeContainer& m_container;
        const ShapeRayBundleCastInput& m_input;
        ShapeRayCastInput m_firstRay;
        ShapeRayBundleCastOutput& m_output;
        ShapeBuffer m_buffer;
    };

    if (!m_code)
        return m_child->castRayBundle(input, output, activeMask);
    ClosestHits visitor(*getContainer(), input, output);
    mopp::castRayBundle(*m_code, input.from, input.to, activeMask, visitor);
    return visitor.hits;
}

} // namespace hk
