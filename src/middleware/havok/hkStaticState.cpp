// File-scope state set up by Havok static initialisers (see hkStaticState.h). Each
// definition carries the tag of the "_GLOBAL__I_" entry of the source file it belongs
// to; C++ static initialisation does the same job in the port.
#include "middleware/havok/hkStaticState.h"

#include <cstring>

#include "middleware/havok/hkMath.h"

namespace hk {

// @func 0x00943C50 _GLOBAL__I_hkpSimulation (static init: hkpSimulation optional component)
OptionalComponent hkpSimulationComponent = {"hkpSimulation"};
// @func 0x00949BB8 _GLOBAL__I_hkpContinuousSimulation (static init: optional component)
OptionalComponent hkpContinuousSimulationComponent = {"hkpContinuousSimulation"};
// @func 0x00955DB4 _GLOBAL__I_hkpMultiThreadedSimulation (static init: optional component)
OptionalComponent hkpMultiThreadedSimulationComponent = {"hkpMultiThreadedSimulation"};
// @func 0x00988118 _GLOBAL__I_hkpTreeBroadPhase (static init: optional component)
OptionalComponent hkpTreeBroadPhaseComponent = {"hkpTreeBroadPhase"};
// @func 0x0085F424 _GLOBAL__I_hkpHeightFieldAgent (static init: optional component)
OptionalComponent hkpHeightFieldAgentComponent = {"hkpHeightFieldAgent"};
// @func 0x009DD40C _GLOBAL__I_hkpAccurateInertiaTensorComputer (static init: optional component)
OptionalComponent hkpAccurateInertiaTensorComputerComponent = {"hkpAccurateInertiaTensorComputer"};

// The 3-axis sweep file registers its optional component and fills its axis table.
// @func 0x008683F0 _GLOBAL__I_hkp3AxisSweep (static init: optional component, axis table)
OptionalComponent hkp3AxisSweepComponent = {"hkp3AxisSweep"};
const SweepAxisTable hkp3AxisSweepAxisTable = {{8, 10, 0, 4, 2, 6}};

namespace {
bool hostIsLittleEndian()
{
    const std::uint32_t one = 1;
    std::uint8_t first;
    std::memcpy(&first, &one, 1);
    return first == 1;
}
} // namespace

// @func 0x00806314 _GLOBAL__I_hkStructureLayout (static init: HostLayoutRules byte order)
const LayoutRules HostLayoutRules = {std::uint8_t(sizeof(void*)), std::uint8_t(hostIsLittleEndian() ? 1 : 0), 1, 1};

// @func 0x008062A0 hkStructureLayout::hkStructureLayout
StructureLayout::StructureLayout() : rules(HostLayoutRules) {}

// Per-file hkBool switches (hkBool has a constructor, so even "= false" runs at start-up).
// They gate optional debug behaviour in the files' larger routines; the port keeps them
// off.
// NOTE: their names are not in the binary.
namespace switches {
// @func 0x0092E158 _GLOBAL__I_hkpWorld (static init: file-local hkBool switch)
bool hkpWorldSwitch = false;
// @func 0x008B7180 _GLOBAL__I_hkpBvCompressedMeshAgent (static init: two file-local hkBool switches)
bool bvCompressedMeshAgentSwitchA = true;
bool bvCompressedMeshAgentSwitchB = false;
// The four GSK / convex-convex source files after hkpGskCache.
// @func 0x009B27E8 _GLOBAL__I_ (static init: GSK file-local hkBool switch)
bool gskSwitch0 = false;
// @func 0x009B5110 _GLOBAL__I_ (static init: GSK file-local hkBool switch)
bool gskSwitch1 = false;
// @func 0x009B8BC8 _GLOBAL__I_ (static init: GSK file-local hkBool switch)
bool gskSwitch2 = false;
// @func 0x009BB5F0 _GLOBAL__I_ (static init: GSK file-local hkBool switch)
bool gskSwitch3 = false;
// @func 0x009B8B88 _GLOBAL__I_ (static init: GSK file-local hkBool switch)
bool gskSwitch4 = false;
// @func 0x009BE970 _GLOBAL__I_ (static init: static compound shape file-local hkBool switch)
bool staticCompoundSwitch = false;
// @func 0x0090B7AC _GLOBAL__I_ (static init: constraint data file-local hkBool switch)
// @func 0x0090B780 __static_initialization_and_destruction_0 (clears the switch on the init pass, priority 0xFFFF; its first word is an empty debug hook the contact constraint setup calls)
bool constraintDataSwitch = false;
// @func 0x009CE850 _GLOBAL__I_ (static init: character controller file-local hkBool switch)
bool characterControllerSwitch = false;
// @func 0x00A12208 _GLOBAL__I_hkgpMesh (static init: file-local hkBool switch)
bool hkgpMeshSwitch = false;
// @func 0x007E0724 _GLOBAL__I_ (static init: stream file-local hkBool switch)
bool streamSwitch = false;
// Animation compression source files.
// @func 0x00A95094 _GLOBAL__I_ (static init: animation file-local hkBool switch)
bool animationSwitch0 = false;
// @func 0x00AA5B30 _GLOBAL__I_ (static init: animation file-local hkBool switch)
bool animationSwitch1 = false;
// @func 0x00AB6180 _GLOBAL__I_ (static init: animation file-local hkBool switch)
bool animationSwitch2 = false;
// @func 0x00AB8300 _GLOBAL__I_ (static init: animation file-local hkBool switch)
bool animationSwitch3 = false;
// @func 0x00AB9A50 _GLOBAL__I_ (static init: animation file-local hkBool switch)
bool animationSwitch4 = false;
// @func 0x00AB9C58 _GLOBAL__I_ (static init: animation file-local hkBool switch)
bool animationSwitch5 = false;
} // namespace switches

// hkpCompressedMeshShape's file-scope vertex scratch (hkVector4 has a constructor, so
// the zeroing runs at start-up): 288 vectors.
// @func 0x0088D368 _GLOBAL__I_hkpCompressedMeshShape (static init: vertex scratch)
Vector4 compressedMeshVertexScratch[288];

// A byte table of the spline-compressed animation code, completed at start-up (the
// entries from 0x12 on before the last are constant data).
// NOTE: what the entries count is not recovered.
// @func 0x00AB7E78 _GLOBAL__I_hkaSplineCompressedAnimation (static init: byte table)
const std::uint8_t splineCompressedAnimationTable[27] = {
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 1, 1, 1, 1, 2, 2, 1, 1, 1, 2, 2, 3, 3, 1, 1, 1, 1, 2, 2, 3, 4, 3};

} // namespace hk
