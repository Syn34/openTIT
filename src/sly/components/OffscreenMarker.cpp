// openTIT - <OffscreenMarker> component (0x00257A40, 0x002BA884..0x002BB3F0).
#include "sly/components/OffscreenMarker.h"

#include "ape/core/ApeString.h"
#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeObj.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/SlyGame.h"
#include "sly/entity/Entity.h"
#include "agl/AglRenderTarget.h"
#include "ape/math/ApeMatrixOps.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace components {

namespace {
uint32_t g_markerSerial = 0;   // 0x00F64BEC

// A fresh instance of a marker template ("CompOffscreenMarker<n>").
void* InstanceMarker(uint32_t templateName)
{
    if (templateName == 0)
        return nullptr;
    ++g_markerSerial;
    const char* name = ape::TempFormat("CompOffscreenMarker%u", g_markerSerial);
    void* marker = HudCloneObject(templateName, ape::HashNameNoCase(name));
    if (!marker)
        (void)ape::TempHexString(templateName);   // console warning text
    return marker;
}

// Shader class of the private material copies (hash 0x0FD7FF3E).
constexpr uint32_t kMarkerOverrideClass = ape::NameHash("SimpleColorTxrUV");

// The first material flagged kFlag_20 among the geometry of `object` (its
// LOD 0 mesh), else of its geometry children, depth first.
// @func 0x00257828 FindMarkerMaterial
agl::AglMaterial* FindMarkerMaterial(ape::world::ApeObj* object)
{
    auto* def = static_cast<ape::world::ApeGeomDef*>(object->GetDef());
    if (auto* topology = def ? reinterpret_cast<agl::AglTopology*>(def->m_lods[0].mesh) : nullptr) {
        for (uint16_t i = 0; i < topology->meshCount; ++i) {
            agl::AglMaterial* material = topology->meshes[i].material;
            if (material->flags & agl::AglMaterial::kFlag_20)
                return material;
        }
    }
    for (ape::world::ApeObj* child = object->GetFirstChild(); child; child = child->GetNextSibling()) {
        if (child->GetType() != ape::world::kObjType_GeomInstance)
            continue;
        if (agl::AglMaterial* material = FindMarkerMaterial(child))
            return material;
    }
    return nullptr;
}

void CopyMaterialAnim(agl::AglMaterial* to, const agl::AglMaterial* from)
{
    if (to && from && to->anim && from->anim)
        *to->anim = *from->anim;
}

void AssignEntityRef(entity::Entity*& slot, entity::Entity* value)
{
    if (slot)
        slot->Release(false);
    slot = value;
    if (value && value->IsAlive())
        value->AddRef();
}
} // namespace

// @func 0x00257910 MarkerSetColorOverride
// With `enable` the element's highlight material (the first flagged one of
// its geometry) gets a private copy, made on first use, and a later enable
// refreshes the copy's UV animation from it; without, the element's material
// gets the saved animation state back.
void MarkerSetColorOverride(void* hudObject, MarkerColorOverride& record, bool enable)
{
    auto* element = static_cast<hud::HudObject*>(hudObject);
    if (!enable) {
        if (!record.hudObject)
            return;
        record.hudObject = nullptr;
        if (element->object)
            CopyMaterialAnim(FindMarkerMaterial(element->object), static_cast<agl::AglMaterial*>(record.material));
        return;
    }
    ape::world::ApeObj* object = element->object;
    if (!object || object->GetType() != ape::world::kObjType_GeomInstance || record.hudObject)
        return;
    agl::AglMaterial* source = FindMarkerMaterial(object);
    if (!record.material) {
        agl::AglMaterial* copy = agl::AglMaterial::CreateWithClass(agl::GetShaderClass(kMarkerOverrideClass));
        if (copy && source)
            copy->CopyFrom(*source);
        record.material = copy;
    } else {
        CopyMaterialAnim(static_cast<agl::AglMaterial*>(record.material), source);
    }
    record.hudObject = hudObject;
}

void OffscreenMarkerComponent::HideMarker(void* marker)
{
    if (!marker)
        return;
    HudObjectSetActive(marker, false);
    if (HudObjectAnimState(marker) == 0)
        HudObjectShow(marker, false, true, false);
}

// @func 0x00257A40 OffscreenMarkerComponent::OffscreenMarkerComponent
OffscreenMarkerComponent::OffscreenMarkerComponent(const OffscreenMarkerComponentDesc* desc)
    : EntityComponent(desc)
    , onscreenTemplate(desc->hash14)
    , offscreenTemplate(desc->hash18)
    , rangeSq(desc->rangeSq)
    , startEnabled(desc->startEnabled)
    , overrideOnscreen(desc->hasOnscreenColor)
    , overrideOffscreen(desc->hasOffscreenColor)
    , hideImmediately(desc->flag28)
    , onscreenColor(desc->onscreenColor)
    , offscreenColor(desc->offscreenColor)
{
    onscreenMarker = InstanceMarker(onscreenTemplate);
    offscreenMarker = InstanceMarker(offscreenTemplate);
    if (onscreenMarker && overrideOnscreen)
        MarkerSetColorOverride(onscreenMarker, onscreenOverride, true);
    if (offscreenMarker && overrideOffscreen)
        MarkerSetColorOverride(offscreenMarker, offscreenOverride, true);

    AssignEntityRef(target, owner);
    AssignEntityRef(target2, owner);

    enabled = startEnabled;
    if (!startEnabled) {
        HideMarker(onscreenMarker);
        HideMarker(offscreenMarker);
    }
}

// @func 0x002BA884 OffscreenMarkerComponent::~OffscreenMarkerComponent
// @func 0x002BABC4 OffscreenMarkerComponent::~OffscreenMarkerComponent (deleting)
OffscreenMarkerComponent::~OffscreenMarkerComponent()
{
    for (void* marker : { onscreenMarker, offscreenMarker }) {
        if (!marker)
            continue;
        if (HudObjectAnimState(marker) == 0 || hideImmediately)
            HudObjectHideNow(marker);
        else
            HudObjectShow(marker, false, true, true);
        HudObjectSetActive(marker, false);
    }
    onscreenMarker = nullptr;
    offscreenMarker = nullptr;
    if (target)
        target->Release(false);
    target = nullptr;
    if (target2)
        target2->Release(false);
    target2 = nullptr;
    GameWorldForgetColorOverride(onscreenOverride);
    GameWorldForgetColorOverride(offscreenOverride);
    if (onscreenOverride.material) {
        MaterialRelease(onscreenOverride.material);
        onscreenOverride.material = nullptr;
    }
    if (offscreenOverride.material) {
        MaterialRelease(offscreenOverride.material);
        offscreenOverride.material = nullptr;
    }
}

// @func 0x0025773C OffscreenMarkerComponent::SetOption
void OffscreenMarkerComponent::SetOption(bool on)
{
    enabled = on;
    if (!on) {
        HideMarker(onscreenMarker);
        HideMarker(offscreenMarker);
    }
}

namespace {

constexpr uint8_t kNoTint[4] = {0, 0, 0, 0};   // console colour 0x01164CA4
constexpr int kCallbackList_ColorOverride = 6;
constexpr float kOffScreenMargin = 0.05f;

// Draws a marker with its private colour material: the element's object is
// shown just for the draw (it stays hidden otherwise) (0x002BB960).
// @func 0x002BB960 DrawMarkerColorOverride
void DrawMarkerColorOverride(void* unused, void* context)
{
    (void)unused;
    auto* record = static_cast<MarkerColorOverride*>(context);
    ape::world::ApeObj* object = static_cast<hud::HudObject*>(record->hudObject)->object;
    object->SetVisible(true, true);
    QueueMaterialOverrideDraw(object, static_cast<agl::AglMaterial*>(record->material));
    object->SetVisible(false, true);
}

// The marker's object is hidden and drawn by the colour override pass with
// the private material tinted `color` this frame.
void QueueColorOverride(ape::world::ApeObj* object, MarkerColorOverride& record, const ape::xml::Color8& color)
{
    object->SetVisible(false, true);
    auto* material = static_cast<agl::AglMaterial*>(record.material);
    const float scale = 1.0f / 255.0f;
    material->color0[0] = color.r * scale;
    material->color0[1] = color.g * scale;
    material->color0[2] = color.b * scale;
    material->color0[3] = color.a * scale;
    QueueWorldCallback(kCallbackList_ColorOverride, reinterpret_cast<void*>(&DrawMarkerColorOverride), &record,
                       nullptr);
}

bool IsHidden(const hud::HudObject* marker)
{
    return (marker->animState >> 1) == 0;
}

} // namespace

// @func 0x002BB168 OffscreenMarkerComponent::UpdateOnscreenMarker
void OffscreenMarkerComponent::UpdateOnscreenMarker(const ape::Vec3& hudPosition)
{
    if (!target || !(target->flags & entity::kEnt_Alive) || !onscreenMarker)
        return;
    auto* marker = static_cast<hud::HudObject*>(onscreenMarker);
    ape::world::ApeObj* object = marker->object;
    if (!object)
        return;
    const bool hidden = IsHidden(marker);
    const bool offscreen = target->IsOffScreen(kOffScreenMargin);
    if (!offscreen && hidden)
        marker->ShowText(-1.0f, nullptr, true, false, nullptr, kNoTint);
    else if (offscreen && !hidden)
        marker->Show(false, true, false);
    if (offscreen && IsHidden(marker))
        return;
    object->SetPosition(hudPosition);
    if (onscreenOverride.hudObject)
        QueueColorOverride(object, onscreenOverride, onscreenColor);
}

// @func 0x002BAC40 OffscreenMarkerComponent::UpdateOffscreenMarker
void OffscreenMarkerComponent::UpdateOffscreenMarker(float facing, const ape::Vec3& hudPosition)
{
    if (!target || !(target->flags & entity::kEnt_Alive) || !offscreenMarker)
        return;
    auto* marker = static_cast<hud::HudObject*>(offscreenMarker);
    ape::world::ApeObj* object = marker->object;
    if (!object)
        return;
    const bool hidden = IsHidden(marker);
    bool inRange = true;
    if (rangeSq > 0.0f) {
        inRange = false;
        if (target2 && (target2->flags & entity::kEnt_Alive)) {
            ape::Vec3 delta;
            ape::Vec3Sub(delta, target->Position(), target2->Position());
            inRange = ape::Vec3LengthSq(delta) <= rangeSq;
        }
    }
    if (target->IsOffScreen(kOffScreenMargin) && inRange && !offscreenSuppressed) {
        if (hidden)
            marker->ShowText(-1.0f, nullptr, true, false, nullptr, kNoTint);
    } else {
        if (!hidden)
            marker->Show(false, true, false);
        if (IsHidden(marker))
            return;   // keeps its place while the outro plays
    }

    // The HUD frame: a 8 x 4 rectangle around the HUD origin.
    static const ape::Vec3 s_frameCenter = {0.0f, 0.0f, 0.0f, 0.0f};
    static const ape::Vec3 s_frameHalfSize = {4.0f, 2.0f, 1.0f, 0.0f};
    static const float s_cosFlat = ape::FastCos(1.5707964f);     // 90 degrees
    static const float s_cosFull = ape::FastCos(1.0471976f);     // 60 degrees

    // Targets far out of the screen plane keep the marker nearer the
    // frame's vertical middle.
    const float lift = std::clamp((facing - s_cosFlat) / (s_cosFull - s_cosFlat), 0.0f, 1.0f);
    const float dx = hudPosition.x - s_frameCenter.x;
    const float dy = lift * hudPosition.y - s_frameCenter.y;
    // Pushed out to the frame's edge along that direction.
    const float edge = std::max(std::fabs(dx / s_frameHalfSize.x), std::fabs(dy / s_frameHalfSize.y));
    const float scale = 1.0f / edge;

    ape::Matrix34 frame = object->GetLocal();
    const ape::Vec3 up = {0.0f, 0.0f, 1.0f, 0.0f};   // NOTE: row 2 of the identity matrix global 0x01164BD0
    frame.zAxis = up;
    frame.translation.x = s_frameCenter.x + dx * scale;
    frame.translation.y = s_frameCenter.y + dy * scale;
    frame.translation.z = hudPosition.z;
    // The x axis points back at the frame's middle.
    ape::Vec3 inward = {s_frameCenter.x - dx * scale, s_frameCenter.y - dy * scale, -hudPosition.z, 0.0f};
    const float inverseLength = 1.0f / std::sqrt(inward.x * inward.x + inward.y * inward.y + inward.z * inward.z);
    inward = {inward.x * inverseLength, inward.y * inverseLength, inward.z * inverseLength, 0.0f};
    frame.xAxis = inward;
    frame.yAxis = {up.y * inward.z - up.z * inward.y, up.z * inward.x - up.x * inward.z,
                   up.x * inward.y - up.y * inward.x, 0.0f};
    object->SetLocalTransform(frame);
    if (offscreenOverride.hudObject)
        QueueColorOverride(object, offscreenOverride, offscreenColor);
}

// @func 0x002BB3F0 OffscreenMarkerComponent::PostUpdate
void OffscreenMarkerComponent::PostUpdate(float dt)
{
    (void)dt;
    ape::Vec3 hudPosition = {0.0f, 0.0f, 0.0f, 0.0f};
    float facing = 1.0f;
    if (target && (target->flags & entity::kEnt_Alive) && g_game && g_game->mainView && g_game->hud3dView) {
        agl::AglRenderTarget* mainView = g_game->mainView;
        const agl::AglRenderTarget* hudView = g_game->hud3dView;
        // The target in the main camera's space, placed the same way in
        // front of the HUD_3D camera ...
        ape::Vec3 inCamera;
        ape::Matrix34TransformPoint(inCamera, target->Position(), mainView->view);
        ape::Vec3 inHud;
        ape::Matrix34TransformPoint(inHud, inCamera, hudView->camera);
        // ... and seen from the HUD camera onto the HUD plane (z = 0).
        const ape::Vec3& eye = hudView->camera.translation;
        const ape::Vec3 ray = {inHud.x - eye.x, inHud.y - eye.y, inHud.z - eye.z, 0.0f};
        const float t = -eye.z / ray.z;
        hudPosition = {eye.x + t * ray.x, eye.y + t * ray.y, eye.z + t * ray.z, 0.0f};
        facing = -ray.z / std::sqrt(ray.x * ray.x + ray.z * ray.z);
        // Behind the camera the projection comes out mirrored.
        float screen[4];
        mainView->WorldToScreen(screen, target->Position());
        if (screen[2] < 0.0f) {
            hudPosition.x = -hudPosition.x;
            hudPosition.y = -hudPosition.y;
        }
    }
    UpdateOnscreenMarker(hudPosition);
    UpdateOffscreenMarker(facing, hudPosition);
}

} // namespace components
} // namespace sly
