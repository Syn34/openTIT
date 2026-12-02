// openTIT - <Wheelchair> component (type 0x24, vtable 0x00B1CFD8, 0x190
// bytes): Bentley's wheelchair - its two robotic arms, the remote gadget it
// launches (one of six remote entity definitions) and the abilities it
// blocks while it is busy.
//
// Only the bookkeeping is reconstructed; the constructor (0x00254CA0, bone
// look-ups for the arms and their IK chains), the update (0x002BCD90) and
// the post-update (0x002BED28) are not ported, so the component factory
// does not build the class yet.
#pragma once

#include "sly/components/ComponentDescs.h"
#include "sly/entity/Entity.h"

#include "ape/memory/ApeTArray.h"

#include <cstdint>

namespace sly {
namespace entity { class EntityDef; }
namespace components {

class WheelchairComponent : public entity::EntityComponent {
public:
    static constexpr int kArmCount = 2;
    static constexpr int kRemoteTypeCount = 6;
    static constexpr uint32_t kNoRemote = 6;

    // One robotic arm (record at +0x60, stride 0x70).
    struct Arm {
        float target[3] = {};             // +0x00 NOTE: a position the arm reaches for (role assumed)
        uint32_t field_0C = 0;
        uint32_t field_10 = 0;            // +0x10 set with the target
        uint16_t field_14 = 0;            // +0x14 set with the target
        uint8_t boneCount = 0;            // +0x16 bones of the IK chain found
        uint8_t slaveCount = 0;           // +0x17
        int16_t rootBone = -1;            // +0x18
        int8_t users = 0;                 // +0x1A how many uses hold the arm
        uint8_t state = 0;                // +0x1B NOTE: 2 is tested by IsArmInState2
        int16_t bones[16] = {};           // +0x1C IK chain
        uint8_t field_3C[0x20] = {};
        float valueA = 0.0f;              // +0x5C NOTE: meaning unknown
        float valueB = 0.0f;              // +0x60 NOTE: meaning unknown
        uint8_t field_64[0x0C] = {};
    };

    // TODO(0x00254CA0 WheelchairComponent::WheelchairComponent)
    explicit WheelchairComponent(const WheelchairComponentDesc* desc) : EntityComponent(desc) {}

    // Slot 4: drops the remote gadget and the launched entities, the arms
    // go idle and no remote type is chosen.
    void ResetState() override;

    // Lets go of the arms and the remote gadget (and, with `releaseLaunched`,
    // of every launched entity); blocked abilities are given back (0x002549F8).
    void ResetArms(bool releaseLaunched);
    // Chooses the remote gadget type (0-5; others: none) and looks up its
    // entity definition (0x00254040).
    void SetRemoteType(uint32_t type);
    // Mode (bits 15-22 of the flags): modes 1-3 occupy the second arm
    // (0x00254168).
    void SetMode(uint32_t mode);
    // One more / one less use of an arm.
    // @func 0x002540E0 WheelchairComponent::AddArmUser
    void AddArmUser(int arm) { ++arms[arm].users; }
    // @func 0x00254140 WheelchairComponent::RemoveArmUser
    void RemoveArmUser(int arm) { --arms[arm].users; }
    // Sets an arm's value B, and value A too with `both` (0x00254108).
    void SetArmValue(int arm, float value, bool both);
    // Arm state byte +0x1B is 2. NOTE: meaning of the state unknown.
    // @func 0x002BCA64 WheelchairComponent::IsArmInState2
    bool IsArmInState2(int arm) const { return arms[arm].state == 2; }
    // Sets an arm's target position and the two values stored with it
    // (0x002BCA90).
    void SetArmTarget(int arm, const ape::Vec3& target, uint32_t value10, uint16_t value14);
    // A bomb pocketed with the remote: counts it in the owner's profile (up
    // to 255) and awards the trophy at
    // EntityComp.Wheelchair.Remote.BombPocket.AwardNumBombs (0x002BCADC).
    void CountPocketedBomb() const;

    uint32_t Mode() const { return (flags >> 15) & 0xFF; }
    uint32_t RemoteType() const { return (flags >> 23) & 0xFF; }

    // Flags (+0x180).
    enum Flags : uint32_t {
        kFlag_AbilitiesBlocked = 0x1,   // the chair blocked some of the owner's abilities
        kFlag_UseMask          = 0x78,  // bits 3-6. NOTE: meaning unknown
    };

    uint8_t field_18[0x48] = {};
    Arm arms[kArmCount];                          // +0x60
    ape::ApeTArray<entity::Entity*> launched{4};  // +0x148 entities the chair launched
    uint8_t field_15C[0x14] = {};
    entity::EntityDef* remoteDef = nullptr;       // +0x170 definition of the chosen remote gadget
    entity::Entity* remote = nullptr;             // +0x174 the remote gadget out now
    uint32_t field_178 = 0;                       // +0x178
    uint32_t flags = kNoRemote << 23;             // +0x180
};

} // namespace components
} // namespace sly
