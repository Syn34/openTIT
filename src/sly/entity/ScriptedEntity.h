// openTIT - Stand-ins for the scripted entity base and its definition base.
//
// Most gameplay entities in 0x00160000-0x00200000 (characters, props, alter
// egos, world objects) derive from a scripted entity (console vtable
// 0x00B126B8, constructor 0x000E02D8, code at 0x000E0xxx and 0x00737xxx in the
// entity module) and mix in the two listener interfaces; their definitions
// derive from the scripted definition base (vtable 0x00B11D98). Those bases
// are not ported yet; only what the derived classes need is modelled here.
#pragma once

#include "sly/entity/Entity.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/EntityInterfaces.h"

#include <vector>

namespace sly { struct TextField; }

namespace ape { class ApeAnimScript; class ApeAnimScriptInstance; class ApeAnimScriptState; }
namespace ape::xml { class XmlElement; }
namespace sly::objects { struct ScriptedInstanceDesc; }

namespace sly {
namespace entity {

// Scripted entity (vtable 0x00B126B8). NOTE: overrides Update, PostUpdate,
// Release, SetTimeScale, HandleMessage, Suspend/Resume and returns an anim
// script; adds three virtual slots. Its destructor has no body of its own.
class ScriptedEntity : public Entity {
public:
    ScriptedEntity() = default;
    // 0x000E01C0 (thunk 0x000E02D8): the entity base, health from the
    // description, the state flags (placement bindings, immortality from the
    // definition), the description's extra script and the lifetime script.
    explicit ScriptedEntity(const objects::ScriptedInstanceDesc& desc);
    // @func 0x00747504 ScriptedEntity::~ScriptedEntity
    // @func 0x00747530 ScriptedEntity::~ScriptedEntity (deleting)
    ~ScriptedEntity() override = default;
    // Slot 68: the entity's anim script instance.
    // @func 0x00737848 ScriptedEntity::GetAnimScript
    void* GetAnimScript() override { return animScript; }
    // Slot 24: also mirrored in the state flags (kState_Busy).
    void SetBusyFlag(bool on) override;
    // Slot 79 (+0x13C): adds `amount` (may be negative) to the health, kept
    // within 0..maxHealth.
    virtual void AddHealth(float amount);
    // Slot 80 (+0x140): no health left.
    // @func 0x00737758 ScriptedEntity::IsDead
    virtual bool IsDead() const { return health <= 0.0f; }
    // Slot 82 (+0x148): some hit category can hurt the entity.
    // @func 0x00737840 ScriptedEntity::CanBeDamaged
    virtual bool CanBeDamaged() const { return true; }
    // Slots 89-93: how projectiles hitting the entity are treated: damage
    // scale, reflection (and whether its direction is random), the reflection
    // cone angle and the speed scale of reflected projectiles.
    // @func 0x00743860 ScriptedEntity::ProjectileDamageScale
    virtual float ProjectileDamageScale() const { return 1.0f; }
    // @func 0x00743870 ScriptedEntity::ReflectsProjectiles
    virtual bool ReflectsProjectiles() { return false; }
    // @func 0x00743878 ScriptedEntity::ReflectsProjectilesRandomly
    virtual bool ReflectsProjectilesRandomly() { return false; }
    // @func 0x00743888 ScriptedEntity::ProjectileReflectAngle
    virtual float ProjectileReflectAngle() { return 0.0f; }
    // @func 0x007438A0 ScriptedEntity::ProjectileReflectVelScalar
    virtual float ProjectileReflectVelScalar() { return 1.0f; }

    bool Update(float dt) override;
    bool PostUpdate(float dt) override;
    bool Release(bool kill) override;
    void HandleMessage(const EntityMessage& msg) override;
    // Slot 32: also switches the entity's anim script to the state.
    void SetTimeScale(uint32_t value, bool children) override;
    void OnSuspend() override;
    void OnResume() override;

    // Slots 83-87: a hit of category 0..4 (pure on the console; the derived
    // classes react). NOTE: names follow the dispatch only.
    virtual void OnHitCategory0(struct EntityHitRecord& hit) { (void)hit; }
    virtual void OnHitCategory1(struct EntityHitRecord& hit) { (void)hit; }
    virtual void OnHitCategory2(struct EntityHitRecord& hit) { (void)hit; }
    virtual void OnHitCategory3(struct EntityHitRecord& hit) { (void)hit; }
    virtual void OnHitCategory4(struct EntityHitRecord& hit) { (void)hit; }

    // Takes a hit: during the physics step a deferrable hit is queued (and
    // false returned); otherwise true when the hit carries every damage bit
    // the definition asks for (0x000E0BCC).
    bool ReceiveHit(EntityHitRecord& hit);

    // Slot 81 (base 0x00737790): class bits 17/18 or a running
    // invulnerability timer.
    virtual bool IsInvulnerable() const;
    // Slot 88 (+0x160): takes `amount` damage of `type` from `source`; true
    // while the entity still has health (0x000E1738).
    virtual bool Damage(float amount, Entity* source, uint32_t type);
    // Takes the whole maximum health as damage.
    // @func 0x0074C634 ScriptedEntity::Kill
    bool Kill(Entity* source, uint32_t type) { return Damage(maxHealth, source, type); }

    // State flags (+0x178).
    enum StateFlags : uint32_t {
        kState_Defeated    = 0x00004000,  // bit 14: OnDefeated ran
        kState_Busy        = 0x00008000,  // bit 15 mirror of flags bit 3 (slot 24)
        kState_SpawnPending = 0x00020000, // bit 17: start "Spawn" on the next update
        kState_UsePlacement = 0x00080000, // bit 19: hand the placement values to the script
        kState_StageShift  = 20,          // bits 20-23: damage stage / hits taken
        kState_StageMask   = 0x00F00000,
        kState_DeathStageShift = 24,      // bits 24-27: stage at which the entity dies
        kState_Immortal    = 0x10000000,  // bit 28: health never reaches zero
        kState_Damaged     = 0x20000000,
        kState_Killed      = 0x40000000,
    };

    float maxHealth = 0.0f;                             // 0x158
    float health = 0.0f;                                // 0x15C
    float invulnerableTime = 0.0f;                      // 0x160
    // Selects the script the entity runs (any library); 0 clears it
    // (0x000E13D0).
    void SetScript(uint32_t scriptHash);
    // Runs the entity's script with the placement values (state bit 18) and
    // the given text fields bound, removed when finished with state bit 31,
    // in state 0x04B8CC42 (the "EntityMessage" script command) (0x000E1288).
    void ShowMessages(const std::vector<TextField>& texts, ape::ApeAnimScriptInstance* caller);

    ape::ApeAnimScriptInstance* animScript = nullptr;   // 0x164 (returned by slot 68)
    ape::ApeAnimScript* script = nullptr;               // 0x168
    void* field_16C = nullptr;                          // 0x16C NOTE: cleared on release
    Entity* lastAttacker = nullptr;                     // 0x170
    Entity* killer = nullptr;                           // 0x174
    uint32_t stateFlags = 0;                            // 0x178 StateFlags

    // Defeat reaction (once): "defeated" script state, statistics event 0x16
    // and a script message (0x000E0620).
    void OnDefeated();

protected:
    // Starts the lifetime script: `scriptOverride` (any library) when it
    // names another script than the definition's, else the definition's own
    // (0x000E0000).
    void StartLifetimeScript(uint32_t scriptOverride);

};

// Description of scripted definitions (EntityDefDesc + 0x30 bytes).
struct ScriptedEntityDefDesc : EntityDefDesc {
    using EntityDefDesc::EntityDefDesc;
    float field_4C = 100.0f;        // 0x4C NOTE: default of the scripted placements' +0xDC
    uint32_t lifetimeScript = 0;    // 0x50 script started for each entity (hash)
    uint32_t field_54 = 0;          // 0x54
    float stageHealth[5] = {};      // 0x58 health thresholds of the damage stages
    float invulnerableTime = 0.0f;  // 0x6C after each hit
    uint32_t field_70 = 0;          // 0x70 (definition slot 4)
    uint32_t field_74 = 0;          // 0x74 (definition slot 5)
    uint16_t damageFlags = 0;       // 0x78 bits 4-15 (see ScriptedEntityDef::damageFlags)
    uint16_t hitMask = 0;           // 0x7A

    // Inherits the loader's fields and reads the scripted attributes; a
    // scripted `parent` ("from") supplies the defaults (0x000C3910).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
};

// Scripted entity definition (vtable 0x00B11D98, slot 7 Spawn is pure).
class ScriptedEntityDef : public EntityDef {
public:
    // Copies the description and looks the lifetime script up in every
    // library (0x000C2E8C).
    explicit ScriptedEntityDef(const ScriptedEntityDefDesc& desc);
    // @func 0x007437D0 ScriptedEntityDef::~ScriptedEntityDef
    // @func 0x00743800 ScriptedEntityDef::~ScriptedEntityDef (deleting)
    ~ScriptedEntityDef() override = default;
    // @func 0x007376D8 ScriptedEntityDef::DefSlot4
    uint32_t DefSlot4() const override { return field_B4; }
    // @func 0x007376E0 ScriptedEntityDef::DefSlot5
    uint32_t DefSlot5() const override { return field_B8; }

    float field_8C = 100.0f;                    // 0x8C
    ape::ApeAnimScript* lifetimeScript = nullptr;   // 0x90
    uint32_t lifetimeScriptName = 0;            // 0x94
    uint32_t field_98 = 0;                      // 0x98
    float stageHealth[5] = {};                  // 0x9C health thresholds of the damage stages
    float invulnerableTime = 0.0f;              // 0xB0 after each hit
    uint32_t field_B4 = 0;                      // 0xB4 (returned by slot 4)
    uint32_t field_B8 = 0;                      // 0xB8 (returned by slot 5)
    // 0xBC bits 4-7 stage count, 11 message, 12 busy on hit, 14 hit counting,
    // 15 default of the scripted placements' +0xE8.
    uint16_t damageFlags = 0;
    uint16_t hitMask = 0;                       // 0xBE damage bits a hit must carry to count

protected:
    // NOTE: for subclasses whose console constructors are not ported yet.
    ScriptedEntityDef() = default;
};

} // namespace entity
} // namespace sly
