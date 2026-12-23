// openTIT - the level's physics resource manager (see PhysicsResources.h).
//
// What the packfiles hold is read in PhysicsPackfile.cpp.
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
#include "middleware/havok/hkPackfileCheck.h"
#include "platform/Platform.h"
#include "sly/physics/PhysicsConstraints.h"
#include "sly/physics/PhysicsPackfile.h"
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

namespace {

ResourceManager* g_levelManager = nullptr;   // 0x00F64C98
uint32_t g_loadedBytes = 0;                  // 0x00F64C84
uint32_t g_edgeDataBytes = 0;                // 0x00F64C88

} // namespace

// hkUFloat8 decoding for other modules (contact restitution overrides).
float FromUFloat8(uint8_t value)
{
    return hk::UFloat8::tableValue(value);
}

PhysicsData::~PhysicsData()
{
    for (PhysicsSystem& system : systems) {
        for (Constraint* constraint : system.constraints)
            constraint->RemoveReference();
        for (Phantom* phantom : system.phantoms)
            phantom->RemoveReference();
        for (Body* body : system.bodies)
            body->RemoveReference();
    }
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

std::unique_ptr<PhysicsData> BuildPhysicsData(void* resource, const char* name, uint32_t size)
{
    return PackfileReader(name, size).ReadData(anim::HkResourceFindObject(resource, "hkpPhysicsData"));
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
void ResourceManager::CreateWorld() { CreateWorld(hk::WorldCinfo()); }

void ResourceManager::CreateWorld(const hk::WorldCinfo& info)
{
    hk::getDefaultCollisionDispatcher();
    // The hkpWorld constructor sets up the triangle welding table from the cinfo's snap
    // angles (left at Havok's defaults by the game).
    hk::WeldingUtility::initWeldingTable(hk::WeldingUtility::kDefaultEdgeSnapAngle,
                                         hk::WeldingUtility::kDefaultTriangleSnapAngle);
    m_world = &EnsureWorld(info);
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
    for (Action* action : m_actions)
        m_world->RemoveAction(action);
    for (const std::unique_ptr<PhysicsData>& data : m_data)
        for (const PhysicsSystem& system : data->systems) {
            for (Constraint* constraint : system.constraints)
                if (constraint->GetWorld())
                    constraint->GetWorld()->RemoveConstraint(constraint);
            for (Phantom* phantom : system.phantoms)
                if (phantom->GetWorld())
                    phantom->GetWorld()->Remove(phantom);
            for (Body* body : system.bodies)
                if (body->GetWorld())
                    body->GetWorld()->Remove(body);
        }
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
    // The world belongs to the level (what it holds lies on the level's Havok heap):
    // the next level gets a new one.
    m_border.set(nullptr);
    if (m_world && m_world == CurrentWorld())
        DestroyWorld();
    m_world = nullptr;
    if (g_levelManager == this)
        g_levelManager = nullptr;
}

void ResourceManager::AddSystems(const PhysicsData& data)
{
    for (const PhysicsSystem& system : data.systems) {
        for (const std::unique_ptr<Action>& action : system.actions)
            m_actions.push_back(action.get());
        havok::WorldAddPhysicsSystem(*m_world, system);
        for (Body* body : system.bodies) {
            // The game finds template bodies by name among the systems.
            m_world->RegisterNamedBody(body);
            ExtractEdgeData(body);
        }
    }
}

namespace {

constexpr uint32_t kProp_EdgeGrab = ape::NameHash("EdgeGrab");  // ability "EdgeGrab": the body's edges can be grabbed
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

// Y of the unit face normal, in the body's space when the mesh is a part placed at `offset`.
float FaceNormalY(const TriangleMesh& mesh, size_t index, const ape::Matrix34* offset)
{
    ape::Vec3 a, b, c;
    mesh.Corners(index, a, b, c);
    const ape::Vec3 e1{ b.x - a.x, b.y - a.y, b.z - a.z, 0.0f }, e2{ c.x - b.x, c.y - b.y, c.z - b.z, 0.0f };
    const ape::Vec3 n{ e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x, 0.0f };
    const float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    if (len <= 0.0f)
        return 0.0f;
    return (offset ? n.x * offset->xAxis.y + n.y * offset->yAxis.y + n.z * offset->zAxis.y : n.y) / len;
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
    if (!shape.HasMesh())
        return;
    if (!g_entityCharacterEdgeGrabProcessAll.Get() && !body->GetProperty(kProp_EdgeGrab))
        return;
    const float walkableY = std::cos(g_entityCharacterEdgeGrabYSlopeMax.Get() * kDegreesToRadians);
    const float joinDistSq = g_entityCharacterEdgeGrabMidptDistSqMax.Get();

    std::vector<FaceEdges> found;
    uint32_t totalEdges = 0;
    // The mesh, or every mesh among the parts of a compound (a part's triangles keep the shape keys
    // they have in the whole body, so the faces of all parts go into one list).
    const auto collect = [&](const TriangleMesh& mesh, const ape::Matrix34* offset) {
        for (size_t face = 0; face < mesh.triangles.size(); ++face) {
            ape::Vec3 corner[3];
            mesh.Corners(face, corner[0], corner[1], corner[2]);
            const bool walkable = FaceNormalY(mesh, face, offset) >= walkableY;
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
                    adjacentIndex[e] < 0 ? walkable : walkable != (FaceNormalY(mesh, size_t(adjacentIndex[e]), offset) >= walkableY);
                if (grabbable) {
                    edges.mask |= 1u << e;
                    ++totalEdges;
                }
            }
            if (edges.mask)
                found.push_back(edges);
        }
    };
    if (shape.kind == ShapeKind::Mesh) {
        collect(*shape.mesh, nullptr);
    } else {
        for (const Shape& part : shape.compound->parts)
            if (part.kind == ShapeKind::Mesh && part.mesh)
                collect(*part.mesh, part.hasOffset ? &part.offset : nullptr);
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
    if (!resource)
        return false;
    std::unique_ptr<PhysicsData> data = BuildPhysicsData(resource, name, memSize);
    if (!data || !data->hasWorldInfo) {
        plat::Log(plat::LogLevel::Error, "Physics data \"%s\": %s\n", name && *name ? name : "(unnamed)",
                  data ? "no world description, so nothing of it is used" : "no hkpPhysicsData in it");
        return false;
    }
    if (newWorld || !m_world) {
        // A world made from the data's own construction info; its systems go in below.
        // NOTE: contact points saved along with a system are not restored: the first step finds them again.
        // @func 0x009DF1A8 hkpPhysicsData::createWorld
        // The port's world is shared with other parts of the game; when one is there already it keeps its settings.
        m_gravity = data->gravity;
        CreateWorld(data->worldInfo);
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

constexpr uint32_t kProp_CollisionLayer = ape::NameHash("rbColFlags");
constexpr uint32_t kProp_OwnerType = ape::NameHash("OwnerType");
constexpr uint32_t kProp_OwnerPtr = ape::NameHash("OwnerPtr");
constexpr uint32_t kProp_ColFlags = ape::NameHash("ColFlags");
constexpr uint32_t kProp_001E8860 = ape::NameHash("aabb");
constexpr uint32_t kProp_000130CF = 0x000130CFu;   // NOTE: name unknown
constexpr uint32_t kProp_0022034D = 0x0022034Du;   // NOTE: name unknown

constexpr uint32_t kTriggerLayer = 26;
constexpr uint32_t kDefaultLayer = 1;

// Havok shape types the level set-up looks at (hkcdShapeType).
constexpr uint8_t kHavokShape_Box = 3;
constexpr uint8_t kHavokShape_ConvexVertices = 5;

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
        m_world->RefilterObjects();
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
                const uint8_t shape = i < system.havokShapeTypes.size() ? system.havokShapeTypes[i] : uint8_t(0xFF);
                bool aabb = false;
                if (shape == kHavokShape_Box) {
                    // An unrotated box is covered exactly by its bounds.
                    aabb = ape::Matrix34RotationEqual(0.01f, body->Transform(), IdentityFrame());
                } else if (shape == kHavokShape_ConvexVertices) {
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

namespace {

// A file that was read already, as a stream.
class BytesReader final : public anim::HkStreamReader {
public:
    explicit BytesReader(const std::vector<uint8_t>& bytes) : m_bytes(bytes) {}
    bool IsOk() const override { return m_position < m_bytes.size(); }
    int Read(void* buffer, int size) override
    {
        const size_t count = std::min(size_t(std::max(size, 0)), m_bytes.size() - m_position);
        std::memcpy(buffer, m_bytes.data() + m_position, count);
        m_position += count;
        return int(count);
    }
    int Skip(int size) override
    {
        const size_t count = std::min(size_t(std::max(size, 0)), m_bytes.size() - m_position);
        m_position += count;
        return int(count);
    }
    bool SeekTellSupported() const override { return false; }
    int Seek(int, int) override { return 1; }
    int Tell() const override { return int(m_position); }

private:
    const std::vector<uint8_t>& m_bytes;
    size_t m_position = 0;
};

} // namespace

// The file is looked over before anything follows its offsets.
// @func 0x0034418C ResourceManager::LoadFile
bool ResourceManager::LoadFile(const char* path, bool newWorld)
{
    ape::file::File* file = ape::file::OpenFile(path, "rb");
    if (!file) {
        plat::Log(plat::LogLevel::Error, "Physics data \"%s\": the file does not open\n", path);
        return false;
    }
    const uint32_t size = uint32_t(file->GetSize());
    std::vector<uint8_t> bytes(size);
    size_t numRead = 0;
    {
        anim::FileStreamReader stream(file, false);
        constexpr int kPiece = 0x10000;
        while (numRead < bytes.size()) {
            const int got = stream.Read(&bytes[numRead], int(std::min<size_t>(bytes.size() - numRead, kPiece)));
            if (got <= 0)
                break;
            numRead += size_t(got);
        }
    }
    file->Close();
    std::string fault = numRead < bytes.size() ? "the file ends too early" : hk::findPackfileFault(bytes.data(), numRead);
    if (!fault.empty()) {
        plat::Log(plat::LogLevel::Error, "Physics data \"%s\": %s\n", path, fault.c_str());
        return false;
    }
    BytesReader stream(bytes);
    void* const resource = anim::HkLoadResource(&stream);
    if (!resource) {
        plat::Log(plat::LogLevel::Error, "Physics data \"%s\": no packfile of the console's kind\n", path);
        return false;
    }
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
