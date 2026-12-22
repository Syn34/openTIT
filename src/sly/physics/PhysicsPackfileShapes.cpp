// openTIT - collision shapes from packfiles (see PhysicsPackfile.h).
//
// Mesh shapes are first set up as the middleware's own shape containers, which know how the console numbers and
// decodes their children; their triangles then go into a TriangleMesh with those shape keys (the edge-grab data
// refers to them) and their convex children next to it into a compound. The bounding volume trees the files hold
// (MOPP code, tree nodes) only speed up queries and are not read: the port builds its own.
#include "sly/physics/PhysicsPackfile.h"

#include "ape/math/ApeMatrixOps.h"
#include "middleware/havok/hkBvCompressedMesh.h"
#include "middleware/havok/hkMeshShapes.h"
#include "middleware/havok/hkShapeContainer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace sly {
namespace physics {

namespace {

using anim::HkObjectView;

constexpr float kLargest = 3.402823e38f;

ape::Vec3 V(float x, float y, float z) { return { x, y, z, 0.0f }; }
ape::Vec3 Add(const ape::Vec3& a, const ape::Vec3& b) { return V(a.x + b.x, a.y + b.y, a.z + b.z); }
ape::Vec3 Mul(const ape::Vec3& a, const ape::Vec3& b) { return V(a.x * b.x, a.y * b.y, a.z * b.z); }
ape::Vec3 FromHk(const hk::Vector4& v) { return V(v.x, v.y, v.z); }

hk::Vector4 ReadVector4(const HkObjectView& at, uint32_t field)
{
    return { at.F32(field), at.F32(field + 4), at.F32(field + 8), at.F32(field + 12) };
}

hk::QsTransform ReadQs(const HkObjectView& at, uint32_t field)
{
    hk::QsTransform t;
    t.translation = ReadVector4(at, field);
    t.translation.w = 0.0f;
    t.rotation.vec = ReadVector4(at, field + 0x10);
    t.scale = ReadVector4(at, field + 0x20);
    return t;
}

ape::Matrix34 FrameOf(const hk::Vector4& rotation, const hk::Vector4& translation)
{
    ape::Matrix34 m;
    ape::Matrix34FromQuat(m, { rotation.x, rotation.y, rotation.z, rotation.w }, FromHk(translation));
    return m;
}

bool IsUnit(const ape::Vec3& scale)
{
    constexpr float kTolerance = 1e-5f;
    return std::fabs(scale.x - 1.0f) < kTolerance && std::fabs(scale.y - 1.0f) < kTolerance
        && std::fabs(scale.z - 1.0f) < kTolerance;
}

// A hull shape of these corners (`planes` may be empty), rounded by `radius`. Corners without a volume of their own
// become the box around them.
Shape HullOf(std::vector<ape::Vec3> corners, std::vector<ape::Vec4> planes, float radius)
{
    if (corners.empty())
        return {};
    auto hull = std::make_shared<ConvexHull>();
    hull->vertices = std::move(corners);
    hull->planes = std::move(planes);
    if (hull->Finish()) {
        Shape shape = Shape::MakeConvexHull(std::move(hull));
        shape.radius = radius;
        return shape;
    }
    constexpr float kThinnest = 0.001f;
    ape::Vec3 low = hull->vertices.front(), high = low;
    for (const ape::Vec3& v : hull->vertices) {
        low = V(std::min(low.x, v.x), std::min(low.y, v.y), std::min(low.z, v.z));
        high = V(std::max(high.x, v.x), std::max(high.y, v.y), std::max(high.z, v.z));
    }
    const float extra = std::max(radius, kThinnest);
    ape::Matrix34 frame = IdentityFrame();
    frame.translation = V((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f, (low.z + high.z) * 0.5f);
    return Shape::MakeBox(V((high.x - low.x) * 0.5f + extra, (high.y - low.y) * 0.5f + extra,
                            (high.z - low.z) * 0.5f + extra))
        .PlacedBy(frame);
}

// `shape` as a child with this filter word. Children of its own that have a word that means something keep it.
Shape WithFilterInfo(Shape shape, uint32_t info)
{
    if (shape.kind == ShapeKind::Compound && shape.compound && info != 0) {
        auto compound = std::make_shared<CompoundShape>(*shape.compound);
        for (Shape& part : compound->parts)
            if (part.filterInfo == 0 || part.filterInfo == kOwnersFilterInfo)
                part.filterInfo = info;
        shape.compound = std::move(compound);
    } else if (shape.filterInfo == 0 || shape.filterInfo == kOwnersFilterInfo) {
        shape.filterInfo = info;
    }
    return shape;
}

Shape ScaledCopy(const Shape& shape, const ape::Vec3& scale);

// A shape scaled about its owner's origin. As on the console balls and capsules take the first component for their
// radius, and other rounded shapes keep theirs while their outside scales.
Shape ScaledBy(const Shape& shape, const ape::Vec3& scale)
{
    if (shape.kind == ShapeKind::None || IsUnit(scale))
        return shape;
    Shape scaled = ScaledCopy(shape, scale);
    scaled.filterInfo = shape.filterInfo;
    return scaled;
}

Shape ScaledCopy(const Shape& shape, const ape::Vec3& scale)
{
    const ape::Matrix34 frame = shape.hasOffset ? shape.offset : IdentityFrame();
    const auto placed = [&](const ape::Vec3& local) { return Mul(TransformPoint(frame, local), scale); };
    const ape::Vec3& half = shape.halfExtents;
    switch (shape.kind) {
    case ShapeKind::Sphere: {
        ape::Matrix34 at = IdentityFrame();
        at.translation = placed(V(0.0f, 0.0f, 0.0f));
        return Shape::MakeSphere(shape.radius * std::fabs(scale.x)).PlacedBy(at);
    }
    case ShapeKind::Capsule:
        return Shape::MakeCapsule(placed(V(0.0f, -half.y, 0.0f)), placed(V(0.0f, half.y, 0.0f)),
                                  shape.radius * std::fabs(scale.x));
    case ShapeKind::Box: {
        if (!shape.hasOffset)
            return Shape::MakeBox(V(half.x * std::fabs(scale.x), half.y * std::fabs(scale.y), half.z * std::fabs(scale.z)));
        std::vector<ape::Vec3> corners;
        for (int i = 0; i < 8; ++i)
            corners.push_back(placed(V(i & 1 ? -half.x : half.x, i & 2 ? -half.y : half.y, i & 4 ? -half.z : half.z)));
        return HullOf(std::move(corners), {}, 0.0f);
    }
    case ShapeKind::Cylinder: {
        if (std::fabs(scale.x - scale.y) + std::fabs(scale.y - scale.z) < 1e-4f * std::fabs(scale.x))
            return Shape::MakeCylinder(placed(V(0.0f, -half.y, 0.0f)), placed(V(0.0f, half.y, 0.0f)),
                                       shape.radius * std::fabs(scale.x));
        constexpr int kSides = 16;
        std::vector<ape::Vec3> corners;
        for (int i = 0; i < kSides; ++i) {
            const float angle = 6.2831853f * float(i) / float(kSides);
            for (const float y : { -half.y, half.y })
                corners.push_back(placed(V(shape.radius * std::cos(angle), y, shape.radius * std::sin(angle))));
        }
        return HullOf(std::move(corners), {}, 0.0f);
    }
    case ShapeKind::ConvexHull: {
        std::vector<ape::Vec3> corners;
        ape::Vec3 low = V(kLargest, kLargest, kLargest), high = V(-kLargest, -kLargest, -kLargest);
        for (const ape::Vec3& v : shape.hull->vertices) {
            corners.push_back(placed(v));
            const ape::Vec3& p = corners.back();
            low = V(std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z));
            high = V(std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z));
        }
        const float r = shape.radius;
        if (r > 0.0f) {
            // The scaled inside, stretched so that with the unscaled radius around it, it fills the scaled outside.
            const auto stretch = [r](float& value, float from, float to, float s) {
                const float inner = 0.5f * (to - from);
                if (inner > 0.0f) {
                    const float centre = 0.5f * (from + to);
                    value = centre + (value - centre) * std::max(inner + r * std::fabs(s) - r, 0.0f) / inner;
                }
            };
            for (ape::Vec3& p : corners) {
                stretch(p.x, low.x, high.x, scale.x);
                stretch(p.y, low.y, high.y, scale.y);
                stretch(p.z, low.z, high.z, scale.z);
            }
        }
        return HullOf(std::move(corners), {}, r);
    }
    case ShapeKind::Mesh: {
        auto mesh = std::make_shared<TriangleMesh>();
        mesh->triangles = shape.mesh->triangles;
        mesh->filterInfos = shape.mesh->filterInfos;
        for (const ape::Vec3& v : shape.mesh->vertices)
            mesh->vertices.push_back(placed(v));
        mesh->Finish();
        Shape scaled = Shape::MakeMesh(std::move(mesh));
        scaled.radius = shape.radius;
        return scaled;
    }
    case ShapeKind::Compound: {
        std::vector<Shape> parts;
        for (const Shape& part : shape.compound->parts)
            parts.push_back(ScaledBy(shape.hasOffset ? part.PlacedBy(shape.offset) : part, scale));
        return Shape::MakeCompound(parts);
    }
    default: return {};
    }
}

// Triangles from all over a file, with vertices in the same place counted once.
class MeshBuilder {
public:
    explicit MeshBuilder(const PackfileReader::ChildRules& rules) : m_rules(rules) {}
    void Add(const ape::Vec3 (&corners)[3], uint32_t key, uint32_t filterInfo = 0)
    {
        if (!m_rules.IsOn(key))
            return;
        TriangleMesh::Triangle triangle;
        for (int i = 0; i < 3; ++i)
            triangle.v[i] = IndexOf(corners[i]);
        triangle.key = key;
        if (triangle.v[0] != triangle.v[1] && triangle.v[1] != triangle.v[2] && triangle.v[2] != triangle.v[0]) {
            m_mesh->triangles.push_back(triangle);
            m_mesh->filterInfos.push_back(m_rules.FilterInfoOf(filterInfo));
        }
    }
    Shape Finish(float radius)
    {
        std::vector<uint32_t>& infos = m_mesh->filterInfos;
        if (std::all_of(infos.begin(), infos.end(), [](uint32_t info) { return info == 0; }))
            infos.clear();
        m_mesh->Finish();
        Shape shape = Shape::MakeMesh(std::move(m_mesh));
        shape.radius = radius;
        return shape;
    }

private:
    struct Hash {
        size_t operator()(const ape::Vec3& v) const
        {
            uint32_t bits[3];
            std::memcpy(bits, &v, sizeof bits);
            return size_t(bits[0]) * 73856093u ^ size_t(bits[1]) * 19349663u ^ size_t(bits[2]) * 83492791u;
        }
    };
    struct Same {
        bool operator()(const ape::Vec3& a, const ape::Vec3& b) const { return a.x == b.x && a.y == b.y && a.z == b.z; }
    };

    uint32_t IndexOf(const ape::Vec3& vertex)
    {
        const ape::Vec3 v = V(vertex.x + 0.0f, vertex.y + 0.0f, vertex.z + 0.0f);   // no negative zeros
        const auto [at, isNew] = m_indices.try_emplace(v, uint32_t(m_mesh->vertices.size()));
        if (isNew)
            m_mesh->vertices.push_back(v);
        return at->second;
    }

    const PackfileReader::ChildRules& m_rules;
    std::shared_ptr<TriangleMesh> m_mesh = std::make_shared<TriangleMesh>();
    std::unordered_map<ape::Vec3, uint32_t, Hash, Same> m_indices;
};

bool IsFinite(const ape::Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

} // namespace

Shape PackfileReader::ReadShape(const View& source)
{
    if (!source.Valid())
        return {};
    // Rules for its children make it another shape.
    const bool isShared = m_rules == nullptr;
    const auto known = m_shapes.find({ source.section, source.offset });
    if (isShared && known != m_shapes.end())
        return known->second;
    constexpr int kDeepest = 16;
    if (m_depth >= kDeepest) {
        Complain("shapes inside each other without an end");
        return {};
    }
    ++m_depth;
    const Shape shape = BuildShape(source);
    --m_depth;
    if (isShared)
        m_shapes[{ source.section, source.offset }] = shape;
    return shape;
}

PackfileReader::ChildRules PackfileReader::TakeRules()
{
    const ChildRules* const rules = std::exchange(m_rules, nullptr);
    return rules ? *rules : ChildRules{};
}

uint32_t PackfileReader::Materials::FilterInfoOf(size_t triangle, uint32_t fallback) const
{
    if (triangle >= indices.size() || indices[triangle] >= filterInfos.size())
        return fallback;
    return filterInfos[indices[triangle]];
}

// Materials of `materialSize` bytes, the filter word first; the triangles' indices into them are bytes or words.
PackfileReader::Materials PackfileReader::ReadMaterials(const View& storage, uint32_t materials, uint32_t materialSize,
                                                        uint32_t indices8, uint32_t indices16)
{
    Materials out;
    const Quantity stored = ReadArray(storage, materials, materialSize, "mesh materials");
    for (int32_t i = 0; i < stored.count; ++i)
        out.filterInfos.push_back(stored.data.U32(uint32_t(i) * materialSize));
    if (out.filterInfos.empty())
        return out;
    const Quantity bytes = ReadArray(storage, indices8, 1, "mesh material indices");
    for (int32_t i = 0; i < bytes.count; ++i)
        out.indices.push_back(bytes.data.U8(uint32_t(i)));
    if (out.indices.empty())
        out.indices = ReadWords(storage, indices16, "mesh material indices");
    return out;
}

Shape PackfileReader::ChildShape(const View& parent, uint32_t field, const char* cls)
{
    const View child = parent.Pointer(field);
    if (!child.Valid())
        Complain("%s: no child shape", cls);
    return ReadShape(child);
}

Shape PackfileReader::BuildShape(const View& shape)
{
    const char* const cls = shape.ClassName();
    const auto is = [cls](const char* name) { return !std::strcmp(cls, name); };
    const float radius = shape.F32(0x10);   // of every hkpConvexShape
    const auto checked = [&](bool isGood, Shape made) {
        if (isGood)
            return made;
        Complain("%s: sizes that make no shape", cls);
        return Shape{};
    };

    if (is("hkpSphereShape"))
        return checked(radius > 0.0f && std::isfinite(radius), Shape::MakeSphere(radius));
    if (is("hkpBoxShape")) {
        // The radius lies around the half extents.
        const ape::Vec3 half = Add(ReadVec3(shape, 0x20), V(radius, radius, radius));
        return checked(IsFinite(half) && half.x > 0.0f && half.y > 0.0f && half.z > 0.0f, Shape::MakeBox(half));
    }
    if (is("hkpCapsuleShape")) {
        const ape::Vec3 a = ReadVec3(shape, 0x20), b = ReadVec3(shape, 0x30);
        return checked(IsFinite(a) && IsFinite(b) && radius > 0.0f && std::isfinite(radius),
                       Shape::MakeCapsule(a, b, radius));
    }
    if (is("hkpCylinderShape")) {
        // The radius lies around the round side and both ends.
        const ape::Vec3 a = ReadVec3(shape, 0x20), b = ReadVec3(shape, 0x30);
        const float around = shape.F32(0x14) + radius;
        const ape::Vec3 along = V(b.x - a.x, b.y - a.y, b.z - a.z);
        const float length = std::sqrt(along.x * along.x + along.y * along.y + along.z * along.z);
        if (!(around > 0.0f) || !std::isfinite(around) || !(length > 0.0f) || !std::isfinite(length))
            return checked(false, {});
        const float s = radius / length;
        return Shape::MakeCylinder(V(a.x - along.x * s, a.y - along.y * s, a.z - along.z * s),
                                   V(b.x + along.x * s, b.y + along.y * s, b.z + along.z * s), around);
    }
    if (is("hkpConvexVerticesShape"))
        return BuildConvexVertices(shape);
    if (is("hkpTriangleShape"))
        return BuildTriangle(shape);
    if (is("hkpMultiSphereShape"))
        return BuildMultiSphere(shape);
    if (is("hkpPlaneShape"))
        return BuildPlane(shape);

    // Shapes around one other shape.
    if (is("hkpConvexTranslateShape")) {
        ape::Matrix34 frame = IdentityFrame();
        frame.translation = ReadVec3(shape, 0x20);
        return ChildShape(shape, 0x18, cls).PlacedBy(frame);
    }
    if (is("hkpConvexTransformShape")) {
        const hk::QsTransform placing = ReadQs(shape, 0x20);
        return ScaledBy(ChildShape(shape, 0x18, cls), FromHk(placing.scale))
            .PlacedBy(FrameOf(placing.rotation.vec, placing.translation));
    }
    if (is("hkpTransformShape"))
        return ChildShape(shape, 0x14, cls).PlacedBy(ReadTransform(shape, 0x30));
    if (is("hkpMoppBvTreeShape"))
        return ChildShape(shape, 0x34, cls);
    if (is("hkpBvShape"))   // its bounding volume only saves work
        return ChildShape(shape, 0x18, cls);
    if (is("hkpTriSampledHeightFieldBvTreeShape"))
        return ChildShape(shape, 0x18, cls);
    if (is("hkpConvexPieceMeshShape"))   // the pieces are made of the display mesh's triangles
        return ChildShape(shape, 0x1C, cls);

    // Shapes of many others.
    if (is("hkpListShape")) {
        uint32_t enabled[8];
        for (uint32_t i = 0; i < 8; ++i)
            enabled[i] = shape.U32(0x50 + i * 4);
        const View children = shape.ArrayData(0x18);
        return BuildChildren(shape, 0x18, 0x10, "hkpListShape children", enabled,
                             [children](int32_t i) { return children.U32(uint32_t(i) * 0x10 + 4); }, TakeRules());
    }
    if (is("hkpConvexListShape"))
        return BuildChildren(shape, 0x44, 4, "hkpConvexListShape children", nullptr, nullptr, TakeRules());
    if (is("hkpStaticCompoundShape"))
        return BuildStaticCompound(shape);

    // Meshes.
    if (is("hkpSimpleMeshShape"))
        return BuildSimpleMesh(shape);
    if (is("hkpStorageExtendedMeshShape") || is("hkpExtendedMeshShape"))
        return BuildExtendedMesh(shape);
    if (is("hkpStorageMeshShape"))
        return BuildStorageMesh(shape);
    if (is("hkpCompressedMeshShape"))
        return BuildCompressedMesh(shape);
    if (is("hkpBvCompressedMeshShape"))
        return BuildBvCompressedMesh(shape);
    if (is("hkpTriSampledHeightFieldCollection"))
        return BuildHeightField(shape.Pointer(0x18), shape.F32(0x20));
    if (is("hkpStorageSampledHeightFieldShape") || is("hkpCompressedSampledHeightFieldShape"))
        return BuildHeightField(shape, 0.0f);

    if (is("hkpPhantomCallbackShape"))   // reports what enters it and collides with nothing
        return {};
    if (is("hkpMeshShape") || is("hkpFastMeshShape") || is("hkpSampledHeightFieldShape"))
        Complain("%s: keeps its surface outside of the file", cls);
    else
        Complain("no shape of class \"%s\" can be made", *cls ? cls : "(none)");
    return {};
}

// hkpConvexVerticesShape: the corners stand four to a block (x, y and z of all four), the last block filled up; the
// surface lies around them by the radius.
Shape PackfileReader::BuildConvexVertices(const View& shape)
{
    constexpr uint32_t kBlockSize = 0x30;
    const float radius = shape.F32(0x10);
    const int32_t count = shape.I32(0x4C);
    const Quantity blocks = ReadArray(shape, 0x40, kBlockSize, "hkpConvexVerticesShape corners");
    if (count <= 0 || (count + 3) / 4 > blocks.count || !(radius >= 0.0f) || !std::isfinite(radius)) {
        Complain("hkpConvexVerticesShape: %d corners in %d blocks, radius %g", int(count), int(blocks.count),
                 double(radius));
        return {};
    }
    std::vector<ape::Vec3> corners;
    for (int32_t i = 0; i < count; ++i) {
        const View lane = blocks.data.At(uint32_t(i / 4) * kBlockSize + uint32_t(i % 4) * 4);
        corners.push_back(V(lane.F32(0), lane.F32(0x10), lane.F32(0x20)));
        if (!IsFinite(corners.back())) {
            Complain("hkpConvexVerticesShape: a corner that is no number");
            return {};
        }
    }
    // The planes may be those of the surface; these have to touch the corners.
    std::vector<ape::Vec4> planes;
    const Quantity equations = ReadArray(shape, 0x54, 0x10, "hkpConvexVerticesShape planes");
    for (int32_t i = 0; i < equations.count; ++i) {
        const hk::Vector4 plane = ReadVector4(equations.data, uint32_t(i) * 0x10);
        const float length = std::sqrt(plane.x * plane.x + plane.y * plane.y + plane.z * plane.z);
        if (!(std::fabs(length - 1.0f) < 0.01f)) {
            Complain("hkpConvexVerticesShape: a plane without a direction");
            planes.clear();
            break;
        }
        float furthest = -kLargest;
        for (const ape::Vec3& v : corners)
            furthest = std::max(furthest, plane.x * v.x + plane.y * v.y + plane.z * v.z);
        planes.push_back({ plane.x, plane.y, plane.z, -furthest });
    }
    return HullOf(std::move(corners), std::move(planes), radius);
}

// hkpTriangleShape: a surface of one triangle, or the prism it covers when it is extruded.
Shape PackfileReader::BuildTriangle(const View& shape)
{
    const float radius = shape.F32(0x10);
    const ape::Vec3 corners[3] = { ReadVec3(shape, 0x20), ReadVec3(shape, 0x30), ReadVec3(shape, 0x40) };
    if (!IsFinite(corners[0]) || !IsFinite(corners[1]) || !IsFinite(corners[2])) {
        Complain("hkpTriangleShape: a corner that is no number");
        return {};
    }
    if (shape.U8(0x17)) {
        const ape::Vec3 extrusion = ReadVec3(shape, 0x50);
        return HullOf({ corners[0], corners[1], corners[2], Add(corners[0], extrusion), Add(corners[1], extrusion),
                        Add(corners[2], extrusion) },
                      {}, radius);
    }
    const ChildRules rules;
    MeshBuilder mesh(rules);
    mesh.Add(corners, 0);
    return mesh.Finish(radius);
}

Shape PackfileReader::BuildMultiSphere(const View& shape)
{
    constexpr int32_t kMost = 8;
    const int32_t count = shape.I32(0x10);
    if (count <= 0 || count > kMost) {
        Complain("hkpMultiSphereShape: %d spheres", int(count));
        return {};
    }
    std::vector<Shape> parts;
    for (int32_t i = 0; i < count; ++i) {
        const hk::Vector4 sphere = ReadVector4(shape, 0x20 + uint32_t(i) * 0x10);
        ape::Matrix34 frame = IdentityFrame();
        frame.translation = FromHk(sphere);
        parts.push_back(Shape::MakeSphere(sphere.w).PlacedBy(frame));
    }
    return Shape::MakeCompound(parts);
}

// hkpPlaneShape: everything below the plane is solid, within the shape's box. A slab that reaches as far down as the
// box is wide stands for it.
Shape PackfileReader::BuildPlane(const View& shape)
{
    const hk::Vector4 plane = ReadVector4(shape, 0x10);
    const ape::Vec3 centre = ReadVec3(shape, 0x20), half = ReadVec3(shape, 0x30);
    const float reach = std::sqrt(half.x * half.x + half.y * half.y + half.z * half.z);
    const float length = std::sqrt(plane.x * plane.x + plane.y * plane.y + plane.z * plane.z);
    if (!(reach > 0.0f) || !std::isfinite(reach) || !(std::fabs(length - 1.0f) < 0.01f)) {
        Complain("hkpPlaneShape: no plane");
        return {};
    }
    const hk::Vector4 up{ plane.x, plane.y, plane.z, 0.0f };
    const hk::Vector4 side = std::fabs(up.x) < 0.9f ? hk::Vector4{ 1.0f, 0.0f, 0.0f, 0.0f }
                                                    : hk::Vector4{ 0.0f, 0.0f, 1.0f, 0.0f };
    hk::Vector4 z = side.cross(up);
    z = z * (1.0f / std::sqrt(z.lengthSquared3()));
    const float height = plane.x * centre.x + plane.y * centre.y + plane.z * centre.z + plane.w;
    ape::Matrix34 frame;
    frame.yAxis = FromHk(up);
    frame.zAxis = FromHk(z);
    frame.xAxis = FromHk(up.cross(z));
    frame.translation = Add(centre, FromHk(up * (-height - reach)));
    return Shape::MakeBox(V(reach, reach, reach)).PlacedBy(frame);
}

// Children behind an array of pointers, or of entries that start with one. Those whose bit is off in `enabledBits`
// are left out.
Shape PackfileReader::BuildChildren(const View& shape, uint32_t field, uint32_t stride, const char* what,
                                    const uint32_t* enabledBits,
                                    const std::function<uint32_t(int32_t)>& filterInfoOf, const ChildRules& rules,
                                    uint32_t firstKey)
{
    const Quantity children = ReadArray(shape, field, stride, what);
    std::vector<Shape> parts;
    for (int32_t i = 0; i < children.count; ++i) {
        constexpr int32_t kNumBits = 8 * 32;
        if (enabledBits && i < kNumBits && !(enabledBits[i / 32] >> (i % 32) & 1))
            continue;
        if (!rules.IsOn(firstKey + uint32_t(i)))
            continue;
        const View child = children.data.Pointer(uint32_t(i) * stride);
        if (!child.Valid()) {
            Complain("%s: one is missing", what);
            continue;
        }
        parts.push_back(WithFilterInfo(ReadShape(child), rules.FilterInfoOf(filterInfoOf ? filterInfoOf(i) : 0)));
    }
    return Shape::MakeCompound(parts);
}

namespace {

// Instances of an hkpStaticCompoundShape: their transform's unused fourth components hold flags and which of the
// first child keys are off.
constexpr uint32_t kFlagsField = 0x0C, kMoreKeysField = 0x2C;
constexpr uint32_t kUsesOwnFilterInfoOnly = 0x01, kIsDisabled = 0x10, kSmallKeysDisabled = 0x20, kLargeKeysDisabled = 0x40;
constexpr uint32_t kNumSmallKeys = 37, kNumKeysInFlags = 13, kFirstKeyBit = 11;

} // namespace

// Larger keys are in a hash table, with the instance's number in front: 32 lists of blocks of 63 keys each, in order
// and filled up with ones.
void PackfileReader::ReadDisabledKeys(const View& compound, const View& instance, uint32_t firstKey,
                                      uint32_t childKeyMask, ChildRules& rules)
{
    const uint32_t flags = instance.U32(kFlagsField);
    if (flags & kSmallKeysDisabled)
        for (uint32_t key = 0; key < kNumSmallKeys; ++key)
            if (key < kNumKeysInFlags ? flags >> (key + kFirstKeyBit) & 1
                                      : instance.U32(kMoreKeysField) >> (key - kNumKeysInFlags) & 1)
                rules.disabledKeys.insert(key);
    if (!(flags & kLargeKeysDisabled))
        return;
    constexpr uint32_t kNumLists = 32, kBlockSize = 0x100, kKeysPerBlock = 63, kNextField = 0xFC;
    const View lists = compound.Pointer(0x38);
    const uint32_t usedLists = compound.U32(0x3C);
    for (uint32_t list = 0; list < kNumLists; ++list) {
        if (!(usedLists >> list & 1))
            continue;
        constexpr int kLongestChain = 0x1000;
        View block = lists.At(list * kBlockSize);
        for (int i = 0; block.Valid() && i < kLongestChain; ++i, block = block.Pointer(kNextField))
            for (uint32_t k = 0; k < kKeysPerBlock; ++k) {
                const uint32_t key = block.U32(k * 4);
                if (key != hk::kInvalidShapeKey && (key & ~childKeyMask) == firstKey)
                    rules.disabledKeys.insert(key & childKeyMask);
            }
    }
}

Shape PackfileReader::BuildStaticCompound(const View& shape)
{
    constexpr uint32_t kInstanceSize = 0x40;
    const ChildRules outerRules = TakeRules();
    if (!outerRules.disabledKeys.empty())
        Complain("hkpStaticCompoundShape: one inside another, whose children are switched off one by one");
    const uint32_t numChildBits = shape.U8(0x18);
    const uint32_t childKeyMask = numChildBits < 32 ? (1u << numChildBits) - 1u : 0xFFFFFFFFu;
    const Quantity instances = ReadArray(shape, 0x20, kInstanceSize, "hkpStaticCompoundShape instances");
    std::vector<Shape> parts;
    for (int32_t i = 0; i < instances.count; ++i) {
        const View instance = instances.data.At(uint32_t(i) * kInstanceSize);
        const uint32_t flags = instance.U32(kFlagsField);
        if (flags & kIsDisabled)
            continue;
        ChildRules rules;
        ReadDisabledKeys(shape, instance, numChildBits < 32 ? uint32_t(i) << numChildBits : 0, childKeyMask, rules);
        rules.filterInfoMask = flags & kUsesOwnFilterInfoOnly ? 0 : instance.U32(0x38);
        rules.filterInfoBits = instance.U32(0x34);

        // The next container takes the rules. A shape that is none has one key, 0.
        m_rules = &rules;
        Shape child = ChildShape(instance, 0x30, "hkpStaticCompoundShape");
        if (std::exchange(m_rules, nullptr)) {
            if (!rules.IsOn(0))
                continue;
            child = WithFilterInfo(std::move(child), rules.filterInfoBits);
        }
        const hk::QsTransform placing = ReadQs(instance, 0x00);
        parts.push_back(WithFilterInfo(ScaledBy(child, FromHk(placing.scale))
                                           .PlacedBy(FrameOf(placing.rotation.vec, placing.translation)),
                                       outerRules.filterInfoBits));
    }
    return Shape::MakeCompound(parts);
}

namespace {
std::vector<uint32_t> KeysOf(const hk::ShapeContainer& container)
{
    std::vector<uint32_t> keys;
    for (hk::ShapeKey key = container.getFirstKey(); key != hk::kInvalidShapeKey; key = container.getNextKey(key))
        keys.push_back(key);
    return keys;
}
} // namespace

Shape PackfileReader::Collect(const hk::ShapeContainer& container, const std::vector<uint32_t>& keys,
                              const ChildRules& rules, const std::function<uint32_t(uint32_t)>& filterInfoOf)
{
    MeshBuilder mesh(rules);
    float meshRadius = 0.0f;
    std::vector<Shape> parts;
    bool isBroken = false;
    for (const uint32_t key : keys) {
        if (!rules.IsOn(key))
            continue;
        const uint32_t filterInfo = filterInfoOf ? filterInfoOf(key) : 0;
        hk::ShapeBuffer buffer;
        const hk::Shape* const child = container.getChildShape(key, buffer);
        if (!child)
            continue;
        const auto& convex = *static_cast<const hk::ConvexShape*>(child);
        hk::Vector4 spheres[hk::BvMeshHull::kMaxVertices + 1];
        const int count = convex.getNumCollisionSpheres();
        if (count > int(std::size(spheres)))
            continue;
        const hk::Vector4* const points = convex.getCollisionSpheres(spheres);
        if (child->m_type == hk::kShapeTypeTriangle && count == 3) {
            const ape::Vec3 corners[3] = { FromHk(points[0]), FromHk(points[1]), FromHk(points[2]) };
            if (!IsFinite(corners[0]) || !IsFinite(corners[1]) || !IsFinite(corners[2])) {
                isBroken = true;
                continue;
            }
            mesh.Add(corners, key, filterInfo);
            meshRadius = convex.m_radius;
            continue;
        }
        std::vector<ape::Vec3> corners;   // a hull, or an extruded triangle
        for (int i = 0; i < count; ++i)
            corners.push_back(FromHk(points[i]));
        parts.push_back(WithFilterInfo(HullOf(std::move(corners), {}, convex.m_radius), rules.FilterInfoOf(filterInfo)));
    }
    if (isBroken)
        Complain("a mesh with triangles that are no numbers");
    parts.insert(parts.begin(), mesh.Finish(std::max(meshRadius, 0.0f)));
    return Shape::MakeCompound(parts);
}

// hkpSimpleMeshShape: vertices, and triangles of three 32-bit indices and a welding code.
Shape PackfileReader::BuildSimpleMesh(const View& shape)
{
    constexpr uint32_t kTriangleSize = 0x10;
    const std::vector<ape::Vec3> vertices = ReadPoints(shape, 0x18, "hkpSimpleMeshShape vertices");
    const Quantity triangles = ReadArray(shape, 0x24, kTriangleSize, "hkpSimpleMeshShape triangles");
    const ChildRules rules = TakeRules();
    MeshBuilder mesh(rules);
    for (int32_t i = 0; i < triangles.count; ++i) {
        ape::Vec3 corners[3];
        bool isGood = true;
        for (uint32_t k = 0; k < 3; ++k) {
            const uint32_t index = triangles.data.U32(uint32_t(i) * kTriangleSize + k * 4);
            isGood = isGood && index < vertices.size();
            if (isGood)
                corners[k] = vertices[index];
        }
        if (isGood)
            mesh.Add(corners, uint32_t(i));
        else
            Complain("hkpSimpleMeshShape: a triangle with vertices beyond the last one");
    }
    return mesh.Finish(std::max(shape.F32(0x3C), 0.0f));
}

namespace {

// The native copy of an index array, whatever the width of its entries.
struct IndexCopy {
    std::vector<uint8_t> bytes;
    uint32_t width = 2;

    uint32_t Triangle(int32_t triangle, uint32_t stride, int corner) const
    {
        const uint8_t* const at = &bytes[size_t(triangle) * stride + size_t(corner) * width];
        if (width == 1)
            return *at;
        if (width == 2) {
            uint16_t v;
            std::memcpy(&v, at, sizeof v);
            return v;
        }
        uint32_t v;
        std::memcpy(&v, at, sizeof v);
        return v;
    }
    // Whether every triangle finds its indices and every index its vertex.
    bool IsGood(int32_t numTriangles, uint32_t stride, uint32_t numVertices) const
    {
        if (numTriangles < 0 || stride % width != 0)
            return false;
        if (numTriangles > 0 && size_t(numTriangles - 1) * stride + 3 * width > bytes.size())
            return false;
        for (int32_t t = 0; t < numTriangles; ++t)
            for (int k = 0; k < 3; ++k)
                if (Triangle(t, stride, k) >= numVertices)
                    return false;
        return true;
    }
};

IndexCopy CopyIndices(const HkObjectView& data, int32_t count, uint32_t width)
{
    IndexCopy copy;
    copy.width = width;
    copy.bytes.resize(size_t(count) * width);
    for (int32_t i = 0; i < count; ++i) {
        const uint32_t at = uint32_t(i) * width;
        if (width == 1) {
            copy.bytes[at] = data.U8(at);
        } else if (width == 2) {
            const uint16_t v = data.U16(at);
            std::memcpy(&copy.bytes[at], &v, sizeof v);
        } else {
            const uint32_t v = data.U32(at);
            std::memcpy(&copy.bytes[at], &v, sizeof v);
        }
    }
    return copy;
}

} // namespace

// hkpStorageExtendedMeshShape: subparts of triangles, whose vertices and indices are in a storage object of the same
// number, and subparts of convex shapes. Only the storage class brings the triangles along in the file.
Shape PackfileReader::BuildExtendedMesh(const View& shape)
{
    constexpr uint32_t kTrianglesSize = 0x70, kShapesSize = 0x40;
    const ChildRules rules = TakeRules();
    const bool hasStorage = !std::strcmp(shape.ClassName(), "hkpStorageExtendedMeshShape");
    const Quantity subparts = ReadArray(shape, 0xB8, kTrianglesSize, "extended mesh subparts");
    const Quantity storages = hasStorage ? ReadArray(shape, 0xF0, 4, "extended mesh storage") : Quantity{};
    if (subparts.count > storages.count) {
        Complain(hasStorage ? "hkpStorageExtendedMeshShape: %d subparts with %d storages"
                            : "hkpExtendedMeshShape: %d subparts keep their triangles outside of the file (%d inside)",
                 int(subparts.count), int(storages.count));
    }

    hk::ExtendedMeshShape mesh;
    mesh.m_triangleRadius = std::max(shape.F32(0xE8), 0.0f);
    if (const int32_t bits = shape.I32(0xB4); bits > 0 && bits < 32)
        mesh.m_numBitsForSubpartIndex = bits;
    else
        Complain("extended mesh: %d bits for the subpart", int(bits));

    std::vector<hk::ExtendedMeshShape::TrianglesSubpart> parts(size_t(subparts.count));
    std::vector<std::vector<ape::Vec3>> vertices(parts.size());
    std::vector<IndexCopy> indices(parts.size());
    std::vector<Materials> materials(parts.size());
    for (int32_t i = 0; i < std::min(subparts.count, storages.count); ++i) {
        const View source = subparts.data.At(uint32_t(i) * kTrianglesSize);
        const View storage = storages.data.Pointer(uint32_t(i) * 4);
        if (!storage.Valid()) {
            Complain("extended mesh: a storage is missing");
            continue;
        }
        vertices[size_t(i)] = ReadPoints(storage, 0x08, "extended mesh vertices");
        constexpr uint32_t kMaterialSize = 0x0C, kNamedMaterialSize = 0x08;
        const bool hasNames = storage.ArraySize(0x44) == 0;
        materials[size_t(i)] = hasNames ? ReadMaterials(storage, 0x50, kNamedMaterialSize, 0x38, 0x5C)
                                        : ReadMaterials(storage, 0x44, kMaterialSize, 0x38, 0x5C);
        using Part = hk::ExtendedMeshShape::TrianglesSubpart;
        Part& part = parts[size_t(i)];
        const uint8_t indexType = source.U8(0x2E);
        const uint32_t width = indexType == hk::ExtendedMeshShape::Indices8 ? 1 : indexType == hk::ExtendedMeshShape::Indices32 ? 4 : 2;
        const Quantity stored = ReadArray(storage, width == 1 ? 0x14 : width == 2 ? 0x20 : 0x2C, width, "extended mesh indices");
        indices[size_t(i)] = CopyIndices(stored.data, stored.count, width);
        part.stridingType = width == 1 ? hk::ExtendedMeshShape::Indices8 : width == 2 ? hk::ExtendedMeshShape::Indices16
                                                                                     : hk::ExtendedMeshShape::Indices32;
        part.indexStriding = source.U16(0x2C);
        part.flipAlternateTriangles = source.U8(0x2F);
        part.vertexBase = reinterpret_cast<const uint8_t*>(vertices[size_t(i)].data());
        part.numVertices = int(vertices[size_t(i)].size());
        part.vertexStriding = uint16_t(sizeof(ape::Vec3));
        const hk::QsTransform placing = ReadQs(source, 0x40);
        const auto store = [](float (&to)[4], const hk::Vector4& from) { std::memcpy(to, &from, sizeof to); };
        store(part.translation, placing.translation);
        store(part.rotation, placing.rotation.vec);
        store(part.scaling, placing.scale);
        store(part.extrusion, ReadVector4(source, 0x30));
        const int32_t numTriangles = source.I32(0x14);
        if (!indices[size_t(i)].IsGood(numTriangles, part.indexStriding, uint32_t(part.numVertices))) {
            Complain("extended mesh: %d triangles do not fit their %d indices and %d vertices", int(numTriangles),
                     int(stored.count), part.numVertices);
            continue;
        }
        part.indexBase = indices[size_t(i)].bytes.data();
        part.numTriangleShapes = numTriangles;
    }
    mesh.m_trianglesSubparts = parts.data();
    mesh.m_numTrianglesSubparts = int(parts.size());

    std::vector<Shape> all;
    // The container's own walk takes it for granted that no subpart is empty.
    std::vector<uint32_t> keys;
    for (size_t i = 0; i < parts.size(); ++i)
        for (int t = 0; t < parts[i].numTriangleShapes; ++t)
            keys.push_back(uint32_t(i) << (32 - mesh.m_numBitsForSubpartIndex) | uint32_t(t));
    const uint32_t defaultInfo = shape.U32(0xE0);
    const int subpartShift = 32 - mesh.m_numBitsForSubpartIndex;
    all.push_back(Collect(mesh, keys, rules, [&](uint32_t key) {
        return materials[key >> subpartShift].FilterInfoOf(key & ((1u << subpartShift) - 1u), defaultInfo);
    }));

    const Quantity shapeParts = ReadArray(shape, 0xC4, kShapesSize, "extended mesh shape subparts");
    for (int32_t i = 0; i < shapeParts.count; ++i) {
        const View source = shapeParts.data.At(uint32_t(i) * kShapesSize);
        // NOTE: their materials' filter words are not looked at, only the mesh's own.
        constexpr uint32_t kIsShapeKey = 0x80000000u;
        const Shape children = BuildChildren(source, 0x14, 4, "extended mesh child shapes", nullptr,
                                             [defaultInfo](int32_t) { return defaultInfo; }, rules,
                                             kIsShapeKey | uint32_t(i) << subpartShift);
        if (children.kind != ShapeKind::None)
            all.push_back(children.PlacedBy(FrameOf(ReadVector4(source, 0x20), ReadVector4(source, 0x30))));
    }
    return Shape::MakeCompound(all);
}

// hkpStorageMeshShape, the extended mesh's older relative: vertices are plain floats, x y z after each other.
Shape PackfileReader::BuildStorageMesh(const View& shape)
{
    constexpr uint32_t kSubpartSize = 0x38;
    const Quantity subparts = ReadArray(shape, 0x34, kSubpartSize, "hkpStorageMeshShape subparts");
    const Quantity storages = ReadArray(shape, 0x60, 4, "hkpStorageMeshShape storage");
    if (subparts.count != storages.count)
        Complain("hkpStorageMeshShape: %d subparts with %d storages", int(subparts.count), int(storages.count));
    const int32_t bits = shape.I32(0x30);
    if (bits <= 0 || bits >= 32) {
        Complain("hkpStorageMeshShape: %d bits for the subpart", int(bits));
        return {};
    }
    const ape::Vec3 scaling = ReadVec3(shape, 0x20);
    const ChildRules rules = TakeRules();
    MeshBuilder mesh(rules);
    for (int32_t i = 0; i < std::min(subparts.count, storages.count); ++i) {
        const View source = subparts.data.At(uint32_t(i) * kSubpartSize);
        const View storage = storages.data.Pointer(uint32_t(i) * 4);
        const Materials materials = ReadMaterials(storage, 0x38, 4, 0x2C, 0x44);
        const Quantity floats = ReadArray(storage, 0x08, 4, "hkpStorageMeshShape vertices");
        const uint32_t width = source.U8(0x10) == hk::MeshShape::Indices32 ? 4 : 2;
        const Quantity stored = ReadArray(storage, width == 2 ? 0x14 : 0x20, width, "hkpStorageMeshShape indices");
        const IndexCopy indices = CopyIndices(stored.data, stored.count, width);
        const uint32_t vertexStride = source.U32(0x04), indexStride = source.U32(0x14);
        const int32_t numVertices = source.I32(0x08), numTriangles = source.I32(0x1C);
        const bool hasVertices = numVertices > 0 && vertexStride % 4 == 0 && vertexStride < 0x10000
            && uint64_t(numVertices - 1) * vertexStride + 12 <= uint64_t(floats.count) * 4;
        if (!hasVertices || indexStride > 0x10000 || !indices.IsGood(numTriangles, indexStride, uint32_t(numVertices))) {
            Complain("hkpStorageMeshShape: %d triangles do not fit their %d indices and %d vertices", int(numTriangles),
                     int(stored.count), int(numVertices));
            continue;
        }
        const uint32_t flipped = source.U32(0x18);
        for (int32_t t = 0; t < numTriangles; ++t) {
            ape::Vec3 corners[3];
            for (int k = 0; k < 3; ++k)
                corners[k] = Mul(ReadVec3(floats.data, indices.Triangle(t, indexStride, k) * vertexStride), scaling);
            if (uint32_t(t) & flipped)
                std::swap(corners[1], corners[2]);
            if (IsFinite(corners[0]) && IsFinite(corners[1]) && IsFinite(corners[2]))
                mesh.Add(corners, uint32_t(i) << (32 - bits) | uint32_t(t), materials.FilterInfoOf(size_t(t), 0));
        }
    }
    return mesh.Finish(std::max(shape.F32(0x50), 0.0f));
}

// hkpCompressedMeshShape: chunks of triangle strips and lists over 16-bit vertices, big triangles over full ones, and
// convex pieces.
Shape PackfileReader::BuildCompressedMesh(const View& shape)
{
    constexpr uint32_t kChunkSize = 0x50, kBigTriangleSize = 0x10, kPieceSize = 0x20, kTransformSize = 0x30;
    constexpr uint16_t kNone = 0xFFFF;
    hk::CompressedMeshShape mesh;
    mesh.m_bitsPerWIndex = shape.U32(0x18);
    mesh.m_bitsPerIndex = shape.I32(0x1C);
    mesh.m_wIndexMaskWithWinding = shape.U32(0x20);
    mesh.m_wIndexMask = shape.U32(0x24);
    mesh.m_radius = std::max(shape.F32(0x28), 0.0f);
    mesh.m_error = shape.F32(0x90);
    if (mesh.m_bitsPerWIndex >= 32 || mesh.m_bitsPerIndex <= int(mesh.m_bitsPerWIndex) || mesh.m_bitsPerIndex >= 32
        || mesh.m_wIndexMask != (1u << mesh.m_bitsPerWIndex) - 1u
        || mesh.m_wIndexMaskWithWinding != (1u << mesh.m_bitsPerIndex) - 1u || !std::isfinite(mesh.m_error)) {
        Complain("hkpCompressedMeshShape: keys of %u and %d bits", unsigned(mesh.m_bitsPerWIndex), mesh.m_bitsPerIndex);
        return {};
    }

    auto storage = std::make_unique<hk::CompressedMeshShape::Storage>();
    const Quantity transforms = ReadArray(shape, 0x54, kTransformSize, "hkpCompressedMeshShape transforms");
    for (int32_t i = 0; i < transforms.count; ++i)
        storage->transforms.push_back(ReadQs(transforms.data, uint32_t(i) * kTransformSize));
    const auto isTransform = [&](uint16_t index) { return index == kNone || int32_t(index) < transforms.count; };

    for (const ape::Vec3& v : ReadPoints(shape, 0x60, "hkpCompressedMeshShape big vertices"))
        storage->bigVertices.push_back({ v.x, v.y, v.z, 0.0f });
    const Quantity bigTriangles = ReadArray(shape, 0x6C, kBigTriangleSize, "hkpCompressedMeshShape big triangles");
    for (int32_t i = 0; i < bigTriangles.count; ++i) {
        const View source = bigTriangles.data.At(uint32_t(i) * kBigTriangleSize);
        hk::CompressedMeshShape::BigTriangle triangle{ source.U16(0), source.U16(2), source.U16(4), 0, 0, source.U16(0x0E) };
        const size_t numVertices = storage->bigVertices.size();
        if (triangle.a >= numVertices || triangle.b >= numVertices || triangle.c >= numVertices
            || !isTransform(triangle.transformIndex)) {
            Complain("hkpCompressedMeshShape: a big triangle with vertices beyond the last one");
            return {};
        }
        storage->bigTriangles.push_back(triangle);
    }

    const Quantity chunks = ReadArray(shape, 0x78, kChunkSize, "hkpCompressedMeshShape chunks");
    if (uint32_t(chunks.count) >= (1u << (32 - mesh.m_bitsPerIndex)) - 1u) {
        Complain("hkpCompressedMeshShape: %d chunks are too many for the keys", int(chunks.count));
        return {};
    }
    for (int32_t i = 0; i < chunks.count; ++i) {
        const View source = chunks.data.At(uint32_t(i) * kChunkSize);
        hk::CompressedMeshShape::Chunk chunk;
        chunk.offset = ReadVector4(source, 0x00);
        const std::vector<uint16_t> vertices = ReadWords(source, 0x10, "chunk vertices");
        const std::vector<uint16_t> indices = ReadWords(source, 0x1C, "chunk indices");
        const std::vector<uint16_t> strips = ReadWords(source, 0x28, "chunk strips");
        chunk.reference = source.U16(0x44);
        chunk.transformIndex = source.U16(0x46);
        size_t inStrips = 0;
        for (const uint16_t length : strips)
            inStrips += length;
        const size_t numVertices = vertices.size() / 3;
        const bool isGood = inStrips <= indices.size() && (indices.size() - inStrips) % 3 == 0
            && std::all_of(indices.begin(), indices.end(), [numVertices](uint16_t v) { return v < numVertices; })
            && std::all_of(strips.begin(), strips.end(), [](uint16_t length) { return length >= 3; })
            && (chunk.reference == kNone || int32_t(chunk.reference) < chunks.count) && isTransform(chunk.transformIndex);
        if (!isGood) {
            Complain("hkpCompressedMeshShape: a chunk of %d indices and %d vertices that is no mesh", int(indices.size()),
                     int(numVertices));
            return {};
        }
        chunk.vertices = storage->keep(vertices);
        chunk.indices = storage->keep(indices);
        chunk.stripLengths = storage->keep(strips);
        storage->chunks.push_back(chunk);
    }
    mesh.takeStorage(std::move(storage));

    // The filter words of the materials: one for a chunk, or one for each of its triangles in a table.
    const ChildRules rules = TakeRules();
    const uint32_t defaultInfo = shape.U32(0xC0);
    const uint8_t materialType = shape.U8(0x2D);
    Materials named;
    {
        constexpr uint32_t kNamedMaterialSize = 8;
        const Quantity stored = ReadArray(shape, 0xCC, kNamedMaterialSize, "hkpCompressedMeshShape materials");
        for (int32_t i = 0; i < stored.count; ++i)
            named.filterInfos.push_back(stored.data.U32(uint32_t(i) * kNamedMaterialSize));
    }
    const uint32_t tableWidth = materialType == hk::CompressedMeshShape::MaterialOneByte    ? 1
                                : materialType == hk::CompressedMeshShape::MaterialTwoBytes ? 2
                                                                                            : 4;
    const Quantity table = named.filterInfos.empty()
        ? Quantity{}
        : ReadArray(shape, tableWidth == 1 ? 0x48 : tableWidth == 2 ? 0x3C : 0x30, tableWidth,
                    "hkpCompressedMeshShape material indices");
    const auto filterInfoOf = [&](uint32_t key) {
        if (named.filterInfos.empty())
            return defaultInfo;
        const uint32_t chunk = key >> mesh.m_bitsPerIndex, index = key & mesh.m_wIndexMask;
        uint32_t material = 0xFFFFFFFFu;
        if (chunk == 0) {
            material = bigTriangles.data.U32(index * kBigTriangleSize + 8);
        } else if (int32_t(chunk) <= chunks.count) {
            const uint16_t reference = chunks.data.U16((chunk - 1) * kChunkSize + 0x44);
            const uint32_t info = chunks.data.U32((reference == kNone ? chunk - 1 : reference) * kChunkSize + 0x40);
            if (materialType == hk::CompressedMeshShape::MaterialSingleValuePerChunk)
                material = info;
            else if (materialType != hk::CompressedMeshShape::MaterialNone && uint64_t(info) + index < uint64_t(table.count))
                material = tableWidth == 1   ? table.data.U8(info + index)
                           : tableWidth == 2 ? table.data.U16((info + index) * 2)
                                             : table.data.U32((info + index) * 4);
        }
        return material < named.filterInfos.size() ? named.filterInfos[material] : defaultInfo;
    };

    std::vector<Shape> parts{ Collect(mesh, KeysOf(mesh), rules, filterInfoOf) };
    const Quantity pieces = ReadArray(shape, 0x84, kPieceSize, "hkpCompressedMeshShape convex pieces");
    for (int32_t i = 0; i < pieces.count; ++i) {
        const View source = pieces.data.At(uint32_t(i) * kPieceSize);
        const uint16_t reference = source.U16(0x1C), transform = source.U16(0x1E);
        if ((reference != kNone && int32_t(reference) >= pieces.count) || !isTransform(transform)) {
            Complain("hkpCompressedMeshShape: a convex piece that refers to nothing");
            continue;
        }
        const View data = reference == kNone ? source : pieces.data.At(uint32_t(reference) * kPieceSize);
        const hk::Vector4 offset = ReadVector4(data, 0x00);
        const std::vector<uint16_t> vertices = ReadWords(data, 0x10, "convex piece vertices");
        std::vector<ape::Vec3> corners;
        for (size_t v = 0; v + 2 < vertices.size(); v += 3) {
            hk::Vector4 p{ offset.x + float(vertices[v]) * mesh.m_error, offset.y + float(vertices[v + 1]) * mesh.m_error,
                           offset.z + float(vertices[v + 2]) * mesh.m_error, 0.0f };
            if (transform != kNone)
                p = mesh.m_transforms[transform].transformPosition(p);
            corners.push_back(FromHk(p));
        }
        const uint32_t key = ((1u << (32 - mesh.m_bitsPerIndex)) - 1u) << mesh.m_bitsPerIndex | uint32_t(i);
        if (rules.IsOn(key))
            parts.push_back(WithFilterInfo(HullOf(std::move(corners), {}, mesh.m_radius), rules.FilterInfoOf(defaultInfo)));
    }
    return Shape::MakeCompound(parts);
}

// hkpBvCompressedMeshShape: see hkBvCompressedMesh.h for how it is packed.
Shape PackfileReader::BuildBvCompressedMesh(const View& shape)
{
    constexpr uint32_t kTree = 0x40, kSectionSize = 0x60;
    hk::BvCompressedMeshShape mesh;
    mesh.m_convexRadius = std::max(shape.F32(0x18), 0.0f);
    hk::BvMeshTree& tree = mesh.m_tree;
    const View source = shape.At(kTree);
    tree.domain = { ReadVector4(source, 0x10), ReadVector4(source, 0x20) };

    // The tree only looks at these.
    std::vector<hk::BvMeshPrimitive> primitiveList;
    std::vector<uint16_t> sharedIndices = ReadWords(source, 0x54, "compressed mesh shared indices");
    std::vector<uint32_t> packedVertices;
    std::vector<uint64_t> sharedVertices;
    std::vector<hk::BvMeshSection> sectionList;

    const Quantity primitives = ReadArray(source, 0x48, 4, "compressed mesh primitives");
    for (int32_t i = 0; i < primitives.count; ++i) {
        hk::BvMeshPrimitive primitive;
        for (uint32_t k = 0; k < 4; ++k)
            primitive.indices[k] = primitives.data.U8(uint32_t(i) * 4 + k);
        primitiveList.push_back(primitive);
    }
    const Quantity packed = ReadArray(source, 0x60, 4, "compressed mesh vertices");
    for (int32_t i = 0; i < packed.count; ++i)
        packedVertices.push_back(packed.data.U32(uint32_t(i) * 4));
    const Quantity shared = ReadArray(source, 0x6C, 8, "compressed mesh shared vertices");
    for (int32_t i = 0; i < shared.count; ++i)
        sharedVertices.push_back(uint64_t(shared.data.U32(uint32_t(i) * 8)) << 32 | shared.data.U32(uint32_t(i) * 8 + 4));

    tree.primitives.setDataUserFree(primitiveList.data(), int(primitiveList.size()));
    tree.sharedIndices.setDataUserFree(sharedIndices.data(), int(sharedIndices.size()));
    tree.packedVertices.setDataUserFree(packedVertices.data(), int(packedVertices.size()));
    tree.sharedVertices.setDataUserFree(sharedVertices.data(), int(sharedVertices.size()));

    // Hulls keep their coarser vertices two or four to a word, in the order of the console's memory: the first in the
    // upper bits.
    std::vector<bool> isTurned(size_t(shared.count), false);
    const auto turnHullWords = [&](const hk::BvMeshSection& section, const hk::BvMeshPrimitive& primitive) {
        const int64_t header = int64_t(section.firstSharedIndex) + primitive.indices[0];
        if (header + 3 > tree.sharedIndices.size())
            return false;
        const uint16_t word = tree.sharedIndices[int(header)];
        const int packing = word >> 4 & 3, perWord = 1 << packing;
        const int first = tree.sharedIndices[int(header) + 1], count = ((word >> 8) + perWord - 1) / perWord;
        if (packing > 2 || first + count > tree.sharedVertices.size())
            return false;
        for (int i = first; packing > 0 && i < first + count; ++i) {
            if (isTurned[size_t(i)])
                continue;
            isTurned[size_t(i)] = true;
            const uint64_t v = tree.sharedVertices[i];
            tree.sharedVertices[i] = packing == 1 ? v << 32 | v >> 32
                                                  : v << 48 | (v & 0xFFFF0000u) << 16 | (v >> 16 & 0xFFFF0000u) | v >> 48;
        }
        return true;
    };

    const Quantity sections = ReadArray(source, 0x3C, kSectionSize, "compressed mesh sections");
    for (int32_t i = 0; i < sections.count; ++i) {
        const View from = sections.data.At(uint32_t(i) * kSectionSize);
        hk::BvMeshSection section;
        section.codecOffset = { from.F32(0x30), from.F32(0x34), from.F32(0x38), 0.0f };
        section.codecScale = { from.F32(0x3C), from.F32(0x40), from.F32(0x44), 0.0f };
        section.firstPackedVertex = from.U32(0x48);
        section.firstSharedIndex = from.U32(0x4C) >> 8;
        section.firstPrimitive = from.U32(0x50) >> 8;
        section.numPrimitives = uint8_t(from.U32(0x50));
        section.firstDataRun = from.U32(0x54) >> 8;
        section.numDataRuns = uint8_t(from.U32(0x54));
        section.numPackedVertices = from.U8(0x58);
        section.page = from.U8(0x5C);

        constexpr int kMostPrimitives = 128;   // a key has 7 bits for them
        bool isGood = section.numPrimitives > 0 && section.numPrimitives <= kMostPrimitives
            && uint64_t(section.firstPrimitive) + section.numPrimitives <= uint64_t(tree.primitives.size());
        for (int p = 0; isGood && p < section.numPrimitives; ++p) {
            const hk::BvMeshPrimitive& primitive = tree.primitives[int(section.firstPrimitive) + p];
            if (primitive.type() == hk::BvMeshPrimitive::Type::Hull) {
                isGood = turnHullWords(section, primitive);
                continue;
            }
            for (const uint8_t index : primitive.indices) {
                if (index < section.numPackedVertices) {
                    isGood = isGood && uint64_t(section.firstPackedVertex) + index < uint64_t(tree.packedVertices.size());
                    continue;
                }
                const int64_t at = int64_t(section.firstSharedIndex) + index - section.numPackedVertices;
                isGood = isGood && at < tree.sharedIndices.size()
                    && (int64_t(section.page) << 16) + tree.sharedIndices[int(at)] < tree.sharedVertices.size();
            }
        }
        if (!isGood) {
            Complain("hkpBvCompressedMeshShape: section %d refers to primitives or vertices beyond the last one", int(i));
            return {};
        }
        sectionList.push_back(section);
    }
    tree.sections.setDataUserFree(sectionList.data(), int(sectionList.size()));
    if (!shape.U8(0x1D))
        return Collect(mesh, KeysOf(mesh), TakeRules());

    // Runs of primitives share a value whose low byte leads to their filter word.
    constexpr uint32_t kRunSize = 8;
    const Quantity runs = ReadArray(source, 0x78, kRunSize, "compressed mesh data runs");
    const Quantity palette = ReadArray(shape, 0x20, 4, "compressed mesh filter words");
    return Collect(mesh, KeysOf(mesh), TakeRules(), [&](uint32_t key) -> uint32_t {
        const hk::BvMeshSection& section = sectionList[key >> 8];
        const int primitive = int(key >> 1 & 0x7F);
        for (uint32_t r = section.firstDataRun; r < section.firstDataRun + section.numDataRuns; ++r) {
            if (int64_t(r) >= runs.count)
                break;
            const View run = runs.data.At(r * kRunSize);
            const int first = run.U8(4), count = run.U8(5);
            if (primitive < first || primitive >= first + count)
                continue;
            const uint32_t entry = run.U32(0) & 0xFFu;
            return int32_t(entry) < palette.count ? palette.data.U32(entry * 4) : 0;
        }
        return 0;
    });
}

namespace {

// The heights of a stored field, already as numbers.
class StoredHeightField final : public hk::SampledHeightFieldShape {
public:
    float getHeightAt(int x, int z) const override { return heights[size_t(z) * size_t(m_xRes) + size_t(x)]; }
    bool getTriangleFlip() const override { return isFlipped; }

    std::vector<float> heights;
    bool isFlipped = false;
};

class FieldTriangles final : public hk::TriSampledHeightFieldCollection {
public:
    hk::ShapeKey getFirstKey() const override { return 0; }
    uint32_t getCollisionFilterInfo(hk::ShapeKey) const override { return 0; }
};

} // namespace

// hkpStorageSampledHeightFieldShape (heights as floats) and hkpCompressedSampledHeightFieldShape (16-bit steps between
// a lowest value and a scale), as the triangles hkpTriSampledHeightFieldCollection makes of them.
Shape PackfileReader::BuildHeightField(const View& source, float radius)
{
    const char* const cls = source.ClassName();
    const bool isCompressed = !std::strcmp(cls, "hkpCompressedSampledHeightFieldShape");
    if (!isCompressed && std::strcmp(cls, "hkpStorageSampledHeightFieldShape")) {
        Complain("\"%s\" keeps its heights outside of the file", cls);
        return {};
    }
    StoredHeightField field;
    field.m_xRes = source.I32(0x28);
    field.m_zRes = source.I32(0x2C);
    field.m_intToFloatScale = ReadVector4(source, 0x40);
    field.isFlipped = source.U8(0x8C) != 0;
    const Quantity stored = ReadArray(source, 0x80, isCompressed ? 2 : 4, "height field samples");
    constexpr int32_t kLargestSide = 0x7FFF;   // as many as the keys have bits for
    if (field.m_xRes < 2 || field.m_zRes < 2 || field.m_xRes > kLargestSide || field.m_zRes > kLargestSide
        || int64_t(field.m_xRes) * field.m_zRes > stored.count) {
        Complain("%s: %d x %d samples, but %d are there", cls, field.m_xRes, field.m_zRes, int(stored.count));
        return {};
    }
    const float lowest = source.F32(0x90), step = source.F32(0x94);
    for (int32_t i = 0; i < stored.count; ++i)
        field.heights.push_back(isCompressed ? lowest + step * float(stored.data.U16(uint32_t(i) * 2))
                                             : stored.data.F32(uint32_t(i) * 4));
    FieldTriangles triangles;
    triangles.m_heightfield = &field;
    triangles.m_xRes = field.m_xRes;
    triangles.m_zRes = field.m_zRes;
    triangles.m_radius = std::max(radius, 0.0f);
    return Collect(triangles, KeysOf(triangles), TakeRules());
}

} // namespace physics
} // namespace sly
