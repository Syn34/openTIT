#include "middleware/havok/hkBvCompressedMesh.h"
#include "middleware/havok/hkHullRayCast.h"

#include <algorithm>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <new>

#include "middleware/havok/hkInterfaceDtors.h"
#include "middleware/havok/hkMeshShapes.h"
#include "middleware/havok/hkPairCollisionFilter.h"

namespace hk {

// @func 0x00A7F040 hkAabbUtil::calcAabb
Aabb calcAabb(const Transform& localToWorld, const Aabb& local, const Vector4& extraRadius)
{
    const Vector4 center = (local.max + local.min) * 0.5f;
    const Vector4 halfExtents = (local.max - local.min) * 0.5f;
    const Matrix3& r = localToWorld.rotation;

    Vector4 worldHalf = extraRadius;
    const float he[3] = {halfExtents.x, halfExtents.y, halfExtents.z};
    for (int c = 0; c < 3; ++c) {
        worldHalf.x += std::fabs(r.col[c].x) * he[c];
        worldHalf.y += std::fabs(r.col[c].y) * he[c];
        worldHalf.z += std::fabs(r.col[c].z) * he[c];
        worldHalf.w += std::fabs(r.col[c].w) * he[c];
    }
    const Vector4 worldCenter = transformedPos(localToWorld, center);
    return {worldCenter - worldHalf, worldCenter + worldHalf};
}

// @func 0x00A7F0FC hkAabbUtil::transformAabb
Aabb transformAabb(const Transform& localToWorld, const Aabb& local)
{
    return calcAabb(localToWorld, local, Vector4{0.0f, 0.0f, 0.0f, 0.0f});
}

// @func 0x009C5730 hkcdStaticMeshTree::getPrimitiveDataRun
std::uint32_t BvMeshTree::primitiveData(const BvMeshSection& section, int primitive) const
{
    int lo = 0;
    int hi = section.numDataRuns - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        const BvMeshDataRun& run = dataRuns[int(section.firstDataRun) + mid];
        const int rel = primitive - run.first;
        if (rel < 0)
            hi = mid - 1;
        else if (rel >= run.count)
            lo = mid + 1;
        else
            return run.value;
    }
    std::fprintf(stderr, "Cannot find primitive data\n");
    return 0;
}

// Steps to the next triangle of the quad, the next primitive of the section, or the
// first primitive of the next section.
// @func 0x009C55B8 hkpBvCompressedMeshShape::getNextKey
// @func 0x009C55B0 hkpBvCompressedMeshShape::getNextKey (thunk via hkpShapeContainer)
std::uint32_t BvCompressedMeshShape::getNextKey(std::uint32_t key) const
{
    int section = int(key >> 8);
    int primitive = int((key >> 1) & 0x7F);
    int triangle = int(key & 1);

    const BvMeshSection& s = m_tree.sections[section];
    const BvMeshPrimitive& p = m_tree.primitives[int(s.firstPrimitive) + primitive];
    if (triangle + 1 < p.numTriangles())
        return makeKey(section, primitive, triangle + 1);
    if (primitive + 1 < s.numPrimitives)
        return makeKey(section, primitive + 1, 0);
    if (section + 1 < m_tree.sections.size())
        return makeKey(section + 1, 0, 0);
    return kInvalidKey;
}

// @func 0x009C5918 hkpBvCompressedMeshShape::getCollisionFilterInfo
// @func 0x009C5910 hkpBvCompressedMeshShape::getCollisionFilterInfo (thunk via hkpShapeContainer)
std::uint32_t BvCompressedMeshShape::getCollisionFilterInfo(std::uint32_t key) const
{
    if (!m_hasPerPrimitiveCollisionFilterInfo)
        return 0;
    const BvMeshSection& section = m_tree.sections[int(key >> 8)];
    const std::uint32_t data = m_tree.primitiveData(section, int((key >> 1) & 0x7F));
    if (m_collisionFilterInfoPalette.size() == 0)
        return 0;
    return m_collisionFilterInfoPalette[int(data & 0xFF)];
}

// The tree's domain placed in the world, grown by the tolerance.
// @func 0x009C56E8 hkpBvCompressedMeshShape::getAabb
void BvCompressedMeshShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    out = calcAabb(localToWorld, m_tree.domain, Vector4{tolerance, tolerance, tolerance, tolerance});
}

// @func 0x0099E140 hkcdStaticMeshTree shared vertex decoder (NOTE: name not recovered)
BvMeshVertexCodec::BvMeshVertexCodec(const Aabb& domain)
    : offset(domain.min),
      scale{(domain.max.x - domain.min.x) * (1.0f / 2097151.0f), (domain.max.y - domain.min.y) * (1.0f / 2097151.0f),
            (domain.max.z - domain.min.z) * (1.0f / 4194303.0f), 0.0f}
{
}

Vector4 BvMeshVertexCodec::decode(std::uint64_t packed) const
{
    return {offset.x + float(packed & 0x1FFFFF) * scale.x, offset.y + float((packed >> 21) & 0x1FFFFF) * scale.y,
            offset.z + float(packed >> 42) * scale.z, 0.0f};
}

void BvMeshTree::decodeHull(const BvMeshSection& section, const BvMeshPrimitive& primitive, const Aabb& box,
                            float meshRadius, BvMeshHull& out) const
{
    enum Packing { Shared = 0, Packed32 = 1, Packed16 = 2 };
    constexpr int kHeaderWords = 3;
    out.numVertices = 0;
    const int at = int(section.firstSharedIndex) + primitive.indices[0];
    if (at + kHeaderWords > sharedIndices.size())
        return;
    const std::uint16_t header = sharedIndices[at];
    const int first = sharedIndices[at + 1];
    const int perWord = 1 << ((header >> 4) & 3);
    const int numVertices = std::min(header >> 8, BvMeshHull::kMaxVertices);
    if (first + (numVertices + perWord - 1) / perWord > sharedVertices.size())
        return;
    out.numVertices = numVertices;
    out.radius = meshRadius;
    if ((header >> 6) & 3) {
        const std::uint32_t bits = std::uint32_t(sharedIndices[at + 2]) << 16;
        std::memcpy(&out.radius, &bits, sizeof bits);
    }
    const Vector4 extent = box.max - box.min;
    const auto place = [&](float x, float y, float z) {
        return Vector4{box.min.x + x * extent.x, box.min.y + y * extent.y, box.min.z + z * extent.z, 0.0f};
    };
    const BvMeshVertexCodec shared(domain);
    for (int i = 0; i < out.numVertices; ++i) {
        switch ((header >> 4) & 3) {
        case Shared: out.vertices[i] = shared.decode(sharedVertices[first + i]); break;
        case Packed32: {   // two to a word, in memory order
            const std::uint32_t v = std::uint32_t(sharedVertices[first + i / 2] >> (32 * (i % 2)));
            out.vertices[i] = place(float(v & 0x7FF) / 2047.0f, float((v >> 11) & 0x7FF) / 2047.0f,
                                    float(v >> 22) / 1023.0f);
            break;
        }
        case Packed16: {
            const std::uint32_t v = std::uint32_t(sharedVertices[first + i / 4] >> (16 * (i % 4))) & 0xFFFF;
            out.vertices[i] = place(float(v & 0x1F) / 31.0f, float((v >> 5) & 0x1F) / 31.0f, float(v >> 10) / 63.0f);
            break;
        }
        default:   // the console reports the unknown packing
            out.numVertices = 0;
            return;
        }
    }
}

// Packed vertices: x bits 0-10, y 11-21, z 22-31 scaled into the section's box.
// Shared vertices: x bits 0-20, y 21-41, z 42-63 scaled into the tree's domain
// (BvMeshVertexCodec).
Vector4 BvMeshTree::vertex(const BvMeshSection& section, int index) const
{
    if (index < section.numPackedVertices) {
        const std::uint32_t v = packedVertices[int(section.firstPackedVertex) + index];
        const float q[3] = {float(v & 0x7FF), float((v >> 11) & 0x7FF), float((v >> 22) & 0x3FF)};
        return {section.codecOffset.x + q[0] * section.codecScale.x,
                section.codecOffset.y + q[1] * section.codecScale.y,
                section.codecOffset.z + q[2] * section.codecScale.z, 0.0f};
    }
    const int shared = sharedIndices[int(section.firstSharedIndex) + index - section.numPackedVertices];
    return BvMeshVertexCodec(domain).decode(sharedVertices[(int(section.page) << 16) + shared]);
}

// Decodes the primitive's corners and hands out the selected triangle: a triangle
// primitive is (a, b, c), the two halves of a quad are (a, b, c) and (a, c, d).
// @func 0x00A88A8C hkcdStaticTree::Codec3Axis6::decompress
Aabb decodeCodecNodeBox(const Aabb& parent, const std::uint8_t codes[3])
{
    constexpr float kStep = 1.0f / 226.0f;
    const Vector4 extent = (parent.max - parent.min) * kStep;
    const auto inset = [](std::uint8_t code, bool high) {
        const float n = float(high ? (code >> 4) : (code & 0xF));
        return n * n;
    };
    Aabb box;
    box.min = {parent.min.x + extent.x * inset(codes[0], true), parent.min.y + extent.y * inset(codes[1], true),
               parent.min.z + extent.z * inset(codes[2], true), parent.min.w};
    box.max = {parent.max.x - extent.x * inset(codes[0], false), parent.max.y - extent.y * inset(codes[1], false),
               parent.max.z - extent.z * inset(codes[2], false), parent.max.w};
    return box;
}

// @func 0x009C8BA8 hkpBvCompressedMeshShape::getChildShape
// @func 0x009C8BA0 hkpBvCompressedMeshShape::getChildShape (thunk via hkpShapeContainer)
const Shape* BvCompressedMeshShape::getChildShape(std::uint32_t key, ShapeBuffer& buffer) const
{
    const BvMeshSection& section = m_tree.sections[int(key >> 8)];
    const int primitiveIndex = int((key >> 1) & 0x7F);
    const BvMeshPrimitive& p = m_tree.primitives[int(section.firstPrimitive) + primitiveIndex];
    if (p.type() == BvMeshPrimitive::Type::Degenerate)
        return nullptr;
    if (p.type() == BvMeshPrimitive::Type::Hull) {
        // As many vertices as the buffer has room for.
        BvMeshHull hull;
        m_tree.decodeHull(section, p, hullBox(section), m_convexRadius, hull);
        static_assert(sizeof(ConvexVerticesShape) < sizeof(ShapeBuffer), "the hull must fit the shape buffer");
        using Block = ConvexVerticesShape::FourVectors;
        constexpr std::size_t kBlocksAt = (sizeof(ConvexVerticesShape) + 15) / 16 * 16;
        constexpr int kMaxBlocks = int((sizeof(ShapeBuffer) - kBlocksAt) / sizeof(Block));
        const int count = std::min(hull.numVertices, 4 * kMaxBlocks);
        if (count == 0)
            return nullptr;
        class ChildHull final : public ConvexVerticesShape {
        public:
            using ConvexVerticesShape::ConvexVerticesShape;
            int calcSizeForSpu(const CalcSizeForSpuInput&, int) const override { return -1; }
            int getNumCollisionSpheres() const override { return m_numVertices; }
            void getFirstVertex(Vector4& out) const override
            {
                const Block& block = m_rotatedVertices[0];
                out = {block.x.x, block.y.x, block.z.x, 0.0f};
            }
        };
        static_assert(sizeof(ChildHull) == sizeof(ConvexVerticesShape), "no members of its own");
        auto* const shape = new (buffer.data) ChildHull(hull.radius);
        auto* const blocks = new (buffer.data + kBlocksAt) Block[std::size_t((count + 3) / 4)];
        Aabb box{hull.vertices[0], hull.vertices[0]};
        for (int i = 0; i < (count + 3) / 4 * 4; ++i) {
            const Vector4& v = hull.vertices[std::min(i, count - 1)];
            (&blocks[i / 4].x.x)[i % 4] = v.x;
            (&blocks[i / 4].y.x)[i % 4] = v.y;
            (&blocks[i / 4].z.x)[i % 4] = v.z;
            box.min = {std::min(box.min.x, v.x), std::min(box.min.y, v.y), std::min(box.min.z, v.z), 0.0f};
            box.max = {std::max(box.max.x, v.x), std::max(box.max.y, v.y), std::max(box.max.z, v.z), 0.0f};
        }
        shape->m_aabbCenter = (box.min + box.max) * 0.5f;
        shape->m_aabbHalfExtents = (box.max - box.min) * 0.5f;
        shape->m_rotatedVertices = blocks;
        shape->m_numRotatedVertices = (count + 3) / 4;
        shape->m_numVertices = count;
        return shape;
    }

    int corners[3] = {p.indices[0], p.indices[1], p.indices[2]};
    if (p.type() == BvMeshPrimitive::Type::Quad && (key & 1)) {
        corners[1] = p.indices[2];
        corners[2] = p.indices[3];
    }

    static_assert(sizeof(TriangleShape) <= sizeof(ShapeBuffer), "triangle must fit the shape buffer");
    auto* triangle = new (buffer.data) TriangleShape();
    triangle->m_type = kShapeTypeTriangle;
    triangle->m_radius = m_convexRadius;
    triangle->m_weldingType = m_weldingType;
    triangle->m_weldingInfo = 0;
    for (int i = 0; i < 3; ++i)
        triangle->m_vertices[i] = m_tree.vertex(section, corners[i]);
    return triangle;
}

namespace {

bool overlaps(const Aabb& a, const Aabb& b)
{
    return a.min.x <= b.max.x && b.min.x <= a.max.x && a.min.y <= b.max.y && b.min.y <= a.max.y &&
           a.min.z <= b.max.z && b.min.z <= a.max.z;
}

// Does a box of `halfExtents` around `center`, moved by `path` (fraction 0..1),
// touch `box`? Slab test of the centre's segment against `box` grown by the extents.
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

Aabb BvCompressedMeshShape::hullBox(const BvMeshSection& section)
{
    const Vector4& scale = section.codecScale;
    return {section.codecOffset,
            section.codecOffset + Vector4{2047.0f * scale.x, 2047.0f * scale.y, 1023.0f * scale.z, 0.0f}};
}

Aabb BvCompressedMeshShape::triangleAabb(const BvMeshSection& section, const BvMeshPrimitive& p, int triangle) const
{
    if (p.type() == BvMeshPrimitive::Type::Hull) {
        BvMeshHull hull;
        m_tree.decodeHull(section, p, hullBox(section), m_convexRadius, hull);
        if (hull.numVertices == 0)   // a box nothing overlaps
            return {{1.0f, 1.0f, 1.0f, 0.0f}, {-1.0f, -1.0f, -1.0f, 0.0f}};
        Aabb box{hull.vertices[0], hull.vertices[0]};
        for (int i = 1; i < hull.numVertices; ++i) {
            const Vector4& v = hull.vertices[i];
            box.min = {std::min(box.min.x, v.x), std::min(box.min.y, v.y), std::min(box.min.z, v.z), 0.0f};
            box.max = {std::max(box.max.x, v.x), std::max(box.max.y, v.y), std::max(box.max.z, v.z), 0.0f};
        }
        const Vector4 r{hull.radius, hull.radius, hull.radius, 0.0f};
        return {box.min - r, box.max + r};
    }
    const int corners[3] = {p.indices[0], triangle ? p.indices[2] : p.indices[1],
                            triangle ? p.indices[3] : p.indices[2]};
    Aabb box;
    box.min = box.max = m_tree.vertex(section, corners[0]);
    for (int i = 1; i < 3; ++i) {
        const Vector4 v = m_tree.vertex(section, corners[i]);
        box.min = {std::min(box.min.x, v.x), std::min(box.min.y, v.y), std::min(box.min.z, v.z), 0.0f};
        box.max = {std::max(box.max.x, v.x), std::max(box.max.y, v.y), std::max(box.max.z, v.z), 0.0f};
    }
    // Triangles carry the mesh's convex radius.
    const Vector4 r{m_convexRadius, m_convexRadius, m_convexRadius, 0.0f};
    box.min = box.min - r;
    box.max = box.max + r;
    return box;
}

Aabb BvCompressedMeshShape::sectionAabb(int sectionIndex) const
{
    const BvMeshSection& section = m_tree.sections[sectionIndex];
    Aabb box;
    bool any = false;
    for (int i = 0; i < section.numPrimitives; ++i) {
        const BvMeshPrimitive& p = m_tree.primitives[int(section.firstPrimitive) + i];
        for (int t = 0; t < p.numTriangles(); ++t) {
            const Aabb tri = triangleAabb(section, p, t);
            if (!any) {
                box = tri;
                any = true;
                continue;
            }
            box.min = {std::min(box.min.x, tri.min.x), std::min(box.min.y, tri.min.y), std::min(box.min.z, tri.min.z), 0.0f};
            box.max = {std::max(box.max.x, tri.max.x), std::max(box.max.y, tri.max.y), std::max(box.max.z, tri.max.z), 0.0f};
        }
    }
    if (!any)   // only degenerate primitives: a box nothing overlaps
        box = Aabb{{1.0f, 1.0f, 1.0f, 0.0f}, {-1.0f, -1.0f, -1.0f, 0.0f}};
    return box;
}

int BvCompressedMeshShape::buildNodes(std::vector<int>& sections, int begin, int end, const std::vector<Aabb>& boxes)
{
    const int index = int(m_tree.nodes.size());
    m_tree.nodes.emplace_back();
    Aabb box = boxes[std::size_t(sections[std::size_t(begin)])];
    for (int i = begin + 1; i < end; ++i) {
        const Aabb& b = boxes[std::size_t(sections[std::size_t(i)])];
        box.min = {std::min(box.min.x, b.min.x), std::min(box.min.y, b.min.y), std::min(box.min.z, b.min.z), 0.0f};
        box.max = {std::max(box.max.x, b.max.x), std::max(box.max.y, b.max.y), std::max(box.max.z, b.max.z), 0.0f};
    }
    m_tree.nodes[std::size_t(index)].box = box;
    if (end - begin == 1) {
        m_tree.nodes[std::size_t(index)].section = sections[std::size_t(begin)];
        return index;
    }
    const Vector4 extent = box.max - box.min;
    const int axis = extent.x >= extent.y && extent.x >= extent.z ? 0 : (extent.y >= extent.z ? 1 : 2);
    const auto centre = [&](int s) {
        const Aabb& b = boxes[std::size_t(s)];
        return (&b.min.x)[axis] + (&b.max.x)[axis];
    };
    const int mid = (begin + end) / 2;
    std::nth_element(sections.begin() + begin, sections.begin() + mid, sections.begin() + end,
                     [&](int a, int b) { return centre(a) < centre(b); });
    const int left = buildNodes(sections, begin, mid, boxes);
    const int right = buildNodes(sections, mid, end, boxes);
    m_tree.nodes[std::size_t(index)].children[0] = left;
    m_tree.nodes[std::size_t(index)].children[1] = right;
    return index;
}

void BvCompressedMeshShape::buildNodes()
{
    m_tree.nodes.clear();
    const int count = m_tree.sections.size();
    if (count == 0)
        return;
    std::vector<Aabb> boxes;
    std::vector<int> order;
    for (int s = 0; s < count; ++s) {
        boxes.push_back(sectionAabb(s));
        order.push_back(s);
    }
    buildNodes(order, 0, count, boxes);
}

template <class Enter, class Leaf>
void BvCompressedMeshShape::walkSections(const Enter& enter, const Leaf& leaf) const
{
    if (m_tree.nodes.empty()) {   // no tree built: every section
        for (int s = 0; s < m_tree.sections.size(); ++s)
            leaf(s);
        return;
    }
    std::vector<int> stack{0};
    while (!stack.empty()) {
        const BvMeshNode& node = m_tree.nodes[std::size_t(stack.back())];
        stack.pop_back();
        if (!enter(node.box))
            continue;
        if (node.isLeaf()) {
            leaf(node.section);
            continue;
        }
        stack.push_back(node.children[1]);
        stack.push_back(node.children[0]);
    }
}

// The walkers descend the section tree, skipping every node whose box the query misses,
// and test the triangles of the sections they reach.

// Leaf: keys of the section's triangles overlapping `aabb`.
// @func 0x009C5B28 hkcdStaticMeshTree AabbQuery processLeaf (unlimited)
void BvCompressedMeshShape::collectSection(int sectionIndex, const Aabb& aabb, std::vector<std::uint32_t>& hits) const
{
    const BvMeshSection& section = m_tree.sections[sectionIndex];
    for (int i = 0; i < section.numPrimitives; ++i) {
        const BvMeshPrimitive& p = m_tree.primitives[int(section.firstPrimitive) + i];
        for (int t = 0; t < p.numTriangles(); ++t)
            if (overlaps(triangleAabb(section, p, t), aabb))
                hits.push_back(makeKey(sectionIndex, i, t));
    }
}

// @func 0x009C8288 hkcdStaticTree AabbQuery tree walk (unlimited)
void BvCompressedMeshShape::collectTree(const Aabb& aabb, std::vector<std::uint32_t>& hits) const
{
    walkSections([&](const Aabb& box) { return overlaps(box, aabb); },
                 [&](int s) { collectSection(s, aabb, hits); });
}

// @func 0x009C8978 hkpBvCompressedMeshShape::queryAabb
void BvCompressedMeshShape::queryAabb(const Aabb& aabb, std::vector<std::uint32_t>& hits) const
{
    collectTree(aabb, hits);
}

// Leaf: like collectSection, keeping at most maxNumKeys keys in `hits`; returns the
// overlaps found in the section.
// @func 0x009C7370 hkcdStaticMeshTree AabbQuery processLeaf (limited)
int BvCompressedMeshShape::collectSectionLimited(int sectionIndex, const Aabb& aabb, std::vector<std::uint32_t>& hits,
                                                 int maxNumKeys) const
{
    const BvMeshSection& section = m_tree.sections[sectionIndex];
    int found = 0;
    for (int i = 0; i < section.numPrimitives; ++i) {
        const BvMeshPrimitive& p = m_tree.primitives[int(section.firstPrimitive) + i];
        for (int t = 0; t < p.numTriangles(); ++t) {
            if (!overlaps(triangleAabb(section, p, t), aabb))
                continue;
            ++found;
            if (int(hits.size()) < maxNumKeys)
                hits.push_back(makeKey(sectionIndex, i, t));
        }
    }
    return found;
}

// @func 0x009C7958 hkcdStaticTree AabbQuery tree walk (limited)
int BvCompressedMeshShape::collectTreeLimited(const Aabb& aabb, std::vector<std::uint32_t>& hits, int maxNumKeys) const
{
    int found = 0;
    walkSections([&](const Aabb& box) { return overlaps(box, aabb); },
                 [&](int s) { found += collectSectionLimited(s, aabb, hits, maxNumKeys); });
    return found;
}

// @func 0x009C8048 hkpBvCompressedMeshShape::queryAabbImpl (with key limit)
int BvCompressedMeshShape::queryAabb(const Aabb& aabb, std::vector<std::uint32_t>& hits, int maxNumKeys) const
{
    return collectTreeLimited(aabb, hits, maxNumKeys);
}

// Leaf: reports the section's triangles the swept box touches.
// @func 0x009C6168 hkcdStaticMeshTree AabbCastQuery processLeaf
void BvCompressedMeshShape::castSection(int sectionIndex, const Vector4& center, const Vector4& halfExtents,
                                        const Vector4& path, AabbCastCollector& collector) const
{
    const BvMeshSection& section = m_tree.sections[sectionIndex];
    for (int i = 0; i < section.numPrimitives; ++i) {
        const BvMeshPrimitive& p = m_tree.primitives[int(section.firstPrimitive) + i];
        for (int t = 0; t < p.numTriangles(); ++t)
            if (sweptBoxTouches(center, halfExtents, path, triangleAabb(section, p, t)))
                collector.addLeaf(makeKey(sectionIndex, i, t));
    }
}

// @func 0x009C6890 hkcdStaticTree AabbCastQuery tree walk
void BvCompressedMeshShape::castTree(const Vector4& center, const Vector4& halfExtents, const Vector4& path,
                                     AabbCastCollector& collector) const
{
    walkSections([&](const Aabb& box) { return sweptBoxTouches(center, halfExtents, path, box); },
                 [&](int s) { castSection(s, center, halfExtents, path, collector); });
}

// @func 0x009C70B8 hkpBvCompressedMeshShape::castAabbImpl
void BvCompressedMeshShape::castAabb(const Aabb& from, const Vector4& to, AabbCastCollector& collector) const
{
    const Vector4 center = (from.min + from.max) * 0.5f;
    const Vector4 halfExtents = (from.max - from.min) * 0.5f;
    castTree(center, halfExtents, to - center, collector);
}

// NOTE: the console tests the rays against the packed vertices instead of a triangle shape.
// @func 0x009CD9C0 hkcdStaticTree RayCastQuery tree walk
// @func 0x009C9F70 hkcdStaticMeshTree RayCastQuery processLeaf
template <class Reach, class Visit>
void BvCompressedMeshShape::visitRay(const ShapeRayCastInput& input, const Reach& reach, const Visit& visit) const
{
    const auto toVector = [](const RayVector& v) { return Vector4{v.v[0], v.v[1], v.v[2], 0.0f}; };
    const Vector4 from = toVector(input.m_from);
    const Vector4 path = toVector(input.m_to) - from;
    const auto touches = [&](const Aabb& box) { return sweptBoxTouches(from, {}, path * reach(), box); };
    walkSections(touches, [&](int sectionIndex) {
        const BvMeshSection& section = m_tree.sections[sectionIndex];
        for (int i = 0; i < section.numPrimitives; ++i) {
            const BvMeshPrimitive& primitive = m_tree.primitives[int(section.firstPrimitive) + i];
            for (int t = 0; t < primitive.numTriangles(); ++t) {
                if (!touches(triangleAabb(section, primitive, t)))
                    continue;
                const std::uint32_t key = makeKey(sectionIndex, i, t);
                const CollisionFilter* const filter = input.m_rayShapeCollectionFilter;
                if (filter && !filter->isCollisionEnabled(input, *this, key))
                    continue;
                ShapeBuffer buffer;
                if (const Shape* const triangle = getChildShape(key, buffer))
                    visit(key, *triangle);
            }
        }
    });
}

// Hulls are tested with all their vertices, of which the child shape may have had to leave some out.
bool BvCompressedMeshShape::castRayAtChild(std::uint32_t key, const Shape& child, const ShapeRayCastInput& input,
                                           ShapeRayCastOutput& output) const
{
    const BvMeshSection& section = m_tree.sections[int(key >> 8)];
    const BvMeshPrimitive& p = m_tree.primitives[int(section.firstPrimitive) + int((key >> 1) & 0x7F)];
    if (p.type() != BvMeshPrimitive::Type::Hull)
        return child.castRay(input, output);
    BvMeshHull hull;
    m_tree.decodeHull(section, p, hullBox(section), m_convexRadius, hull);
    const Vector4 from{input.m_from.v[0], input.m_from.v[1], input.m_from.v[2], 0.0f};
    const Vector4 to{input.m_to.v[0], input.m_to.v[1], input.m_to.v[2], 0.0f};
    return gsk::castRayAtPoints(hull.vertices, hull.numVertices, hull.radius, from, to, output);
}

// @func 0x009CE458 hkpBvCompressedMeshShape::castRay
bool BvCompressedMeshShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    bool isHit = false;
    visitRay(input, [&output] { return output.hitFraction; }, [&](std::uint32_t key, const Shape& triangle) {
        output.changeLevel(+1);
        const bool hitsTriangle = castRayAtChild(key, triangle, input, output);
        output.changeLevel(-1);
        if (hitsTriangle)
            output.setKey(key);
        isHit |= hitsTriangle;
    });
    return isHit;
}

// @func 0x009CE1B0 hkpBvCompressedMeshShape::castRayWithCollector
void BvCompressedMeshShape::castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                                 RayHitCollector& collector) const
{
    visitRay(input, [&collector] { return collector.m_earlyOutHitFraction; },
             [&](std::uint32_t key, const Shape& triangle) {
                 const CdBody child{&triangle, key, cdBody.m_motion, &cdBody};
                 triangle.castRayWithCollector(input, child, collector);
             });
}

} // namespace hk
