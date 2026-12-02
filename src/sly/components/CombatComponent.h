// openTIT - <Combat> component (type 3, vtable 0x00B1C050, 0xBC bytes): the
// owner's six attacks (looked up by name in the attack registry) and its hit
// reactions by type (reaction registry), with the combat state the
// character code drives.
#pragma once

#include "sly/components/CombatDefs.h"
#include "sly/components/ComponentDescs.h"
#include "sly/entity/Entity.h"

#include "ape/memory/ApeTArray.h"

namespace ape { class ApeAnimScriptInstance; }

namespace sly {
namespace components {

class CombatComponent : public entity::EntityComponent {
public:
    static constexpr int kAttackCount = 6;

    // 0x0025FE94
    explicit CombatComponent(const CombatComponentDesc* desc);
    ~CombatComponent() override;
    // Slot 2: the combat state block (+0x18).
    // @func 0x007630BC CombatComponent::DataBlockA
    void* DataBlockA() override { return &state; }
    // 0x00276978: the attack slot (0-5) of an attack kind (0-7; 0xFF: none).
    // Characters whose physics component is in movement mode 2 use the
    // second group of attacks. NOTE: which mode 2 is (water or wall
    // climbing) is not established.
    uint8_t AttackSlot(uint32_t kind) const;
    // NOTE: the mode requests once listed here (0x00276558/0x00275110) belong
    // to the FX component (FxComponent.h).
    // TODO(0x002766A8 CombatComponent slot 4), TODO(0x002794F0 CombatComponent::Update).
    // Runs `scriptHash` from the owner's script library as the combat script
    // (one frame of it at once) and returns it. A running script is sent to
    // "End" and let go first when a new one starts or `restart` is set; a
    // zero hash keeps the current one (0x00274EB0). The script's int
    // variable 0x25431D90 receives the collision group of the owner's
    // physics component.
    ape::ApeAnimScriptInstance* PlayScript(uint32_t scriptHash, bool restart);
    // Pad rumble for a player character owner (0x00279414).
    void Rumble(float strength, float duration) const;

    uint32_t state = 0;                   // 0x18 combat state block
    uint32_t field_1C = 0;                // 0x1C
    uint32_t field_20 = 0;                // 0x20
    uint32_t field_24 = 0;                // 0x24
    uint32_t field_28 = 0x10000;          // 0x28
    uint32_t field_2C[5] = {};            // 0x2C
    float value44 = 1.0f;                 // 0x44 CombatComponentDesc::value2C
    CombatAttack* attacks[kAttackCount] = {};   // 0x48 attack records (registry 0x0105752C)
    uint32_t field_60[4] = {};            // 0x60
    ape::ApeTSortedMap<CombatReaction*> reactions{0x10};   // 0x70 reaction type -> reaction
    uint32_t field_88[6] = {};            // 0x88
    ape::ApeTArray<uint32_t> field_A0{4}; // 0xA0 NOTE: element type unknown (4 bytes)
    ape::ApeAnimScriptInstance* script = nullptr;   // 0xB4 let go with the component
    uint32_t voice = 0;                   // 0xB8
};

} // namespace components
} // namespace sly
