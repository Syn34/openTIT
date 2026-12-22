// openTIT - The NavPower world binding: brings the navigation system up and
// down for the AI manager (the NavPower part of the AI manager constructor
// 0x000186CC and of the AI systems teardown 0x00018B30).
#include "sly/levels/nav/NavGraph.h"

#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavObstacles.h"
#include "middleware/navpower/NavPlayback.h"
#include "middleware/navpower/NavPointLink.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavResources.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavSpaces.h"
#include "middleware/navpower/NavStripLink.h"

#include <cstring>

namespace sly {
namespace levels {

namespace {
navpower::small::Vec3 ToNav(const ape::Vec3& v) { return {v.x, v.y, v.z}; }

// Obstacles and links live as counted NavPower reference blocks; the handle the
// game keeps is the block itself (one reference is held for it).
void* KeepHandle(navpower::refs::RefPtr created)
{
    return created.block;
}
navpower::refs::RefPtr HandleOf(void* handle)
{
    return navpower::refs::RefPtr{static_cast<navpower::refs::RefBlock*>(handle)};
}

class NavPowerWorld final : public NavPowerInterface {
public:
    void StartWorld(void* arena, size_t arenaSize) override
    {
        // The system is created in the AI arena first (unit scale 1, up axis Y, no
        // category tracking: the values the AI manager constructor 0x000186CC passes);
        // then the planner, navigator and mover modules go into the system's component
        // slots, and the system starts every component.
        if (!navpower::small::g_navSystem) {
            const navpower::r23::AxisContext context{1.0f, 1, 0};
            navpower::CreateSystem(arena, static_cast<uint32_t>(arenaSize), context, nullptr);
        }
        navpower::api::RegisterPlannerModule();
        navpower::api::RegisterNavigatorModule();
        navpower::api::RegisterMoverModule();
        if (navpower::small::g_navSystem) {
            navpower::SystemStart();
            running = true;
        }
    }

    void StopWorld() override
    {
        if (running)
            navpower::r23::SystemStop();
        running = false;
        // Everything NavPower still holds lies in the arena, which is about to be freed.
        if (navpower::small::g_navSystem)
            navpower::DestroySystem();
    }

    void Simulate(float dt) override
    {
        if (!running)
            return;
        navpower::replay::AsyncSimSpec spec{};
        spec.applyThreadPriority = false;
        spec.threadPriority = 0;
        spec.xbox360Processor = 3;
        navpower::api::SystemSimulateAsync(dt, &spec);
    }

    // The image is baked in world space, so it goes in untransformed; NavPower works
    // on the image in place.
    void AddNavGraph(const void* data, size_t, const ape::Matrix34& transform) override
    {
        if (!running)
            return;
        navpower::replay::ResourceOffset offset{};
        offset.position = {transform.translation.x, transform.translation.y, transform.translation.z};
        const auto rotation = navpower::r23::QuatFromForwardUp(ToNav(transform.xAxis), ToNav(transform.yAxis));
        std::memcpy(offset.rotation, &rotation, sizeof offset.rotation);
        offset.layer = 0;
        navpower::AddResourceInDefaultSpace(static_cast<uint32_t*>(const_cast<void*>(data)), &offset);
    }

    void UnloadGraph(void* data) override
    {
        if (running)
            navpower::RemoveResourceInDefaultSpace(static_cast<uint32_t*>(data));
    }

    bool FindNearestPoint(const ape::Vec3& position, ape::Vec3* out) override
    {
        if (!running)
            return false;
        const navpower::small::Vec3 from = ToNav(position);
        // Every area and link will do (query settings 0x011AD1AC).
        navpower::replay::PathSpec any{};
        any.obstacleBlockageFlags = 0xFFFF;
        any.areaUsageFlags = 0xFFFFFFFFu;
        any.linkUsageFlags = 0xFFFFFFFFu;
        navpower::spaces::AreaRef area;
        navpower::api::GetClosestAreaInDefaultSpace(&area, &from, 0, &any);
        const bool found = area.proxy && area.proxy->target;
        if (found && out) {
            const navpower::small::Vec3 point = navpower::r23::ClosestPointOnAreaRef(area, from, nullptr);
            *out = {point.x, point.y, point.z, 0.0f};
        }
        area.Clear();
        return found;
    }

    // An oriented box: NavPower's box frame has the length axis first, then the width
    // and the height.
    NavObstacleHandle CreateObstacle(const NavObstacleDesc& desc) override
    {
        if (!running)
            return nullptr;
        const navpower::replay::Vec3 position = {desc.transform.translation.x, desc.transform.translation.y,
                                                 desc.transform.translation.z};
        const auto frame = navpower::r23::QuatFromForwardUp(ToNav(desc.transform.zAxis), ToNav(desc.transform.xAxis));
        navpower::replay::Rotation rotation;
        static_assert(sizeof rotation == sizeof frame, "quaternion layout");
        std::memcpy(&rotation, &frame, sizeof rotation);
        const navpower::replay::Slot14Value extents = {desc.extents.z, desc.extents.x, desc.extents.y};
        navpower::obstacles::ObstacleSettings settings{};
        settings.data.affectedLayers = 0xFFFFFFFFu;
        settings.data.penalty = 15.0f;
        settings.data.blockageFlags = desc.mask;
        settings.name_18 = desc.name;
        return KeepHandle(navpower::api::CreateObstacleAsync(&position, &rotation, &extents, &settings));
    }

    void DestroyObstacle(NavObstacleHandle handle) override
    {
        if (!running || !handle)
            return;
        navpower::refs::RefPtr reference = HandleOf(handle);
        navpower::refs::DestroyObstacleHandle(reference);
        navpower::api::ReleaseHandle(&reference);
    }

    void* CreateJumpLink(const NavJumpLinkDesc& desc) override
    {
        if (!running)
            return nullptr;
        navpower::replay::LinkData data{};
        data.layerMask = 0xFFFFFFFFu;
        data.type = desc.platform ? 1 : 0;
        data.bidirectional = true;
        data.linkUsageFlags = desc.users;
        data.penaltyMult = 1.5f;
        data.maxSnapDist = desc.maxSnapDist;
        data.mayUseDist = desc.useDist;
        data.mustUseDist = desc.useDist;
        data.stopToUseLink = false;
        data.userData = reinterpret_cast<uintptr_t>(desc.owner);
        if (desc.count == 4) {
            // The strip joins the edge between the splines' first points with the one
            // between their last points.
            const navpower::small::Vec3 start[2] = {ToNav(desc.points[0]), ToNav(desc.points[2])};
            const navpower::small::Vec3 end[2] = {ToNav(desc.points[1]), ToNav(desc.points[3])};
            return KeepHandle(navpower::api::CreateLinkStripAsync(start, end, data));
        }
        return KeepHandle(navpower::api::CreateLinkAsync(ToNav(desc.points[0]), ToNav(desc.points[1]), data));
    }

    void ReleaseJumpLink(void* link) override
    {
        if (!running || !link)
            return;
        navpower::refs::RefPtr reference = HandleOf(link);
        navpower::refs::DestroyLinkRef(reference.block);
        reference.Release();
    }

private:
    bool running = false;
};

NavPowerWorld g_navPowerWorld;
} // namespace

void InstallNavPowerWorld()
{
    SetNavPower(&g_navPowerWorld);
}

} // namespace levels
} // namespace sly
