// openTIT - The level AI's use of NavPower: points and agents on the nav mesh.
//
// A "nav point" is a counted reference to a mesh area plus nothing else: the
// console keeps the reference inside the controller, the port on the heap.
// An agent is a NavPower navigator.
#include "sly/levels/ai/AIHooks.h"

#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavPlayback.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSpaces.h"
#include "sly/levels/nav/NavGraph.h"

namespace sly {
namespace levels {
namespace ai {

namespace {

using navpower::replay::PathSpec;
using navpower::spaces::AreaRef;
using NavVec3 = navpower::small::Vec3;

NavVec3 ToNav(const ape::Vec3& v) { return {v.x, v.y, v.z}; }
ape::Vec3 FromNav(const NavVec3& v) { return {v.x, v.y, v.z, 0.0f}; }

// Every obstacle blocks, every kind of area may be entered. `filter` holds
// the kinds of jump link the walker may use, `searchRadius` limits a search
// (0 = no limit).
PathSpec MakePathSpec(uint32_t filter, float searchRadius)
{
    PathSpec spec{};
    spec.obstacleMode = 0;
    spec.obstacleBlockageFlags = 0xFFFF;
    spec.areaUsageFlags = 0xFFFFFFFFu;
    spec.linkUsageFlags = filter;
    spec.usePathSharingPenalty = false;
    spec.maxSearchDist = searchRadius;
    return spec;
}
PathSpec MakePathSpec(const NavQuery& query)
{
    return MakePathSpec(static_cast<uint32_t>(query.filter), query.searchRadius);
}
// The settings of plain lookups (0x011AD1AC).
PathSpec AnyPath() { return MakePathSpec(0xFFFFFFFFu, 0.0f); }

bool NavReady() { return navpower::small::g_navSystem != nullptr; }
AreaRef* AreaOf(void* point) { return static_cast<AreaRef*>(point); }
bool IsLive(const AreaRef& area) { return area.proxy && area.proxy->target; }
navpower::r23::NavigatorGoal* NavigatorOf(NavAgent* agent)
{
    return reinterpret_cast<navpower::r23::NavigatorGoal*>(agent);
}

} // namespace

bool NavPointIsValid(void* point) { return NavReady() && point && IsLive(*AreaOf(point)); }

void NavPointRelease(void*& point)
{
    if (!point)
        return;
    AreaOf(point)->Clear();
    delete AreaOf(point);
    point = nullptr;
}

void* NavCreatePoint(const ape::Vec3& position, const NavQuery& query)
{
    if (!NavReady())
        return nullptr;
    const NavVec3 from = ToNav(position);
    const PathSpec spec = MakePathSpec(query);
    AreaRef* area = new AreaRef;
    navpower::api::GetClosestAreaInDefaultSpace(area, &from, 0, &spec);
    if (IsLive(*area))
        return area;
    area->Clear();
    delete area;
    return nullptr;
}

bool NavPathToPlayerExists(void* from, const NavQuery& query)
{
    const NavManager* nav = GetNavManager();
    if (!nav || !NavPointIsValid(from))
        return false;
    // NOTE: the console's tracker keeps the player's area itself; the port
    // looks it up again from the point it keeps.
    const NavVec3 player = ToNav(nav->playerTracker.meshPoint);
    const PathSpec any = AnyPath();
    AreaRef area;
    navpower::api::GetClosestAreaInDefaultSpace(&area, &player, 0, &any);
    const PathSpec spec = MakePathSpec(query);
    const bool reachable = IsLive(area) && navpower::api::IsAreaReachableFromArea(*AreaOf(from), area, &spec);
    area.Clear();
    return reachable;
}

bool NavPointMoveToward(void* from, const ape::Vec3& to, const NavQuery& query, ape::Vec3& out)
{
    if (!NavPointIsValid(from))
        return false;
    const NavVec3 wanted = ToNav(to);
    const PathSpec spec = MakePathSpec(query);
    AreaRef area;
    navpower::api::GetClosestReachableArea(&area, &wanted, *AreaOf(from), &spec);
    const bool found = IsLive(area);
    if (found)
        out = FromNav(navpower::r23::ClosestPointOnAreaRef(area, wanted, nullptr));
    area.Clear();
    return found;
}

NavAgent* NavAgentCreate(const NavAgentDesc& desc, ape::Vec3& placed)
{
    placed = desc.position;
    if (!NavReady())
        return nullptr;
    navpower::replay::NavigatorTune tune;
    navpower::r18::InitNavigatorTune(&tune);
    tune.radius = desc.radius;
    tune.bulk = desc.field_14;
    tune.repulsorIdentityFlags = static_cast<uint32_t>(desc.field_18);
    tune.repulsorBlockageFlags = desc.field_1C;
    tune.pathSpec.linkUsageFlags = static_cast<uint32_t>(desc.filter);
    return reinterpret_cast<NavAgent*>(navpower::r23::CreateNavigatorInDefaultSpace(ToNav(desc.position), &tune));
}

void NavAgentDestroy(NavAgent* agent)
{
    if (agent && NavReady())
        navpower::spaces::DestroyNavigator(NavigatorOf(agent));
}

void NavAgentRequestGoal(NavAgent* agent, const ape::Vec3& goal)
{
    if (agent)
        navpower::r23::NavigatorSetGoalPos(NavigatorOf(agent), ToNav(goal), &navpower::spaces::g_invalidAreaRef);
}

ape::Vec3 NavAgentGoal(NavAgent* agent)
{
    return agent ? FromNav(navpower::r23::NavigatorGetGoalPos(NavigatorOf(agent))) : ape::Vec3{};
}

void NavAgentSetPosition(NavAgent* agent, const ape::Vec3& position)
{
    if (agent)
        navpower::r23::NavigatorSetPos(NavigatorOf(agent), ToNav(position), &navpower::spaces::g_invalidAreaRef);
}

ape::Vec3 NavAgentNextPoint(NavAgent* agent)
{
    return agent ? FromNav(navpower::r23::NavigatorGetPos(NavigatorOf(agent))) : ape::Vec3{};
}

void* NavAgentCurrentPoint(NavAgent* agent)
{
    if (!agent)
        return nullptr;
    AreaRef* area = new AreaRef;
    navpower::r23::NavigatorGetArea(area, NavigatorOf(agent));
    return area;
}

float NavAgentPathLength(NavAgent* agent)
{
    return agent ? navpower::r23::NavigatorCalculatePathDistanceToGoal(NavigatorOf(agent)) : 0.0f;
}

void NavLinkEdges(void* navLink, ape::Vec3 startEdge[2], ape::Vec3 endEdge[2])
{
    const navpower::refs::RefPtr link{static_cast<navpower::refs::RefBlock*>(navLink)};
    NavVec3 start[2]{}, end[2]{};
    navpower::api::GetLinkEdges(link, start, end);
    for (int i = 0; i < 2; ++i) {
        startEdge[i] = FromNav(start[i]);
        endEdge[i] = FromNav(end[i]);
    }
}

void NavAgentPathStep(NavAgent* agent, float lookahead, NavPathStep& step)
{
    step = NavPathStep{};
    if (!agent)
        return;
    navpower::replay::PosAlongPathSpec spec;
    spec.distAlongPath = lookahead;
    spec.stopAtLink = true;
    navpower::r23::PosAlongPathResult result{};
    navpower::r23::NavigatorGetPosAlongPath(NavigatorOf(agent), &spec, &result);
    step.point = FromNav(result.position_0);
    step.onLink = result.kind_C == 1;
    if (step.onLink) {
        navpower::replay::LinkData data{};
        navpower::api::GetLinkData(&data, result.link_1C);
        step.link = reinterpret_cast<const NavJumpLink*>(static_cast<uintptr_t>(data.userData));
        step.reversed = result.oneWayLink_18;   // NOTE: as the console hands it to OnPlatformLink
        // The edge the walker leaves from, in the direction it uses the link.
        NavVec3 start[2]{}, end[2]{};
        navpower::api::GetLinkEdges(result.link_1C, start, end);
        const NavVec3* edge = result.oneWayLink_18 ? start : end;
        step.edgeStart = FromNav(edge[0]);
        step.edgeEnd = FromNav(edge[1]);
    }
    result.link_1C.Release();
    result.area_10.Clear();
}

} // namespace ai
} // namespace levels
} // namespace sly
