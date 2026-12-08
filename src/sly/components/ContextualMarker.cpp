// openTIT - <ContextualMarker> component (0x0025FA1C-0x0025FACC,
// 0x0027BB20-0x0027BDC8).
#include "sly/components/ContextualMarker.h"

#include "ape/world/ApeObj.h"
#include "sly/components/ComponentHooks.h"
#include <cmath>
#include <algorithm>
#include "sly/components/ComponentTuning.h"
#include "ape/math/ApeMatrixOps.h"
#include "agl/AglRenderTarget.h"
#include "sly/game/SlyGame.h"
#include "sly/game/EntityPartFrame.h"

namespace sly {
namespace components {

// @func 0x0025FACC ContextualMarkerComponent::ContextualMarkerComponent
// The attach point is a locator of the owner's object definition, else a
// bone, else an object below the owner.
ContextualMarkerComponent::ContextualMarkerComponent(const ContextualMarkerComponentDesc* desc)
    : EntityComponent(desc)
    , attachRot(desc->attachRot)
    , scaleMin(desc->scaleMin)
    , scaleMax(desc->scaleMax)
    , scaleDistMin(desc->scaleDistMin)
    , scaleDistMax(desc->scaleDistMax)
    , scaleFactorFOV(desc->scaleFactorFOV)
    , hasScaleFactorFOV(desc->hasScaleFactorFOV)
    , applyRotation(desc->applyRotation)
{
    attachOffset = { desc->attachOffset.x, desc->attachOffset.y, desc->attachOffset.z, 0.0f };
    attachCameraOffset = { desc->attachCameraOffset.x, desc->attachCameraOffset.y, desc->attachCameraOffset.z,
                           0.0f };
    geometry = desc->geomDef ? MarkerGeometry(desc->geomDef) : nullptr;

    if (desc->attachPart && owner) {
        locator = owner->object ? EntityFindLocator(owner, desc->attachPart) : nullptr;
        if (!locator) {
            bone = owner->FindBone(desc->attachPart);
            if (bone == -1)
                attachObject = entity::EntityFindObject(owner, desc->attachPart);
        }
    }
    if (geometry)
        geometry->SetVisible(true, true);
    enabled = desc->startEnabled;
    SetVisible(enabled, true);
}

// @func 0x0027BB20 ContextualMarkerComponent::~ContextualMarkerComponent
// @func 0x0027BC64 ContextualMarkerComponent::~ContextualMarkerComponent (deleting)
ContextualMarkerComponent::~ContextualMarkerComponent()
{
    entity::UnregisterObject(entity::kList_C, this);
    if (geometry) {
        geometry->Release();
        geometry = nullptr;
    }
}

// @func 0x0027BDC8 ContextualMarkerComponent::Update
void ContextualMarkerComponent::Update(float dt)
{
    (void)dt;
    if (geometry && geometry->IsVisible())
        entity::AddToInstanceRenderList(this);
}

// @func 0x0027BE38 ContextualMarkerComponent::RenderInstance
// The scale runs from ScaleMin at ScaleDistMin to ScaleMax at ScaleDistMax
// from the main camera (negative values take the
// EntityComp.ContextualMarker.* tuning), widened by the camera's field of
// view through ScaleFactorFOV.
void ContextualMarkerComponent::RenderInstance()
{
    ape::Matrix34 frame = EntityAttachFrame(owner, static_cast<const ape::world::ApeLocator*>(locator), bone,
                                            attachObject, attachOffset, attachCameraOffset, attachRot);
    ape::Matrix34 animation;
    animation.xAxis = {1.0f, 0.0f, 0.0f, 0.0f};
    animation.yAxis = {0.0f, 1.0f, 0.0f, 0.0f};
    animation.zAxis = {0.0f, 0.0f, 1.0f, 0.0f};
    animation.translation = {0.0f, 0.0f, 0.0f, 0.0f};
    if (void* node = geometry->GetRenderNode())
        RenderNodeAnimate(g_game ? g_game->FrameTime() : 0.0f, node, animation);
    ape::Matrix34PreMultiply(frame, animation);
    if (applyRotation) {
        geometry->SetLocalTransform(frame);
    } else {
        geometry->SetPosition(frame.translation);
    }

    agl::AglRenderTarget* view = g_game ? g_game->mainView : nullptr;
    const ape::Vec3 eye = view ? view->camera.translation : ape::Vec3{};
    const float dx = frame.translation.x - eye.x;
    const float dy = frame.translation.y - eye.y;
    const float dz = frame.translation.z - eye.z;
    const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    const float minScale = scaleMin >= 0.0f ? scaleMin : g_contextualMarkerScaleMin.Get();
    const float maxScale = scaleMax >= 0.0f ? scaleMax : g_contextualMarkerScaleMax.Get();
    const float minDistance = scaleDistMin >= 0.0f ? scaleDistMin : g_contextualMarkerScaleDistMin.Get();
    const float maxDistance = scaleDistMax >= 0.0f ? scaleDistMax : g_contextualMarkerScaleDistMax.Get();
    float scale = minScale;
    if (distance > minDistance)
        scale = minScale + (maxScale - minScale) * (distance - minDistance) / (maxDistance - minDistance);
    scale = std::min(scale, maxScale);
    const float fovFactor = hasScaleFactorFOV ? scaleFactorFOV : g_contextualMarkerScaleFactorFOV.Get();
    if (std::fabs(fovFactor) > 0.01f && view) {
        // NOTE: the console turns the field of view to degrees and back.
        const float wide = std::tan(view->fov * 57.2958f * 0.5f * 0.0174533f) * 2.0f - 1.0f;
        scale = std::max(scale * (wide * fovFactor + 1.0f), 0.01f);
    }
    const ape::Vec3& current = geometry->GetScale();
    if (!(std::fabs(current.x - scale) < 1e-05f) || !(std::fabs(current.y - scale) < 1e-05f) ||
        !(std::fabs(current.z - scale) < 1e-05f)) {
        geometry->SetScale({scale, scale, scale, 0.0f}, false);
    }
    geometry->UpdateWorld(false, false);
}

// @func 0x0025FA1C ContextualMarkerComponent::SetOption
void ContextualMarkerComponent::SetOption(bool on)
{
    enabled = on;
    SetVisible(on, true);
}

// @func 0x0025FA64 ContextualMarkerComponent::SetVisible
void ContextualMarkerComponent::SetVisible(bool visible, bool immediate)
{
    if (geometry)
        geometry->SetVisible(visible, immediate);
}

} // namespace components
} // namespace sly
