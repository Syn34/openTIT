// openTIT - AI driven characters: the character class and definition the
// level AI spawns (vtables 0x00B0DE40 and 0x00B0DE10).
#pragma once

#include "sly/entity/Character.h"

namespace sly {
namespace levels {
namespace ai {

// Character whose AI component may also be component type 0x30.
// NOTE: class name unknown.
class AICharacter : public entity::Character {
public:
    explicit AICharacter(const objects::ScriptedInstanceDesc& desc) : entity::Character(desc) {}
    // @func 0x00733EFC AICharacter::~AICharacter
    // @func 0x00738864 AICharacter::~AICharacter (deleting)
    ~AICharacter() override = default;
    // AI characters always take part in interactions.
    // @func 0x0073885C AICharacter::InteractionNeeds
    uint32_t InteractionNeeds(int kind, Entity* other) override { (void)kind; (void)other; return 1; }
    entity::EntityComponent* GetComponent0D() override;
    // Switching the character off turns its AI option on and vice versa.
    void SetActive(bool active) override;
};

// Definition that spawns AICharacter (0x550 bytes).
class AICharacterDef : public entity::CharacterDef {
public:
    explicit AICharacterDef(const entity::CharacterDefDesc& desc) : CharacterDef(desc) {}
    ~AICharacterDef() override;
    // Slot 7: like CharacterDef::Spawn, with the AI type bit added and an
    // AICharacter built.
    entity::Entity* Spawn(entity::EntityPlacement* placement) override;
};

// Definition loader of the AI character element 0xF004220B (0x0001BFE0):
// a character definition (CreateCharacterDef's parsing and tuning blocks)
// that spawns AICharacter.
entity::EntityDef* CreateAICharacterDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                        const entity::EntityDefDesc& loader, const entity::EntityDef* parent);

// Turns the AI highlight of `entity` on or off: a draw callback on its
// world object (applied to the object's render children with `recurse`)
// (0x0001CC30).
void SetAIHighlight(entity::Entity* entity, bool on, bool recurse);

// Event 1 / 0 to the AI controller listening to `entity` (its slot 11).
void SignalAIControllerOn(entity::Entity* entity);
void SignalAIControllerOff(entity::Entity* entity);

} // namespace ai
} // namespace levels
} // namespace sly
