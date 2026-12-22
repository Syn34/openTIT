// File-scope state of Havok source files that their static initialisers set up at
// start-up: hkOptionalComponent records, hkStructureLayout's host layout rules, the
// data-world's shared empty interned string and per-file hkBool switches.
#pragma once
#include <cstdint>

#include "middleware/havok/hkMap.h"

namespace hk {

// hkOptionalComponent: a component the application may link in or leave out (a
// simulation type, a broad phase, a collision agent...). Start-up clears both flags;
// registering it (hk::RegisterCheckUtil::registerComponent) links it into the list of
// linked components and sets isRegistered; using it sets isUsed.
// NOTE: the type name is not in the binary; it follows Havok's convention.
struct OptionalComponent {
    const char* name;
    OptionalComponent* next = nullptr;   // +0x04
    bool isUsed = false;                 // +0x08
    bool isRegistered = false;           // +0x09
};

extern OptionalComponent hkpSimulationComponent;
extern OptionalComponent hkpContinuousSimulationComponent;
extern OptionalComponent hkpMultiThreadedSimulationComponent;
extern OptionalComponent hkpTreeBroadPhaseComponent;
extern OptionalComponent hkpHeightFieldAgentComponent;
extern OptionalComponent hkp3AxisSweepComponent;
extern OptionalComponent hkpAccurateInertiaTensorComputerComponent;

// hkStructureLayout::LayoutRules: how the compiler lays out a class (pointer size,
// byte order, padding re-use, empty-base optimisation), used by packfile loading to
// decide whether data can be used in place.
struct LayoutRules {
    std::uint8_t bytesInPointer;
    std::uint8_t littleEndian;
    std::uint8_t reusePaddingOptimization;
    std::uint8_t emptyBaseClassOptimization;
};
// The rules of the running build; the byte order is tested at start-up.
extern const LayoutRules HostLayoutRules;

class Class;
class ClassMember;

// hkStructureLayout: the layout rules a packfile is written or read with.
struct StructureLayout {
    // The running build's rules.
    StructureLayout();
    explicit StructureLayout(const LayoutRules& layoutRules) : rules(layoutRules) {}
    LayoutRules rules;

    // Classes already laid out by computeMemberOffsetsInplace.
    using DoneMap = HashMap<std::uint64_t>;
    // Lays a class out by these rules: sets the offset of every member it or a parent
    // declares and their object sizes. With `recursive`, classes used by the members and
    // not in `done` yet are laid out first.
    void computeMemberOffsetsInplace(Class& klass, DoneMap& done, bool recursive) const;
};

// The 3-axis sweep broad phase's per-axis endpoint layout, filled at start-up.
// NOTE: the meaning of the six values is not recovered; they are kept as loaded.
struct SweepAxisTable {
    std::int32_t values[6];
};
extern const SweepAxisTable hkp3AxisSweepAxisTable;

} // namespace hk
