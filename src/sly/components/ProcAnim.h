// openTIT - <ProcAnim> component (type 0x0F, vtable 0x00B1C578, 0x90 bytes):
// a chain of bones that swings on springs (tails, antennae, ropes of hair).
//
// Each listed bone points at the next one (the last continues the line of
// the one before it, a single bone at the description's offset); the
// component simulates the world positions of those tips and turns the bones
// toward them after the animation has posed the skeleton. The console runs
// the simulation as an SPU job (EntityComp.ProcAnim.ProcMode 2/3) or on the
// PPU (mode 1); the port always runs it on the calling thread.
#pragma once

#include "sly/entity/Entity.h"

#include <cstdint>

namespace ape::world { struct ApeSkeleton; }

namespace sly {
namespace components {

struct ProcAnimComponentDesc;

// One bone of the chain (0xC0 bytes).
struct alignas(16) ProcAnimBone {
    ape::Matrix34 model{};     // +0x00 bind model space matrix of the bone
    ape::Matrix34 local{};     // +0x40 bind matrix relative to the parent bone
    ape::Vec3 tip{};           // +0x80 the point the bone aims at, in the bone's frame
    ape::Vec3 position{};      // +0x90 simulated world position of the tip
    ape::Vec3 velocity{};      // +0xA0 velocity of the tip
    float length = 0.0f;       // +0xB0 distance from the bone to its tip
    uint16_t flags = 0;        // +0xB4 bit 15: used by the solver. NOTE: meaning unknown
    int16_t bone = -1;         // +0xB6 skeleton bone index (negative: not found)
    uint8_t pad[8] = {};
};

// Parameter block handed to the solver (0xC0 bytes; an SPU job on the
// console, filled by ProcAnimComponent::Simulate).
struct alignas(16) ProcAnimJob {
    enum Flags : uint8_t {
        kFlag_HasScale = 0x10,   // the skeleton has scaled bones
        kFlag_Flag30   = 0x20,   // description flag 30
        kFlag_Flag31   = 0x40,   // description flag 31
        kFlag_Reset    = 0x80,   // restart the simulation from the posed skeleton
    };
    ProcAnimBone* bones = nullptr;        // 0x00
    ape::Vec3* lastRoot = nullptr;        // 0x04 receives the chain root position
    ape::Matrix34* skeletonModel = nullptr;   // 0x08
    ape::Matrix34* skeletonLocal = nullptr;   // 0x0C
    volatile int32_t* pending = nullptr;  // 0x10 count of jobs in flight
    int16_t* skeletonParents = nullptr;   // 0x14
    ape::Vec3* skeletonScales = nullptr;  // 0x18
    uint32_t boneCount = 0;               // 0x1C
    uint32_t skeletonBoneCount = 0;       // 0x20
    uint32_t iterations = 0;              // 0x24
    float spring = 0.0f;                  // 0x28
    float dampingWorld = 0.0f;            // 0x2C
    ape::Matrix34 world{};                // 0x30 world transform of the object, unit axes
    ape::Vec3 gravity{};                  // 0x70
    ape::Vec3 velocity{};                 // 0x80 velocity of the owner
    ape::Vec3 root{};                     // 0x90 world position of the chain root
    ape::Vec3 anchor{};                   // 0xA0
    float dampingLocal = 0.0f;            // 0xB0
    float angleMax = 0.0f;                // 0xB4 degrees
    float dt = 0.0f;                      // 0xB8
    int16_t rootBone = -1;                // 0xBC parent bone of the chain
    uint8_t flags = 0;                    // 0xBE Flags
};

class ProcAnimComponent : public entity::EntityComponent {
public:
    explicit ProcAnimComponent(const ProcAnimComponentDesc* desc);
    ~ProcAnimComponent() override;
    // Slot 7: queues the simulation on world callback list 0 while
    // EntityComp.ProcAnim.ProcMode is on.
    void PostUpdate(float dt) override;

    // The frame's simulation (0x00285D08).
    void Simulate(float dt);
    // World callback (0x00286350).
    static void WorldCallback(void* unused, ProcAnimComponent* component);

    uint32_t BoneCount() const { return boneCount; }

    bool flag31 = false;              // 0x20 bit 31 (desc). NOTE: chooses the side of the anchor
    bool flag30 = false;              // 0x20 bit 30 (desc)
    uint8_t iterations = 2;           // 0x20 bits 22-29
    float spring = 0.05f;             // 0x24
    float dampingWorld = 0.1f;        // 0x28
    float dampingLocal = 0.1f;        // 0x2C
    float angleMax = 30.0f;           // 0x30 degrees
    ape::Vec3 gravity{0.0f, -9.81f, 0.0f, 0.0f};   // 0x40
    ape::Vec3 endOffset{};            // 0x50 tip of a single bone chain (desc vec50)
    uint16_t boneCount = 0;           // 0x60 bits 0-14
    bool resetPending = true;         // 0x60 bit 15: restart from the pose next frame
    int16_t rootBone = 0;             // 0x62 parent of the first bone
    ProcAnimBone* bones = nullptr;    // 0x64
    ape::Vec3 lastRoot{};             // 0x70 chain root of the last simulation
    ape::Vec3 anchor{};               // 0x80
};

// Angle (radians) between `a` and `b` and the unit axis turning `a` toward
// `b` (0x00284528). Degenerate vectors give angle 0 about the x axis;
// parallel ones an axis perpendicular to `a`.
float RotationBetween(const ape::Vec3& a, const ape::Vec3& b, ape::Vec3& axis);

// Runs one simulation step of a bone chain and writes the bones back into
// the skeleton (0x00284860).
void SolveProcAnimJob(ProcAnimJob& job);
// Hands the chain to the job system (0x00456E48); see ProcAnim.cpp.
void StartProcAnimJob(ProcAnimJob& job);

// Waits until no procedural animation job is in flight (0x00286300). The
// port solves on the calling thread, so nothing is ever pending here.
void WaitForProcAnimJobs();

} // namespace components
} // namespace sly
