// openTIT - Level navigation: nav graph loading, nav mesh queries and dynamic obstacles.
//
// The console uses the NavPower middleware (Babel Flux, "bfx") for AI path
// finding. Each level ships a baked graph "Levels/<level>/NavGraph.bfx_res"
// that is handed to NavPower; gameplay code then queries nearest nav mesh
// points and registers dynamic obstacles.
//
// NavPower is not part of this project. The game reaches it only through
// NavPowerInterface; the default implementation does nothing (no graph, no
// nav mesh hits), which is what the original does for a level without a
// nav graph.
#pragma once

#include "ape/math/ApeMath.h"

namespace ape::setting { class Setting; }

#include <cstddef>
#include <cstdint>

namespace sly {
namespace entity { class Entity; }
namespace levels {

// Opaque NavPower obstacle handle.
using NavObstacleHandle = void*;

// Description of a dynamic obstacle. NOTE: the console builds it from a
// transform and box extents (0x0067C024 decomposes the transform); the exact
// NavPower parameters were not recovered.
struct NavObstacleDesc {
    ape::Matrix34 transform;
    ape::Vec3 extents;
    const char* name = nullptr;   // debug name (the owner's name)
    uint32_t mask = 0xFFFF;       // blockage flags of the obstacle
};

struct NavJumpLink;

// A jump link to create (the NavPower link record 0x00010B18 fills in).
struct NavJumpLinkDesc {
    ape::Vec3 points[4]{};        // point link: start, end; strip link: start edge a -> b
                                  // (points 0, 1) and end edge (points 2, 3) as spline ends
    int count = 2;                // 2 = point link, 4 = strip link
    bool platform = false;        // platform link (link type 1)
    uint32_t users = 0;           // NavJumpLinkUsers bits
    float maxSnapDist = 0.0f;
    float useDist = 0.0f;         // may/must be used within this distance
    NavJumpLink* owner = nullptr; // handed back by path queries
};
// Who may use a link (matched against AIController::NavFilter).
enum NavJumpLinkUsers : uint32_t {
    kNavUser_Heavy = 1,
    kNavUser_Light = 2,
    kNavUser_Boss = 4,
    kNavUser_Player = 8,
    kNavUser_Compass = 16,
};

class NavPowerInterface {
public:
    virtual ~NavPowerInterface() = default;

    // Hands a loaded graph image to NavPower (0x00677C7C).
    virtual void AddNavGraph(const void* data, size_t size, const ape::Matrix34& transform)
    {
        (void)data; (void)size; (void)transform;
    }
    // Nearest nav mesh point to `position` (0x00630F94 query, 0x0062D25C
    // result, 0x0062E094/0x0062D08C release). False if there is none.
    virtual bool FindNearestPoint(const ape::Vec3& position, ape::Vec3* out)
    {
        (void)position; (void)out;
        return false;
    }
    // Obstacles (0x006382A8 create, 0x00637C3C compare, 0x00637894/0x00638360 destroy).
    virtual NavObstacleHandle CreateObstacle(const NavObstacleDesc& desc)
    {
        (void)desc;
        return nullptr;
    }
    virtual void DestroyObstacle(NavObstacleHandle handle) { (void)handle; }
    // Jump links: 0x0060F9E0 / 0x0060FE80 create a point or a strip link (the
    // returned handle is kept with 0x0062FF90), 0x0060EABC takes one down.
    virtual void* CreateJumpLink(const NavJumpLinkDesc& desc)
    {
        (void)desc;
        return nullptr;
    }
    virtual void ReleaseJumpLink(void* link) { (void)link; }
    // Takes the loaded graph image down again (0x0067738C).
    virtual void UnloadGraph(void* data) { (void)data; }
    // Brings the NavPower world up in a memory arena of `arenaSize` bytes
    // (0x0067B670 and the system initialisers 0x0067C3DC, 0x0067D190,
    // 0x0062CAB4, 0x006CAD10, 0x00685A9C, 0x0067BF74) and takes it down
    // again (0x0067BE20, 0x0067BCD4).
    virtual void StartWorld(void* arena, size_t arenaSize) { (void)arena; (void)arenaSize; }
    virtual void StopWorld() {}
    // Advances the world by `dt` seconds (0x0067C8B8, asynchronously).
    virtual void Simulate(float dt) { (void)dt; }
};

NavPowerInterface& NavPower();
// Installs the NavPower binding (null restores the inert default).
void SetNavPower(NavPowerInterface* navPower);
// Installs the binding that starts/stops the NavPower system (planner,
// navigator and mover modules) with the nav manager (NavPowerWorld.cpp).
void InstallNavPowerWorld();

// Jump link created from a "SAINavJumpLink_" level object (0x38 bytes).
struct NavJumpLink {
    // Point and strip links are both kLink; only platform links resolve
    // their objects.
    enum Type : int32_t { kUnused = 0, kLink = 1, kPlatformLink = 2 };
    int32_t type = kUnused;                       // +0x00
    void* link = nullptr;                         // +0x04 NavPower link object
    uint32_t settingName = 0;                     // +0x08 level object holding the link's properties
    class entity::Entity* objects[6] = {};        // +0x0C entities named by Object1..Object6
    int32_t objectCount = 0;                      // +0x24
    // Properties of the link's setting (SAINavJumpLink_).
    float platformJumpDistXZ = 0.0f;              // +0x28
    float platformJumpHeight = 0.0f;              // +0x2C
    float platformFallHeight = 0.0f;              // +0x30
    bool walk = false;                            // +0x34
};

// Per-level navigation state.
// Tracks whether the player stands on the nav mesh, with a one second
// hysteresis before the answer flips (the nav manager's +0x0C..+0x18).
struct PlayerNavTracker {
    ape::Vec3 meshPoint{};      // +0x0C last nav mesh point under the player
    bool onMesh = false;        // +0x14
    float switchTimer = 0.0f;   // +0x18
};

struct NavManager {
    static constexpr int kMaxObstacles = 0x200;
    static constexpr int kMaxJumpLinks = 0x200;

    // NavPower arena size the manager is created with.
    static constexpr size_t kArenaSize = 0x400000;

    void* graphData = nullptr;                    // +0x0000 loaded NavGraph.bfx_res image
    void* arena = nullptr;                        // +0x0004 NavPower memory arena (kArenaSize)
    size_t graphSize = 0;
    PlayerNavTracker playerTracker;               // +0x000C
    int32_t jumpLinkCount = 0;                    // +0x001C
    int32_t obstacleCount = 0;                    // +0x0020
    NavJumpLink jumpLinks[kMaxJumpLinks];         // +0x0024
    NavObstacleHandle obstacles[kMaxObstacles] = {};  // +0x7024 (pointer to the array on the console)
};

// The level's nav manager (console pointer 0x00F557EC), may be null.
NavManager* GetNavManager();
void SetNavManager(NavManager* nav);
// Creates the nav manager with its NavPower world and installs it (part of
// the AI manager constructor 0x000186CC).
NavManager* CreateNavManager();
// Takes the installed nav manager down: obstacles, NavPower world, arena,
// jump links (part of the AI systems teardown 0x00018B30).
void DestroyNavManager();

// Platform links: looks up the entities their Object1..Object6 properties
// name (0x00010238).
void ResolveJumpLinkObjects(NavManager& nav);
// Association callback of the "SAINavJumpLink_" setting (0x00010B18):
// `splineName` names the level spline the link follows. A strip link takes
// its second edge from the spline's first child. Nothing happens on reload or
// without a nav manager.
void AssociateNavJumpLink(ape::setting::Setting* setting, const char* splineName, bool reload);
// One update (0x000104C8): steps the NavPower world, then follows the player.
void UpdatePlayerNavTracker(PlayerNavTracker& tracker, const ape::Vec3* playerPosition, float dt);

// Level reset: drops every jump link and obstacle and unloads the graph
// (part of 0x0001A840).
void ResetNavManager(NavManager& nav);

// Loads "Levels/<levelName>/NavGraph.bfx_res" once and registers it.
void LoadNavGraph(NavManager& nav, const char* levelName);

// Nearest nav mesh point to `position`, or `position` itself when the level
// has no graph or nothing is found.
ape::Vec3 SnapToNavMesh(const NavManager& nav, const ape::Vec3& position);

// True when the nav mesh point nearest `position` lies within `radius`
// horizontally and within [minDy, maxDy] vertically. The point is stored in
// `out` (if given) when the height test passes.
bool IsNearNavMesh(const NavManager& nav, const ape::Vec3& position, float radius, float minDy,
                   float maxDy, ape::Vec3* out);

// Creates an obstacle and remembers it. Returns the handle (null when the
// level has no graph or the list is full).
NavObstacleHandle AddNavObstacle(NavManager& nav, const NavObstacleDesc& desc);
// Destroys a remembered obstacle.
void RemoveNavObstacle(NavManager& nav, NavObstacleHandle handle);
// Obstacle shaped like a physics body: a box the size of the body's shape,
// placed with the body (and the shape's own offset, for shapes that wrap a
// child shape with a translation or a transform).
NavObstacleHandle AddBodyNavObstacle(NavManager& nav, void* body, const char* name, uint32_t mask);

} // namespace levels
} // namespace sly
