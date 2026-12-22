// hkpBvCompressedMeshShape: a triangle mesh stored as an hkcdStaticMeshTree. The mesh is
// cut into sections of up to 128 primitives; each primitive is four 8-bit vertex
// indices into its section and is a triangle (indices c == d), a quad (two triangles)
// or a degenerate entry with no triangles. Per-primitive data (collision filter and
// user data palette indices) is stored run-length encoded per section.
//
// Shape keys: bits 8+ section, bits 1..7 primitive within the section, bit 0 the
// triangle of a quad.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkShapeContainer.h"

namespace hk {

class AabbCastCollector;
class RayHitCollector;
struct CdBody;
struct ShapeRayCastInput;
struct ShapeRayCastOutput;

// hkAabbUtil::calcAabb: the bounding box of `local` placed by `localToWorld`, grown by
// `extraRadius` on each axis.
Aabb calcAabb(const Transform& localToWorld, const Aabb& local, const Vector4& extraRadius);
// hkAabbUtil::transformAabb: the bounding box of `local` placed by `localToWorld`.
Aabb transformAabb(const Transform& localToWorld, const Aabb& local);

struct BvMeshPrimitive {
    std::uint8_t indices[4];

    enum class Type { Degenerate, Triangle, Quad, Hull };
    // NOTE: a primitive whose last three indices are equal is of the console's third kind; it is taken for a hull
    // when the first one, which finds its header, is another.
    Type type() const
    {
        if (indices[2] != indices[3])
            return Type::Quad;
        if (indices[1] != indices[3])
            return Type::Triangle;
        return indices[0] == indices[1] ? Type::Degenerate : Type::Hull;
    }
    int numTriangles() const
    {
        switch (type()) {
        case Type::Triangle: return 1;
        case Type::Quad: return 2;
        case Type::Hull: return 1;   // one key, though it is no triangle
        default: return 0;
        }
    }
};

// One run of consecutive primitives that share the same data value.
struct BvMeshDataRun {
    std::uint32_t value;   // low 8 bits: filter palette index, rest: user data index
    std::uint8_t first;    // first primitive of the run (section-local)
    std::uint8_t count;    // primitives in the run
};

struct BvMeshSection {
    // Offset/count pairs into the tree's shared arrays (packed as offset << 8 | count).
    std::uint32_t firstPrimitive;
    std::uint8_t numPrimitives;
    std::uint32_t firstDataRun;
    std::uint8_t numDataRuns;
    // Vertex storage (section +0x30..+0x5C). The first numPackedVertices indices of a
    // primitive address 32-bit section-local vertices (11/11/10 bits dequantised with
    // codecOffset/codecScale); higher indices go through the shared index table to
    // 64-bit tree-wide vertices (21/21/22 bits dequantised by the tree's domain).
    Vector4 codecOffset;
    Vector4 codecScale;
    std::uint32_t firstPackedVertex = 0;
    std::uint8_t numPackedVertices = 0;
    std::uint32_t firstSharedIndex = 0;
    std::uint8_t page = 0;   // shared vertices of this section start at page << 16
};

// A node of the tree over the sections (hkcdStaticTree's codec nodes, decoded): an
// inner node has two children, a leaf names one section.
struct BvMeshNode {
    Aabb box;
    int children[2] = {-1, -1};   // node indices; -1 for a leaf
    int section = -1;             // leaf: section index
    bool isLeaf() const { return section >= 0; }
};

// hkcdStaticTree::Codec3Axis6 decode: a child node's box stored as three bytes, one
// per axis, each holding two 4-bit codes; the high nibble pulls the minimum in from
// the parent's and the low nibble the maximum, quadratically (code^2 / 226 of the
// parent's extent), so small children near an edge stay precise.
Aabb decodeCodecNodeBox(const Aabb& parent, const std::uint8_t codes[3]);

// The vertices all sections share are packed into the tree's box: 21 bits for x and y, 22 for z.
struct BvMeshVertexCodec {
    Vector4 offset;
    Vector4 scale;
    explicit BvMeshVertexCodec(const Aabb& domain);
    Vector4 decode(std::uint64_t packed) const;
};

// A convex hull among the triangles.
struct BvMeshHull {
    static constexpr int kMaxVertices = 255;
    Vector4 vertices[kMaxVertices];
    int numVertices = 0;
    float radius = 0.0f;
};

struct BvMeshTree {
    Aabb domain;                          // tree +0x10
    std::vector<BvMeshNode> nodes;        // tree +0x30 (root first; empty: walk every section)
    Array<BvMeshSection> sections;        // tree +0x3C
    Array<BvMeshPrimitive> primitives;    // tree +0x48
    Array<BvMeshDataRun> dataRuns;        // tree +0x78
    Array<std::uint16_t> sharedIndices;   // tree +0x54
    Array<std::uint32_t> packedVertices;  // tree +0x60
    Array<std::uint64_t> sharedVertices;  // tree +0x6C

    // The decoded position of vertex `index` of a primitive of `section`.
    Vector4 vertex(const BvMeshSection& section, int index) const;

    // The hull behind a primitive of that type. Its header is three words of `sharedIndices`: the number of
    // vertices (upper byte), how they are packed (bits 4-5) and whether it has a radius of its own (bits 6-7);
    // where its vertices start in `sharedVertices`; the upper half of that radius. `box` is the primitive's box,
    // which the two coarser packings are scaled into.
    void decodeHull(const BvMeshSection& section, const BvMeshPrimitive& primitive, const Aabb& box, float meshRadius,
                    BvMeshHull& out) const;

    // hkcdStaticMeshTree::getPrimitiveDataRun: the data value of primitive `primitive`
    // of `section` (binary search of the section's runs). Reports an error and
    // returns 0 when no run covers it.
    std::uint32_t primitiveData(const BvMeshSection& section, int primitive) const;
};

class BvCompressedMeshShape : public ShapeContainer {
public:
    static constexpr std::uint32_t kInvalidKey = 0xFFFFFFFFu;

    static std::uint32_t makeKey(int section, int primitive, int triangle)
    {
        return std::uint32_t(section) << 8 | std::uint32_t(primitive) << 1 | std::uint32_t(triangle);
    }

    // Builds m_tree.nodes from the sections' triangles (boxes include the convex
    // radius), splitting the sections at the median of the longest axis.
    void buildNodes();

    std::uint32_t getFirstKey() const override { return m_tree.sections.size() ? 0 : kInvalidKey; }
    std::uint32_t getNextKey(std::uint32_t key) const override;
    // Collision filter info of the primitive behind `key` (0 without per-primitive info).
    std::uint32_t getCollisionFilterInfo(std::uint32_t key) const override;
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const;
    // The triangle behind `key`, built in `buffer` (nullptr for a degenerate primitive).
    const Shape* getChildShape(std::uint32_t key, ShapeBuffer& buffer) const override;

    // hkpBvTreeShape queries, in the mesh's own frame.
    // Keys of every triangle whose bounding box overlaps `aabb`.
    void queryAabb(const Aabb& aabb, std::vector<std::uint32_t>& hits) const;
    // Same, stopping after `maxNumKeys` keys; returns the number of overlaps found
    // (which may exceed the keys stored).
    int queryAabb(const Aabb& aabb, std::vector<std::uint32_t>& hits, int maxNumKeys) const;
    // Sweeps `from` so that its centre moves to `to` and reports every triangle whose
    // bounding box the swept box touches.
    void castAabb(const Aabb& from, const Vector4& to, AabbCastCollector& collector) const;
    // The nearest triangle the ray hits before `output`'s hit fraction; its key goes to the present level of
    // the output.
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const;
    // Every triangle the ray hits, as far as the collector still wants them. `cdBody` is the mesh's body: each
    // triangle becomes a child of it, with its key.
    void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody, RayHitCollector& collector) const;

private:
    // The box hulls of a section are packed into. NOTE: on the console that of the hull's own leaf; the port's
    // tree ends with the sections, so their packed vertices' box stands for it.
    static Aabb hullBox(const BvMeshSection& section);
    Aabb triangleAabb(const BvMeshSection& section, const BvMeshPrimitive& p, int triangle) const;
    Aabb sectionAabb(int section) const;
    int buildNodes(std::vector<int>& sections, int begin, int end, const std::vector<Aabb>& boxes);
    // Visits the sections whose node boxes pass `enter` (root to leaves, depth first).
    template <class Enter, class Leaf>
    void walkSections(const Enter& enter, const Leaf& leaf) const;
    void collectSection(int section, const Aabb& aabb, std::vector<std::uint32_t>& hits) const;
    void collectTree(const Aabb& aabb, std::vector<std::uint32_t>& hits) const;
    int collectSectionLimited(int section, const Aabb& aabb, std::vector<std::uint32_t>& hits, int maxNumKeys) const;
    int collectTreeLimited(const Aabb& aabb, std::vector<std::uint32_t>& hits, int maxNumKeys) const;
    void castSection(int section, const Vector4& center, const Vector4& halfExtents, const Vector4& path,
                     AabbCastCollector& collector) const;
    void castTree(const Vector4& center, const Vector4& halfExtents, const Vector4& path,
                  AabbCastCollector& collector) const;
    bool castRayAtChild(std::uint32_t key, const Shape& child, const ShapeRayCastInput& input,
                        ShapeRayCastOutput& output) const;
    // Calls visit(key, triangle) for every triangle whose box the ray touches within `reach()` of its length and
    // that the input's filter lets through.
    template <class Reach, class Visit>
    void visitRay(const ShapeRayCastInput& input, const Reach& reach, const Visit& visit) const;
public:

    float m_convexRadius = 0.0f;                         // +0x18
    std::uint8_t m_weldingType = 0;                      // +0x1C

    bool m_hasPerPrimitiveCollisionFilterInfo = false;   // +0x1D
    Array<std::uint32_t> m_collisionFilterInfoPalette;   // +0x20
    BvMeshTree m_tree;                                  // +0x40
};

} // namespace hk
