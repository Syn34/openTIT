// openTIT - the level's physics resource manager.
//
// On the console the animation streaming module owns a 0x70-byte manager
// (vtable 0x00B1F328, kept in 0x00F64C98) that loads the level's Havok
// physics packfiles ('HVKF' chunks or stand-alone files), keeps each
// hkpPhysicsData and adds its physics systems to the level's hkpWorld; the
// game then finds template bodies by name among those systems
// (World::FindNamedBody). The PC manager loads the same packfiles through
// HkLoadResource and converts their objects into the port's: bodies with
// their shapes, constraints, actions and phantoms (PhysicsPackfile.h).
#pragma once

#include "middleware/havok/hkBroadPhaseBorder.h"
#include "middleware/havok/hkWorldCinfo.h"
#include "sly/physics/PhysicsWorld.h"
#include "ape/math/ApeBounds.h"
#include "ape/math/ApeMath.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sly {
namespace physics {

class Constraint;

// One hkpPhysicsSystem: its rigid bodies (the system holds a
// reference on them, its constraints and phantoms).
struct PhysicsSystem {
    PhysicsSystem() = default;
    PhysicsSystem(PhysicsSystem&&) noexcept = default;
    PhysicsSystem& operator=(PhysicsSystem&&) noexcept = default;

    std::string name;
    bool isActive = true;   // its bodies are awake when they enter a world
    std::vector<Body*> bodies;
    std::vector<Constraint*> constraints;
    std::vector<Phantom*> phantoms;
    // What acts on the bodies every step; the world takes them over when the system enters it.
    mutable std::vector<std::unique_ptr<Action>> actions;
    // The Havok motion type of each body (hkpMotion::m_type, +0xE8 of the
    // rigid body); the port's MotionType folds the inertia kinds into
    // Dynamic, the level set-up still tells them apart.
    std::vector<uint8_t> havokMotionTypes;
};

// One hkpPhysicsData: the world construction values and its systems.
struct PhysicsData {
    bool hasWorldInfo = false;
    ape::Vec3 gravity{ 0.0f, -9.81f, 0.0f, 0.0f };   // hkpWorldCinfo::m_gravity
    ape::Aabb worldBox{};                             // hkpWorldCinfo::m_broadPhaseWorldAabb
    hk::WorldCinfo worldInfo;                         // the whole description
    std::vector<PhysicsSystem> systems;
    PhysicsData() = default;
    PhysicsData(const PhysicsData&) = delete;
    PhysicsData& operator=(const PhysicsData&) = delete;
    ~PhysicsData();

    // The first body (system by system) whose name matches, ignoring case; null
    // when none does (hkpPhysicsData::findRigidBodyByName).
    Body* FindRigidBodyByName(const char* name) const;
};

// Builds the physics data held by a loaded Havok resource (the root
// container's hkpPhysicsData); null when it holds none. `name` and `size` (in
// bytes) are the file's: what is wrong with it goes to the log.
std::unique_ptr<PhysicsData> BuildPhysicsData(void* resource, const char* name = nullptr, uint32_t size = 0);

// Edge-grab data of one level body ('GBED' chunk): its faces with, per
// face, which of the three edges can be grabbed and the neighbouring face
// across each edge. The body's 0xC2928F03 property points at it.
struct EdgeFace {
    uint16_t key = 0;            // face key << 3, bits 0-2: edge i is a valid grab edge
    uint16_t adjacent[3] = {};   // key of the face across each edge
    uint16_t FaceKey() const { return key >> 3; }
    bool ValidEdge(int edge) const { return (key >> edge) & 1; }
};

struct EdgeData {
    Body* body = nullptr;
    uint16_t totalEdges = 0;
    std::vector<EdgeFace> faces;
};

constexpr uint32_t kProp_EdgeData = 0xC2928F03u;      // pointer to the body's EdgeData
constexpr uint32_t kProp_EdgeValidate = 0x8CFD3EFDu;  // set to 1: the edges still need validating

class ResourceManager {
public:
    // Clears the lists and takes the default gravity; `createWorld` makes
    // the level world straight away (0x003430F8).
    explicit ResourceManager(bool createWorld);
    // Drops every physics data and resource and leaves the world (0x00344398).
    virtual ~ResourceManager();

    // Makes the level world with the manager's gravity (0x00342A30).
    void CreateWorld();
    // Takes a loaded resource: finds its physics data and adds the systems
    // to the world (or, with `newWorld` or no world yet, makes a world from
    // the data's construction info first). `memSize` is added to the
    // physics memory total. False when the resource holds no physics data
    // (0x00343CF4).
    bool AddResource(const char* name, void* resource, uint32_t memSize, bool newWorld);
    // Loads a stand-alone packfile and adds it (0x0034418C).
    bool LoadFile(const char* path, bool newWorld);

    // Level set-up once every physics packfile is in (0x003451C0): takes the
    // level's gravity; bodies named "Trigger..." become phantoms on layer
    // 26, every other body gets the layer of its "CollisionLayer" property
    // (1 without one); "COLSTATIC_<name>" template bodies leave the world
    // and a copy of one is placed at every visible static geometry instance
    // whose definition is named "STATIC_<name>".
    void SetUpLevel(const ape::Vec3& gravity);
    // Replaces `body` by a phantom on collision layer `layer` with its name
    // and its owner / collision properties: an AABB phantom over the body's
    // bounds with `aabbPhantom`, else a shape phantom with its shape and
    // transform. The body leaves the world (0x00344910).
    Phantom* ReplaceWithPhantom(Body* body, uint32_t layer, bool aabbPhantom);

    // Builds the edge-grab data of a mesh body as it loads (0x00343250).
    void ExtractEdgeData(Body* body);
    // Keeps edge-grab data loaded for the level (list +0x2C on the console).
    void AddEdgeData(std::unique_ptr<EdgeData> data);
    // Bytes of edge-grab data loaded this level (0x00F64C88).
    static uint32_t EdgeDataBytes();

    // Rigid bodies of all loaded physics systems (0x00346AF8).
    int BodyCount() const;
    // Phantoms in the physics world, 0 without a world (0x00346B84).
    int PhantomCount() const;

    World* GetWorld() const { return m_world; }
    const std::vector<std::unique_ptr<PhysicsData>>& Data() const { return m_data; }
    PhysicsData* LastData() const { return m_data.empty() ? nullptr : m_data.back().get(); }
    // Bytes of physics packfiles loaded this level (0x00F64C84).
    static uint32_t LoadedBytes();

private:
    void AddSystems(const PhysicsData& data);
    void CreateWorld(const hk::WorldCinfo& info);

    World* m_world = nullptr;                              // +0x04
    std::vector<void*> m_resources;                        // +0x08
    std::vector<std::unique_ptr<PhysicsData>> m_data;      // +0x14
    std::vector<std::unique_ptr<EdgeData>> m_edgeData;     // +0x2C
    ape::Vec3 m_gravity{ 0.0f, -9.81f, 0.0f, 0.0f };       // +0x50
    // Phantoms and placed static bodies made by SetUpLevel (the console
    // hands them to the world and keeps no list).
    std::vector<WorldObject*> m_levelObjects;
    std::vector<Action*> m_actions;   // of the systems, owned by the world
    hk::BroadPhaseBorderSlot m_border;   // hkpWorld's on the console
};

// The level's manager (0x00F64C98); null outside a level.
ResourceManager* LevelResourceManager();
void SetLevelResourceManager(ResourceManager* manager);

// Decodes an hkUFloat8 (8-bit index into Havok's exponential table).
float FromUFloat8(uint8_t value);

} // namespace physics
} // namespace sly
