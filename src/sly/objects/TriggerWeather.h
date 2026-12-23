// openTIT - Weather trigger volumes: switch the weather script while a
// player is inside.
//
// Vtables: definition 0x00B1AE70, entity 0x00B1AEA0.
#pragma once

#include "ape/core/ApeString.h"
#include "sly/objects/Trigger.h"

#include <cstdint>

namespace ape { class ApeAnimScript; class ApeAnimScriptInstance; }

namespace sly {
namespace objects {

constexpr uint32_t kDefClass_WeatherTrigger = 0x20000000;
constexpr uint32_t kAttr_WeatherScript = 0xF988A90E;     // NOTE: name unknown (script of the default library)
constexpr uint32_t kAttr_WeatherBlendTime = ape::NameHash("GridSize");  // NOTE: name unknown (seconds, default 15)

struct WeatherTriggerDefDesc : TriggerDefDesc {
    uint32_t script = 0;         // 0x54
    float blendTime = 15.0f;     // 0x58
    explicit WeatherTriggerDefDesc(const EntityDefDesc& loader);
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
};

class WeatherTriggerDef : public TriggerDef {
public:
    explicit WeatherTriggerDef(const WeatherTriggerDefDesc& desc);
    Entity* Spawn(EntityPlacement* placement) override;
    // The member-wise destruction is TriggerDef::~TriggerDef (its copies are
    // tagged there); the deleting variant returns the block to the bucket
    // allocator.
    // @func 0x0075BABC WeatherTriggerDef::~WeatherTriggerDef (deleting)
    ~WeatherTriggerDef() override = default;

    ape::ApeAnimScript* script = nullptr;   // 0xB0 looked up in the default library
    // 0xB4 NOTE: named after the attribute's guessed meaning; the trigger
    // uses it as the spacing of its 3x3x3 grid of weather scripts.
    float blendTime = 15.0f;
};

class WeatherTrigger : public TriggerBase {
public:
    explicit WeatherTrigger(const TriggerInstanceDesc& desc);
    // Nothing of its own to release (the base destructor does the work).
    // @func 0x0075BC54 WeatherTrigger::~WeatherTrigger (deleting)
    ~WeatherTrigger() override = default;
    bool Release(bool immediate) override;
    bool IsDebugDisplayed() const override;
    // The weather follows the camera: a 3x3x3 grid of the definition's
    // script, one instance per cell, centred on the cell the camera is in.
    // Leaving the centre cell moves the grid by one cell (the instances
    // that fall off are reused for the new cells); a jump further away
    // lays the whole grid out again.
    bool Update(float dt) override;
    // A player entering takes the weather over from the weather trigger it
    // was in before; leaving hands it back to another weather trigger the
    // entity is still in.
    void OnEnter(Entity* entity) override;
    void OnExit(Entity* entity) override;

private:
    using ScriptInstance = ape::ApeAnimScriptInstance;
    // Fills the empty cells around the camera.
    void SpawnWeather(Entity* entity);
    // Ends every instance of the grid (they finish on their own).
    void EndWeather();
    // Another weather trigger watching `entity`, null if none.
    WeatherTrigger* OtherWeatherTrigger(Entity* entity) const;
    ape::Vec3 CellPosition(int x, int y, int z) const;
    void MoveToCell(ScriptInstance* instance, int x, int y, int z) const;

    ScriptInstance* m_scripts[3][3][3] = {};     // 0x1AC [x][y][z], cell offsets -1..1
    ScriptInstance* m_moved[3][3][3] = {};       // 0x218 scratch grid of Update
    ape::Vec3 m_origin{};                        // 0x290 centre of the grid
    bool m_active = false;                       // 0x2A0 a player is inside
};

EntityDef* CreateWeatherTriggerDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                   const EntityDefDesc& loader, const EntityDef* parent);

} // namespace objects
} // namespace sly
