// File-scope static objects of the NavPower translation units. Every original .cpp had a
// compiler-generated "static initialization and destruction" routine reached through a
// 16-byte stub (one for construction, one for destruction). Each namespace below stands
// for one such TU; the stub tags sit on the TU's static object(s), whose constructors
// and destructors do the same work.
#include "NavStatics.h"

namespace navpower {

namespace nav_math {
// Math helpers TU.
// @func 0x0060E9F4 StaticInit_nav_math
const HeaderConstants kConstants;
}  // namespace nav_math

namespace planner {
// Path planner: debug switches of the area drawing and the island dumps.
// @func 0x00618058 StaticInit_planner
// @func 0x00618068 StaticInit_planner
const HeaderConstants kConstants;
bool gDrawIslands = false;
bool gDrawRefCount = false;
bool gDrawObstacleLists = false;
bool gDrawAreaPointers = false;
bool gPrintIslandGraph = false;
bool gPrintIslandStats = false;
bool gDrawSearchCache = false;
BoolDebugParam gIslandsParam("planner_islands", &gDrawIslands);
BoolDebugParam gRefCountParam("planner_refcount", &gDrawRefCount);
BoolDebugParam gObstacleListsParam("area_obstacle_lists", &gDrawObstacleLists);
BoolDebugParam gAreaPointersParam("area_ptrs", &gDrawAreaPointers);
BoolDebugParam gIslandGraphParam("island_graph", &gPrintIslandGraph);
BoolDebugParam gIslandStatsParam("island_stats", &gPrintIslandStats);
BoolDebugParam gSearchCacheParam("xgraph", &gDrawSearchCache);
}  // namespace planner

namespace navgraph_resource {
// NavGraph resource loader: header constants plus a table of precomputed direction vectors.
// @func 0x00624544 StaticInit_navgraph_resource
const HeaderConstants kConstants;
}  // namespace navgraph_resource

namespace resource_timers {
// Timers of a resource TU (names come from data tables, not recovered).
// @func 0x00628620 StaticInit_resource_timers
// @func 0x00628630 StaticInit_resource_timers
const HeaderConstants kConstants;
// NOTE: the original TU registers several HTimers here; their names are not yet known.
}  // namespace resource_timers

namespace tu_637738 {
// Header constants only.
// @func 0x0063777C StaticInit_tu_637738
// @func 0x00637734 StaticInitBody_tu_637738
// NOTE: 0x00637734 is the initializer body ({0,0,0,FLT_MAX,-FLT_MAX} into the zero vector and
// empty range of kConstants), preceded by an empty 4-byte function in the same item.
const HeaderConstants kConstants;
}  // namespace tu_637738

namespace tu_63922c {
// Header constants only.
// @func 0x00639270 StaticInit_tu_63922c
const HeaderConstants kConstants;
}  // namespace tu_63922c

namespace tu_642c2c {
// Header constants only.
// @func 0x00642D24 StaticInit_tu_642c2c
const HeaderConstants kConstants;
}  // namespace tu_642c2c

namespace smart_path {
// Smart path: rebuild warnings and area drawing switches.
// @func 0x006469B8 StaticInit_smart_path
// @func 0x006469C8 StaticInit_smart_path
const HeaderConstants kConstants;
bool gShowRebuildWarnings = false;
bool gDrawAreas = false;
BoolDebugParam gRebuildWarningsParam("smart_path_display_path_rebuild_warnings", &gShowRebuildWarnings);
BoolDebugParam gDrawAreasParam("smart_path_draw_areas", &gDrawAreas);
}  // namespace smart_path

namespace tu_64e6f4 {
// Header constants only.
// @func 0x0064E7EC StaticInit_tu_64e6f4
const HeaderConstants kConstants;
}  // namespace tu_64e6f4

namespace tu_6541e0 {
// Header constants only.
// @func 0x006542D8 StaticInit_tu_6541e0
const HeaderConstants kConstants;
}  // namespace tu_6541e0

namespace tu_6575b8 {
// Header constants only.
// @func 0x006576B0 StaticInit_tu_6575b8
const HeaderConstants kConstants;
}  // namespace tu_6575b8

namespace tu_65c998 {
// Header constants only.
// @func 0x0065C9DC StaticInit_tu_65c998
const HeaderConstants kConstants;
}  // namespace tu_65c998

namespace tu_65eea4 {
// Header constants only.
// @func 0x0065EEE8 StaticInit_tu_65eea4
const HeaderConstants kConstants;
}  // namespace tu_65eea4

namespace tu_66332c {
// Header constants only.
// @func 0x00663370 StaticInit_tu_66332c
const HeaderConstants kConstants;
}  // namespace tu_66332c

namespace tu_665424 {
// Header constants only.
// @func 0x00665528 StaticInit_tu_665424
const HeaderConstants kConstants;
}  // namespace tu_665424

namespace tu_666910 {
// Header constants only.
// @func 0x00666A08 StaticInit_tu_666910
const HeaderConstants kConstants;
}  // namespace tu_666910

namespace tu_667ef0 {
// Header constants only.
// @func 0x00667F34 StaticInit_tu_667ef0
const HeaderConstants kConstants;
}  // namespace tu_667ef0

namespace tu_66b44c {
// Header constants only.
// @func 0x0066B47C StaticInit_tu_66b44c
const HeaderConstants kConstants;
}  // namespace tu_66b44c

namespace tu_66b534 {
// Header constants only.
// @func 0x0066B578 StaticInit_tu_66b534
const HeaderConstants kConstants;
}  // namespace tu_66b534

namespace tu_66c24c {
// Header constants only.
// @func 0x0066C344 StaticInit_tu_66c24c
const HeaderConstants kConstants;
}  // namespace tu_66c24c

namespace pool_66f228 {
// File-scope empty list.
// @func 0x0066F258 StaticInit_pool_66f228
const HeaderConstants kConstants;
ListHead gList;
}  // namespace pool_66f228

namespace tu_6714bc {
// Header constants plus angle constants (2*pi, 1/16).
// @func 0x006716AC StaticInit_tu_6714bc
const HeaderConstants kConstants;
const float kTwoPi = 6.28318531f;
const float kSixteenth = 0.0625f;
}  // namespace tu_6714bc

namespace replay {
// Replay recorder: version/divergence warning switches.
// @func 0x00674968 StaticInit_replay
const HeaderConstants kConstants;
bool gDisableVersionWarning = false;
bool gWarnOnDivergence = false;
BoolDebugParam gVersionWarningParam("disable_replay_version_warning", &gDisableVersionWarning);
BoolDebugParam gDivergenceParam("warn_on_replay_divergence", &gWarnOnDivergence);
}  // namespace replay

namespace pool_6752a0 {
// File-scope empty list.
// @func 0x006752D0 StaticInit_pool_6752a0
const HeaderConstants kConstants;
ListHead gList;
}  // namespace pool_6752a0

namespace resource_manager {
// Resource manager: "add resource" timer.
// @func 0x00676994 StaticInit_resource_manager
// @func 0x006769A4 StaticInit_resource_manager
const HeaderConstants kConstants;
HTimer gAddResourceTimer("add resource");

// NOTE: the item at 0x00676888 clears one word; the code after it (0x00676894) is the
// construct/destroy body of the "add resource" timer above.
// @func 0x00676888 ClearWord
void ClearWord(uint32_t* word) { *word = 0; }
}  // namespace resource_manager

namespace debug_params {
// Debug-parameter registry TU (owns the list head, see DebugParam::Head).
// @func 0x00677D64 StaticInit_debug_params
const HeaderConstants kConstants;
}  // namespace debug_params

namespace tu_677f74 {
// Header constants only.
// @func 0x00677FB8 StaticInit_tu_677f74
const HeaderConstants kConstants;
}  // namespace tu_677f74

namespace bfx_string {
// String class: registers its runtime type name.
// @func 0x0067A424 StaticInit_bfx_string
const HeaderConstants kConstants;
const uint8_t kTypeId = RegisterTypeName("String");
}  // namespace bfx_string

namespace simulation {
// Simulation step timers.
// @func 0x0067B94C StaticInit_simulation
// @func 0x0067B95C StaticInit_simulation
const HeaderConstants kConstants;
HTimer gDrawTimer("draw");
HTimer gSimulateTimer("simulate");
}  // namespace simulation

namespace pool_67c578 {
// File-scope list plus a mode word initialised to 3.
// @func 0x0067C5C0 StaticInit_pool_67c578
const HeaderConstants kConstants;
ListHead gList;
struct { bool flag = false; uint32_t value = 0; uint32_t mode = 3; } gState;
}  // namespace pool_67c578

namespace tu_67d73c {
// Header constants only.
// @func 0x0067D780 StaticInit_tu_67d73c
const HeaderConstants kConstants;
}  // namespace tu_67d73c

namespace htimers {
// Hierarchical timers: global enable switch.
// @func 0x00680168 StaticInit_htimers
// @func 0x00680178 StaticInit_htimers
const HeaderConstants kConstants;
bool gEnableHTimers = false;
BoolDebugParam gEnableParam("enable_htimers", &gEnableHTimers);
}  // namespace htimers

namespace pool_683b10 {
// File-scope empty list.
// @func 0x00683B40 StaticInit_pool_683b10
const HeaderConstants kConstants;
ListHead gList;
}  // namespace pool_683b10

namespace mover_colors {
// Mover debug colouring switch.
// @func 0x006841B8 StaticInit_mover_colors
// @func 0x006841C8 StaticInit_mover_colors
const HeaderConstants kConstants;
bool gColorizeAllMovers = false;
BoolDebugParam gColorizeParam("colorize_all_movers", &gColorizeAllMovers);
}  // namespace mover_colors

namespace client_motion {
// Client motion switches.
// @func 0x00687E9C StaticInit_client_motion
// @func 0x00687EAC StaticInit_client_motion
const HeaderConstants kConstants;
bool gDisableClientMotion = false;
bool gDrawNextCorners = false;
bool gDrawFollowerData = false;
BoolDebugParam gDisableParam("disable_client_motion", &gDisableClientMotion);
// NOTE: may be a count parameter in the original rather than a switch.
BoolDebugParam gDrawCornersParam("draw_next_n_corners", &gDrawNextCorners);
BoolDebugParam gFollowerDataParam("draw_follower_data", &gDrawFollowerData);
}  // namespace client_motion

namespace tu_68a8d4 {
// Header constants only.
// @func 0x0068A9DC StaticInit_tu_68a8d4
const HeaderConstants kConstants;
}  // namespace tu_68a8d4

namespace ground_probe {
// Ground probing switch.
// @func 0x0068CF34 StaticInit_ground_probe
// @func 0x0068CF44 StaticInit_ground_probe
const HeaderConstants kConstants;
bool gProbeForGround = true;
BoolDebugParam gProbeParam("probe_for_ground", &gProbeForGround);
}  // namespace ground_probe

namespace mover_detour {
// Mover detour / target position drawing switches.
// @func 0x0068FC9C StaticInit_mover_detour
// @func 0x0068FCAC StaticInit_mover_detour
const HeaderConstants kConstants;
bool gDrawDetour = false;
bool gDrawTargetPos = false;
BoolDebugParam gDetourParam("mover_detour", &gDrawDetour);
BoolDebugParam gTargetPosParam("mover_target_pos", &gDrawTargetPos);
}  // namespace mover_detour

namespace tu_69da50 {
// Header constants only.
// @func 0x0069DB48 StaticInit_tu_69da50
const HeaderConstants kConstants;
}  // namespace tu_69da50

namespace mover_manager {
// Mover manager: id drawing switch and creation timer.
// @func 0x006A1FB4 StaticInit_mover_manager
// @func 0x006A1FC4 StaticInit_mover_manager
const HeaderConstants kConstants;
bool gDrawMoverIds = false;
BoolDebugParam gDrawIdsParam("draw_mover_ids", &gDrawMoverIds);
HTimer gCreateTimer("mover create");
}  // namespace mover_manager

namespace mover_timers {
// Timers of a mover TU (names not recovered).
// @func 0x006A68C0 StaticInit_mover_timers
// @func 0x006A68D0 StaticInit_mover_timers
const HeaderConstants kConstants;
// NOTE: the original TU registers several HTimers here; their names are not yet known.
}  // namespace mover_timers

namespace bfx_mover {
// bfxMover: registers its runtime type name.
// @func 0x006B0D98 StaticInit_bfx_mover
const HeaderConstants kConstants;
const uint8_t kTypeId = RegisterTypeName("bfxMover");
}  // namespace bfx_mover

namespace tu_6b14f8 {
// Header constants only.
// @func 0x006B153C StaticInit_tu_6b14f8
const HeaderConstants kConstants;
}  // namespace tu_6b14f8

namespace tu_6ba454 {
// Header constants only.
// @func 0x006BA54C StaticInit_tu_6ba454
const HeaderConstants kConstants;
}  // namespace tu_6ba454

namespace idle_behavior {
// Idle behaviour state drawing switch.
// @func 0x006BB340 StaticInit_idle_behavior
// @func 0x006BB350 StaticInit_idle_behavior
const HeaderConstants kConstants;
bool gDrawIdleState = false;
BoolDebugParam gIdleStateParam("idle_state", &gDrawIdleState);
}  // namespace idle_behavior

namespace tu_6bf4e8 {
// Header constants only.
// @func 0x006BF5E0 StaticInit_tu_6bf4e8
const HeaderConstants kConstants;
}  // namespace tu_6bf4e8

namespace tu_6c0430 {
// Header constants only.
// @func 0x006C0530 StaticInit_tu_6c0430
const HeaderConstants kConstants;
}  // namespace tu_6c0430

namespace navigator_debug {
// Navigator corner / free-wedge drawing switches.
// @func 0x006C39B4 StaticInit_navigator_debug
// @func 0x006C39C4 StaticInit_navigator_debug
const HeaderConstants kConstants;
bool gDrawCorners = false;
bool gDrawFreeWedges = false;
BoolDebugParam gCornersParam("draw_navigator_corners", &gDrawCorners);
BoolDebugParam gWedgesParam("draw_navigator_free_wedges", &gDrawFreeWedges);
}  // namespace navigator_debug

namespace tu_6c5464 {
// Header constants only.
// @func 0x006C54A8 StaticInit_tu_6c5464
// @func 0x006C5460 StaticInitBody_tu_6c5464
// NOTE: 0x006C5460 is the initializer body ({0,0,0,FLT_MAX,-FLT_MAX} into the zero vector and
// empty range of kConstants), preceded by an empty 4-byte function in the same item.
const HeaderConstants kConstants;
}  // namespace tu_6c5464


namespace bfx_navigator {
// bfxNavigator: registers its runtime type name.
// @func 0x006CA214 StaticInit_bfx_navigator
const HeaderConstants kConstants;
const uint8_t kTypeId = RegisterTypeName("bfxNavigator");
}  // namespace bfx_navigator

namespace repulsor {
// Repulsor n-body drawing switch.
// @func 0x006CBB4C StaticInit_repulsor
// @func 0x006CBB5C StaticInit_repulsor
const HeaderConstants kConstants;
bool gDrawNBody = false;
BoolDebugParam gNBodyParam("draw_repulsor_nbody", &gDrawNBody);
}  // namespace repulsor

namespace tu_6cd8b4 {
// Header constants only.
// @func 0x006CD8F8 StaticInit_tu_6cd8b4
const HeaderConstants kConstants;
}  // namespace tu_6cd8b4

namespace tu_6d0644 {
// Header constants only.
// @func 0x006D073C StaticInit_tu_6d0644
const HeaderConstants kConstants;
}  // namespace tu_6d0644

namespace tu_6d3390 {
// Header constants only.
// @func 0x006D33D4 StaticInit_tu_6d3390
const HeaderConstants kConstants;
}  // namespace tu_6d3390

namespace tu_70700c {
// Header constants only.
// @func 0x00707110 StaticInit_tu_70700c
const HeaderConstants kConstants;
}  // namespace tu_70700c

namespace planner_types {
// bfxPlanner: registers its type name and the names of its allocation categories.
// @func 0x006386C4 StaticInit_planner_types
const uint8_t kPlannerTypes[] = {
    RegisterTypeName("bfxPlanner"), RegisterTypeName("paths"),    RegisterTypeName("upaths"),
    RegisterTypeName("ppaths"),     RegisterTypeName("obstacles"), RegisterTypeName("dynAreas"),
    RegisterTypeName("islands"),    RegisterTypeName("xgraph"),
};
}  // namespace planner_types

namespace tu_65b214 {
// Header constants only.
// @func 0x0065B30C StaticInit_tu_65b214
const HeaderConstants kConstants;
}  // namespace tu_65b214

namespace tu_66dc10 {
// Header constants only.
// @func 0x0066DCCC StaticInit_tu_66dc10
const HeaderConstants kConstants;
}  // namespace tu_66dc10

namespace pool_66fd18 {
// File-scope empty list.
// @func 0x0066FD48 StaticInit_pool_66fd18
ListHead gList;
}  // namespace pool_66fd18

namespace bfx_system {
// bfxSystem: registers its type name and the "Replay" category.
// @func 0x0067D4B4 StaticInit_bfx_system
const uint8_t kTypeIds[] = {RegisterTypeName("bfxSystem"), RegisterTypeName("Replay")};
}  // namespace bfx_system

namespace tu_6bda74 {
// Header constants only.
// @func 0x006BDAB8 StaticInit_tu_6bda74
// NOTE: the initializer body at 0x006BDA74 ({0,0,0,FLT_MAX,-FLT_MAX} into kConstants) follows
// the jumping behaviour's empty vtable slot 20 (0x006BDA70, JumpingBehavior::Slot20).
const HeaderConstants kConstants;
}  // namespace tu_6bda74

namespace nbody {
// N-body repulsion: header constants plus its allocation categories.
// @func 0x00708EBC StaticInit_nbody
const HeaderConstants kConstants;
// Allocation categories: boxes, endpoint lists, overlap lists (used by NavSweepPrune).
extern const uint8_t kTypeIds[3];
const uint8_t kTypeIds[3] = {RegisterTypeName("NBody"), RegisterTypeName("NBody endpts"),
                             RegisterTypeName("NBody pairs")};
}  // namespace nbody

}  // namespace navpower
