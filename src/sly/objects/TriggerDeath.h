// openTIT - Death trigger volumes: characters that enter die (fall, drown,
// burn, ...), optionally only in one physics state.
//
// Definition vtable 0x00B1A418, placement 0x00B1A448, entity 0x00B1A460.
#pragma once

#include "ape/core/ApeString.h"
#include "sly/objects/Trigger.h"

#include <cstdint>

namespace sly { namespace audio { struct SoundName; } }

namespace sly {
namespace objects {

// Def class / placement flag of death triggers.
constexpr uint32_t kTrigType_Death = 0x10000000;

constexpr uint32_t kAttr_DeathType     = ape::NameHash("DeathType");  // NOTE: name unknown (hash of the death kind)
constexpr uint32_t kAttr_DamageAmount  = ape::NameHash("DamageAmount");
// NOTE: the five flags below have no recovered names.
constexpr uint32_t kAttr_DeathFlag0 = ape::NameHash("ForceDeath");
constexpr uint32_t kAttr_DeathForceRewind = ape::NameHash("ForceRewind");
constexpr uint32_t kAttr_DeathFlag2 = 0x945416B0;
constexpr uint32_t kAttr_DeathFlag3 = 0xF1D47360;
constexpr uint32_t kAttr_DeathFlag4 = 0xF403C89E;

// Death kinds (table 0x00AD3654): drowning (plays the two splash sounds), the fall off
// a cliff (the default), then reactions that come as a fatal hit.
constexpr uint32_t kDeathTypes[6] = {
    ape::NameHash("Water"), ape::NameHash("Cliff"), ape::NameHash("Electric"),
    ape::NameHash("Fire"),  ape::NameHash("Poison"), ape::NameHash("Ice"),
};
constexpr uint32_t kDefaultDeathType = ape::NameHash("Cliff");

class DeathTriggerDef : public TriggerDef {
public:
    DeathTriggerDef(const TriggerDefDesc& desc, uint32_t deathType, uint32_t scriptName,
                    int physicsState, float damage, bool flag0, bool flag1);
    Entity* Spawn(EntityPlacement* placement) override;
    // The member-wise destruction is TriggerDef::~TriggerDef (its copies are
    // tagged there); the deleting variant returns the block to the bucket
    // allocator.
    // @func 0x0075B4B8 DeathTriggerDef::~DeathTriggerDef (deleting)
    ~DeathTriggerDef() override = default;

    uint32_t deathType = kDefaultDeathType; // 0xB0
    uint32_t scriptName = 0;                // 0xB4 "ScriptLifetime"
    void* script = nullptr;                 // 0xB8 the script, looked up at load
    int physicsState = -1;                  // 0xBC
    float damage = 0.0f;                    // 0xC0
    bool flag0 = false;                     // 0xC4 bit 31 (attribute "ForceRewind")
    bool flag1 = false;                     // 0xC4 bit 30 (attribute 0xF403C89E)
};

class DeathTriggerPlacement : public TriggerPlacement {
public:
    explicit DeathTriggerPlacement(const char* placementName);
    // @func 0x00759A40 DeathTriggerPlacement::~DeathTriggerPlacement
    // @func 0x0075B510 DeathTriggerPlacement::~DeathTriggerPlacement (deleting)
    ~DeathTriggerPlacement() override = default;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;

    uint32_t deathType = 0;     // 0xBC
    int physicsState = -1;      // 0xC0
    float damage = 0.0f;        // 0xC4
    bool deathFlags[5] = {};    // 0xC8 bits 31..27
};

struct DeathTriggerInstanceDesc : TriggerInstanceDesc {
    DeathTriggerInstanceDesc(const char* instanceName, DeathTriggerDef* ownerDef);
    uint32_t deathType = kDefaultDeathType; // 0x9C
    int physicsState = -1;                  // 0xA0
    float damage = 0.0f;                    // 0xA4
    bool flags[5] = {};                     // 0xA8 bits 31..27
};

class DeathTrigger : public TriggerBase {
public:
    explicit DeathTrigger(const DeathTriggerInstanceDesc& desc);
    ~DeathTrigger() override;

    bool Update(float dt) override;
    void SetEnabled(bool enabled) override;
    bool IsDebugDisplayed() const override;
    // Kills what enters (characters in the required physics state only):
    // falls and physics deaths of characters with their own reactions play
    // them, other characters go to the dying state with the trigger's flags
    // and damage, and every other kind of death or entity takes a fatal hit.
    void OnEnter(Entity* entity) override;

private:
    // The top of the volume, or for sphere and box volumes the height where
    // a vertical ray through the character meets its surface.
    float SurfaceHeight(const Entity* character) const;
public:

private:
    void* m_script = nullptr;                  // 0x1AC script instance of the definition
    audio::SoundName* m_splashSound = nullptr;   // 0x1B0 (kind 0 only)
    audio::SoundName* m_splashSound2 = nullptr;  // 0x1B4
    uint32_t m_deathKind = 1;                  // 0x1B8 index into kDeathTypes
    int m_physicsState = -1;                   // 0x1BC
    float m_damage = 0.0f;                     // 0x1C0
    bool m_flags[5] = {};                      // 0x1C4 bits 31..27
};

EntityDef* CreateDeathTriggerDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                 const EntityDefDesc& loader, const EntityDef* parent);
EntityPlacement* ParseDeathTriggerPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                            const char* name);

} // namespace objects
} // namespace sly
