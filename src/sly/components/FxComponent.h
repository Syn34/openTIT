// openTIT - <FX> component (type 0x17, vtable 0x00B1C788, 0x170 bytes): the
// visual "power" states of an entity - cloak, electricity, fire, poison, ice
// and slow time - plus a glow effect.
//
// The component is in one mode at a time (0 none, 1 cloak, 2 electricity,
// 3 fire, 4 poison, 5 ice, 6 glow, 7 slow time, 8 the owner's own geometry
// definition). A mode change is requested with SetMode and carried out by
// ApplyMode, at once or (for modes with an effect definition) from the
// component sync list. Each effect has a world object - a placed instance
// of that name, or a new instance of the geometry definition of that name -
// and an effect definition. While cloaked or slowing time, a player
// character pays for the power from its meter.
#pragma once

#include "sly/components/ComponentDescs.h"
#include "sly/entity/Entity.h"

#include <cstdint>

namespace ape { class ApeAnimScriptInstance; namespace world { class ApeObj; class ApeDef; } }

namespace sly {
namespace components {

class FxComponent : public entity::EntityComponent {
public:
    enum Mode : uint32_t {
        kMode_None        = 0,
        kMode_Cloak       = 1,
        kMode_Electricity = 2,
        kMode_Fire        = 3,
        kMode_Poison      = 4,
        kMode_Ice         = 5,
        kMode_Glow        = 6,
        kMode_SlowTime    = 7,
        kMode_OwnGeometry = 8,
    };
    static constexpr int kPowerCount = 5;    // cloak .. ice (modes 1-5)

    explicit FxComponent(const FxComponentDesc* desc);
    ~FxComponent() override;

    // Slot 6: runs the power timer; a player pays for cloak and slow time
    // from the meter and drops back to mode 0 when it runs dry or the
    // power's timeout has passed.
    void Update(float dt) override;
    // Slot 9: carries out a deferred mode switch (component sync list).
    void Slot9() override;
    // Slots 12 / 14: passed on to the world object of the current mode.
    void SetVisible(bool visible, bool immediate) override;
    void SetAlpha(uint8_t alpha, bool children) override;

    // 0x00276558: requests mode `mode` (0-31). The switch happens at once,
    // or (while deferred switching is on and either mode is in modeMask)
    // when the component sync list runs. Characters entering modes 2 and 4
    // are made opaque.
    void SetMode(uint32_t mode);
    // 0x00275110: carries out the requested mode switch: ends the current
    // mode (effect, script, swapped geometry, world speed) and starts the
    // requested one, restarting the power timer.
    void ApplyMode();

    uint32_t CurrentMode() const { return (state >> 25) & 0x1F; }
    uint32_t RequestedMode() const { return (state >> 20) & 0x1F; }
    // Bits 30-31 of the state word: 1 while a timed power runs.
    uint32_t Phase() const { return state >> 30; }
    static constexpr uint32_t kState_Pending = 0x00080000u;

    // One power effect: the script it runs, its world object (copied by the
    // delayed copies effect), its effect geometry (worn by the owner while
    // the power runs) and the handle of the FX manager effect.
    struct Effect {
        ape::ApeAnimScriptInstance* script = nullptr;   // +0x00
        ape::world::ApeObj* object = nullptr;           // +0x04 (holds a reference)
        ape::world::ApeDef* def = nullptr;              // +0x08
        uint32_t fxHandle = 0;                          // +0x0C
    };

    // State word (+0x18): bits 25-29 the current mode, bits 20-24 the
    // requested mode, bit 19 a request is pending, bits 30-31 the phase.
    uint32_t state = 0;                       // +0x18
    // +0x1C: bit n set when mode n has an effect definition (those switch
    // through the sync list).
    uint32_t modeMask = 0;
    float timer = 0.0f;                       // +0x20 time in the current power
    float timeout = 0.0f;                     // +0x24 negative: no limit
    ape::world::ApeDef* ownerDef = nullptr;   // +0x28 the owner's geometry definition (reference)
    uint32_t field_2C[2] = {};                // +0x2C
    // +0x34 Havok bone map of the effect geometry the owner wears (owned;
    // handed to the owner's animation controller).
    uint16_t* boneMap = nullptr;
    Effect effects[kPowerCount];              // +0x38 cloak, electricity, fire, poison, ice
    // The glow (mode 6): a world object drawn into the motion trail effect.
    struct Glow {
        uint32_t field_00 = 0;                         // +0x88
        ape::world::ApeObj* object = nullptr;          // +0x8C (holds a reference)
        uint32_t fxHandle = 0;                         // +0x90
        uint32_t field_0C = 0;                         // +0x94
    } glow;
    uint32_t field_98[2] = {};                // +0x98
    ape::world::ApeObj* ownObject = nullptr;  // +0xA0 object of mode 8
    uint32_t ownFxHandle = 0;                 // +0xA4
    // +0xB0 copy of the description: the five powers and the cloak cost.
    PowerFx cloak;                            // +0xB0
    float cloakPowerCost = 0.0f;              // +0xC0 meter per second
    PowerFx electricity;                      // +0xC4
    PowerFx fire;                             // +0xD4
    PowerFx poison;                           // +0xE4
    PowerFx ice;                              // +0xF4
    uint32_t glowObjName = 0;                 // +0x110
    float glow84 = 0.0f;                      // +0x114
    ape::Vec3 glowScale = {0.0f, 0.0f, 0.0f, 0.0f};   // +0x120
    float colorScale[4] = {};                 // +0x130
    bool glowB0 = false;                      // +0x140
    bool glowB1 = false;                      // +0x141
    float slowTimeRadius = 0.0f;              // +0x150
    float slowTimeTimeout = 0.0f;             // +0x154
    float slowTimeScale = 0.0f;               // +0x158
    float slowTimePowerCost = 0.0f;           // +0x15C meter per second
    uint32_t slowTimeHashD0 = 0;              // +0x160
    float slowTimeD4 = 0.0f;                  // +0x164
    float slowTimeD8 = 0.0f;                  // +0x168

private:
    // World object of the current mode, null when the mode has none.
    ape::world::ApeObj* CurrentObject() const;
    // Puts the owner back into its own geometry definition after a power
    // that swapped it (the bone map goes back to the definition's).
    void RestoreOwnerGeometry(const Effect& effect);
    // The power's effect geometry on the owner, its script and the delayed
    // copies of its world object.
    void StartPower(Effect& effect, const PowerFx& power);
    void EndPower(Effect& effect);
    // Drains `costPerSecond * dt` from the owner's player meter and drops to
    // mode 0 once it is empty (players only).
    void PayFromMeter(float costPerSecond, float dt);
};

} // namespace components
} // namespace sly
