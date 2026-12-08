// openTIT - <Combat> component (type 3, vtable 0x00B1C050, 0xBC bytes): the
// owner's six attacks (looked up by name in the attack registry) and its hit
// reactions by type (reaction registry), with the combat state the
// character code drives.
#pragma once

#include "sly/components/CombatDefs.h"
#include "sly/components/CombatHitVolume.h"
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
    // TODO(0x002794F0 CombatComponent::Update).
    // Slot 4: back to idle: a reaction that drives an FX mode ends it, the
    // hit volumes go, the attack's layer and every animation sound stop,
    // the combat script ends and the combat state is cleared (0x002766A8).
    void ResetState() override;
    // Runs `scriptHash` from the owner's script library as the combat script
    // (one frame of it at once) and returns it. A running script is sent to
    // "End" and let go first when a new one starts or `restart` is set; a
    // zero hash keeps the current one (0x00274EB0). The script's int
    // variable 0x25431D90 receives the collision group of the owner's
    // physics component.
    ape::ApeAnimScriptInstance* PlayScript(uint32_t scriptHash, bool restart);
    // Pad rumble for a player character owner (0x00279414).
    void Rumble(float strength, float duration) const;
    // Hit volumes: every one is taken out of its physics world and dropped
    // (0x00275030), or only the one following `part` (0x0027B530).
    void RemoveAllHitVolumes();
    void RemoveHitVolume(uint32_t part);
    // Puts a hit volume of `shape` on the owner's locator or bone `part`,
    // placed by `offset` relative to it, dealing `damage` (0x00278830).
    // Nothing happens while Combat.Mode bit 0 is clear, with four volumes
    // already up or for a shape of no size. The volume takes the owner's
    // collision group; its layer is the attack layer (10 for players, 11
    // otherwise, or the owner's own layer for attacks with flag bit 13) or,
    // for AI characters, the one their controller asks for. The entities
    // hit so far are forgotten.
    void AddHitVolume(const CombatAttack::VolumeShape& shape, const HitVolumeDamage& damage,
                      const ape::Matrix34& offset, uint32_t part, HitVolumeFilter filter = nullptr,
                      void* filterData = nullptr);
    // Moves every hit volume with its bone (optionally with a new `offset`
    // and, for all of them, a new `shape`) and lets each hit what it
    // touches; true when any volume touched something (0x00278000).
    bool UpdateHitVolumes(float dt, const ape::Matrix34* offset = nullptr,
                          const CombatAttack::VolumeShape* shape = nullptr);
    int HitVolumeCount() const { return int((field_28 >> 7) & 0xF); }
    // The first target of the owner's targeting list (kind 0) that the
    // attack being performed would finish: an opposing character whose aim
    // point the hit volume touches, whose health is at most the attack's
    // minimum damage and whose AI takes hits (0x00279158).
    entity::Entity* FindFinishableTarget() const;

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
    // 0x88 the attack being performed (CombatAttack*) and 0x8C the hit
    // reaction being played (CombatReaction*). NOTE: kept as an array for
    // the users that clear them by index.
    void* field_88[2] = {};
    // 0x90 the attacks' hit volumes; their count is bits 7-10 of field_28.
    static constexpr int kMaxHitVolumes = 4;
    HitVolume* hitVolumes[kMaxHitVolumes] = {};
    // 0xA0 entities the hit volumes have hit (each once; nulled when a new
    // volume comes up).
    ape::ApeTArray<entity::Entity*> hitEntities{4};
    ape::ApeAnimScriptInstance* script = nullptr;   // 0xB4 let go with the component
    uint32_t voice = 0;                   // 0xB8
};

} // namespace components
} // namespace sly
