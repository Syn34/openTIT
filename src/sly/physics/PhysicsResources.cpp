// openTIT - the level's physics resource manager (see PhysicsResources.h).
//
// Console layouts read here (Havok 2011.3, 4-byte pointers). The offsets the
// game code itself touches are marked (game); the rest follow the Havok
// class layouts and are NOTE-level until checked against the game's data.
//
//   hkpPhysicsData    +0x08 m_worldCinfo (game), +0x0C m_systems (game)
//   hkpWorldCinfo     +0x10 m_gravity
//   hkpPhysicsSystem  +0x08 m_rigidBodies (game), +0x38 m_name
//   hkpRigidBody      +0x10 m_collidable.m_shape, +0x2A broad-phase quality
//                     type, +0x2C collision filter info, +0x78 m_name,
//                     +0x7C m_properties (game: 16-byte {key, -, u64 value}),
//                     +0x8C friction, +0x90 restitution, +0xA6 contact point
//                     callback delay (game, Body::field_A6), +0xE0 motion:
//                     +0xE8 motion type, +0xF0 transform (three axis columns
//                     and the translation), +0x194 / +0x196 linear / angular
//                     damping (hkHalf), +0x19A / +0x19B velocity limits
//                     (hkUFloat8), +0x1AC inverse mass.
//   shapes            by class name; see BuildShape.
#include "middleware/havok/hkBaseSystem.h"
#include "middleware/havok/hkUFloat8.h"
#include "middleware/havok/hkCollisionQueryJobs.h"
#include "sly/game/PhysicsJobQueue.h"
#include "sly/physics/PhysicsResources.h"
#include "sly/physics/HavokWorldAdapters.h"

#include <cctype>

#include "ape/file/ApeFile.h"
#include "sly/anim/AnimHavok.h"
#include "sly/tuning/PhysicsDebugTuning.h"
#include "sly/anim/AnimStream.h"
#include "sly/anim/HavokPackfile.h"
#include "sly/physics/PhysicsWorld.h"
#include "middleware/havok/hkPairCollisionFilter.h"
#include "middleware/havok/hkAgentRegisterUtil.h"
#include "middleware/havok/hkWeldingUtility.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/core/ApeString.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeDef.h"
#include "sly/tuning/PhysicsDebugTuning.h"

#include <algorithm>
#include <memory>

namespace hk {
GroupFilter* createGameGroupFilter(); // hkGameCollectors.cpp (0x00341E24)
}
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sly {
namespace physics {

using anim::HkObjectView;

namespace {

ResourceManager* g_levelManager = nullptr;   // 0x00F64C98
uint32_t g_loadedBytes = 0;                  // 0x00F64C84
uint32_t g_edgeDataBytes = 0;                // 0x00F64C88

ape::Vec3 ReadVec3(const HkObjectView& at, uint32_t field)
{
    return { at.F32(field), at.F32(field + 4), at.F32(field + 8), 0.0f };
}

// hkHalf: the upper 16 bits of a float.
float ReadHalf(const HkObjectView& at, uint32_t field)
{
    const uint32_t bits = uint32_t(at.U16(field)) << 16;
    float value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

// hkTransform: three axis columns and the translation, 16 bytes each.
ape::Matrix34 ReadTransform(const HkObjectView& at, uint32_t field)
{
    ape::Matrix34 m;
    m.xAxis = ReadVec3(at, field);
    m.yAxis = ReadVec3(at, field + 0x10);
    m.zAxis = ReadVec3(at, field + 0x20);
    m.translation = ReadVec3(at, field + 0x30);
    return m;
}

// Places `child` (already in its own frame) with `frame`.
Shape Placed(Shape child, const ape::Matrix34& frame)
{
    child.offset = child.hasOffset ? Concatenate(child.offset, frame) : frame;
    child.hasOffset = true;
    return child;
}

// A box over local bounds (the stand-in for shapes the port has no
// counterpart of).
Shape BoxOver(const ape::Aabb& box)
{
    const ape::Vec3 half{ (box.max.x - box.min.x) * 0.5f, (box.max.y - box.min.y) * 0.5f,
                          (box.max.z - box.min.z) * 0.5f, 0.0f };
    if (half.x < 0.0f || half.y < 0.0f || half.z < 0.0f)
        return {};
    Shape shape = Shape::MakeBox(half);
    ape::Matrix34 frame = IdentityFrame();
    frame.translation = { (box.max.x + box.min.x) * 0.5f, (box.max.y + box.min.y) * 0.5f,
                          (box.max.z + box.min.z) * 0.5f, 0.0f };
    return Placed(shape, frame);
}

// Appends the triangles of one index list (`stride` indices per triangle,
// the first three used) to `mesh`; vertex indices are offset by `base`.
template <typename ReadIndex>
void AddTriangles(TriangleMesh& mesh, uint32_t base, int32_t indexCount, int stride, uint32_t& nextKey,
                  ReadIndex readIndex)
{
    const uint32_t vertexCount = uint32_t(mesh.vertices.size());
    for (int32_t i = 0; i + 2 < indexCount; i += stride) {
        TriangleMesh::Triangle t;
        for (int k = 0; k < 3; ++k)
            t.v[k] = base + readIndex(i + k);
        t.key = nextKey++;
        if (t.v[0] < vertexCount && t.v[1] < vertexCount && t.v[2] < vertexCount)
            mesh.triangles.push_back(t);
    }
}

void ReadVertices(TriangleMesh& mesh, const HkObjectView& owner, uint32_t field)
{
    const HkObjectView data = owner.ArrayData(field);
    const int32_t count = owner.ArraySize(field);
    for (int32_t i = 0; i < count; ++i)
        mesh.vertices.push_back(ReadVec3(data, uint32_t(i) * 0x10));
}

// Index lists are padded to four entries per triangle when they divide so.
int IndexStride(int32_t count) { return count % 4 == 0 ? 4 : 3; }

// hkpSimpleMeshShape: +0x18 m_vertices (hkVector4), +0x24 m_triangles
// (16 bytes: three int32 indices and the welding info). NOTE: Havok class
// layout, not checked against the game's data.
std::shared_ptr<TriangleMesh> BuildSimpleMesh(const HkObjectView& shape)
{
    auto mesh = std::make_shared<TriangleMesh>();
    ReadVertices(*mesh, shape, 0x18);
    const HkObjectView triangles = shape.ArrayData(0x24);
    const int32_t count = shape.ArraySize(0x24);
    uint32_t key = 0;
    AddTriangles(*mesh, 0, count * 4, 4, key,
                 [&](int32_t i) { return triangles.U32(uint32_t(i / 4) * 0x10 + uint32_t(i % 4) * 4); });
    return mesh;
}

// hkpStorageExtendedMeshShape: the mesh sub-part storages (objects of class
// hkpStorageExtendedMeshShapeMeshSubpartStorage) are found by scanning the
// shape for the array of pointers to them, since the extended mesh base
// layout in front of it is not known. Each storage: +0x08 m_vertices,
// +0x14 m_indices8, +0x20 m_indices16, +0x2C m_indices32 (NOTE: Havok
// class layout). Keys number the triangles in order; the console key of a
// triangle in sub-part n > 0 also carries n in its top bits (NOTE: the
// edge-grab data of single-part meshes, the usual case, matches).
std::shared_ptr<TriangleMesh> BuildStorageMesh(const HkObjectView& shape)
{
    auto mesh = std::make_shared<TriangleMesh>();
    uint32_t key = 0;
    for (uint32_t field = 0x10; field < 0x200; field += 4) {
        const int32_t count = shape.ArraySize(field);
        if (count <= 0 || count > 4096)
            continue;
        const HkObjectView parts = shape.ArrayData(field);
        if (!parts.Valid() ||
            std::strcmp(parts.Pointer(0).ClassName(), "hkpStorageExtendedMeshShapeMeshSubpartStorage"))
            continue;
        for (int32_t p = 0; p < count; ++p) {
            const HkObjectView part = parts.Pointer(uint32_t(p) * 4);
            if (!part.Valid())
                continue;
            const uint32_t base = uint32_t(mesh->vertices.size());
            ReadVertices(*mesh, part, 0x08);
            const int32_t n8 = part.ArraySize(0x14), n16 = part.ArraySize(0x20), n32 = part.ArraySize(0x2C);
            const HkObjectView i8 = part.ArrayData(0x14), i16 = part.ArrayData(0x20), i32 = part.ArrayData(0x2C);
            if (n16 > 0)
                AddTriangles(*mesh, base, n16, IndexStride(n16), key,
                             [&](int32_t i) { return uint32_t(i16.U16(uint32_t(i) * 2)); });
            else if (n32 > 0)
                AddTriangles(*mesh, base, n32, n32 % 3 == 0 ? 3 : 4, key,
                             [&](int32_t i) { return i32.U32(uint32_t(i) * 4); });
            else if (n8 > 0)
                AddTriangles(*mesh, base, n8, IndexStride(n8), key,
                             [&](int32_t i) { return uint32_t(i8.U8(uint32_t(i))); });
        }
        break;
    }
    return mesh;
}

Shape MeshShape(std::shared_ptr<TriangleMesh> mesh)
{
    mesh->Finish();
    return Shape::MakeMesh(std::move(mesh));
}

// hkpMoppBvTreeShape: the MOPP code only accelerates queries over the child
// collection, so the child is converted. Its hkpSingleShapeContainer sits
// after the MOPP base (+0x14 m_code -> hkpMoppCode); the child pointer is
// the first pointer past it that leads to a shape. NOTE: found by scanning.
HkObjectView MoppChild(const HkObjectView& mopp)
{
    for (uint32_t field = 0x18; field < 0x60; field += 4) {
        const HkObjectView child = mopp.Pointer(field);
        const char* cls = child.Valid() ? child.ClassName() : "";
        if (!std::strncmp(cls, "hkp", 3) && std::strcmp(cls, "hkpMoppCode"))
            return child;
    }
    return {};
}

// hkpConvexVerticesShape: +0x40 m_rotatedVertices (hkArray of
// hkFourTransposedPoints: 48 bytes holding four corners as x[4] y[4] z[4]),
// +0x4C m_numVertices, +0x50 m_planeEquations (hkArray<hkVector4>, outward
// normal and offset). NOTE: layout of the Havok 2011 class as the port
// reads it; checked only against the AABB fields at +0x20/+0x30.
Shape ConvexVerticesShape(const HkObjectView& shape)
{
    const int32_t count = shape.I32(0x4C);
    const int32_t blocks = shape.ArraySize(0x40);
    if (count < 4 || blocks * 4 < count)
        return {};
    auto hull = std::make_shared<ConvexHull>();
    const HkObjectView points = shape.ArrayData(0x40);
    for (int32_t i = 0; i < count; ++i) {
        const HkObjectView block = points.At(uint32_t(i / 4) * 0x30);
        const uint32_t lane = uint32_t(i % 4) * 4;
        hull->vertices.push_back({ block.F32(lane), block.F32(0x10 + lane), block.F32(0x20 + lane), 0.0f });
    }
    const HkObjectView planes = shape.ArrayData(0x50);
    for (int32_t i = 0; i < shape.ArraySize(0x50); ++i) {
        const HkObjectView plane = planes.At(uint32_t(i) * 0x10);
        hull->planes.push_back({ plane.F32(0), plane.F32(4), plane.F32(8), plane.F32(0xC) });
    }
    if (!hull->Finish())
        return {};
    return Shape::MakeConvexHull(std::move(hull));
}

// Converts an hkpShape tree. Spheres, boxes, capsules and the transform
// wrappers map directly, as do cylinders and convex hulls (the hull's AABB
// box when its corners cannot be read), list shapes the box around their children, MOPP trees over simple /
// storage meshes keep their triangles. NOTE: compressed meshes, non-storage
// extended meshes and other compound shapes have no PC counterpart and
// collide with nothing.
Shape BuildShape(const HkObjectView& shape, int depth = 0)
{
    if (!shape.Valid() || depth > 8)
        return {};
    const char* cls = shape.ClassName();
    if (!std::strcmp(cls, "hkpSphereShape"))
        return Shape::MakeSphere(shape.F32(0x10));
    if (!std::strcmp(cls, "hkpBoxShape")) {
        // The convex radius (+0x10) lies around the half extents.
        const ape::Vec3 half = ReadVec3(shape, 0x20);
        const float radius = shape.F32(0x10);
        return Shape::MakeBox({ half.x + radius, half.y + radius, half.z + radius, 0.0f });
    }
    if (!std::strcmp(cls, "hkpCapsuleShape"))
        return Shape::MakeCapsule(ReadVec3(shape, 0x20), ReadVec3(shape, 0x30), shape.F32(0x10));
    if (!std::strcmp(cls, "hkpCylinderShape"))
        return Shape::MakeCylinder(ReadVec3(shape, 0x20), ReadVec3(shape, 0x30), shape.F32(0x14));
    if (!std::strcmp(cls, "hkpConvexTranslateShape")) {
        ape::Matrix34 frame = IdentityFrame();
        frame.translation = ReadVec3(shape, 0x20);
        return Placed(BuildShape(shape.Pointer(0x18), depth + 1), frame);
    }
    if (!std::strcmp(cls, "hkpConvexTransformShape"))
        return Placed(BuildShape(shape.Pointer(0x18), depth + 1), ReadTransform(shape, 0x20));
    if (!std::strcmp(cls, "hkpTransformShape"))
        return Placed(BuildShape(shape.Pointer(0x14), depth + 1), ReadTransform(shape, 0x30));
    if (!std::strcmp(cls, "hkpConvexVerticesShape")) {
        if (Shape hull = ConvexVerticesShape(shape); hull.kind != ShapeKind::None)
            return hull;
        const ape::Vec3 half = ReadVec3(shape, 0x20);
        const ape::Vec3 centre = ReadVec3(shape, 0x30);
        return BoxOver({ { centre.x - half.x, centre.y - half.y, centre.z - half.z, 0.0f },
                         { centre.x + half.x, centre.y + half.y, centre.z + half.z, 0.0f } });
    }
    if (!std::strcmp(cls, "hkpMoppBvTreeShape"))
        return BuildShape(MoppChild(shape), depth + 1);
    if (!std::strcmp(cls, "hkpSimpleMeshShape"))
        return MeshShape(BuildSimpleMesh(shape));
    if (!std::strcmp(cls, "hkpStorageExtendedMeshShape"))
        return MeshShape(BuildStorageMesh(shape));
    if (!std::strcmp(cls, "hkpListShape")) {
        // m_childInfo +0x18: 16-byte entries, the child shape first.
        const HkObjectView children = shape.ArrayData(0x18);
        const int32_t count = shape.ArraySize(0x18);
        bool any = false;
        ape::Aabb total{};
        for (int32_t i = 0; i < count; ++i) {
            const Shape child = BuildShape(children.At(uint32_t(i) * 0x10).Pointer(0), depth + 1);
            if (child.kind == ShapeKind::None)
                continue;
            if (child.kind == ShapeKind::Mesh && count == 1)
                return child;
            const ape::Aabb box = child.LocalBounds();
            if (!any) {
                total = box;
                any = true;
                continue;
            }
            total.min = { std::min(total.min.x, box.min.x), std::min(total.min.y, box.min.y),
                          std::min(total.min.z, box.min.z), 0.0f };
            total.max = { std::max(total.max.x, box.max.x), std::max(total.max.y, box.max.y),
                          std::max(total.max.z, box.max.z), 0.0f };
        }
        return any ? BoxOver(total) : Shape{};
    }
    return {};
}

MotionType ToMotionType(uint8_t havokType)
{
    switch (havokType) {
    case 4: return MotionType::Keyframed;
    case 5: return MotionType::Fixed;
    default: return MotionType::Dynamic;
    }
}

// hkUFloat8 velocity limits: an 8-bit index into Havok's exponential table.
float DecodeUFloat8(uint8_t value)
{
    return hk::UFloat8::tableValue(value);
}

Body* BuildBody(const HkObjectView& rb)
{
    BodyInfo info;
    info.shape = BuildShape(rb.Pointer(0x10));
    info.transform = ReadTransform(rb, 0xF0);
    info.motionType = ToMotionType(rb.U8(0xE8));
    const float inverseMass = rb.F32(0x1AC);
    info.mass = inverseMass > 0.0f ? 1.0f / inverseMass : 1.0f;
    info.friction = rb.F32(0x8C);
    info.restitution = rb.F32(0x90);
    info.linearDamping = ReadHalf(rb, 0x194);
    info.angularDamping = ReadHalf(rb, 0x196);
    info.filterInfo = rb.U32(0x2C);
    info.qualityType = rb.U8(0x2A);

    Body* body = new Body(info);
    body->SetName(rb.String(0x78));
    body->field_A6 = rb.U16(0xA6);
    if (const uint8_t limit = rb.U8(0x19A))
        body->SetMaxLinearVelocity(DecodeUFloat8(limit));
    if (const uint8_t limit = rb.U8(0x19B))
        body->SetMaxAngularVelocity(DecodeUFloat8(limit));
    const HkObjectView properties = rb.ArrayData(0x7C);
    const int32_t count = rb.ArraySize(0x7C);
    for (int32_t i = 0; i < count; ++i) {
        const HkObjectView property = properties.At(uint32_t(i) * 0x10);
        const uint64_t value = uint64_t(property.U32(8)) << 32 | property.U32(12);
        body->SetProperty(property.U32(0), value);
    }
    return body;
}

} // namespace

// hkUFloat8 decoding for other modules (contact restitution overrides).
float FromUFloat8(uint8_t value)
{
    return hk::UFloat8::tableValue(value);
}

PhysicsData::~PhysicsData()
{
    for (PhysicsSystem& system : systems)
        for (Body* body : system.bodies)
            body->RemoveReference();
}

// @func 0x009DEE58 hkpPhysicsData::findRigidBodyByName
Body* PhysicsData::FindRigidBodyByName(const char* name) const
{
    const auto sameIgnoringCase = [](const char* a, const char* b) {
        for (; *a && *b; ++a, ++b) {
            if (std::tolower(static_cast<unsigned char>(*a)) != std::tolower(static_cast<unsigned char>(*b)))
                return false;
        }
        return *a == *b;
    };
    for (const PhysicsSystem& system : systems) {
        for (Body* body : system.bodies) {
            const char* bodyName = body->Name();
            if (bodyName && *bodyName && sameIgnoringCase(bodyName, name))
                return body;
        }
    }
    return nullptr;
}

std::unique_ptr<PhysicsData> BuildPhysicsData(void* resource)
{
    const HkObjectView source = anim::HkResourceFindObject(resource, "hkpPhysicsData");
    if (!source.Valid())
        return nullptr;
    auto data = std::make_unique<PhysicsData>();
    const HkObjectView cinfo = source.Pointer(0x08);
    if (cinfo.Valid()) {
        data->hasWorldInfo = true;
        data->gravity = ReadVec3(cinfo, 0x10);
        data->worldBox = { ReadVec3(cinfo, 0x30), ReadVec3(cinfo, 0x40) };
    }
    const HkObjectView systems = source.ArrayData(0x0C);
    const int32_t systemCount = source.ArraySize(0x0C);
    for (int32_t s = 0; s < systemCount; ++s) {
        const HkObjectView system = systems.At(uint32_t(s) * 4).Pointer(0);
        if (!system.Valid())
            continue;
        PhysicsSystem out;
        if (const char* name = system.String(0x38))
            out.name = name;
        const HkObjectView bodies = system.ArrayData(0x08);
        const int32_t bodyCount = system.ArraySize(0x08);
        for (int32_t b = 0; b < bodyCount; ++b) {
            const HkObjectView rb = bodies.At(uint32_t(b) * 4).Pointer(0);
            if (rb.Valid()) {
                out.bodies.push_back(BuildBody(rb));
                out.havokMotionTypes.push_back(rb.U8(0xE8));
            }
        }
        data->systems.push_back(std::move(out));
    }
    return data;
}

namespace {
// Silences the Havok messages the game's data is known to trigger.
// NOTE: what the messages say is not known.
// @func 0x00342E00 DisableHavokWarnings
void DisableHavokWarnings()
{
    static constexpr uint32_t kDisabledIds[] = {
        0x38F1276D, 0x34DF5494, 0x2FF8C16F, 0x6CEE9071, 0xF03421DE, 0x23CD067C, 0x5FE59C18, 0x41278654,
        0xF02E32E0, 0xF02E32E1, 0xF02E32E2, 0xF02132D3, 0x54479D9C, 0x63280484, 0xF02184ED,
    };
    hk::DefaultError* error = hk::BaseSystem::error();
    if (!error)
        return;
    for (uint32_t id : kDisabledIds)
        error->setEnabled(int(id), false);
}
} // namespace

// The console clears its five hkArrays and takes the default gravity from
// 0x01164B40.
// @func 0x003430F8 ResourceManager::ResourceManager
ResourceManager::ResourceManager(bool createWorld)
{
    DisableHavokWarnings();
    if (createWorld)
        CreateWorld();
}

// NOTE: the console builds an hkpWorld from a fresh hkpWorldCinfo (gravity
// +0x50, broad-phase border "fix entity", a tuned collision tolerance), a
// 0x3B0-byte group filter and a fixed ground body; the PC level world is the
// shared physics::World, so only the gravity applies. The console's world gets its
// collision agents here; the port fills the shared Havok-compatible dispatcher.
// @func 0x00342A30 ResourceManager::CreateWorld
void ResourceManager::CreateWorld()
{
    hk::getDefaultCollisionDispatcher();
    // The hkpWorld constructor sets up the triangle welding table from the cinfo's snap
    // angles (left at Havok's defaults by the game).
    hk::WeldingUtility::initWeldingTable(hk::WeldingUtility::kDefaultEdgeSnapAngle,
                                         hk::WeldingUtility::kDefaultTriangleSnapAngle);
    m_world = &EnsureWorld();
    m_world->SetGravity(m_gravity.y);
    // A cube of Havok.Default.WorldSize; a level's own data has the box it needs.
    const float half = 0.5f * g_havokDefaultWorldSize.Get();
    m_world->SetBroadPhaseBox({ { -half, -half, -half, 0.0f }, { half, half, half, 0.0f } });
    if (hk::JobQueue* queue = sly::GetHavokJobQueue())
        havok::WorldRegisterWithJobQueue(*m_world, *queue);
}

// @func 0x00344398 ResourceManager::~ResourceManager
// @func 0x003448C0 ResourceManager::~ResourceManager (deleting)
ResourceManager::~ResourceManager()
{
    g_loadedBytes = 0;
    g_edgeDataBytes = 0;
    for (const std::unique_ptr<PhysicsData>& data : m_data)
        for (const PhysicsSystem& system : data->systems)
            for (Body* body : system.bodies)
                if (body->GetWorld())
                    body->GetWorld()->Remove(body);
    for (WorldObject* object : m_levelObjects) {
        if (object->GetWorld())
            object->GetWorld()->Remove(object);
        object->RemoveReference();
    }
    m_levelObjects.clear();
    m_data.clear();
    for (void* resource : m_resources)
        anim::HkDeleteResource(resource);
    m_resources.clear();
    if (g_levelManager == this)
        g_levelManager = nullptr;
}

void ResourceManager::AddSystems(const PhysicsData& data)
{
    for (const PhysicsSystem& system : data.systems) {
        havok::WorldAddPhysicsSystem(*m_world, system);
        for (Body* body : system.bodies) {
            // The game finds template bodies by name among the systems.
            m_world->RegisterNamedBody(body);
            ExtractEdgeData(body);
        }
    }
}

namespace {

constexpr uint32_t kProp_EdgeGrab = 0x89EEC189u;   // ability "EdgeGrab": the body's edges can be grabbed
constexpr float kDegreesToRadians = 0.0174532924f;
constexpr uint32_t kNoFace = 0xFFFFFFFFu;

struct FaceEdges {
    uint32_t key;
    uint32_t mask;          // bit i: edge i (corner i to corner i+1) can be grabbed
    uint32_t adjacent[3];   // key of the face across each edge, kNoFace for open edges
};

ape::Vec3 Midpoint(const ape::Vec3& a, const ape::Vec3& b)
{
    return { (a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f, 0.0f };
}

// Y of the unit face normal.
float FaceNormalY(const TriangleMesh& mesh, size_t index)
{
    ape::Vec3 a, b, c;
    mesh.Corners(index, a, b, c);
    const ape::Vec3 e1{ b.x - a.x, b.y - a.y, b.z - a.z, 0.0f }, e2{ c.x - b.x, c.y - b.y, c.z - b.z, 0.0f };
    const ape::Vec3 n{ e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x, 0.0f };
    const float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    return len > 0.0f ? n.y / len : 0.0f;
}

} // namespace

// Finds the grabbable edges of a level mesh body while it loads (with the
// "Process In Game" / "Validate Loaded" edge-grab switches on, for bodies
// with the EdgeGrab ability or for all with ProcessAll). A face counts as
// walkable when its normal is within YSlopeMax of up; an edge can be
// grabbed where a walkable face ends (an open edge) or meets a face that is
// not walkable (or vice versa). Faces are joined across edges whose
// midpoints lie within MidptDistSqMax (squared distance). The faces with
// grabbable edges, sorted by key, become the body's EdgeData. NOTE: the
// console also computes cos(FaceAngleMin) here but never uses it.
// @func 0x00343250 ResourceManager::ExtractEdgeData
void ResourceManager::ExtractEdgeData(Body* body)
{
    if (!g_entityCharacterEdgeGrabProcessInGame.Get() && !g_entityCharacterEdgeGrabValidateLoaded.Get())
        return;
    const Shape& shape = body->GetShape();
    if (shape.kind != ShapeKind::Mesh || !shape.mesh)
        return;
    if (!g_entityCharacterEdgeGrabProcessAll.Get() && !body->GetProperty(kProp_EdgeGrab))
        return;
    const TriangleMesh& mesh = *shape.mesh;
    const float walkableY = std::cos(g_entityCharacterEdgeGrabYSlopeMax.Get() * kDegreesToRadians);
    const float joinDistSq = g_entityCharacterEdgeGrabMidptDistSqMax.Get();

    std::vector<FaceEdges> found;
    uint32_t totalEdges = 0;
    for (size_t face = 0; face < mesh.triangles.size(); ++face) {
        ape::Vec3 corner[3];
        mesh.Corners(face, corner[0], corner[1], corner[2]);
        const bool walkable = FaceNormalY(mesh, face) >= walkableY;
        ape::Vec3 mid[3];
        for (int e = 0; e < 3; ++e)
            mid[e] = Midpoint(corner[e], corner[(e + 1) % 3]);

        FaceEdges edges{ mesh.triangles[face].key, 0, { kNoFace, kNoFace, kNoFace } };
        int adjacentIndex[3] = { -1, -1, -1 };
        std::vector<size_t> near;
        const float reach = std::sqrt(joinDistSq);
        const auto [lowX, highX] = std::minmax({ corner[0].x, corner[1].x, corner[2].x });
        const auto [lowY, highY] = std::minmax({ corner[0].y, corner[1].y, corner[2].y });
        const auto [lowZ, highZ] = std::minmax({ corner[0].z, corner[1].z, corner[2].z });
        mesh.ForEachNear({ { lowX - reach, lowY - reach, lowZ - reach, 0.0f },
                           { highX + reach, highY + reach, highZ + reach, 0.0f } },
                         [&](size_t other) {
                             if (other != face)
                                 near.push_back(other);
                             return true;
                         });
        std::sort(near.begin(), near.end());
        for (const size_t other : near) {
            ape::Vec3 oc[3];
            mesh.Corners(other, oc[0], oc[1], oc[2]);
            for (int e = 0; e < 3; ++e) {
                if (edges.adjacent[e] != kNoFace)
                    continue;
                for (int j = 0; j < 3; ++j) {
                    const ape::Vec3 m = Midpoint(oc[j], oc[(j + 1) % 3]);
                    const float dx = m.x - mid[e].x, dy = m.y - mid[e].y, dz = m.z - mid[e].z;
                    if (dx * dx + dy * dy + dz * dz <= joinDistSq) {
                        edges.adjacent[e] = mesh.triangles[other].key;
                        adjacentIndex[e] = int(other);
                        break;
                    }
                }
            }
        }
        for (int e = 0; e < 3; ++e) {
            const bool grabbable =
                adjacentIndex[e] < 0 ? walkable : walkable != (FaceNormalY(mesh, size_t(adjacentIndex[e])) >= walkableY);
            if (grabbable) {
                edges.mask |= 1u << e;
                ++totalEdges;
            }
        }
        if (edges.mask)
            found.push_back(edges);
    }
    if (found.empty())
        return;
    std::sort(found.begin(), found.end(), [](const FaceEdges& a, const FaceEdges& b) { return a.key < b.key; });

    auto data = std::make_unique<EdgeData>();
    data->body = body;
    data->totalEdges = uint16_t(totalEdges);
    data->faces.reserve(found.size());
    for (const FaceEdges& edges : found) {
        EdgeFace face;
        face.key = uint16_t((edges.key << 3) | edges.mask);
        for (int e = 0; e < 3; ++e)
            face.adjacent[e] = uint16_t(edges.adjacent[e]);
        data->faces.push_back(face);
    }
    body->SetProperty(kProp_EdgeData, uint64_t(reinterpret_cast<uintptr_t>(data.get())));
    AddEdgeData(std::move(data));
}

// @func 0x00343CF4 ResourceManager::AddResource
bool ResourceManager::AddResource(const char* name, void* resource, uint32_t memSize, bool newWorld)
{
    (void)name;
    if (!resource)
        return false;
    std::unique_ptr<PhysicsData> data = BuildPhysicsData(resource);
    if (!data || !data->hasWorldInfo)
        return false;
    if (newWorld || !m_world) {
        // A world made from the data's own construction info; its systems go in below.
        // NOTE: contact points saved along with a system are not restored: the first step finds them again.
        // @func 0x009DF1A8 hkpPhysicsData::createWorld
        m_gravity = data->gravity;
        CreateWorld();
        const ape::Aabb& box = data->worldBox;
        if (box.max.x > box.min.x && box.max.y > box.min.y && box.max.z > box.min.z)
            m_world->SetBroadPhaseBox(box);
    }
    AddSystems(*data);
    m_data.push_back(std::move(data));
    m_resources.push_back(resource);
    g_loadedBytes += memSize;
    return true;
}

namespace {

constexpr uint32_t kProp_CollisionLayer = 0x81D42737u;
constexpr uint32_t kProp_OwnerType = 0xA734004Du;
constexpr uint32_t kProp_OwnerPtr = 0x91C7CF5Bu;
constexpr uint32_t kProp_ColFlags = 0x08A94D07u;
constexpr uint32_t kProp_001E8860 = 0x001E8860u;   // NOTE: name unknown
constexpr uint32_t kProp_000130CF = 0x000130CFu;   // NOTE: name unknown
constexpr uint32_t kProp_0022034D = 0x0022034Du;   // NOTE: name unknown

constexpr uint32_t kTriggerLayer = 26;
constexpr uint32_t kDefaultLayer = 1;

// Havok motion types the level set-up looks at.
constexpr uint8_t kHavokBoxInertia = 3;
constexpr uint8_t kHavokFixed = 5;

bool StartsWith(const char* name, const char* prefix)
{
    return name && ape::StrNCaseCompare(name, prefix, std::strlen(prefix)) == 0;
}

} // namespace

// @func 0x00344910 ResourceManager::ReplaceWithPhantom
Phantom* ResourceManager::ReplaceWithPhantom(Body* body, uint32_t layer, bool aabbPhantom)
{
    body->AddReference();
    if (body->GetWorld() == m_world)
        m_world->Remove(body);

    Phantom* phantom = aabbPhantom ? new Phantom(body->GetShape().WorldBounds(body->Transform()))
                                   : new Phantom(body->GetShape(), body->Transform());
    phantom->SetFilterInfo(layer);
    // The owner, collision flag and layer properties the game reads from
    // trigger volumes; the layer property defaults to the phantom's layer.
    for (uint32_t key : { kProp_OwnerType, kProp_OwnerPtr, kProp_ColFlags, kProp_001E8860, kProp_000130CF,
                          kProp_0022034D }) {
        if (body->HasProperty(key) && !phantom->HasProperty(key))
            phantom->SetProperty(key, body->GetProperty(key));
    }
    if (!phantom->HasProperty(kProp_CollisionLayer))
        phantom->SetProperty(kProp_CollisionLayer, body->GetProperty(kProp_CollisionLayer, layer));
    phantom->SetName(body->Name());
    body->RemoveReference();

    m_world->Add(phantom);
    m_levelObjects.push_back(phantom);
    return phantom;
}

// NOTE: the console also installs the game's collision filter (a 0x110-byte
// filter made by 0x00341E24, kept at +0x60); the PC world has its own layer
// table. The border takes bodies that leave the world's box out of it.
// @func 0x003451C0 ResourceManager::SetUpLevel
void ResourceManager::SetUpLevel(const ape::Vec3& gravity)
{
    if (!m_world)
        return;
    m_gravity.x = gravity.x;
    m_gravity.y = gravity.y;
    m_gravity.z = gravity.z;

    // The game's collision layer table (the hkpGroupFilter installed on the world).
    {
        std::unique_ptr<hk::GroupFilter> filter(hk::createGameGroupFilter());
        for (uint32_t a = 0; a < 32; ++a)
            for (uint32_t b = a; b < 32; ++b)
                m_world->EnableLayerPair(a, b, filter->isCollisionEnabled(a, b));
    }

    if (hk::BroadPhaseBorder* const border = hk::createGameBroadPhaseBorder(m_world)) {
        m_border.set(border);
        border->removeReference();   // the slot has its own
    }

    // Trigger volumes become phantoms, other bodies get their layer.
    for (const std::unique_ptr<PhysicsData>& data : m_data) {
        for (const PhysicsSystem& system : data->systems) {
            for (size_t i = 0; i < system.bodies.size(); ++i) {
                Body* body = system.bodies[i];
                if (!StartsWith(body->Name(), "Trigger")) {
                    body->SetFilterInfo(uint32_t(body->GetProperty(kProp_CollisionLayer, kDefaultLayer)));
                    continue;
                }
                const uint8_t motion = i < system.havokMotionTypes.size() ? system.havokMotionTypes[i] : 0;
                bool aabb = false;
                if (motion == kHavokBoxInertia) {
                    // An unrotated box is covered exactly by its bounds.
                    aabb = ape::Matrix34RotationEqual(0.01f, body->Transform(), IdentityFrame());
                } else if (motion == kHavokFixed) {
                    aabb = !body->HasProperty(kProp_0022034D) && !body->HasProperty(kProp_000130CF);
                }
                ReplaceWithPhantom(body, kTriggerLayer, aabb);
            }
        }
    }

    // Static collision templates leave the world; they are found by name.
    std::vector<std::pair<uint32_t, Body*>> templates;
    for (const std::unique_ptr<PhysicsData>& data : m_data) {
        for (const PhysicsSystem& system : data->systems) {
            for (Body* body : system.bodies) {
                if (!StartsWith(body->Name(), "COLSTATIC_"))
                    continue;
                if (body->GetWorld() == m_world)
                    m_world->Remove(body);
                templates.emplace_back(ape::HashNameNoCase(body->Name()), body);
            }
        }
    }

    // One copy of the template per visible "STATIC_<name>" geometry instance.
    ape::ApeTListAllocator<ape::world::ApeGeomInstance>::GetAllocator().ForEach([&](ape::world::ApeGeomInstance* instance) {
        if (!instance->IsVisible() || !instance->GetDef())
            return;
        const char* defName = instance->GetDef()->GetName();
        if (!StartsWith(defName, "STATIC_"))
            return;
        char colName[128];
        std::snprintf(colName, sizeof colName, "COLSTATIC_%s", defName + 7);
        const uint32_t hash = ape::HashNameNoCase(colName);
        auto it = std::find_if(templates.begin(), templates.end(),
                               [hash](const auto& entry) { return entry.first == hash; });
        if (it == templates.end())
            return;
        Body* copy = new Body(it->second->Info());
        copy->SetName(it->second->Name());
        for (const auto& property : it->second->Properties())
            copy->SetProperty(property.first, property.second);
        ape::Matrix34 frame = instance->GetLocal();
        frame.xAxis.pad = frame.yAxis.pad = frame.zAxis.pad = frame.translation.pad = 0.0f;
        copy->SetTransform(frame);
        copy->SetFilterInfo(kDefaultLayer);
        m_world->Add(copy);
        m_levelObjects.push_back(copy);
    });
}

void ResourceManager::AddEdgeData(std::unique_ptr<EdgeData> data)
{
    g_edgeDataBytes += uint32_t(8 + data->faces.size() * sizeof(EdgeFace));
    m_edgeData.push_back(std::move(data));
}

// @func 0x00346AF8 ResourceManager::BodyCount
int ResourceManager::BodyCount() const
{
    int count = 0;
    for (const std::unique_ptr<PhysicsData>& data : m_data)
        for (const PhysicsSystem& system : data->systems)
            count += int(system.bodies.size());
    return count;
}

// @func 0x00346B84 ResourceManager::PhantomCount
int ResourceManager::PhantomCount() const
{
    return m_world ? int(m_world->Phantoms().size()) : 0;
}

uint32_t ResourceManager::EdgeDataBytes() { return g_edgeDataBytes; }

// @func 0x0034418C ResourceManager::LoadFile
bool ResourceManager::LoadFile(const char* path, bool newWorld)
{
    ape::file::File* file = ape::file::OpenFile(path, "rb");
    if (!file)
        return false;
    const uint32_t size = uint32_t(file->GetSize());
    void* resource = nullptr;
    {
        anim::FileStreamReader stream(file, false);
        resource = anim::HkLoadResource(&stream);
    }
    file->Close();
    if (!resource)
        return false;
    if (AddResource(path, resource, size, newWorld))
        return true;
    anim::HkDeleteResource(resource);
    return false;
}

uint32_t ResourceManager::LoadedBytes() { return g_loadedBytes; }

ResourceManager* LevelResourceManager() { return g_levelManager; }
void SetLevelResourceManager(ResourceManager* manager) { g_levelManager = manager; }

} // namespace physics
} // namespace sly
