// openTIT - AI driven character and definition.
#include "sly/levels/ai/AICharacter.h"

#include "sly/levels/ai/AIController.h"
#include "sly/entity/TunableBlocks.h"

#include "sly/objects/EntityPlacements.h"

#include "ape/world/ApeBase.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeRenderOutline.h"

namespace sly {
namespace levels {
namespace ai {

// @func 0x0001CD40 AICharacter::GetComponent0D
entity::EntityComponent* AICharacter::GetComponent0D()
{
    if (entity::EntityComponent* comp = GetComponent(entity::kComp_0D))
        return comp;
    return GetComponent(0x30);
}

// @func 0x0001CB78 AICharacter::SetActive
void AICharacter::SetActive(bool active)
{
    if (entity::EntityComponent* ai = GetComponent0D())
        ai->SetOption(!active);
    entity::Character::SetActive(active);
}

// @func 0x0001BF4C AICharacterDef::~AICharacterDef
// @func 0x0001BF7C AICharacterDef::~AICharacterDef (deleting)
AICharacterDef::~AICharacterDef() = default;

// @func 0x0001BFE0 CreateAICharacterDef
entity::EntityDef* CreateAICharacterDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                        const entity::EntityDefDesc& loader, const entity::EntityDef* parent)
{
    entity::CharacterDefDesc desc(loader);
    desc.geomName = loader.geomName;
    desc.templateName = loader.templateName;

    // The blocks the description points at, loaded from the tuning.
    entity::MoveSettingsBlock moveBlock;
    moveBlock.LoadDefaults();
    entity::DamageSettings damageBlock;
    damageBlock.LoadDefaults();
    entity::CameraSettingsBlock cameraBlock;
    cameraBlock.settings.Reset();
    cameraBlock.LoadDefaults();
    entity::SettingsBlockB14120 followBlock;
    followBlock.LoadDefaults();
    entity::ShoulderSettingsBlock shoulderBlock;
    shoulderBlock.LoadDefaults();
    entity::DisguiseSettingsBlock disguiseBlock;
    disguiseBlock.LoadDefaults();

    desc.Parse(root, elem, loader, parent, &moveBlock, &damageBlock, &cameraBlock, &followBlock, &shoulderBlock,
               &disguiseBlock);
    return new AICharacterDef(desc);
}

// @func 0x0001C984 AICharacterDef::Spawn
entity::Entity* AICharacterDef::Spawn(entity::EntityPlacement* placement)
{
    objects::ScriptedInstanceDesc desc(4, 0x80, InstanceName(placement), this, nullptr, "",
                                       ape::world::kWorldIdentity, ape::world::kWorldUnitScale, true, false, false,
                                       true, false, true, false, false, 0, 0xFF, 0);
    desc.typeBits[0] |= 0x18;   // character + AI character
    placement->FillInstanceDesc(desc);
    auto* character = new AICharacter(desc);
    character->OnSpawn();
    return character;
}

namespace {
// Draws one frame of the AI highlight: the object again as an additive
// overlay in the render-object colour, skipped while that colour is fully
// transparent. The callback is one-shot and removes itself afterwards;
// SetAIHighlight re-arms it. The callback context is the draw request
// (its draw parameters at +8).
// @func 0x0001CDA4 DrawAIHighlight
void DrawAIHighlight(ape::world::ApeRenderObj* object, void* context)
{
    struct HighlightContext {
        uint32_t field_0;
        uint32_t field_4;
        const ape::world::ApeDrawParams* drawParams;   // +8
    };
    const uint8_t color[4] = {ape::world::g_defaultObjectColor[0], ape::world::g_defaultObjectColor[1],
                              ape::world::g_defaultObjectColor[2], ape::world::g_defaultObjectColor[3]};
    if (color[3] != 0) {
        const auto* ctx = static_cast<const HighlightContext*>(context);
        const float width = ape::world::kWorldUnitScale.x;   // 1.0 (first float of 0x01164B30)
        ape::world::DrawObjectOutline(object, *ctx->drawParams, ape::world::OutlineStyle::Overlay, color, width);
    }
    object->SetRenderCallback(0, nullptr, nullptr, false);
}
} // namespace

// @func 0x0001CC30 SetAIHighlight
void SetAIHighlight(entity::Entity* entity, bool on, bool recurse)
{
    auto* object = static_cast<ape::world::ApeRenderObj*>(entity->object);
    if (!object)
        return;
    if (on)
        object->SetRenderCallback(0, &DrawAIHighlight, entity, recurse);
    else
        object->SetRenderCallback(0, nullptr, nullptr, recurse);
}

// @func 0x0001CCA8 SignalAIControllerOn
void SignalAIControllerOn(entity::Entity* entity)
{
    if (auto* controller = dynamic_cast<AIController*>(entity->listener))
        controller->OnEvent(1);
}

// @func 0x0001CCF4 SignalAIControllerOff
void SignalAIControllerOff(entity::Entity* entity)
{
    if (auto* controller = dynamic_cast<AIController*>(entity->listener))
        controller->OnEvent(0);
}

} // namespace ai
} // namespace levels
} // namespace sly
