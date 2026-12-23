// openTIT - The radar's path guide markers: their definition (0x0020A0F0 /
// 0x0020A298, vtable 0x00B19378) and entity (0x0020A688-0x0020BB9C, vtable
// 0x00B193C8).
#include "sly/entity/MiscEntities.h"
#include "ape/core/ApeString.h"

#include "sly/components/ComponentHooks.h"
#include "sly/entity/EntityHooks.h"
#include "sly/game/SlyGame.h"
#include "sly/objects/EntityPlacements.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/level/ApeGui.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeWorldMath.h"
#include "ape/xml/ApeXml.h"

#include <algorithm>
#include <cmath>
#include "agl/AglRenderTarget.h"
#include "ape/world/ApeProcAnim.h"
#include "sly/tuning/ScoreMarkerTuning.h"

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kAttr_4C = 0x3D6A1C6Cu;
constexpr uint32_t kAttr_AttachName = 0xBD10D20Cu;
constexpr uint32_t kAttr_LabelColor = 0xC9796122u;
constexpr uint32_t kAttr_Script = ape::NameHash("ScriptLifetime");
constexpr uint32_t kAttr_ScaleDistMin = ape::NameHash("ScaleDistMin");
constexpr uint32_t kAttr_ScaleDistMax = ape::NameHash("ScaleDistMax");
constexpr uint32_t kAttr_ScaleMin = ape::NameHash("ScaleMin");
constexpr uint32_t kAttr_ScaleMax = ape::NameHash("ScaleMax");
constexpr uint32_t kAttr_NoScale = ape::NameHash("noScale");
constexpr uint32_t kAttr_InheritRot = ape::NameHash("inheritRot");
constexpr uint32_t kAttr_SpinRate = 0x291411AEu;
constexpr uint32_t kAttr_72 = 0xD41AD6F9u;
constexpr uint32_t kVar_Transform = ape::NameHash("FooterMatrix");  // matrix variable of the guide script
constexpr int kCallbackList_Guide = 10;
constexpr float kDegToRad = 0.017453292f;

const ape::Matrix34 kIdentity{
    {1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};

// Rotation (x, y, z, w) of XYZ Euler angles in radians.
ape::Quat QuatFromEuler(float x, float y, float z)
{
    const float cx = ape::FastCos(x * 0.5f), sx = ape::FastSin(x * 0.5f);
    const float cy = ape::FastCos(y * 0.5f), sy = ape::FastSin(y * 0.5f);
    const float cz = ape::FastCos(z * 0.5f), sz = ape::FastSin(z * 0.5f);
    ape::Quat q;
    q.x = sy * sz * cx + cy * cz * sx;
    q.y = cz * sy * cx + cy * sz * sx;
    q.z = cy * sz * cx - cz * sy * sx;
    q.w = cy * cz * cx - sy * sz * sx;
    return q;
}
} // namespace

// -- definition -------------------------------------------------------------------

// The class defaults (inline in the factory): the loader's names, flag 0
// and the registry word.
EntityDefB19378Desc::EntityDefB19378Desc(const EntityDefDesc& loader)
{
    name = loader.name;
    geomName = loader.geomName;
    templateName = loader.templateName;
    registryFlags = EntityDefB19378::kRegistryWord;
    flags[0] = true;
}

void EntityDefB19378Desc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                                const EntityDef* parent)
{
    (void)root;   // only quoted by the warnings (stripped)
    InheritDefDesc(loader, *this);
    flags[0] = true;

    // Defaults: the class's, or another guide definition's (a parent of
    // another class only draws a warning).
    EntityDefB19378Desc defaults(loader);
    bool flag72Default = false;
    if (parent && (parent->registryFlags & EntityDefB19378::kRegistryWord)) {
        const auto* guide = static_cast<const EntityDefB19378*>(parent);
        // NOTE: the console reads +0xCC of the object at the parent's +0x8C,
        // which the definition always leaves null.
        defaults.field_4C = 0;
        defaults.attachName = guide->attachName;
        defaults.labelColor = guide->labelColor;
        // NOTE: a parent's script gives the hash of an empty name (none).
        defaults.script = 0;
        defaults.scaleDistMin = guide->scaleDistMin;
        defaults.scaleDistMax = guide->scaleDistMax;
        defaults.scaleMin = guide->scaleMin;
        defaults.scaleMax = guide->scaleMax;
        defaults.noScale = guide->noScale;
        defaults.inheritRot = guide->inheritRot;
        flag72Default = guide->field_B2;
    }
    elem->GetHash(kAttr_4C, &field_4C, defaults.field_4C);
    elem->GetHash(kAttr_AttachName, &attachName, defaults.attachName);
    elem->GetHash(kAttr_LabelColor, &labelColor, defaults.labelColor);
    elem->GetHash(kAttr_Script, &script, defaults.script);
    elem->GetFloat(kAttr_ScaleDistMin, &scaleDistMin, defaults.scaleDistMin);
    elem->GetFloat(kAttr_ScaleDistMax, &scaleDistMax, defaults.scaleDistMax);
    elem->GetFloat(kAttr_ScaleMin, &scaleMin, defaults.scaleMin);
    elem->GetFloat(kAttr_ScaleMax, &scaleMax, defaults.scaleMax);
    elem->GetBool(kAttr_NoScale, &noScale, defaults.noScale);
    elem->GetBool(kAttr_InheritRot, &inheritRot, defaults.inheritRot);
    // NOTE: the spin rate never comes from the parent.
    elem->GetFloat(kAttr_SpinRate, &spinRate, 10.0f);
    elem->GetBool(kAttr_72, &field_72, flag72Default);
}

// @func 0x0020A0F0 EntityDefB19378::EntityDefB19378
EntityDefB19378::EntityDefB19378(const EntityDefB19378Desc& desc)
    : EntityDef(desc), attachName(desc.attachName), labelColor(desc.labelColor), scaleDistMin(desc.scaleDistMin),
      scaleDistMax(desc.scaleDistMax), scaleMin(desc.scaleMin), scaleMax(desc.scaleMax), spinRate(desc.spinRate),
      noScale(desc.noScale), inheritRot(desc.inheritRot), field_B2(desc.field_72)
{
    if (ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0))
        script = library->FindScript(desc.script);
}

// @func 0x00759328 EntityDefB19378::~EntityDefB19378
// @func 0x00759358 EntityDefB19378::~EntityDefB19378 (deleting)
EntityDefB19378::~EntityDefB19378() = default;

// @func 0x0020A298 CreateEntityDefB19378
EntityDef* CreateEntityDefB19378(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                                 const EntityDef* parent)
{
    EntityDefB19378Desc desc(loader);
    desc.Parse(root, elem, loader, parent);
    return new EntityDefB19378(desc);
}

// @func 0x0020A9C8 EntityDefB19378::Spawn
Entity* EntityDefB19378::Spawn(EntityPlacement* placement)
{
    objects::InstanceDescB193A8 desc(-1.0f, -1.0f, 0, 0, InstanceName(placement), this, nullptr, "",
                                     ape::world::kWorldIdentity, ape::world::kWorldUnitScale, false, false, false,
                                     true, true, false, false, false, 0, 0xFF, 0);
    desc.typeBits[2] |= 0x80u;
    desc.flags |= 0x280u;
    placement->FillInstanceDesc(desc);
    auto* guide = new ScriptedObjectB193C8(desc);
    guide->OnSpawn();
    return guide;
}

// -- the guide ----------------------------------------------------------------------

// @func 0x0020A688 ScriptedObjectB193C8::ScriptedObjectB193C8
ScriptedObjectB193C8::ScriptedObjectB193C8(const objects::InstanceDescB193A8& desc)
    : Entity(desc), field_1B0(static_cast<ape::ApeGuiObject*>(desc.label))
{
    guideFlags = desc.field_94 ? 0 : kGuide_Shown;
    const auto* guideDef = static_cast<const EntityDefB19378*>(def);
    projector = GetComponent(kComp_14);
    if (object && object->GetRenderNode())
        components::RenderNodeBoundsSetFlag20(object);

    if (guideDef->script) {
        auto* script = StartScript(guideDef->script, 0, true);
        animScript = script;
        if (script) {
            ape::ApeAnimScriptVar* var = script->FindVar(kVar_Transform);
            if (var && var->GetType() == ape::AnimScriptVarType::Matrix)
                static_cast<ape::ApeAnimScriptMatrixVar*>(var)->SetMatrix(desc.transform);
            script->SetRemoveWhenFinished(false);   // it stays as long as the guide does
        }
    }

    if (field_1B0) {
        if (guideDef->attachName != 0) {
            labelObject = EntityFindObject(this, guideDef->attachName);
            if (!labelObject)
                labelBone = FindBone(guideDef->attachName);
        }
        // NOTE: the console's fallback colour (0x01164CA0) is set at run time;
        // opaque white stands in.
        static const uint8_t kFallback[4] = {0xFF, 0xFF, 0xFF, 0xFF};
        uint8_t color[4];
        components::NamedHudColor(guideDef->labelColor, kFallback, color);
        field_1B0->SetColor(ape::xml::Color8{color[0], color[1], color[2], color[3]});
    }
}

// @func 0x0020AD00 ScriptedObjectB193C8::Update
bool ScriptedObjectB193C8::Update(float dt)
{
    AddToInstanceRenderList(this);
    Entity::Update(dt);
    if (!projector)
        return true;

    // The projector's place: its offset in the guide's frame.
    const ape::Vec3 offset = ProjectorOffset(projector);
    ape::Vec3 position;
    position.x = transform.xAxis.x * offset.x + transform.yAxis.x * offset.y + transform.zAxis.x * offset.z +
                 transform.translation.x;
    position.y = transform.xAxis.y * offset.x + transform.yAxis.y * offset.y + transform.zAxis.y * offset.z +
                 transform.translation.y;
    position.z = transform.xAxis.z * offset.x + transform.yAxis.z * offset.y + transform.zAxis.z * offset.z +
                 transform.translation.z;
    position.pad = 0.0f;

    // Its turn: its own angles with the spin about the up axis, then the
    // guide's rotation.
    const ape::Vec3 angles = ProjectorAngles(projector);
    ape::Matrix34 turn;
    ape::Matrix34FromQuat(turn, QuatFromEuler(angles.x * kDegToRad, (angles.y + spin) * kDegToRad,
                                              angles.z * kDegToRad),
                          {0.0f, 0.0f, 0.0f, 0.0f});
    ape::Matrix34 rotation = transform;
    rotation.translation = {0.0f, 0.0f, 0.0f, 0.0f};
    ape::Matrix34PreMultiply(rotation, turn);
    ape::Quat orientation;
    ape::QuatFromMatrix34(orientation, rotation);
    ProjectorSetPose(projector, position, ape::Vec4{orientation.x, orientation.y, orientation.z, orientation.w});

    spin += dt * static_cast<const EntityDefB19378*>(def)->spinRate;
    return true;
}

// @func 0x0020B060 ScriptedObjectB193C8::UpdateFade
void ScriptedObjectB193C8::UpdateFade()
{
    constexpr uint8_t kGameState_Play = 2;
    if (projector) {
        const bool shown = (guideFlags & kGuide_Shown) != 0;
        projector->SetVisible(shown, true);
        if (!shown)
            ProjectorSetAlpha(projector, 0.0f);
    }
    Entity::UpdateFade();

    if ((flags & kEnt_Visible) && object) {
        // The marker at its offset from the anchor, in the anchor's frame.
        const auto* guideDef = static_cast<const EntityDefB19378*>(def);
        const float* tuned = guideDef->field_B2 ? g_markerTriggerJobOffset.Get() : g_markerOffset.Get();
        const ape::Vec3 offset{tuned[0], tuned[1], tuned[2], 0.0f};
        ape::Matrix34 frame = field_160;
        ape::Matrix34TransformPoint(frame.translation, offset, field_160);

        ape::Matrix34 animated = ape::world::kWorldIdentity;
        if (ape::world::ApeRenderNode* node = object->GetRenderNode())
            ape::world::AnimateProcAnim(*node, g_game->FrameTime(), animated);
        ape::Matrix34PostMultiply(animated, frame);
        object->SetLocal(animated);
        object->MarkDirty();

        if (!guideDef->noScale) {
            // Bigger further away, between the definition's limits.
            const ape::Vec3& eye = g_game->mainView->camera.translation;
            const float dx = animated.translation.x - eye.x;
            const float dy = animated.translation.y - eye.y;
            const float dz = animated.translation.z - eye.z;
            const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            float scale = guideDef->scaleMin;
            if (distance > guideDef->scaleDistMin)
                scale += (guideDef->scaleMax - guideDef->scaleMin) * (distance - guideDef->scaleDistMin) /
                         (guideDef->scaleDistMax - guideDef->scaleDistMin);
            scale = std::min(scale, guideDef->scaleMax);
            const ape::Vec3& current = object->m_scale;
            constexpr float kSame = 1e-05f;
            if (!(std::fabs(current.x - scale) < kSame && std::fabs(current.y - scale) < kSame &&
                  std::fabs(current.z - scale) < kSame))
                object->SetScale({scale, scale, scale, 0.0f}, false);
        }
        object->UpdateWorld(false, false);
    }

    if (!field_1B0)
        return;
    const bool labelWanted = object && (flags & kEnt_Visible) && !g_game->menu &&
                             g_game->GetState(1) == kGameState_Play;
    if (!labelWanted) {
        field_1B0->SetVisible(false);
        return;
    }
    // Over the label object, the label bone or the entity.
    ape::Vec3 anchor = transform.translation;
    if (labelObject)
        anchor = labelObject->GetWorld().translation;
    else if (labelBone != -1)
        anchor = BoneTransform(labelBone, true, true).translation;
    float size[2];
    ape::GetGuiScreenSize(size);
    float screen[4];
    g_game->mainView->WorldToScreen(screen, anchor);
    if (!(screen[2] >= 0.0f)) {
        field_1B0->SetVisible(false);   // behind the camera
        return;
    }
    ape::xml::Color8 color = field_1B0->GetColor();
    if (object->GetType() == ape::world::kObjType_GeomInstance)
        color.a = object->m_byteA8;   // NOTE: the object's opacity byte
    field_1B0->SetColor(color);
    field_1B0->SetPosition({screen[0] * size[0] - size[0] * 0.5f, screen[1] * size[1] - size[1] * 0.5f, 0.0f, 0.0f});
    field_1B0->SetVisible(true);
    g_game->AddCallback(kCallbackList_Guide, reinterpret_cast<void*>(&HideLabelCallback), this, nullptr);
}

// @func 0x0020B9D0 ScriptedObjectB193C8::SetVisible
void ScriptedObjectB193C8::SetVisible(bool visible, bool immediate, bool children, bool components)
{
    if (visible && projector && components)
        ProjectorSetAlpha(projector, 1.0f);
    Entity::SetVisible(visible, immediate, children, components);
    // A guide whose projector is not to be shown keeps it hidden.
    if (projector && !(guideFlags & kGuide_Shown) && visible)
        projector->SetVisible(false, true);
}

// @func 0x0020B8DC ScriptedObjectB193C8::SetGuideAlpha
void ScriptedObjectB193C8::SetGuideAlpha(uint8_t alpha, bool children)
{
    Entity::SetAlpha(alpha, children, true, false);
    if (projector)
        ProjectorSetAlphaByte(projector, alpha);
}

// @func 0x0020BB9C ScriptedObjectB193C8::HideLabelCallback
void ScriptedObjectB193C8::HideLabelCallback(void* unused, ScriptedObjectB193C8* guide)
{
    (void)unused;
    if (guide && guide->field_1B0)
        guide->field_1B0->SetVisible(false);
}

} // namespace entity
} // namespace sly
