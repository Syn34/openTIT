// openTIT - The simpler camera modes (see CameraModes.h).
#include "sly/camera/CameraModes.h"
#include "sly/camera/FollowCameraMode.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeFrameClock.h"
#include "sly/entity/Entity.h"
#include "sly/entity/Character.h"
#include "sly/entity/GameEntityHooks.h"
#include "ape/level/ApeGui.h"

#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "agl/AglRenderTarget.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeFrameClock.h"
#include "crt/libc/Libc.h"
#include "sly/camera/CameraHooks.h"
#include "sly/components/TargetingComponent.h"
#include "sly/game/GameMath.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/SlyGame.h"
#include "sly/tuning/CameraTuning.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/entity/PhysicsHooks.h"
#include <algorithm>
#include "sly/physics/PhysicsQuery.h"
#include "sly/components/ComponentTuning.h"
#include "sly/components/Binocucom.h"
#include "sly/components/ComponentDescs.h"
#include "sly/components/ShootingComponent.h"

#include <cmath>
#include <cstring>
#include <vector>
#include "sly/components/PhysicsComponent.h"
#include "sly/objects/Vehicle.h"

namespace sly {
namespace camera {

namespace {

ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f };
}

ape::Vec3 ScaledVec(const ape::Vec3& v, float s)
{
    return {v.x * s, v.y * s, v.z * s, 0.0f};
}

ape::Vec3 Normalized(const ape::Vec3& v)
{
    const float inv = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return { v.x * inv, v.y * inv, v.z * inv, 0.0f };
}

void SetXYZ(ape::Vec3& out, const ape::Vec3& v)
{
    out.x = v.x;
    out.y = v.y;
    out.z = v.z;
}

// Takes a counted reference on `entity` for `slot`, dropping the old one.
void AssignEntity(Entity*& slot, Entity* entity)
{
    if (slot)
        slot->Release(false);
    slot = entity;
    if (entity)
        entity->AddRef();
}

} // namespace

// @func 0x000FD040 LookAlong
void LookAlong(const ape::Vec3& forward, ape::Matrix34& out)
{
    const float lenSq = forward.x * forward.x + forward.y * forward.y + forward.z * forward.z;
    if (lenSq < 1e-05f)
        return;
    const ape::Vec3 z = Normalized(forward);
    const ape::Vec3 worldY = { 0.0f, 1.0f, 0.0f, 0.0f };
    const ape::Vec3 worldZ = { 0.0f, 0.0f, 1.0f, 0.0f };
    const ape::Vec3& up = std::fabs(z.y) >= 0.999f ? worldZ : worldY;
    const ape::Vec3 x = Normalized(Cross(up, z));
    SetXYZ(out.xAxis, x);
    SetXYZ(out.yAxis, Cross(z, x));
    SetXYZ(out.zAxis, z);
}

// @func 0x00101958 ClampDirectionPitch
void ClampDirectionPitch(float pitchA, float pitchB, ape::Vec3& out, const ape::Vec3& dir)
{
    constexpr float kLimit = 1.5533431f;    // 89 degrees
    constexpr float kHalfPi = 1.5707964f;
    const float low = ape::Clamp(std::min(pitchA, pitchB), -kLimit, kLimit);
    const float high = ape::Clamp(std::max(pitchA, pitchB), -kLimit, kLimit);
    const ape::Vec3 up = { 0.0f, 1.0f, 0.0f, 0.0f };
    const ape::Vec3 down = { 0.0f, -1.0f, 0.0f, 0.0f };
    // At most (90 - low) degrees from straight up, then at most (90 + high)
    // degrees from straight down. NOTE: the second axis is the console's
    // global 0x01164B90, read as the negative y axis.
    ape::Vec3 limited;
    RotateTowards(kHalfPi - low, limited, up, dir);
    RotateTowards(high + kHalfPi, out, down, limited);
}

// @func 0x001026D0 BlendDirection
// Moves the unit direction `from` a fraction t (clamped to 0..1) of the way
// towards `to`: first turns the heading about the world y axis, then closes
// the remaining pitch difference. Straight-up/down directions have no heading
// and are blended along the great circle directly.
// NOTE: the yaw step rotates with the console's global matrix 0x01164BD0 as
// the frame, read here as identity with +y up.
void BlendDirection(ape::Vec3& out, const ape::Vec3& from, const ape::Vec3& to, float t)
{
    const float amount = std::clamp(t, 0.0f, 1.0f);
    ape::Vec3 dir = {from.x, from.y, from.z, 0.0f};
    ape::Vec3 goal = {to.x, to.y, to.z, 0.0f};
    ape::Vec3Normalize(dir);
    ape::Vec3Normalize(goal);
    out = {dir.x, dir.y, dir.z, out.pad};

    auto clampedAcos = [](float c) { return crt::ACosF(std::clamp(c, -1.0f, 1.0f)); };

    // Heading step, only when both directions have a horizontal part.
    if (std::fabs(out.y) < 1.0f && std::fabs(goal.y) < 1.0f) {
        ape::Vec3 headFrom = {out.x, 0.0f, out.z, 0.0f};
        ape::Vec3 headTo = {goal.x, 0.0f, goal.z, 0.0f};
        ape::Vec3Normalize(headFrom);
        ape::Vec3Normalize(headTo);
        const float cosine = headFrom.x * headTo.x + headFrom.z * headTo.z;
        if (cosine < 1.0f) {
            float yaw = clampedAcos(cosine);
            // Side of headTo relative to headFrom about +y.
            if (headFrom.z * headTo.x - headFrom.x * headTo.z < 0.0f) {
                yaw = -yaw;
            }
            ape::Matrix34 turn;
            ape::Matrix34RotationY(yaw * amount, turn);
            ape::Matrix34RotateVectorInPlace(out, turn);
        }
    }

    // Pitch step.
    if (std::fabs(out.y - goal.y) < 1e-05f) {
        return;
    }
    ape::Vec3 target = goal;
    if (std::fabs(out.y) < 1.0f && std::fabs(goal.y) < 1.0f) {
        // Same heading as `out`, same pitch as the goal.
        ape::Vec3 heading = {out.x, 0.0f, out.z, 0.0f};
        ape::Vec3Normalize(heading);
        const float horizontal = std::sqrt(goal.x * goal.x + goal.z * goal.z);
        target = {heading.x * horizontal, goal.y, heading.z * horizontal, 0.0f};
    }
    const float cosine = out.x * target.x + out.y * target.y + out.z * target.z;
    ape::Vec3 result;
    RotateTowards(clampedAcos(cosine) * amount, result, out, target);
    out = {result.x, result.y, result.z, out.pad};
}

// @func 0x001007D0 RotateTowards
// NOTE: past the opposite-direction case the console's code is AltiVec the
// reference cannot decode; the general case is written as a rotation about
// the axis both directions span, which is what the visible parts set up.
void RotateTowards(float maxAngle, ape::Vec3& out, const ape::Vec3& from, const ape::Vec3& to)
{
    ape::Vec3 start = { from.x, from.y, from.z, 0.0f };
    ape::Vec3Normalize(start);
    const float toLengthSq = to.x * to.x + to.y * to.y + to.z * to.z;
    if (std::fabs(toLengthSq) < 1e-05f) {
        out = { start.x, start.y, start.z, out.pad };
        return;
    }
    const float angle = std::max(std::min(maxAngle, 3.14159274f), 0.0f);
    ape::Vec3 goal = { to.x, to.y, to.z, 0.0f };
    ape::Vec3Normalize(goal);
    if (std::fabs(angle) < 0.001f) {
        out = { start.x, start.y, start.z, out.pad };
        return;
    }
    const float cosine = goal.x * start.x + goal.y * start.y + goal.z * start.z;
    // Within reach: arrive.
    if (ape::FastCos(angle) <= cosine || angle >= 3.14159274f) {
        out = { goal.x, goal.y, goal.z, out.pad };
        return;
    }
    ape::Vec3 axis;
    if (cosine <= -0.999f) {
        // Opposite directions: turn about any axis perpendicular to the start.
        const ape::Vec3 unitX = { 1.0f, 0.0f, 0.0f, 0.0f };
        const ape::Vec3 unitY = { 0.0f, 1.0f, 0.0f, 0.0f };
        ape::Vec3Cross(axis, start, unitX);
        if (std::fabs(ape::Vec3LengthSq(axis)) < 1e-05f)
            ape::Vec3Cross(axis, start, unitY);
    } else {
        ape::Vec3Cross(axis, start, goal);
    }
    ape::Vec3Normalize(axis);
    ape::Matrix34 rotation;
    ape::MatrixAxisAngle(angle, rotation, axis);
    // Row vectors: the start direction through the rotation's axes.
    out = { start.x * rotation.xAxis.x + start.y * rotation.yAxis.x + start.z * rotation.zAxis.x,
            start.x * rotation.xAxis.y + start.y * rotation.yAxis.y + start.z * rotation.zAxis.y,
            start.x * rotation.xAxis.z + start.y * rotation.yAxis.z + start.z * rotation.zAxis.z, out.pad };
}

// @func 0x000FD1A0 ClosestPointOnSegment
ape::Vec3 ClosestPointOnSegment(const ape::Vec3& a, const ape::Vec3& b, const ape::Vec3& point)
{
    ape::Vec3 dir = { b.x - a.x, b.y - a.y, b.z - a.z, 0.0f };
    const float length = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    if (length >= 1e-05f) {
        dir = { dir.x / length, dir.y / length, dir.z / length, 0.0f };
        const float fromA = dir.x * (point.x - a.x) + dir.y * (point.y - a.y) + dir.z * (point.z - a.z);
        if (fromA > 0.0f) {
            const float fromB = dir.x * (point.x - b.x) + dir.y * (point.y - b.y) + dir.z * (point.z - b.z);
            if (fromB >= 0.0f)
                return { b.x, b.y, b.z, 0.0f };
            return { b.x + dir.x * fromB, b.y + dir.y * fromB, b.z + dir.z * fromB, 0.0f };
        }
    }
    return { a.x, a.y, a.z, 0.0f };
}

// ===========================================================================
// Anim
// ===========================================================================

// @func 0x000FD2D0 AnimCameraMode::Update
void AnimCameraMode::Update(float /*dt*/, CameraViewState& view)
{
    if (camera->cameraFlags & entity::kCamFlag_AnimHold)
        return;
    ape::world::ApeObj* object = camera->object;
    if (!object || object->GetType() != ape::world::kObjType_CameraInstance)
        return;

    object->UpdateWorld(false, false);
    const ape::Matrix34& world = object->GetWorld();
    // The camera object uses the renderer's convention (x and z mirrored).
    view.transform.xAxis = { -world.xAxis.x, -world.xAxis.y, -world.xAxis.z, view.transform.xAxis.pad };
    view.transform.yAxis = { world.yAxis.x, world.yAxis.y, world.yAxis.z, view.transform.yAxis.pad };
    view.transform.zAxis = { -world.zAxis.x, -world.zAxis.y, -world.zAxis.z, view.transform.zAxis.pad };
    SetXYZ(view.transform.translation, world.translation);
    if (useAnimFov && CameraInstanceFov(object) > 0.0f)
        view.fov = CameraInstanceFov(object);
}

// ===========================================================================
// Fixed
// ===========================================================================

// @func 0x0074C500 FixedCameraMode::FixedCameraMode
FixedCameraMode::FixedCameraMode(GameCamera* owner, const ape::Matrix34& view, float fieldOfView, Entity* follow)
    : CameraMode(owner)
{
    SetView(view);
    fov = fieldOfView;
    dofEnabled = false;
    dofIterations = 1;
    dofBlendAlpha = 0.0f;
    dofRange = 0.0f;
    focusDistance = 0.0f;
    target = follow;
    if (follow)
        follow->AddRef();
}

// @func 0x0074CD7C FixedCameraMode::SetView
void FixedCameraMode::SetView(const ape::Matrix34& view)
{
    SetXYZ(transform.xAxis, view.xAxis);
    SetXYZ(transform.yAxis, view.yAxis);
    SetXYZ(transform.zAxis, view.zAxis);
    SetXYZ(transform.translation, view.translation);
}

// @func 0x0074950C FixedCameraMode::~FixedCameraMode
// @func 0x00749588 FixedCameraMode::~FixedCameraMode (deleting)
FixedCameraMode::~FixedCameraMode()
{
    AssignEntity(target, nullptr);
}

// @func 0x000FD408 FixedCameraMode::Update
void FixedCameraMode::Update(float /*dt*/, CameraViewState& view)
{
    if (fov >= 0.0f)
        view.fov = fov;
    view.dofBlendAlpha = dofBlendAlpha;
    view.dofRange = dofRange;
    view.dofEnabled = dofEnabled;
    view.focusDistance = focusDistance;
    view.dofIterations = dofIterations;

    ape::Matrix34 result = transform;
    if (target) {
        // Turn toward the target; the focus follows its distance.
        const ape::Vec3 aim = EntityFocusPoint(target);
        const ape::Vec3 pos = transform.translation;
        const ape::Vec3 dir = { aim.x - pos.x, aim.y - pos.y, aim.z - pos.z, 0.0f };
        const float distance = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
        view.focusDistance = distance;
        const ape::Vec3 z = { dir.x / distance, dir.y / distance, dir.z / distance, 0.0f };
        const ape::Vec3 x = Normalized(Cross({ 0.0f, 1.0f, 0.0f, 0.0f }, z));
        SetXYZ(result.xAxis, x);
        SetXYZ(result.yAxis, Cross(z, x));
        SetXYZ(result.zAxis, z);
    }
    SetXYZ(view.transform.xAxis, result.xAxis);
    SetXYZ(view.transform.yAxis, result.yAxis);
    SetXYZ(view.transform.zAxis, result.zAxis);
    SetXYZ(view.transform.translation, result.translation);
}

// ===========================================================================
// Ortho
// ===========================================================================

// @func 0x00113608 OrthoCameraMode::OrthoCameraMode
OrthoCameraMode::OrthoCameraMode(float fovDegrees, GameCamera* owner, Entity* entity)
    : CameraMode(owner), fov(fovDegrees)
{
    SetTarget(entity);
}

// @func 0x001136E0 OrthoCameraMode::~OrthoCameraMode
// @func 0x0011375C OrthoCameraMode::~OrthoCameraMode (deleting)
OrthoCameraMode::~OrthoCameraMode()
{
    AssignEntity(target, nullptr);
}

void OrthoCameraMode::SetTarget(Entity* entity)
{
    AssignEntity(target, entity);
    if (entity)
        LoadFromTarget();
}

// @func 0x001134D8 OrthoCameraMode::LoadFromTarget
void OrthoCameraMode::LoadFromTarget()
{
    if (!target || !IsVehicleEntity(target))
        return;
    const OrthoCameraDesc* desc = VehicleOrthoCamera(target);
    if (!desc)
        return;
    offset = desc->offset;
    up = desc->up;
    fov = desc->fov;

    // Look back from the offset toward the target.
    const ape::Vec3 z = Normalized({ -offset.x, -offset.y, -offset.z, 0.0f });
    const ape::Vec3 x = Normalized(Cross(up, z));
    SetXYZ(transform.xAxis, x);
    SetXYZ(transform.yAxis, Cross(z, x));
    SetXYZ(transform.zAxis, z);
}

// @func 0x00113800 OrthoCameraMode::Update
void OrthoCameraMode::Update(float /*dt*/, CameraViewState& view)
{
    if (target) {
        const ape::Vec3& pos = target->Position();
        transform.translation.x = pos.x + offset.x;
        transform.translation.y = pos.y + offset.y;
        transform.translation.z = pos.z + offset.z;
        SetXYZ(view.transform.xAxis, transform.xAxis);
        SetXYZ(view.transform.yAxis, transform.yAxis);
        SetXYZ(view.transform.zAxis, transform.zAxis);
        SetXYZ(view.transform.translation, transform.translation);
    }
    if (fov >= 0.0f)
        view.fov = fov;
}

// ===========================================================================
// Shooter
// ===========================================================================

// @func 0x00112BC8 ShooterCameraMode::ShooterCameraMode
ShooterCameraMode::ShooterCameraMode(GameCamera* owner) : CameraMode(owner) {}

// @func 0x00112C58 ShooterCameraMode::~ShooterCameraMode
// @func 0x00112C68 ShooterCameraMode::~ShooterCameraMode (deleting)
// (the destructor is defaulted in the header)

// @func 0x00113458 ShooterCameraMode::ComputeOffset
void ShooterCameraMode::ComputeOffset()
{
    if (!spline || !cameraDef)
        return;
    const ape::Vec3& from = spline->GetWorld().translation;
    const ape::Vec3& to = cameraDef->m_transform.translation;
    // Only the height difference is kept.
    offset.x = 0.0f;
    offset.y = 0.0f;
    offset.z = to.z - from.z;
}

// @func 0x00112CC8 ShooterCameraMode::Update
void ShooterCameraMode::Update(float dt, CameraViewState& view)
{
    if (followCamera) {
        // Ride along with the game camera, drifting toward the aim offset.
        GameCamera* owner = camera;
        view.dofEnabled = false;
        view.dofRange = 0.0f;
        view.dofBlendAlpha = 0.0f;
        view.dofIterations = 0;
        view.filterEnabled = false;
        view.filterBlend = 0.0f;
        view.filterColor[0] = 0;
        view.filterColor[1] = 0;
        view.filterColor[2] = 0;
        view.filterColor[3] = 0xFF;
        view.focusDistance = owner->focusDistance;
        view.fov = IsDisplay4x3() ? g_cameraShooter43FOV.Get() : owner->fov;
        SetXYZ(view.transform.xAxis, owner->transform.xAxis);
        SetXYZ(view.transform.yAxis, owner->transform.yAxis);
        SetXYZ(view.transform.zAxis, owner->transform.zAxis);
        ape::Vec3& pos = view.transform.translation;
        pos = { owner->transform.translation.x, owner->transform.translation.y,
                owner->transform.translation.z, pos.pad };
        pos.z = pos.z * 0.9f + 0.6f;
        pos.x = (aimOffset.x - 2.0f) * 0.1f + pos.x * 0.9f;
        pos.y = aimOffset.y * 0.1f + pos.y * 0.9f;
        return;
    }

    if (IsGameTimeFrozen())
        dt = 0.0f;
    if (IsShooterSplineForcedToEnd())
        progress = 1.0f;
    if (!cameraDef)
        return;

    // Orientation from the camera definition (stored in the renderer's convention).
    const ape::Matrix34& placed = cameraDef->m_transform;
    view.transform.xAxis = { -placed.xAxis.x, -placed.xAxis.y, -placed.xAxis.z, view.transform.xAxis.pad };
    SetXYZ(view.transform.yAxis, placed.yAxis);
    view.transform.zAxis = { -placed.zAxis.x, -placed.zAxis.y, -placed.zAxis.z, view.transform.zAxis.pad };
    SetXYZ(view.transform.translation, placed.translation);
    view.fov = IsDisplay4x3() ? g_cameraShooter43FOV.Get() : cameraDef->m_fov;

    // Find the spline points around the current progress.
    const ape::ApeSpline& path = spline->GetSplineDef()->m_spline;
    const ape::SplinePoint* points = path.GetPoints();
    const uint32_t count = path.GetNumPoints();
    while (segment < count - 1 && points[segment].param <= progress)
        ++segment;
    while (segment != 0 && points[segment].param >= progress)
        --segment;

    // Move at `speed` metres per second along the current segment.
    const ape::SplinePoint& a = points[segment];
    const ape::SplinePoint& b = points[segment + 1];
    const float dx = a.position.x - b.position.x;
    const float dy = a.position.y - b.position.y;
    const float dz = a.position.z - b.position.z;
    float step = (b.param - a.param) * speed * speedScale * dt / std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!rewinding) {
        const float timer = rampTimer;
        if (timer > 0.0f) {
            rampTimer = timer - dt;
            step *= 1.0f - timer / rampTime;
        }
    } else {
        rampTimer = rampTime;
        step *= -5.0f;
    }

    progress = ape::Clamp(progress + step, 0.0f, 1.0f);
    if (progress == 0.0f)
        rewinding = false;

    ape::Vec3 pos;
    spline->EvaluatePosition(progress, pos, false);
    view.transform.translation.x = pos.x + offset.x;
    view.transform.translation.y = pos.y + offset.y;
    view.transform.translation.z = pos.z + offset.z;
    if (rewinding && progress <= rewindStop)
        rewinding = false;
}

// @func 0x00113350 ShooterCameraMode::Finish
void ShooterCameraMode::Finish()
{
    GameCamera* owner = camera;
    CameraMode* below = owner->ModeBelow(this);
    owner->RemoveMode(-1.0f, this);
    // NOTE: the mode underneath is told to finish as well.
    if (below)
        below->Finish();
    delete this;
}

// ===========================================================================
// Crawl
// ===========================================================================

// @func 0x0074C998 CrawlCameraMode::CrawlCameraMode
CrawlCameraMode::CrawlCameraMode(GameCamera* owner, const ape::Matrix34& view, Entity* player)
    : CameraMode(owner), player(player)
{
    transform = view;
    savedFov = owner->fov;
    const float* idleRange = g_cameraCrawlIdleTimeMinMax.Get();
    idleLimit = ape::RandomRange(idleRange[0], idleRange[1], ape::g_gameRandom);
}

// @func 0x0010B6A8 CrawlCameraMode::Update
void CrawlCameraMode::Update(float /*dt*/, CameraViewState& view)
{
    SetXYZ(view.transform.xAxis, transform.xAxis);
    SetXYZ(view.transform.yAxis, transform.yAxis);
    SetXYZ(view.transform.zAxis, transform.zAxis);
    SetXYZ(view.transform.translation, transform.translation);
    if (g_cameraCrawlFOV >= 0.0f)
        view.fov = g_cameraCrawlFOV;
    view.dofBlendAlpha = g_cameraCrawlDOFIntensity;
    view.dofEnabled = g_cameraCrawlDOFEnable;
    view.dofRange = g_cameraCrawlDOFRange;
    view.dofIterations = 1;
    view.focusDistance = g_cameraCrawlDOFFocalDist;
}

// @func 0x0010B790 CrawlCameraMode::UpdateStage2
void CrawlCameraMode::UpdateStage2(float dt, CameraViewState& view)
{
    if (!player)
        return;
    void* pad = PlayerPad(player);
    constexpr uint32_t kLookToggleButton = 0x2000;
    if (PadButtonPressed(pad, kLookToggleButton))
        lookLocked = !lookLocked;
    const float moveX = PadAxis(pad, 0);
    const float moveY = -PadAxis(pad, 1);
    const float lookX = PadAxis(pad, 2);
    const float lookY = -PadAxis(pad, 3);

    // Any input (or a busy character) resets the idle timer.
    const float* idleRange = g_cameraCrawlIdleTimeMinMax.Get();
    if (lookLocked || moveX * moveX + moveY * moveY >= 0.0625f || lookX * lookX + lookY * lookY >= 0.0625f ||
        Component03Flag31(player)) {
        panState = kPan_Stick;
        idleTime = 0.0f;
        idleLimit = ape::RandomRange(idleRange[0], idleRange[1], ape::g_gameRandom);
    } else {
        idleTime += dt;
    }

    const float* panMax = g_cameraCrawlPanMax.Get();
    if (idleLimit <= idleTime) {
        // Glance somewhere at random for a while.
        const float range = g_cameraCrawlLookRandMax;
        panTargetYaw = ape::RandomRange(-range, range, ape::g_gameRandom) * panMax[0];
        panTargetPitch = ape::RandomRange(-range, range, ape::g_gameRandom) * panMax[1];
        idleTime = 0.0f;
        panState = kPan_Glance;
        const float* lookTime = g_cameraCrawlLookTimeMinMax.Get();
        idleLimit = ape::RandomRange(lookTime[0], lookTime[1], ape::g_gameRandom);
    } else if (panState == kPan_Stick && !lookLocked) {
        panTargetYaw = lookX * panMax[0];
        panTargetPitch = lookY * panMax[1];
    }

    panPitch = ApproachExp(panPitch, panTargetPitch, g_cameraCrawlPanInterp, dt);
    panYaw = ApproachExp(panYaw, panTargetYaw, g_cameraCrawlPanInterp, dt);

    // Turn the view about its own position: yaw, then pitch.
    constexpr float kDegToRad = 0.017453292f;
    const ape::Vec3 pos = view.transform.translation;
    ape::Matrix34 turn;
    ape::Matrix34RotationY(-panYaw * kDegToRad, turn);
    ape::Matrix34 yawed;
    ape::Matrix34MulRotation(yawed, view.transform, turn);
    ape::Matrix34RotationX(-panPitch * kDegToRad, turn);
    ape::Matrix34MulRotation(view.transform, yawed, turn);
    SetXYZ(view.transform.translation, pos);
}

// @func 0x0010BCD8 CrawlCameraMode::Activate
void CrawlCameraMode::Activate()
{
    agl::AglRenderTarget* target = MainRenderTarget();
    savedNear = target->zNear;
    target->SetNear(0.02f);
}

// @func 0x0010BD28 CrawlCameraMode::Deactivate
void CrawlCameraMode::Deactivate()
{
    MainRenderTarget()->SetNear(savedNear);
    camera->fov = savedFov;
}

// @func 0x0010BD7C CrawlCameraMode::Finish
void CrawlCameraMode::Finish()
{
    savedNear = 0.0f;
}

// ===========================================================================
// Spotlight
// ===========================================================================

// @func 0x00111FE0 SpotlightCameraMode::SpotlightCameraMode
SpotlightCameraMode::SpotlightCameraMode(GameCamera* owner, Entity* user, Entity* light)
    : CameraMode(owner), player(user), spotlight(light)
{
    const ape::Matrix34 lightTransform = light->transform;
    // A first basis along the game camera's view (replaced below).
    if (g_game && g_game->camera)
        LookAlong(g_game->camera->transform.zAxis, transform);
    savedSpotlight = lightTransform;

    // The camera sits at the definition's offset in the light's frame and is
    // turned by the definition's rotation relative to the light.
    const ape::Vec3 offset = SpotlightCameraOffset(light);
    const ape::Vec4 rotation = SpotlightCameraRotation(light);
    ape::Matrix34 turn;
    const ape::Vec3 noTranslation = {0.0f, 0.0f, 0.0f, 0.0f};
    ape::Matrix34FromQuat(turn, rotation, noTranslation);
    const auto rotate = [](const ape::Vec3& v, const ape::Matrix34& m) {
        return ape::Vec3{v.x * m.xAxis.x + v.y * m.yAxis.x + v.z * m.zAxis.x,
                         v.x * m.xAxis.y + v.y * m.yAxis.y + v.z * m.zAxis.y,
                         v.x * m.xAxis.z + v.y * m.yAxis.z + v.z * m.zAxis.z, 0.0f};
    };
    const ape::Vec3 position = rotate(offset, lightTransform);
    SetXYZ(transform.translation, {position.x + lightTransform.translation.x, position.y + lightTransform.translation.y,
                                   position.z + lightTransform.translation.z, 0.0f});
    SetXYZ(transform.xAxis, rotate(lightTransform.xAxis, turn));
    SetXYZ(transform.yAxis, rotate(lightTransform.yAxis, turn));
    SetXYZ(transform.zAxis, rotate(lightTransform.zAxis, turn));
    ape::Matrix34NormalizeAxes(transform);
}

// @func 0x001125D8 SpotlightCameraMode::~SpotlightCameraMode
// @func 0x00112648 SpotlightCameraMode::~SpotlightCameraMode (deleting)
SpotlightCameraMode::~SpotlightCameraMode()
{
    EntitySetWorldTransform(spotlight, savedSpotlight);
}

// @func 0x001126D4 SpotlightCameraMode::Update
void SpotlightCameraMode::Update(float /*dt*/, CameraViewState& view)
{
    SetXYZ(view.transform.xAxis, transform.xAxis);
    SetXYZ(view.transform.yAxis, transform.yAxis);
    SetXYZ(view.transform.zAxis, transform.zAxis);
    SetXYZ(view.transform.translation, transform.translation);

    // The light hangs below the camera by the offset in its definition.
    ape::Matrix34 light = transform;
    const ape::Vec3 offset = SpotlightCameraOffset(spotlight);
    light.translation.x -= transform.xAxis.x * offset.x + transform.yAxis.x * offset.y + transform.zAxis.x * offset.z;
    light.translation.y -= transform.xAxis.y * offset.x + transform.yAxis.y * offset.y + transform.zAxis.y * offset.z;
    light.translation.z -= transform.xAxis.z * offset.x + transform.yAxis.z * offset.y + transform.zAxis.z * offset.z;
    EntitySetWorldTransform(spotlight, light);
}

// @func 0x00112870 SpotlightCameraMode::UpdateStage2
void SpotlightCameraMode::UpdateStage2(float dt, CameraViewState& /*view*/)
{
    if (!(player->classBits & 1))   // only a player steers
        return;
    void* pad = PlayerPad(player);
    const float stickY = PadAxis(pad, 3);
    const float stickX = PadAxis(pad, 2);
    const float* accel = g_cameraSpotlightRotationalAcceleration.Get();
    const float* damping = g_cameraSpotlightRotationalDamping.Get();
    const float* maxSpeed = g_cameraSpotlightRotationalMaxSpeed.Get();

    // Squared stick response, then drag back toward rest, then a speed cap.
    pitchSpeed += accel[0] * (stickY * std::fabs(stickY)) * dt;
    pitchSpeed = ApproachExp(pitchSpeed, 0.0f, damping[0], dt);
    if (std::fabs(pitchSpeed) > maxSpeed[0])
        pitchSpeed *= maxSpeed[0] / std::fabs(pitchSpeed);
    yawSpeed -= accel[1] * (stickX * std::fabs(stickX)) * dt;
    yawSpeed = ApproachExp(yawSpeed, 0.0f, damping[1], dt);
    if (std::fabs(yawSpeed) > maxSpeed[1])
        yawSpeed *= maxSpeed[1] / std::fabs(yawSpeed);

    // Turn about the camera's own position.
    const ape::Vec3 pos = transform.translation;
    ape::Matrix34 turn;
    ape::Matrix34RotationY(yawSpeed * dt, turn);
    ape::Matrix34 yawed;
    ape::Matrix34MulRotation(yawed, transform, turn);
    ape::Matrix34RotationX(pitchSpeed * dt, turn);
    ape::Matrix34MulRotation(transform, yawed, turn);
    SetXYZ(transform.translation, pos);
}

// ===========================================================================
// Default
// ===========================================================================

// @func 0x001002C4 DefaultCameraMode::~DefaultCameraMode
// @func 0x00100470 DefaultCameraMode::~DefaultCameraMode (deleting)
// @func 0x00100504 DefaultCameraMode::~DefaultCameraMode (thunk)
// @func 0x001004B8 DefaultCameraMode::~DefaultCameraMode (deleting thunk)
DefaultCameraMode::~DefaultCameraMode()
{
    AssignEntity(target, nullptr);
    if (phantomB) {
        DestroyPhantom(phantomB);
        phantomB = nullptr;
    }
    if (probeLink) {
        ReleaseProbeLink(probeLink);
        probeLink = nullptr;
    }
    if (phantomA)
        DestroyPhantom(phantomA);
    if (probeBodyB)
        DestroyHavokEntity(probeBodyB);
    if (probeBodyA)
        DestroyHavokEntity(probeBodyA);
}

namespace {
constexpr float kProbeAngularDamping = 7.0f;   // of probe body B, per second
}

// @func 0x000FF0D8 DefaultCameraMode::DefaultCameraMode
// The probe is a pair of bodies in the physics world: a heavy sphere (A)
// riding on the target and a light capsule (B) at the camera whose far end
// is joined to A. Body B's contacts (OnStep) tell the camera where the view
// is blocked; phantom A and phantom B (twice the size) test the space
// around the camera.
DefaultCameraMode::DefaultCameraMode(GameCamera* owner, Entity* entity) : CameraMode(owner)
{
    PushOverride(&targetSettings, false);
    AssignEntity(target, entity);
    if (target) {
        LoadTargetSettings();
        UpdateCollisionFilter();
    }

    ResolveSettings(current);
    current.colRadius = std::clamp(current.colRadius, 0.1f, 1.0f);
    probeFarLimit = current.colRadius;
    current.angleMin = std::clamp(current.angleMin, -89.0f, 89.0f);
    current.angleMax = std::clamp(current.angleMax, -89.0f, 89.0f);
    current.angleHome = std::max(std::min(current.angleHome, current.angleMax), current.angleMin);

    // The probe shares the target's collision group so it never hits the
    // target itself; a target without a body gets a group of its own.
    // NOTE: the console reads the group and the start position from the
    // target's rigid body; the entity position stands in for the body's.
    physics::World& world = physics::EnsureWorld();
    uint32_t targetFilter = 0;
    const uint32_t group = (target && EntityCollisionFilter(target, targetFilter)) ? (targetFilter >> 16)
                                                                                  : sly::NewCollisionSystemGroup();
    const ape::Vec3 start = target ? target->transform.translation : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
    collisionFilter = (group << 16) | 0x10;

    physics::BodyInfo infoA;
    infoA.shape = physics::Shape::MakeSphere(0.4f);
    infoA.transform.translation = start;
    infoA.mass = 1000.0f;
    infoA.linearDamping = 0.1f;
    infoA.angularDamping = 0.0f;
    infoA.gravityFactor = 0.0f;
    infoA.friction = 0.0f;
    infoA.restitution = 0.0f;
    infoA.filterInfo = (group << 16) | 0x1A;
    auto* bodyA = new physics::Body(infoA);
    bodyA->SetInertiaLocal(physics::IdentityFrame());
    bodyA->SetMaxAngularVelocity(3.14159274f);
    bodyA->SetAllowedPenetrationDepth(0.1f);
    world.Add(bodyA);
    probeBodyA = bodyA;

    // Next to nothing in mass, but as hard to turn as a ball of 4.5 m radius:
    // the level then stops the eye end without throwing it back. UpdateStage3
    // caps the turning speed.
    constexpr float kProbeMass = 0.01f;
    constexpr float kProbeInertiaRadius = 4.5f;
    physics::BodyInfo infoB;
    infoB.shape = physics::Shape::MakeCapsule({0.0f, 0.0f, 0.0f, 0.0f}, {probeEndX, probeEndY, probeLength, 0.0f},
                                              current.colRadius);
    infoB.transform.translation = start;
    infoB.mass = kProbeMass;
    infoB.angularDamping = kProbeAngularDamping;
    infoB.friction = 0.0f;
    infoB.restitution = 0.0f;
    infoB.gravityFactor = 0.0f;
    infoB.filterInfo = collisionFilter;
    infoB.qualityType = 5;
    auto* bodyB = new physics::Body(infoB);
    const float inertia = 0.4f * kProbeMass * kProbeInertiaRadius * kProbeInertiaRadius;   // of a solid ball
    ape::Matrix34 tensor = physics::IdentityFrame();
    tensor.xAxis.x = tensor.yAxis.y = tensor.zAxis.z = inertia;
    bodyB->SetInertiaLocal(tensor);
    bodyB->SetAllowedPenetrationDepth(current.colRadius * 0.25f);
    world.Add(bodyB);
    probeBodyB = bodyB;
    // NOTE: two properties of unknown meaning (0xA734004D = 0x7A30D7E3,
    // 0x91C7CF5B = 0).
    bodyB->SetProperty(ape::NameHash("OwnerType"), ape::NameHash("Entity"));
    bodyB->SetProperty(ape::NameHash("OwnerPtr"), 0);
    entity::RigidBodyAddContactListener(bodyB, static_cast<entity::EntityInterface17C*>(this));
    bodyB->field_A6 = 0;
    UpdateProbeLink();

    phantomA = CreateSpherePhantom(probeFarLimit, collisionFilter);
    phantomB = CreateSpherePhantom(probeFarLimit * 2.0f, collisionFilter);
}

// @func 0x000FE050 DefaultCameraMode::UpdateProbeLink
void DefaultCameraMode::UpdateProbeLink()
{
    if (!probeBodyA || !probeBodyB || !static_cast<physics::Body*>(probeBodyB)->InWorld())
        return;
    const ape::Vec3 nearEnd{0.0f, 0.0f, 0.5f, 0.0f};
    const ape::Vec3 farEnd{probeEndX, probeEndY, probeLength, 0.0f};
    if (probeLink)
        SetProbeLinkSegment(probeLink, nearEnd, farEnd);
    else
        probeLink = CreateProbeLink(probeBodyA, probeBodyB, nearEnd, farEnd);
}

// @func 0x00104310 DefaultCameraMode::SetProbeLength
void DefaultCameraMode::SetProbeLength(float distance)
{
    const float length = std::clamp(distance, 0.5f, 16.0f) + 1.0f;
    if (std::fabs(probeLength - length) < 0.01f)
        return;
    probeLength = length;
    auto* bodyB = static_cast<physics::Body*>(probeBodyB);
    if (!bodyB)
        return;
    physics::Shape capsule = bodyB->GetShape();
    // The capsule's far end (its local bounds less the radius along z).
    if (std::fabs(capsule.LocalBounds().max.z - capsule.radius - length) < 0.05f)
        return;
    bodyB->SetShape(physics::Shape::MakeCapsule({0.0f, 0.0f, 0.0f, 0.0f}, {probeEndX, probeEndY, length, 0.0f},
                                                capsule.radius));
    UpdateProbeLink();
}

// @func 0x001016A0 DefaultCameraMode::ProbeBlocked
bool DefaultCameraMode::ProbeBlocked(float dt)
{
    if (dt <= 0.0f || !probeBodyB)
        return false;
    auto* phantom = static_cast<physics::Phantom*>(static_cast<physics::WorldObject*>(phantomB));
    if (!phantom || !phantom->InWorld())
        return false;
    const auto* bodyB = static_cast<const physics::Body*>(probeBodyB);
    ape::Matrix34 frame = phantom->Transform();
    frame.translation = bodyB->Position();
    phantom->SetTransform(frame);

    // Penetrations of the phantom's shape with every body its filter
    // accepts, the probe bodies aside.
    physics::World& world = *phantom->GetWorld();
    for (physics::Body* body : world.Bodies()) {
        if (body == probeBodyA || body == probeBodyB)
            continue;
        if (!world.FilterAccepts(phantom->FilterInfo(), body->FilterInfo()))
            continue;
        if (physics::ShapesOverlap(phantom->GetShape(), frame, body->GetShape(), body->Transform()))
            return true;
    }
    return false;
}

// @func 0x00105360 DefaultCameraMode::ResetProbe
void DefaultCameraMode::ResetProbe(const ape::Vec3& eye, bool place)
{
    if (!target || !probeBodyA || !probeBodyB)
        return;
    const ape::Vec3 anchor = target->GetLocatorPosition(nullptr);
    auto* bodyA = static_cast<physics::Body*>(probeBodyA);
    if (bodyA->InWorld()) {
        ape::Matrix34 frame = bodyA->Transform();
        frame.translation = {anchor.x, anchor.y, anchor.z, frame.translation.pad};
        bodyA->SetTransform(frame);
        bodyA->SetLinearVelocity({0.0f, 0.0f, 0.0f, 0.0f});
        bodyA->SetAngularVelocity({0.0f, 0.0f, 0.0f, 0.0f});
    }
    MoveProbeTo(eye, place);
}

namespace {
// Sweeps the sphere phantom `probe` between two points; the nearest contact
// point in `at`.
bool SweepProbe(void* probe, const ape::Vec3& from, const ape::Vec3& to, ape::Vec3& at)
{
    auto* object = static_cast<physics::WorldObject*>(probe);
    if (!object || !object->InWorld())
        return false;
    std::vector<physics::ShapeCastResult> hits;
    if (object->AsPhantom()->LinearCastAll(from, to, hits) == 0)
        return false;
    at = hits.front().position;
    return true;
}
} // namespace

// @func 0x00103AC0 DefaultCameraMode::MoveProbeTo
// Puts probe body B at `eye` (no farther from body A than the probe length),
// its capsule axis (+z) pointing back at body A, at rest. With `place` the
// spot is first pulled in front of whatever lies between A and the eye.
void DefaultCameraMode::MoveProbeTo(const ape::Vec3& eye, bool place)
{
    if (!target || !probeBodyA || !probeBodyB)
        return;
    const ape::Vec3 anchor = static_cast<physics::Body*>(probeBodyA)->Position();
    ape::Vec3 spot = eye;
    ape::Vec3 offset = {eye.x - anchor.x, eye.y - anchor.y, eye.z - anchor.z, 0.0f};
    const float distance = std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z);
    if (distance > probeLength) {
        const float scale = probeLength / distance;
        spot = {anchor.x + offset.x * scale, anchor.y + offset.y * scale, anchor.z + offset.z * scale, 0.0f};
    }

    if (place) {
        // Phantom A (a sphere) swept from A to the spot: its nearest contact.
        ape::Vec3 at;
        if (SweepProbe(phantomA, anchor, spot, at)) {
            ape::Vec3 dir = {at.x - anchor.x, at.y - anchor.y, at.z - anchor.z, 0.0f};
            const float hitDistance = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
            if (hitDistance > 1e-5f) {
                dir.x /= hitDistance;
                dir.y /= hitDistance;
                dir.z /= hitDistance;
            }
            float keep = hitDistance - current.colRadius;
            if (keep < 0.1f)
                keep = 0.1f;
            spot = {anchor.x + dir.x * keep, anchor.y + dir.y * keep, anchor.z + dir.z * keep, 0.0f};
        }
    }

    // Direction from the spot back to body A (the stored fallback when the
    // two meet), then the shortest rotation taking +z onto it.
    ape::Vec3 back = {anchor.x - spot.x, anchor.y - spot.y, anchor.z - spot.z, 0.0f};
    float backLength = std::sqrt(back.x * back.x + back.y * back.y + back.z * back.z);
    if (backLength < 0.01f) {
        back = lastView.zAxis;
        backLength = std::sqrt(back.x * back.x + back.y * back.y + back.z * back.z);
    }
    ape::Quat rotation = {0.0f, 0.0f, 0.0f, 1.0f};
    if (backLength > 0.0f) {
        const float x = back.x / backLength, y = back.y / backLength, z = back.z / backLength;
        // Half-way vector between +z and the direction.
        const float hx = x, hy = y, hz = z + 1.0f;
        const float w = hz;   // dot(half, +z)
        if (std::fabs(w) > 0.001f) {
            // cross(+z, half) = (-hy, hx, 0)
            rotation = {-hy, hx, 0.0f, w};
            const float len = std::sqrt(hx * hx + hy * hy + w * w);
            rotation = {rotation.x / len, rotation.y / len, 0.0f, w / len};
        } else {
            // Opposite directions: half a turn about the x axis.
            rotation = {1.0f, 0.0f, 0.0f, 0.0f};
        }
    }

    auto* bodyB = static_cast<physics::Body*>(probeBodyB);
    if (!bodyB->InWorld())
        return;
    ape::Matrix34 frame;
    ape::Matrix34FromQuat(frame, rotation, spot);
    frame.translation.pad = 0.0f;
    bodyB->SetTransform(frame);
    bodyB->SetLinearVelocity({0.0f, 0.0f, 0.0f, 0.0f});
    bodyB->SetAngularVelocity({0.0f, 0.0f, 0.0f, 0.0f});
}

// @func 0x00100C18 DefaultCameraMode::UpdateFocus
void DefaultCameraMode::UpdateFocus(float dt)
{
    // The focus follows the target's locator. While a character is off the
    // ground (in the air, or no physics mode) its height stays at the
    // height anchor, so jumps do not bob the camera; the anchor catches up
    // whenever followHeight is set.
    ape::Vec3 locator = target->GetLocatorPosition(nullptr);
    const ape::Vec3 targetUp = target->transform.yAxis;
    const ape::Vec3 targetForward = target->transform.zAxis;

    bool settled = false;   // the target stands on something: anchor follows, followHeight off
    if (IsCharacterEntity(target)) {
        if (field_C1) {
            followHeight = true;
        } else {
            auto* physics = static_cast<components::PhysicsComponent*>(target->GetComponent00());
            const uint32_t mode = physics ? uint32_t(physics->MovementMode()) : 0u;
            if (physics && mode != components::kPhysMode_None && mode != components::kPhysMode_Air &&
                mode <= components::kPhysMode_WallClimb) {
                settled = true;
            } else if (target->GetState(0) == 1) {
                // In the air. Only the character's own jump (bit 31 of the
                // move flags) keeps the height; falls and launches take the
                // camera along, as do two more flags (NOTE: their meaning is
                // unknown).
                bool follow = followHeight;
                if (const uint8_t* data = target->StateData(0)) {
                    uint32_t stateFlags;
                    std::memcpy(&stateFlags, data + 0x30, sizeof(stateFlags));
                    constexpr uint32_t kOwnJump = 0x80000000u;
                    follow = follow || !(stateFlags & kOwnJump) || (stateFlags & (0x8000u | 0x400u)) != 0;
                }
                follow = follow || target->GetState(1) == 2;
                follow = follow || (target->classBits & 0x100000u) != 0;
                if (physics && (physics->flags & 0x04000000u))
                    settled = true;
                // Fallen below the anchor by more than the soft minimum.
                follow = follow || locator.y < heightAnchor.y + current.targetYMinSoft;
                followHeight = follow;
            }
        }
    } else if (target->typeBits[2] & (0x800u | 0x2000u)) {
        settled = true;
    }
    if (settled || followHeight || (field_150 & 0x80000000u))
        heightAnchor = locator;
    if (settled)
        followHeight = false;
    locator.y = heightAnchor.y;

    // Wanted offset: blends from Camera.Default.PosAdjustMin (camera close)
    // to the settings' posAdjust (camera at PosAdjustThreshold or farther).
    const float threshold = std::max(float(g_cameraDefaultPosAdjustThreshold), 0.6f);
    const float blend = std::clamp((current.gimbalRadius - 0.5f) / (threshold - 0.5f), 0.0f, 1.0f);
    const float* minAdjust = g_cameraDefaultPosAdjustMin.Get();
    const ape::Vec3 adjust = {minAdjust[0] + (current.posAdjust.x - minAdjust[0]) * blend,
                              minAdjust[1] + (current.posAdjust.y - minAdjust[1]) * blend,
                              minAdjust[2] + (current.posAdjust.z - minAdjust[2]) * blend, 0.0f};

    // The offset is expressed in the target's heading frame: right and
    // forward flat around the world up axis. An upright target (up within
    // 45 degrees of vertical) heads along its z axis, a tipped one along
    // its y axis.
    const float tilt = crt::ACosF(std::clamp(std::fabs(targetUp.y), -1.0f, 1.0f));
    const ape::Vec3 heading = tilt < 0.785398f ? targetForward : targetUp;
    const ape::Vec3 worldUp = {0.0f, 1.0f, 0.0f, 0.0f};
    ape::Vec3 right;
    ape::Vec3Cross(right, worldUp, heading);
    ape::Vec3Normalize(right);
    ape::Vec3 forward;
    ape::Vec3Cross(forward, right, worldUp);
    ape::Vec3 offset = {right.x * adjust.x + worldUp.x * adjust.y + forward.x * adjust.z,
                        right.y * adjust.x + worldUp.y * adjust.y + forward.y * adjust.z,
                        right.z * adjust.x + worldUp.z * adjust.y + forward.z * adjust.z, 0.0f};

    // Smoothed velocity of the (anchored) locator, for the look-ahead.
    if (field_150 & 0x80000000u) {
        locatorVelocity = {0.0f, 0.0f, 0.0f, 0.0f};
    } else if (dt > 1e-05f) {
        const float inv = 1.0f / dt;
        const ape::Vec3 velocity = {(locator.x - lastLocator.x) * inv, (locator.y - lastLocator.y) * inv,
                                    (locator.z - lastLocator.z) * inv, 0.0f};
        ape::Vec3 eased;
        ApproachExp3(eased, g_cameraDefaultLookAheadVelInterp, dt, locatorVelocity, velocity);
        locatorVelocity = eased;
    }
    lastLocator = locator;

    if (current.lookAheadVelMode != 0) {
        // Camera.Default.LookAheadVelMode 2 looks ahead along the target's
        // own velocity instead of the smoothed locator velocity.
        const ape::Vec3 velocity = g_cameraDefaultLookAheadVelMode == 2 ? target->GetVelocity() : locatorVelocity;
        offset.x += velocity.x * current.lookAheadXZ;
        offset.y += velocity.y * current.lookAheadY;
        offset.z += velocity.z * current.lookAheadXZ;
    }
    offset.y = std::max(std::min(offset.y, current.targetYMaxSoft), current.targetYMinSoft);

    if (field_C1) {
        // Just activated: jump straight to the offset.
        focusOffset.target = offset;
        focusOffset.targetVelocity = {0.0f, 0.0f, 0.0f, 0.0f};
        focusOffset.timeLeft = 0.0f;
        focusOffset.value = offset;
        focusOffset.velocity = {0.0f, 0.0f, 0.0f, 0.0f};
    } else if (dt > 0.0f) {
        const float inv = 1.0f / dt;
        focusOffset.targetVelocity = {(offset.x - focusOffset.target.x) * inv, (offset.y - focusOffset.target.y) * inv,
                                      (offset.z - focusOffset.target.z) * inv, 0.0f};
        focusOffset.target = offset;
        focusOffset.Step(1.0f / std::max(focusOffset.timeLeft, 0.05f), focusOffset.damping, dt);
    }
    focusOffset.timeLeft = std::max(current.posAdjustTime, 0.0f);

    wantedFocus = {locator.x + focusOffset.value.x, locator.y + focusOffset.value.y,
                   locator.z + focusOffset.value.z, 0.0f};
}

// @func 0x00101CC0 DefaultCameraMode::Update
void DefaultCameraMode::Update(float dt, CameraViewState& view)
{
    // A target that went away (or died) leaves the camera at its last view.
    if (!target || !(target->flags & entity::kEnt_Alive)) {
        view.transform = lastView;
        AssignEntity(target, nullptr);
        return;
    }

    // The eye is wherever the collision probe ended up.
    // NOTE: the console checks that the level has a physics world.
    auto* bodyB = static_cast<physics::Body*>(probeBodyB);
    if (bodyB && bodyB->InWorld())
        view.transform.translation = bodyB->Position();
    ape::Vec3& eye = view.transform.translation;
    current.gimbalRadius = std::clamp(ClampedLookAt(eye, focus, view.transform), 0.5f, 17.0f);
    ape::Vec3 direction = view.transform.zAxis;

    if (field_150 & 0x80000000u) {
        viewFrame = view.transform;
        field_150 &= 0x7FFFFFFFu;
    } else {
        // The remembered view frame trails the eye (Camera.Default.Smoothness).
        const float t = std::clamp(g_cameraDefaultSmoothness * dt, 0.0f, 1.0f);
        const ape::Vec3& from = viewFrame.translation;
        const ape::Vec3 trailed = {from.x + (eye.x - from.x) * t, from.y + (eye.y - from.y) * t,
                                   from.z + (eye.z - from.z) * t, 0.0f};
        ClampedLookAt(trailed, focus, viewFrame);
    }
    lastView = view.transform;
    {
        const float dx = focus.x - eye.x, dy = focus.y - eye.y, dz = focus.z - eye.z;
        view.focusDistance = std::sqrt(dx * dx + dy * dy + dz * dz);
    }

    CameraSettings wanted;
    ResolveSettings(wanted);
    current.BlendToward(dt, wanted);
    // While the probe is blocked the distance may shrink but not grow.
    // NOTE: the console passes twice probeFarLimit as ProbeBlocked's time.
    const bool blocked = ProbeBlocked(probeFarLimit * 2.0f);
    if ((!blocked || current.gimbalRadius > wanted.gimbalRadius) &&
        std::fabs(current.gimbalRadius - wanted.gimbalRadius) >= 1e-05f)
        current.gimbalRadius = ApproachExp(current.gimbalRadius, wanted.gimbalRadius, wanted.interp, dt);

    // Depth of field: focused on the farther of the target and the
    // secondary target, or easing back to Target.DOF.StartDist (and off
    // once there).
    view.fov = current.fov;
    view.dofEnabled = g_cameraDefaultTargetDOFEnable;
    view.dofBlendAlpha = g_cameraDefaultTargetDOFBlendAlpha;
    view.dofIterations = uint32_t(int32_t(g_cameraDefaultTargetDOFIterations));
    if (secondaryTarget) {
        auto distanceTo = [&](const ape::Vec3& p) {
            const float dx = p.x - eye.x, dy = p.y - eye.y, dz = p.z - eye.z;
            return std::sqrt(dx * dx + dy * dy + dz * dz);
        };
        const float farthest = std::max(distanceTo(target->Position()), distanceTo(secondaryTarget->Position()));
        dofDistance = ApproachExp(dofDistance, farthest, g_cameraDefaultTargetDOFInterpIn, dt);
    } else {
        const float start = g_cameraDefaultTargetDOFStartDist;
        dofDistance = ApproachExp(dofDistance, start, g_cameraDefaultTargetDOFInterpOut, dt);
        if (std::fabs(dofDistance - start) < 0.001f)
            view.dofEnabled = false;
    }
    if (view.dofEnabled) {
        const float halfFov = current.fov * 0.5f * 0.017453292f;
        view.dofRange = g_cameraDefaultTargetDOFOffsetDist + dofDistance * 0.5f / crt::TanF(halfFov);
    }

    // Ease the focus toward the wanted one; vertically at the up or down
    // rate, never lagging outside the soft height limits.
    UpdateFocus(dt);
    const float oldY = focus.y;
    ape::Vec3 eased;
    ApproachExp3(eased, current.lookAtXZInterp, dt, focus, wantedFocus);
    focus = eased;
    const float rate = wantedFocus.y >= oldY ? current.lookAtYUpInterp : current.lookAtYDownInterp;
    const float y = ApproachExp(oldY, wantedFocus.y, rate, dt);
    const float lag = std::max(std::min(wantedFocus.y - y, current.targetYMaxSoft), current.targetYMinSoft);
    focus.y = wantedFocus.y - lag;

    // Look down at least angleMin degrees, up to Camera.Default.CorneredAngle
    // as the camera is pushed within CorneredThreshold (+0.5) of the target.
    const float threshold = std::max(std::min(float(g_cameraDefaultCorneredThreshold), 3.0f), 0.1f);
    const float cornered = std::clamp((threshold + 0.5f - current.gimbalRadius) / threshold, 0.0f, 1.0f);
    const float minDown = current.angleMin + (g_cameraDefaultCorneredAngle - current.angleMin) * cornered;
    const ape::Vec3 down = {0.0f, -1.0f, 0.0f, 0.0f};
    ape::Vec3 limited;
    RotateTowards((90.0f - minDown) * 0.017453292f, limited, down, direction);
    direction = limited;
    LookAlong(direction, view.transform);
    eye = {focus.x - direction.x * current.gimbalRadius, focus.y - direction.y * current.gimbalRadius,
           focus.z - direction.z * current.gimbalRadius, eye.pad};
}

// @func 0x00102BE8 DefaultCameraMode::UpdateStage2
// Steers the look direction: the right stick turns it (or, while the
// invert-Y prompt is up, answers it), a pending TurnToward eases it toward
// wantedDirection, otherwise it drifts behind a moving target's heading or
// pitches down while the target falls. The result is kept inside the pitch
// limits and the eye is placed gimbalRadius behind the focus along it.
void DefaultCameraMode::UpdateStage2(float dt, CameraViewState& view)
{
    if (!target)
        return;
    constexpr float kDegToRad = 0.017453292f;
    ape::Vec3 dir = {view.transform.zAxis.x, view.transform.zAxis.y, view.transform.zAxis.z, 0.0f};
    const float joyMin = g_cameraDefaultAdjustJoyMin;

    // Right stick of the player controlling the target.
    float stickX = 0.0f, stickY = 0.0f;
    if (CameraStickControlsTarget(target)) {
        void* pad = PlayerPad(target);
        // NOTE: axis 0x18 is subtracted from both sticks; its meaning is unknown.
        stickX = PadAxis(pad, 2) - PadAxis(pad, 0x18);
        stickY = PadAxis(pad, 3) - PadAxis(pad, 0x18);
        uint32_t* options = g_game ? &g_game->settings.flags : nullptr;
        if (field_214 && options) {
            // Invert-Y prompt: up inverts, down keeps the normal look.
            if (stickY >= joyMin) {
                *options |= GameSettings::kFlag_InvertCameraY;
                field_214 = false;
            } else if (stickY <= -joyMin) {
                *options &= ~GameSettings::kFlag_InvertCameraY;
                field_214 = false;
            } else {
                stickX = 0.0f;
            }
        }
        if (options && (*options & GameSettings::kFlag_InvertCameraX))
            stickX = -stickX;
        if (options && (*options & GameSettings::kFlag_InvertCameraY))
            stickY = -stickY;
        if (std::fabs(stickX) >= joyMin || std::fabs(stickY) >= joyMin)
            lastStickTime = ape::GetFrameClock().totalTime;
    }

    // Probe contacts are judged against the stick direction in the view plane.
    probeDirection = {view.transform.xAxis.x * stickX + view.transform.yAxis.x * stickY,
                      view.transform.xAxis.y * stickX + view.transform.yAxis.y * stickY,
                      view.transform.xAxis.z * stickX + view.transform.yAxis.z * stickY, 0.0f};
    if (probeDirection.x * probeDirection.x + probeDirection.y * probeDirection.y +
            probeDirection.z * probeDirection.z > 1.0f)
        ape::Vec3Normalize(probeDirection);

    // Pushing the camera into a wall pulls it in.
    const float pushRate = g_cameraDefaultGimbalRadiusPushRate;
    if (probeFacing > 0.0f && pushRate > 0.0f)
        current.gimbalRadius = std::clamp(current.gimbalRadius - probeFacing * probeFacing * pushRate * dt, 0.5f, 17.0f);
    probeFacing = 0.0f;

    // Direction blended toward `want` at `blend` per second, turning at most
    // `maxTurn` radians this frame.
    auto steer = [&](const ape::Vec3& want, float blend, float maxTurn) {
        const ape::Vec3 previous = dir;
        BlendDirection(dir, previous, want, blend * dt);
        ape::Vec3 limited;
        RotateTowards(maxTurn, limited, previous, dir);
        dir = {limited.x, limited.y, limited.z, 0.0f};
    };

    if (turnTime > 0.0f) {
        turnTime -= dt;
        const float rate = std::clamp(float(g_cameraDefaultColMaxAngularVelocity), 0.5f, 10.0f);
        steer(wantedDirection, g_cameraDefaultReorientStrength, std::max(1.0f, rate * 180.0f) * dt);
    } else if (!(target->GetState(0) == 2 && (target->GetState(1) == 5 || target->GetState(1) == 1))) {
        if (stickX * stickX + stickY * stickY >= joyMin * joyMin) {
            // Stick: pitch about the view's x axis, then yaw about world y.
            ape::Matrix34 frame = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 0 } };
            LookAlong(dir, frame);
            if (std::fabs(stickY) >= joyMin) {
                ape::Matrix34 pitch;
                ape::Matrix34RotationX(stickY * current.vertInputRotScalar * dt * kDegToRad, pitch);
                ape::Matrix34PreMultiply(frame, pitch);
            }
            if (std::fabs(stickX) >= joyMin) {
                ape::Matrix34 yaw;
                ape::Matrix34RotationY(-(stickX * current.horzInputRotScalar * dt * kDegToRad), yaw);
                ape::Matrix34PostMultiply(frame, yaw);
            }
            dir = {frame.zAxis.x, frame.zAxis.y, frame.zAxis.z, 0.0f};
        } else {
            const ape::Vec3 velocity = target->GetVelocity();
            const float speed = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
            const bool moving = speed >= g_cameraDefaultAdjustSqVelMin && target->GetState(0) != 3;
            const bool followHeading = moving || (target->typeBits[2] & (0x800u | 0x2000u)) != 0;
            if (followHeading) {
                // Drift behind the target's heading at the home pitch, faster
                // the faster it moves.
                const float span = current.headingHighSpeed - current.headingLowSpeed;
                const float t = std::clamp((speed - current.headingLowSpeed) / span, 0.0f, 1.0f);
                const float blend = current.headingLowSpeedInterp +
                                    (current.headingHighSpeedInterp - current.headingLowSpeedInterp) * t;
                ape::Vec3 heading = {target->transform.zAxis.x, 0.0f, target->transform.zAxis.z, 0.0f};
                const float flat = heading.x * heading.x + heading.z * heading.z;
                if (std::fabs(flat) >= 1e-05f) {
                    const float inv = 1.0f / std::sqrt(flat);
                    const float home = current.angleHome * kDegToRad;
                    const float c = ape::FastCos(home);
                    const ape::Vec3 want = {heading.x * inv * c, -ape::FastSin(home), heading.z * inv * c, 0.0f};
                    steer(want, blend, current.headingMaxRate * kDegToRad * dt);
                }
            } else if (target->GetState(0) == 1 && target->GetState(1) == 0 && followHeight) {
                // Falling: pitch down to Camera.Default.FallPitch.
                const float flat = dir.x * dir.x + dir.z * dir.z;
                if (std::fabs(flat) >= 1e-05f) {
                    const float inv = 1.0f / std::sqrt(flat);
                    const float pitch = g_cameraDefaultFallPitch * kDegToRad;
                    const float c = ape::FastCos(pitch);
                    const ape::Vec3 want = {dir.x * inv * c, -ape::FastSin(pitch), dir.z * inv * c, 0.0f};
                    ape::Vec3 turned;
                    RotateTowards(g_cameraDefaultFallPitchRate * kDegToRad * dt, turned, dir, want);
                    dir = {turned.x, turned.y, turned.z, 0.0f};
                }
            }
        }
    }

    // Pitch limits (drowning has its own lower limit), then the eye behind
    // the focus.
    const bool drowning = target->GetState(0) == 2 && target->GetState(1) == 3;
    const float lowLimit = drowning ? float(g_cameraDefaultAngleMinDrowning) : current.angleMin;
    const ape::Vec3 back = {-dir.x, -dir.y, -dir.z, 0.0f};
    ape::Vec3 limited;
    ClampDirectionPitch(lowLimit * kDegToRad, current.angleMax * kDegToRad, limited, back);
    dir = {-limited.x, -limited.y, -limited.z, 0.0f};
    const float radius = current.gimbalRadius;
    view.transform.translation.x = focus.x - dir.x * radius;
    view.transform.translation.y = focus.y - dir.y * radius;
    view.transform.translation.z = focus.z - dir.z * radius;
    LookAlong(dir, view.transform);
}


// @func 0x00104508 DefaultCameraMode::UpdateStage3
// Drives the probe bodies for the physics step: body A toward the target's
// locator, body B toward the eye placed by stage 2, and body B's turn toward
// the eye's direction from the locator, all as velocities reaching their goal
// in one frame (scaled by the camera's time scale). A probe stretched or
// squashed past its length for 0.3 s is snapped back into shape. The view
// itself is the probe frame cached by the last step (viewFrame).
void DefaultCameraMode::UpdateStage3(float dt, CameraViewState& view)
{
    if (dt == 0.0f || !target)
        return;
    auto* bodyA = static_cast<physics::Body*>(probeBodyA);
    auto* bodyB = static_cast<physics::Body*>(probeBodyB);
    if (!bodyA || !bodyB)
        return;
    // NOTE: the camera entity's +0xD4 is its time scale (named cullDistance in Entity).
    const float timeScale = camera ? camera->cullDistance : 1.0f;
    constexpr float kPi = 3.14159274f;
    bodyB->SetMaxAngularVelocity(std::clamp(float(g_cameraDefaultColMaxAngularVelocity), 0.5f, 10.0f) * kPi * timeScale);

    ape::Vec3 anchor = bodyA->Position();
    ape::Vec3 probeEnd = bodyB->Position();
    const ape::Vec3 locator = target->GetLocatorPosition(nullptr);
    const ape::Vec3 eye = view.transform.translation;
    const ape::Vec3 probeAxis = bodyB->Transform().zAxis;
    auto along = [&](const ape::Vec3& a, const ape::Vec3& b) {
        return probeAxis.x * (a.x - b.x) + probeAxis.y * (a.y - b.y) + probeAxis.z * (a.z - b.z);
    };
    const float span = along(anchor, probeEnd);
    SetProbeLength(span);

    if (probeLink) {
        relinkCooldown = std::max(relinkCooldown - dt, 0.0f);
        const float slack = current.colRadius + 0.4f;
        if (span < -slack || span > probeLength + slack)
            stretchTime += dt;
        else
            stretchTime = 0.0f;
        if (stretchTime >= 0.3f && relinkCooldown <= 0.0f) {
            MoveProbeTo(probeEnd, true);
            anchor = bodyA->Position();
            probeEnd = bodyB->Position();
            stretchTime = 0.0f;
            relinkCooldown = 1.0f;
        }
    }

    const float invDt = 1.0f / dt;
    if (bodyA->InWorld()) {
        bodyA->SetLinearVelocity({(locator.x - anchor.x) * invDt * timeScale, (locator.y - anchor.y) * invDt * timeScale,
                                  (locator.z - anchor.z) * invDt * timeScale, 0.0f});
    }
    if (bodyB->InWorld()) {
        // Body B's mass sits at body A's end of the probe, so it turns about the target.
        bodyB->SetLocalCenterOfMass({0.0f, 0.0f, along(anchor, probeEnd), 0.0f});
        bodyB->SetLinearVelocity({(eye.x - probeEnd.x) * invDt * timeScale, (eye.y - probeEnd.y) * invDt * timeScale,
                                  (eye.z - probeEnd.z) * invDt * timeScale, 0.0f});
    }

    // Turn body B so the probe (A to B) lines up with locator-to-eye; when
    // either is degenerate, the stored view's z axis toward the new one.
    ape::Vec3 currentDir = {probeEnd.x - anchor.x, probeEnd.y - anchor.y, probeEnd.z - anchor.z, 0.0f};
    ape::Vec3 wantedDir = {eye.x - locator.x, eye.y - locator.y, eye.z - locator.z, 0.0f};
    auto lengthSq = [](const ape::Vec3& v) { return v.x * v.x + v.y * v.y + v.z * v.z; };
    if (!(lengthSq(currentDir) > 0.001f && lengthSq(wantedDir) > 0.001f)) {
        currentDir = lastView.zAxis;
        wantedDir = view.transform.zAxis;
    } else {
        ape::Vec3Normalize(currentDir);
        ape::Vec3Normalize(wantedDir);
    }
    ape::Vec3 spin;
    ape::Vec3Cross(spin, currentDir, wantedDir);
    // The tuned number makes up for what the body's damping takes in 1/60 s.
    // PC: in a shorter frame it takes less.
    const float damped = 1.0f - kProbeAngularDamping / 60.0f;
    const float dampedHere = 1.0f - kProbeAngularDamping / 60.0f * ape::FrameShare();
    const float gain = g_cameraDefaultSecretCameraAntiDampingNumber * 0.01f * (damped / dampedHere) / dt * timeScale;
    spin = {spin.x * gain, spin.y * gain, spin.z * gain, 0.0f};
    if (std::sqrt(lengthSq(spin)) < 0.01f)
        spin = {0.0f, 0.0f, 0.0f, 0.0f};
    if (bodyB->InWorld())
        bodyB->SetAngularVelocity(spin);

    SetXYZ(view.transform.xAxis, viewFrame.xAxis);
    SetXYZ(view.transform.yAxis, viewFrame.yAxis);
    SetXYZ(view.transform.zAxis, viewFrame.zAxis);
    SetXYZ(view.transform.translation, viewFrame.translation);
}


// @func 0x00105610 DefaultCameraMode::FindClearEye
void DefaultCameraMode::FindClearEye(ape::Vec3& eye)
{
    static constexpr float kNearLimit = 2.0f;
    // Headings tried, in degrees off the target's facing.
    static constexpr float kHeadings[12] = {0.0f, 30.0f, -30.0f, 60.0f, -60.0f, 90.0f,
                                            -90.0f, 120.0f, -120.0f, 150.0f, -150.0f, 180.0f};
    if (!target || !phantomA)
        return;
    if (!static_cast<physics::WorldObject*>(phantomA)->InWorld())
        return;
    const ape::Vec3 anchor = target->GetLocatorPosition(nullptr);
    auto distanceFromAnchor = [&](const ape::Vec3& p) {
        const float dx = p.x - anchor.x, dy = p.y - anchor.y, dz = p.z - anchor.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    };
    // Distance to the first obstacle, or to the eye when the way is clear.
    auto clearance = [&](const ape::Vec3& to) {
        ape::Vec3 at;
        return SweepProbe(phantomA, anchor, to, at) ? distanceFromAnchor(at) : -1.0f;
    };
    const float first = clearance(eye);
    if ((first < 0.0f ? distanceFromAnchor(eye) : first) >= kNearLimit)
        return;

    // The target's facing flattened onto the ground (+z when it has none),
    // pitched down by the home angle.
    const ape::Vec3& facing = target->transform.zAxis;
    float fx = facing.x, fz = facing.z;
    const float flat = fx * fx + fz * fz;
    if (std::fabs(flat) < 1e-05f) {
        fx = 0.0f;
        fz = 1.0f;
    } else {
        const float inv = 1.0f / std::sqrt(flat);
        fx *= inv;
        fz *= inv;
    }
    const float home = current.angleHome * 0.017453292f;
    const float c = ape::FastCos(home);
    const ape::Vec3 base = {fx * c, -ape::FastSin(home), fz * c, 0.0f};
    for (float heading : kHeadings) {
        ape::Matrix34 turn;
        ape::Matrix34RotationY(heading * 0.017453292f, turn);
        ape::Vec3 dir = base;
        ape::Matrix34RotateVectorInPlace(dir, turn);
        const float distance = current.gimbalRadius;
        const ape::Vec3 candidate = {focus.x - dir.x * distance, focus.y - dir.y * distance,
                                     focus.z - dir.z * distance, 0.0f};
        const float blocked = clearance(candidate);
        if (blocked < 0.0f || blocked > kNearLimit) {
            eye = {candidate.x, candidate.y, candidate.z, eye.pad};
            return;
        }
    }
}

// @func 0x00104F80 DefaultCameraMode::Activate
void DefaultCameraMode::Activate()
{
    field_C1 = true;
    probeDirection = {0.0f, 0.0f, 0.0f, 0.0f};
    if (!target)
        return;

    CameraViewState view;
    view.transform = camera->transform;
    view.fov = camera->fov;
    view.focusDistance = camera->focusDistance;

    ResolveSettings(current);
    current.colRadius = std::clamp(current.colRadius, 0.1f, 1.0f);
    current.angleMin = std::clamp(current.angleMin, -89.0f, 89.0f);
    current.angleMax = std::clamp(current.angleMax, -89.0f, 89.0f);
    current.angleHome = std::max(std::min(current.angleHome, current.angleMax), current.angleMin);
    UpdateFocus(0.0f);
    focus = wantedFocus;

    // Behind the target's flattened facing (+z when it has none), pitched
    // down by the home angle, at the current distance.
    const bool chosen = startDirection.x != 0.0f || startDirection.z != 0.0f;
    const ape::Vec3 facing = chosen ? startDirection : target->transform.zAxis;
    startDirection = {};
    float fx = facing.x, fz = facing.z;
    const float flat = fx * fx + fz * fz;
    if (std::fabs(flat) < 1e-05f) {
        fx = 0.0f;
        fz = 1.0f;
    } else {
        const float inv = 1.0f / std::sqrt(flat);
        fx *= inv;
        fz *= inv;
    }
    const float home = current.angleHome * 0.017453292f;
    const float c = ape::FastCos(home);
    const ape::Vec3 dir = {fx * c, -ape::FastSin(home), fz * c, 0.0f};
    const float distance = current.gimbalRadius;
    const ape::Vec3 eye = {focus.x - dir.x * distance, focus.y - dir.y * distance, focus.z - dir.z * distance, 0.0f};
    view.transform.translation = eye;
    ClampedLookAt(eye, focus, view.transform);
    ActivateFrom(view);
    field_150 |= 0x80000000u;
}

// @func 0x00105F90 DefaultCameraMode::ActivateFrom
void DefaultCameraMode::ActivateFrom(const CameraViewState& previous)
{
    field_C1 = true;
    field_150 &= 0x7FFFFFFFu;
    probeDirection = {0.0f, 0.0f, 0.0f, 0.0f};
    if (!target)
        return;

    ResolveSettings(current);
    current.colRadius = std::clamp(current.colRadius, 0.1f, 1.0f);
    current.angleMin = std::clamp(current.angleMin, -89.0f, 89.0f);
    current.angleMax = std::clamp(current.angleMax, -89.0f, 89.0f);
    current.angleHome = std::max(std::min(current.angleHome, current.angleMax), current.angleMin);

    UpdateFocus(0.0f);
    focus = wantedFocus;
    UpdateCollisionFilter();

    // Start from the previous camera position (moved clear if it is boxed
    // in), looking at the focus from a distance kept within 0.5..16.
    // NOTE: the console adjusts the caller's view in place; the callers only
    // pass a scratch view, so a copy behaves the same.
    CameraViewState view = previous;
    ape::Vec3& eye = view.transform.translation;
    FindClearEye(eye);
    const float distance = ClampedLookAt(eye, focus, view.transform);
    current.gimbalRadius = std::clamp(distance, 0.5f, 16.0f);
    if (std::fabs(current.gimbalRadius - distance) >= 1e-05f) {
        const ape::Vec3& z = view.transform.zAxis;
        eye = {focus.x - z.x * current.gimbalRadius, focus.y - z.y * current.gimbalRadius,
               focus.z - z.z * current.gimbalRadius, eye.pad};
    }

    SetProbeLength(current.gimbalRadius);
    physics::World& world = physics::EnsureWorld();
    for (void* body : {probeBodyA, probeBodyB}) {
        auto* probe = static_cast<physics::Body*>(body);
        if (probe && !probe->InWorld())
            world.Add(probe);
    }
    UpdateProbeLink();
    ResetProbe(eye, true);

    smoothingTime = 0.0f;
    lastView = view.transform;
    viewFrame = view.transform;
}

// @func 0x000FE828 DefaultCameraMode::UpdateCollisionFilter
void DefaultCameraMode::UpdateCollisionFilter()
{
    if (!target)
        return;
    uint32_t filter;
    if (!EntityCollisionFilter(target, filter))
        return;
    // Same group as the target (so it never collides with it), layer 0x10.
    filter = (filter & 0xFFFF0000u) | 0x10;
    if (filter == collisionFilter)
        return;
    collisionFilter = filter;
    if (probeBodyA)
        SetEntityCollisionFilter(probeBodyA, filter);
    if (probeBodyB)
        SetEntityCollisionFilter(probeBodyB, filter);
    if (phantomA)
        SetPhantomCollisionFilter(phantomA, filter);
    if (phantomB)
        SetPhantomCollisionFilter(phantomB, filter);
}

// @func 0x00108480 FollowCameraMode::LoadTargetSettings
void FollowCameraMode::LoadTargetSettings()
{
    constexpr uint32_t kTypeBit_Character = 3;
    const entity::Entity* character = target && target->HasTypeBit(kTypeBit_Character) ? target : nullptr;
    if (character) {
        settings = static_cast<const entity::CharacterDef*>(character->def)->followBlock;
    } else {
        settings.LoadDefaults();
    }
    gimbalReturn = (settings.gimbalReturn & 1) != 0;
    changedA |= 0xFFFFu;
    changedB |= 0x1Fu;
}

// @func 0x001088E4 FollowCameraMode::SetTarget
void FollowCameraMode::SetTarget(Entity* entity)
{
    AssignEntity(target, entity);
    if (entity)
        LoadTargetSettings();
}

// @func 0x000FEACC DefaultCameraMode::LoadTargetSettings
void DefaultCameraMode::LoadTargetSettings()
{
    const CameraSettings* source = nullptr;
    if (target) {
        if (IsCharacterEntity(target))
            source = CharacterCameraSettings(target);
        else if (IsVehicleEntity(target))
            source = VehicleCameraSettings(target);
    }
    if (source)
        targetSettings = *source;
    else
        targetSettings.LoadDefaults();
}

// @func 0x000FEEBC DefaultCameraMode::SetTarget
void DefaultCameraMode::SetTarget(Entity* entity)
{
    AssignEntity(target, entity);
    if (entity) {
        LoadTargetSettings();
        UpdateCollisionFilter();
    }
}

// @func 0x000FE3E8 DefaultCameraMode::ResolveSettings
void DefaultCameraMode::ResolveSettings(CameraSettings& out) const
{
    out = targetSettings;
    for (int i = 0; i < overrideCount; ++i) {
        if (overrides[i])
            out.ApplyOverride(*overrides[i]);
    }
}

// @func 0x000FEF54 DefaultCameraMode::PushOverride
void DefaultCameraMode::PushOverride(CameraSettings* settings, bool keepOnTop)
{
    settings->field_78 = keepOnTop;
    if (!keepOnTop && overrideCount != 0 && overrides[overrideCount - 1]->field_78) {
        // Slide in below the entries that stay on top.
        for (int i = overrideCount; i > 0; --i) {
            if (!overrides[i - 1]->field_78) {
                overrides[i] = settings;
                ++overrideCount;
                return;
            }
            overrides[i] = overrides[i - 1];
        }
        // NOTE: with every entry flagged the console drops the new one.
        return;
    }
    overrides[overrideCount++] = settings;
}

// @func 0x001071CC DefaultCameraMode::RemoveOverride
CameraSettings* DefaultCameraMode::RemoveOverride(CameraSettings* settings)
{
    if (overrideCount >= 2 && overrides[overrideCount - 1] == settings) {
        overrides[--overrideCount] = nullptr;
        return settings;
    }
    for (int i = overrideCount - 1; i > 0; --i) {
        if (overrides[i] != settings)
            continue;
        --overrideCount;
        for (int j = i; j < overrideCount; ++j)
            overrides[j] = overrides[j + 1];
        overrides[overrideCount] = nullptr;
        return settings;
    }
    return nullptr;
}

// @func 0x00106700 DefaultCameraMode::SetSecondaryTarget
void DefaultCameraMode::SetSecondaryTarget(Entity* entity)
{
    if (secondaryTarget != entity)
        targetSettings.fov = entity ? g_cameraDefaultTargetFOV : g_cameraDefaultFOV;
    secondaryTarget = entity;
}

// @func 0x001062B8 DefaultCameraMode::Deactivate
void DefaultCameraMode::Deactivate()
{
    if (probeLink) {
        ReleaseProbeLink(probeLink);
        probeLink = nullptr;
    }
    if (probeBodyB)
        RemoveHavokEntityFromWorld(probeBodyB);
    if (probeBodyA)
        RemoveHavokEntityFromWorld(probeBodyA);
}

// @func 0x00106350 DefaultCameraMode::ResetSettings
void DefaultCameraMode::ResetSettings()
{
    targetSettings.LoadDefaults();
    const bool flag = targetSettings.field_78;
    const uint32_t mask = targetSettings.overrideMask;
    current = targetSettings;
    current.field_78 = flag;
    current.overrideMask = mask;
    angleInterp = g_cameraDefaultAngleInterp;
}

// @func 0x00100570 DefaultCameraMode::Tick
bool DefaultCameraMode::Tick(float dt, CameraViewState& view)
{
    if (std::fabs(dt) >= 1e-05f) {
        // Smooth the frame time, fading the smoothing in over five seconds.
        if (smoothingTime <= 0.1f) {
            dtSpring.target = dt;
            dtSpring.targetVelocity = 0.0f;
            dtSpring.value = dt;
            dtSpring.velocity = 0.0f;
        }
        smoothingTime += dt;
        dtSpring.timeLeft = 2.0f;
        dtSpring.Update(dt, dt);
        const float weight = ape::Saturate(smoothingTime / 5.0f);
        dt = (dtSpring.value - dt) * weight + dt;
    }
    UpdateCollisionFilter();
    Update(dt, view);
    UpdateStage2(dt, view);
    UpdateStage3(dt, view);

    // Optional roll.
    ape::Matrix34 roll;
    ape::Matrix34RotationZ(g_cameraDefaultRotationZ * 0.017453292f, roll);
    const ape::Matrix34 rolled = view.transform;
    ape::Matrix34MulRotationKeepTranslation(view.transform, rolled, roll);
    field_C1 = false;
    probeContacts = 0;
    return true;
}

// @func 0x0010660C DefaultCameraMode::GetDebugText
const char* DefaultCameraMode::GetDebugText()
{
    return ape::TempFormat("Target: %s\nSec Tgt: %s\nGimbal Radius: %5.2f", target ? EntityName(target) : "<none>",
                           secondaryTarget ? EntityName(secondaryTarget) : "<none>", current.gimbalRadius);
}

// @func 0x00106B80 DefaultCameraMode::OnStep
// @func 0x00106F20 DefaultCameraMode::OnStep (thunk, +0x0C)
// Contact callback of the probe bodies: a contact is kept (and counted)
// only when it lies between the two probe bodies along body B's z axis;
// contacts not past probeFarLimit also raise probeFacing.
void DefaultCameraMode::OnStep(const void* info)
{
    auto* event = const_cast<physics::ContactPointEvent*>(static_cast<const physics::ContactPointEvent*>(info));
    if (!event || !probeBodyA || !probeBodyB)
        return;
    const auto* bodyA = static_cast<const physics::Body*>(probeBodyA);
    const auto* bodyB = static_cast<const physics::Body*>(probeBodyB);
    if (!bodyB->InWorld())
        return;
    entity::ContactEventSetFriction(event, 0.0f);

    // NOTE: the console refreshes the cached frame on every callback except
    // the first of a manifold that has more to come; the PC event has no
    // manifold flags, so it is refreshed each time.
    probeBPosition = bodyB->Position();
    probeAPosition = bodyA->Position();
    probeFrame = bodyB->Transform();
    const ape::Vec3& axis = probeFrame.zAxis;
    probeSpan = axis.x * (probeAPosition.x - probeBPosition.x) + axis.y * (probeAPosition.y - probeBPosition.y) +
                axis.z * (probeAPosition.z - probeBPosition.z);

    const ape::Vec3& point = event->position;
    const float along = axis.x * (point.x - probeBPosition.x) + axis.y * (point.y - probeBPosition.y) +
                        axis.z * (point.z - probeBPosition.z);
    if (along <= probeFarLimit) {
        // From the obstacle towards the probe. NOTE: the console takes the
        // normal as it is; its probe is always body 0 there.
        ape::Vec3 n = entity::ContactEventNormal(event);
        if (event->bodies[0] != bodyA && event->bodies[0] != bodyB)
            n = {-n.x, -n.y, -n.z, 0.0f};
        const float facing = -(probeDirection.x * n.x + probeDirection.y * n.y + probeDirection.z * n.z);
        probeFacing = std::max(probeFacing, facing);
    }
    if (along < probeSpan) {
        event->disabled = false;
        ++probeContacts;
    } else {
        event->disabled = true;
    }
}

// ===========================================================================
// Shoulder
// ===========================================================================

// @func 0x001072BC ShoulderSettings::LoadDefaults
void ShoulderSettings::LoadDefaults()
{
    const float* o = g_cameraShoulderOffset.Get();
    offset = { o[0], o[1], o[2], offset.pad };
    const float* c = g_cameraShoulderColOffset.Get();
    colOffset = { c[0], c[1], c[2], colOffset.pad };
    fov = g_cameraShoulderFOV;
}

// @func 0x00107320 ShoulderCameraMode::ShoulderCameraMode
ShoulderCameraMode::ShoulderCameraMode(GameCamera* owner, Entity* entity) : CameraMode(owner), target(entity)
{
    settings.LoadDefaults();
    const uint32_t group = (entity && IsCharacterEntity(entity)) ? CharacterCollisionGroup(entity) : 0;
    phantom = CreateSpherePhantom(g_cameraShoulderColRadius, (group << 16) | 0x10);
}

// @func 0x00107618 ShoulderCameraMode::~ShoulderCameraMode
// @func 0x00107698 ShoulderCameraMode::~ShoulderCameraMode (deleting)
ShoulderCameraMode::~ShoulderCameraMode()
{
    if (phantom) {
        DestroyPhantom(phantom);
        phantom = nullptr;
    }
}

// @func 0x00761730 ShoulderCameraMode::SetFov
void ShoulderCameraMode::SetFov(float fov)
{
    const float capped = 179.0f - fov >= 0.0f ? fov : 179.0f;   // NaN gives 179
    settings.fov = capped - 1.0f >= 0.0f ? capped : 1.0f;
}

// @func 0x00107890 ShoulderCameraMode::Update
// The view looks along the target's shooting aim direction, or its
// own forward axis, from the shoulder offset; when the sphere phantom swept
// from the target to that position hits something the view eases over to
// the collision offset (Camera.Shoulder.ColEaseInTime), stays there until
// the way has been clear for ColResetTime and eases back (ColEaseOutTime).
void ShoulderCameraMode::Update(float dt, CameraViewState& view)
{
    if (!target || !phantom)
        return;

    ape::Vec3 right, up, forward;
    if (auto* shooting = static_cast<components::ShootingComponent*>(entity::EntityComponent25(target))) {
        const ape::Vec3& d = shooting->aimDirection;
        const float invD = 1.0f / std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        forward = {d.x * invD, d.y * invD, d.z * invD, 0.0f};
        // right = worldUp x forward, up = forward x right.
        right = {forward.z, 0.0f, -forward.x, 0.0f};
        const float invR = 1.0f / std::sqrt(right.x * right.x + right.y * right.y + right.z * right.z);
        right = {right.x * invR, right.y * invR, right.z * invR, 0.0f};
        up = {forward.y * right.z - forward.z * right.y, forward.z * right.x - forward.x * right.z,
              forward.x * right.y - forward.y * right.x, 0.0f};
    } else {
        right = target->transform.xAxis;
        up = target->transform.yAxis;
        forward = target->transform.zAxis;
    }

    const ape::Vec3 focus = target->GetLocatorPosition(nullptr);
    auto shoulderPoint = [&](const ape::Vec3& offset) {
        // Raised along the world up, then -x to the side and z along the view.
        return ape::Vec3{focus.x + right.x * -offset.x + forward.x * offset.z,
                         focus.y + offset.y + right.y * -offset.x + forward.y * offset.z,
                         focus.z + right.z * -offset.x + forward.z * offset.z, 0.0f};
    };
    const ape::Vec3 eye = shoulderPoint(settings.offset);
    const ape::Vec3 colEye = shoulderPoint(settings.colOffset);

    std::vector<physics::ShapeCastResult> hits;
    if (physics::Phantom* sphere = static_cast<physics::WorldObject*>(phantom)->AsPhantom())
        sphere->LinearCastAll(focus, eye, hits);
    const bool hit = !hits.empty();

    auto place = [&](const ape::Vec3& position) {
        view.transform.xAxis = right;
        view.transform.yAxis = up;
        view.transform.zAxis = forward;
        view.transform.translation = {position.x, position.y, position.z, 0.0f};
    };
    auto ease = [](float time, float duration) {
        float f = time / duration;
        f = std::clamp(f, 0.0f, 1.0f);
        return std::min((std::cos((1.0f - f) * 3.1415927f) + 1.0f) * 0.5f, 1.0f);
    };
    auto lerp = [](const ape::Vec3& a, const ape::Vec3& b, float t) {
        return ape::Vec3{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, 0.0f};
    };
    auto enter = [this](BlockState next) {
        blockState = next;
        blockTime = 0.0f;
    };

    for (bool done = false; !done;) {
        switch (blockState) {
        case kBlock_EaseIn: {
            const float duration = g_cameraShoulderColEaseInTime;
            const float time = blockTime + dt;
            if (duration <= 0.0f || time >= duration) {
                enter(kBlock_Held);
                break;
            }
            blockTime = time;
            place(lerp(eye, colEye, ease(time, duration)));
            done = true;
            break;
        }
        case kBlock_Held:
            place(colEye);
            if (!hit)
                blockTime += dt;
            if (blockTime >= g_cameraShoulderColResetTime)
                enter(kBlock_EaseOut);
            done = true;
            break;
        case kBlock_EaseOut: {
            if (hit) {
                enter(kBlock_Held);
                break;
            }
            const float duration = g_cameraShoulderColEaseOutTime;
            const float time = blockTime + dt;
            if (duration <= 0.0f || time >= duration) {
                enter(kBlock_Free);
                break;
            }
            blockTime = time;
            place(lerp(colEye, eye, ease(time, duration)));
            done = true;
            break;
        }
        default:
            if (hit) {
                // Right after activation the view cuts straight to the collision position.
                enter(justActivated ? kBlock_Held : kBlock_EaseIn);
                break;
            }
            place(eye);
            done = true;
            break;
        }
    }
    view.fov = settings.fov;
}

// @func 0x001082F0 ShoulderCameraMode::Activate
// A cut starts like a blend from a default view.
void ShoulderCameraMode::Activate()
{
    CameraViewState view;
    ActivateFrom(view);
}

// @func 0x00108468 ShoulderCameraMode::ActivateFrom
void ShoulderCameraMode::ActivateFrom(const CameraViewState& /*previous*/)
{
    blockState = kBlock_Free;
    blockTime = 0.0f;
    justActivated = true;
}

// @func 0x00107734 ShoulderCameraMode::Tick
bool ShoulderCameraMode::Tick(float dt, CameraViewState& view)
{
    Update(dt, view);
    UpdateStage2(dt, view);
    UpdateStage3(dt, view);
    justActivated = false;
    return true;
}

// ===========================================================================
// Spline
// ===========================================================================

// @func 0x0010B0E4 SplineCameraMode::Activate
// With a target spline the camera tracks a point between that spline and
// the target; otherwise it starts where the position spline comes closest
// to the target.
void SplineCameraMode::Activate()
{
    if (!target)
        return;
    const ape::Vec3 focus = EntityFocusPoint(target);
    ape::Vec3 point = focus;
    float param;
    if (!targetSpline) {
        param = static_cast<ape::world::ApeSplineInstance*>(positionSpline)->FindClosestParam(point, nullptr, nullptr);
    } else {
        auto* spline = static_cast<ape::world::ApeSplineInstance*>(targetSpline);
        ape::Vec3 onSpline{};
        spline->EvaluatePosition(spline->FindClosestParam(focus, nullptr, nullptr), onSpline, false);
        point = { targetBlend * (focus.x - onSpline.x) + onSpline.x, targetBlend * (focus.y - onSpline.y) + onSpline.y,
                  targetBlend * (focus.z - onSpline.z) + onSpline.z, 0.0f };
        param = spline->FindClosestParam(point, nullptr, nullptr);
    }
    t = param;
    trackPoint = { point.x, point.y, point.z, trackPoint.pad };
    splineFlags |= 1u << 29;
}

// @func 0x00109B38 SplineCameraMode::Update
// Places the camera on its position spline and aims it. Until the mode is
// set up (splineFlags bit 30) it holds the last view. A target that is gone
// or dead is dropped. Three placements:
//  * bit 26 with a target spline: the camera sits at the target's position
//    (height taken from the target spline at the position spline's closest
//    parameter) shifted by tagOffset in the frame of the position spline's
//    smoothed tangent, and looks at the target (or the tracked point
//    between it and the look-at entity);
//  * bit 27 with a target spline: t follows the target's closest parameter
//    on the target spline (5 per second, wrapping on closed splines); the
//    camera sits on the position spline at t looking at the target spline
//    at t;
//  * otherwise t eases towards the parameter closest to the target (or to
//    the point targetBlend of the way from the target spline to the target)
//    at most speedMax metres per second; the camera looks at the tracked
//    point, and with a target spline pans towards it from the direction of
//    the target spline (yaw, then pitch, damped and limited by the pan
//    tuning).
// The view is remembered and the focus distance is the tracked point's.
void SplineCameraMode::Update(float dt, CameraViewState& view)
{
    constexpr uint32_t kFlag_Active = 1u << 30;
    constexpr uint32_t kFlag_Placed = 1u << 29;
    constexpr uint32_t kFlag_FollowTargetSpline = 1u << 27;
    constexpr uint32_t kFlag_TangentOffset = 1u << 26;
    constexpr float kEpsilon = 1e-5f;

    if (!(splineFlags & kFlag_Active)) {
        view = savedView;
        return;
    }
    if (!target || !target->IsAlive()) {
        AssignEntity(target, nullptr);
        AssignEntity(lookAt, nullptr);
        return;
    }
    view.fov = splineFov > 0.0f ? splineFov : 55.0f;

    auto* positionPath = static_cast<ape::world::ApeSplineInstance*>(positionSpline);
    auto* targetPath = static_cast<ape::world::ApeSplineInstance*>(targetSpline);
    auto sub = [](const ape::Vec3& a, const ape::Vec3& b) {
        return ape::Vec3{a.x - b.x, a.y - b.y, a.z - b.z, 0.0f};
    };
    auto length = [](const ape::Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); };
    auto isClosed = [](ape::world::ApeSplineInstance* spline) {
        return spline->GetSplineDef()->m_spline.IsClosed();
    };
    // On a closed spline a parameter more than half a lap away is taken
    // from the other side.
    auto unwrapTowards = [&](ape::world::ApeSplineInstance* spline, float param) {
        if (isClosed(spline) && std::fabs(param - t) > 0.5f)
            return std::pair<float, bool>(param < t ? param + 1.0f : param - 1.0f, true);
        return std::pair<float, bool>(param, false);
    };
    ape::Vec3& eye = view.transform.translation;

    if ((splineFlags & kFlag_TangentOffset) && targetPath) {
        ape::Vec3 focus = target->GetLocatorPosition(nullptr);
        const float param = positionPath->FindClosestParam(focus, nullptr, nullptr);
        ape::Vec3 onPosition{}, onTarget{};
        positionPath->EvaluatePosition(param, onPosition, false);
        targetPath->EvaluatePosition(param, onTarget, false);
        focus.y = onTarget.y;
        ape::Vec3 tangent{};
        positionPath->EvaluateTangent(param, tangent, false);
        if (splineFlags & kFlag_Placed) {
            SetXYZ(field_D0, tangent);
            splineFlags &= ~kFlag_Placed;
        }
        const float ease = ape::EasePerFrame(0.075f);
        field_D0.x += (tangent.x - field_D0.x) * ease;
        field_D0.y += (tangent.y - field_D0.y) * ease;
        field_D0.z += (tangent.z - field_D0.z) * ease;
        // Frame of the smoothed tangent (x = up x z, y = z x x, unnormalised).
        // NOTE: the console transforms tagOffset with AltiVec code; taken as
        // tagOffset expressed in this frame.
        const ape::Vec3 z = field_D0;
        const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};
        const ape::Vec3 x = Cross(up, z);
        const ape::Vec3 y = Cross(z, x);
        const ape::Vec3 position = {
            focus.x + x.x * tagOffset.x + y.x * tagOffset.y + z.x * tagOffset.z,
            onPosition.y + x.y * tagOffset.x + y.y * tagOffset.y + z.y * tagOffset.z,
            focus.z + x.z * tagOffset.x + y.z * tagOffset.y + z.z * tagOffset.z, 0.0f};
        if (lookAt) {
            UpdateTrackPoint(focus, view.transform);
            SetXYZ(focus, trackPoint);
        }
        SetXYZ(eye, position);
        LookAlong(Normalized(sub(focus, position)), view.transform);
    } else if ((splineFlags & kFlag_FollowTargetSpline) && targetPath) {
        const ape::Vec3 focus = target->GetLocatorPosition(nullptr);
        const float param = targetPath->FindClosestParam(focus, nullptr, nullptr);
        if (splineFlags & kFlag_Placed) {
            splineFlags &= ~kFlag_Placed;
            t = param;
        } else {
            const auto [goal, wrapped] = unwrapTowards(targetPath, param);
            t += (goal - t) * (dt * 5.0f);
            if (wrapped) {
                if (t < 0.0f)
                    t += 1.0f;
                else if (t >= 1.0f)
                    t -= 1.0f;
                t = ape::Clamp(t, 0.0f, 1.0f);
            }
        }
        ape::Vec3 aim{};
        targetPath->EvaluatePosition(t, aim, false);
        ape::Vec3 position{};
        positionPath->EvaluatePosition(t, position, false);
        SetXYZ(eye, position);
        LookAlong(Normalized(sub(aim, position)), view.transform);
    } else {
        const ape::Vec3 targetPos = target->GetLocatorPosition(nullptr);
        ape::Vec3 point = targetPos;
        float param;
        if (targetPath) {
            ape::Vec3 onTarget{};
            targetPath->EvaluatePosition(targetPath->FindClosestParam(point, nullptr, nullptr), onTarget, false);
            point = {targetBlend * (targetPos.x - onTarget.x) + onTarget.x,
                     targetBlend * (targetPos.y - onTarget.y) + onTarget.y,
                     targetBlend * (targetPos.z - onTarget.z) + onTarget.z, 0.0f};
            // NOTE: like Activate, the parameter is searched on the target
            // spline and used on the position spline.
            param = targetPath->FindClosestParam(point, nullptr, nullptr);
        } else {
            param = positionPath->FindClosestParam(point, nullptr, nullptr);
        }
        const auto [goal, wrapped] = unwrapTowards(positionPath, param);
        // Largest step in parameter: speedMax metres per second.
        const float splineLength = positionPath->GetSplineDef()->m_spline.GetLength();
        const float maxStep = splineLength > kEpsilon ? speedMax / splineLength * dt : 1.0f;
        float step = ApproachExp(t, goal, speedInterp, dt) - t;
        if (std::fabs(step) > maxStep)
            step = step > 0.0f ? maxStep : -maxStep;
        float next = t + step;
        if (wrapped) {
            next += 1.0f;
            next -= std::trunc(next);
        } else {
            next = ape::Clamp(next, 0.0f, 1.0f);
        }
        t = next;
        ape::Vec3 position{};
        positionPath->EvaluatePosition(t, position, false);
        SetXYZ(eye, position);
        UpdateTrackPoint(point, view.transform);
        const ape::Vec3 toTrack = sub(trackPoint, position);
        if (!targetPath) {
            LookAlong(toTrack, view.transform);
        } else if (!PanTowards(dt, param, position, toTrack, view)) {
            return;   // degenerate directions: the view is left alone
        }
    }

    savedView = view;
    view.focusDistance = length(sub(trackPoint, eye));
}

// Pan of the spline camera with a target spline (part of 0x00109B38): the
// frame looks from `position` at the target spline at `param`; the yaw
// towards `toTrack` (horizontal angle, less panResistance, within
// panAngleMaxH) and then the pitch (within panAngleMaxV) are eased in
// with the pan damping, at most panSpeedMax degrees per second, and the
// view looks along the turned frame. False when a direction is too short.
bool SplineCameraMode::PanTowards(float dt, float param, const ape::Vec3& position, const ape::Vec3& toTrack,
                                  CameraViewState& view)
{
    constexpr float kEpsilon = 1e-5f;
    constexpr float kRadToDeg = 57.2958f;
    constexpr float kDegToRad = 0.0174533f;
    auto length = [](const ape::Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); };

    const float maxTurn = panSpeedMax * dt;
    ape::Vec3 aim{};
    static_cast<ape::world::ApeSplineInstance*>(targetSpline)->EvaluatePosition(param, aim, false);
    const ape::Vec3 toAim = {aim.x - position.x, aim.y - position.y, aim.z - position.z, 0.0f};
    const float aimLength = length(toAim);
    if (aimLength <= kEpsilon || length(toTrack) <= kEpsilon)
        return false;

    ape::Matrix34 frame = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 0 } };
    const ape::Vec3 z = ScaledVec(toAim, 1.0f / aimLength);
    ape::Vec3 x = Cross(frame.yAxis, z);
    if (length(x) <= kEpsilon) {
        x = Cross(toTrack, z);
        if (length(x) <= kEpsilon)
            return false;
    }
    x = Normalized(x);
    SetXYZ(frame.xAxis, x);
    SetXYZ(frame.yAxis, Cross(z, x));
    SetXYZ(frame.zAxis, z);

    // Signed horizontal angle from the aim direction to the tracked point.
    float yaw = 0.0f;
    const float aimFlat = std::sqrt(toAim.x * toAim.x + toAim.z * toAim.z);
    if (aimFlat > kEpsilon) {
        const float ax = toAim.x / aimFlat, az = toAim.z / aimFlat;
        float bx = toTrack.x, bz = toTrack.z;
        const float trackFlat = std::sqrt(bx * bx + bz * bz);
        if (trackFlat > kEpsilon) {
            bx /= trackFlat;
            bz /= trackFlat;
            yaw = std::acos(ape::Clamp(ax * bx + az * bz, -1.0f, 1.0f));
        }
        if (bx * az - bz * ax < 0.0f)
            yaw = -yaw;
    }
    auto limit = [](float value, float max) {
        return std::fabs(value) > max ? value * (max / std::fabs(value)) : value;
    };
    auto ease = [&](float& pan, float wanted, float damping) {
        float step = BlendKeep(pan, wanted, damping, dt) - pan;
        if (std::fabs(step) > maxTurn)
            step *= maxTurn / std::fabs(step);
        pan += step;
    };

    ease(panH, limit(yaw * kRadToDeg * (1.0f - panResistance), panAngleMaxH), panDampingH);
    ape::Matrix34 turn;
    ape::Matrix34RotationY(panH * kDegToRad, turn);
    ape::Matrix34 turned;
    ape::world::Matrix34Mul(turned, frame, turn);

    ape::Vec3 local{};
    ape::Matrix34InvTransformPoint(local, toTrack, turned);
    const float pitch = -std::atan2(local.y, local.z);
    ease(panV, limit(pitch * kRadToDeg * (1.0f - panResistance), panAngleMaxV), panDampingV);
    ape::Matrix34RotationX(panV * kDegToRad, turn);
    ape::Matrix34PreMultiply(turned, turn);
    LookAlong(turned.zAxis, view.transform);
    return true;
}

// @func 0x0010AD50 SplineCameraMode::UpdateStage2
void SplineCameraMode::UpdateStage2(float dt, CameraViewState& view)
{
    if (!(splineFlags & (1u << 30)) || !(splineFlags & (1u << 28)))
        return;
    if (!target || !target->IsAlive()) {
        // The target went away: let go of it and of the look-at entity.
        if (target)
            target->Release(false);
        target = nullptr;
        if (lookAt) {
            lookAt->Release(false);
            lookAt = nullptr;
        }
        return;
    }
    if (!(target->classBits & 1))
        return;
    void* pad = PlayerPad(target);
    if (PadButtonPressed(pad, 0x2000))
        splineFlags ^= 1u << 31;
    if (!(splineFlags & (1u << 31))) {
        // Narrow views pan less.
        const float range = std::min(view.fov / 65.0f, 1.0f);
        stickYaw = ApproachExp(stickYaw, range * 30.0f * PadAxis(pad, 2), 0.15f, dt);
        stickPitch = ApproachExp(stickPitch, range * 20.0f * -PadAxis(pad, 3), 0.15f, dt);
    }
    // Turn the view by the stick angles, keeping its position. NOTE: the
    // console multiplies the yaw in with AltiVec code and the pitch with an
    // in-place helper; both are taken as applied after the view rotation.
    const ape::Vec3 position = view.transform.translation;
    ape::Matrix34 yaw;
    ape::Matrix34RotationY(-stickYaw * 0.017453292f, yaw);
    ape::Matrix34 turned;
    ape::world::Matrix34Mul(turned, view.transform, yaw);
    ape::Matrix34 pitch;
    ape::Matrix34RotationX(-stickPitch * 0.017453292f, pitch);
    ape::world::Matrix34Mul(view.transform, turned, pitch);
    view.transform.translation = { position.x, position.y, position.z, view.transform.translation.pad };
}

// @func 0x0010B348 SplineCameraMode::DebugDraw
void SplineCameraMode::DebugDraw(uint32_t flags)
{
    if (!(flags & 1))
        return;
    // Both splines in the same half-transparent colour. NOTE: the console
    // also evaluates the target spline at t; what it draws there is not
    // visible in the reference.
    static const uint8_t kTargetColor[4] = { 0xB0, 0x90, 0x40, 0xC0 };
    static const uint8_t kPositionColor[4] = { 0xB0, 0x90, 0x40, 0xC0 };
    if (targetSpline) {
        DebugDrawSpline(targetSpline, kTargetColor);
        ape::Vec3 unused{};
        static_cast<ape::world::ApeSplineInstance*>(targetSpline)->EvaluatePosition(t, unused, false);
    }
    DebugDrawSpline(positionSpline, kPositionColor);
}

// @func 0x001096C0 SplineCameraMode::~SplineCameraMode
// @func 0x00109774 SplineCameraMode::~SplineCameraMode (deleting)
SplineCameraMode::~SplineCameraMode()
{
    AssignEntity(target, nullptr);
    AssignEntity(lookAt, nullptr);
}

// @func 0x00108A34 SplineCameraMode::SetTarget
void SplineCameraMode::SetTarget(Entity* entity)
{
    AssignEntity(target, entity);
    if (!entity)
        AssignEntity(lookAt, nullptr);
}

// @func 0x001089A8 SplineCameraMode::SetLookAt
void SplineCameraMode::SetLookAt(Entity* entity)
{
    if (lookAt != entity)
        AssignEntity(lookAt, entity);
}

// @func 0x00109878 SplineCameraMode::UpdateTrackPoint
void SplineCameraMode::UpdateTrackPoint(const ape::Vec3& point, const ape::Matrix34& view)
{
    if (!lookAt) {
        SetXYZ(trackPoint, point);
        return;
    }
    const ape::Vec3 other = lookAt->GetLocatorPosition(nullptr);
    ape::Vec3 wanted = {(point.x + other.x) * 0.5f, (point.y + other.y) * 0.5f, (point.z + other.z) * 0.5f, 0.0f};
    const ape::Vec3& eye = view.translation;
    ape::Vec3 toPoint = {point.x - eye.x, point.y - eye.y, point.z - eye.z, 0.0f};
    ape::Vec3 toMiddle = {wanted.x - eye.x, wanted.y - eye.y, wanted.z - eye.z, 0.0f};
    ape::Vec3Normalize(toPoint);
    ape::Vec3Normalize(toMiddle);
    const float degrees = ape::AngleFromCosine(ape::Vec3Dot(toPoint, toMiddle)) * 57.29578f;
    if (degrees > 40.0f)
        wanted = point;
    const float ease = ape::EasePerFrame(0.1f);
    trackPoint.x += (wanted.x - trackPoint.x) * ease;
    trackPoint.y += (wanted.y - trackPoint.y) * ease;
    trackPoint.z += (wanted.z - trackPoint.z) * ease;
}

// @func 0x0010B240 SplineCameraMode::Finish
void SplineCameraMode::Finish()
{
    GameCamera* owner = camera;
    CameraMode* below = owner->ModeBelow(this);
    owner->RemoveMode(-1.0f, this);
    if (below)
        below->Finish();
    delete this;
}

// @func 0x0010B574 SplineCameraMode::GetDebugText
const char* SplineCameraMode::GetDebugText()
{
    return ape::TempFormat("Target: %s\nTgt Spline: %s\nPos Spline: %s\nT: %5.3f\npan: (%5.1f,%5.1f)",
                           target ? EntityName(target) : "<none>",
                           targetSpline ? targetSpline->GetName() : "<none>", positionSpline->GetName(), t, panV,
                           panH);
}

// ===========================================================================
// Binocucom
// ===========================================================================

// @func 0x0010BD88 BinocucomCameraMode::BinocucomCameraMode
BinocucomCameraMode::BinocucomCameraMode(GameCamera* owner, Entity* playerEntity,
                                         const ape::world::ApeObj* viewPoint)
    : CameraMode(owner), player(playerEntity)
{
    fov = float(g_cameraBinocucomFOVMax);
    focusDistance = 25.0f;
    // NOTE: field_A0 starts from the constant block 0x01164C90 (filled at
    // static init; assumed to be the identity quaternion).
    field_A0 = ape::Vec4{0.0f, 0.0f, 0.0f, 1.0f};
    // Bits 10-12 of the flags carry the input mode; the hold bits start clear.
    zoomFlags = uint16_t((int32_t(g_cameraBinocucomInputMode) & 7) << 10);
    savedFov = owner->fov;

    view = viewPoint ? viewPoint->GetWorld() : owner->transform;
    constexpr uint32_t kHeadBone = 0x0021C5E0;
    headBone = player->FindBone(kHeadBone);
    if (headBone >= 0) {
        // Eye at the head; keep the look direction but level it to world up.
        const ape::Matrix34 head = player->BoneTransform(headBone, true, true);
        view.translation = head.translation;
        view.yAxis = ape::Vec3{0.0f, 1.0f, 0.0f, 0.0f};
        ape::Vec3Cross(view.xAxis, view.yAxis, view.zAxis);
        ape::Vec3Cross(view.zAxis, view.xAxis, view.yAxis);
        ape::Matrix34NormalizeAxes(view);
    } else {
        const float up = float(g_cameraBinocucomOffsetY);
        const float back = float(g_cameraBinocucomOffsetZ);
        const ape::Vec3& pos = player->transform.translation;
        view.translation = ape::Vec3{pos.x + view.yAxis.x * up - view.zAxis.x * back,
                                     pos.y + view.yAxis.y * up - view.zAxis.y * back,
                                     pos.z + view.yAxis.z * up - view.zAxis.z * back, 0.0f};
    }

    // Photo targets: a camera-based targeting component on the player.
    components::TargetingComponentDesc desc(ape::HashNameNoCase("CompTargeting_Binocucom"));
    desc.ranges[0].maxTargets = 32;
    desc.ranges[0].radius = 200.0f;
    desc.ranges[0].angle = 180.0f;
    desc.useCamera = true;
    desc.owner = player;
    photoComponent = player->AddComponent(&desc, true);
}

// Unless the player hangs on a path (attached, state 3; the tip of a spire,
// 1, leaves him free to turn), he turns to where the binocucom looked.
static bool BinocucomTurnsPlayer(Entity* player)
{
    return entity::EntityGetState(player, 0) != 3 || entity::EntityGetState(player, 1) == 1;
}

// @func 0x0010C3C8 BinocucomCameraMode::~BinocucomCameraMode
// @func 0x0010C60C BinocucomCameraMode::~BinocucomCameraMode (deleting)
BinocucomCameraMode::~BinocucomCameraMode()
{
    if (photoComponent) {
        player->RemoveComponent(photoComponent);
        photoComponent = nullptr;
    }
    if (ape::ApeGuiObject* photo = ape::FindGuiObject(".InGame.BinocucomPhoto", nullptr))
        photo->SetVisible(false);
    // The player turns to face where the binocucom looked, keeping its up axis.
    if (!BinocucomTurnsPlayer(player))
        return;
    ape::Matrix34 m = player->transform;
    const ape::Vec3& up = m.yAxis;
    ape::Vec3 side;
    ape::Vec3Cross(side, up, view.zAxis);
    ape::Vec3Normalize(side);
    ape::Vec3 forward;
    ape::Vec3Cross(forward, side, up);
    ape::Vec3Normalize(forward);
    m.xAxis = { side.x, side.y, side.z, m.xAxis.pad };
    m.zAxis = { forward.x, forward.y, forward.z, m.zAxis.pad };
    EntitySetWorldTransform(player, m);
}

// @func 0x0010D258 BinocucomCameraMode::UpdateStage2
void BinocucomCameraMode::UpdateStage2(float dt, CameraViewState& out)
{
    (void)out;
    zoomFlags &= ~(kZoom_In | kZoom_Out);
    if (zoomHolds > 0)
        return;
    constexpr float kDegToRad = 0.017453292f;
    constexpr float kRadToDeg = 57.29578f;

    // Sticks: right stick turns, left stick Y zooms.
    void* pad = PlayerPad(player);
    float pitchInput = PadAxis(pad, 3);
    float yawInput = PadAxis(pad, 2);
    const float zoomInput = -PadAxis(pad, 1);
    const uint32_t options = g_game ? g_game->settings.flags : 0;
    if (options & GameSettings::kFlag_InvertCameraY)
        pitchInput = -pitchInput;
    if (options & GameSettings::kFlag_InvertCameraX)
        yawInput = -yawInput;
    const float joyMin = g_cameraBinocucomInputJoyMin;
    if (std::fabs(pitchInput) >= joyMin || std::fabs(yawInput) >= joyMin)
        zoomFlags &= ~kZoom_InputModeMask;   // NOTE: the stick overrides the input mode bits

    pitchInput *= std::fabs(pitchInput);
    yawInput *= std::fabs(yawInput);
    const float tilt = std::sqrt(pitchInput * pitchInput + yawInput * yawInput);
    if (tilt > 0.9f)
        fullStickTime += dt;
    else if (tilt < 0.3f)
        fullStickTime = 0.0f;

    const float* speeds = fullStickTime < float(g_cameraBinocucomAngVelThresholdTime)
                              ? g_cameraBinocucomAngularVelocity1.Get()
                              : g_cameraBinocucomAngularVelocity2.Get();
    float pitchSpeed = speeds[0] * kDegToRad;
    float yawSpeed = speeds[1] * kDegToRad;
    // Zoomed in turns slower, down to FOV.RotDamp at the narrowest view.
    const float fovMin = g_cameraBinocucomFOVMin;
    const float fovMax = g_cameraBinocucomFOVMax;
    const float zoomed = (fovMax - fov) / (fovMax - fovMin);
    const float rotDamp = g_cameraBinocucomFOVRotDamp;
    const float zoomScale = (1.0f - zoomed) * (1.0f - rotDamp) + rotDamp;
    pitchSpeed *= zoomScale;
    yawSpeed *= zoomScale;

    // Aim assist: with a photo target in the gadget's cone, turn at a fixed
    // fraction of the base speed.
    auto* gadget = static_cast<components::BinocucomComponent*>(entity::EntityGadget(player));
    if (gadget && gadget->field_A10 > 0.0f && FindTargetInView(gadget->field_A14 * 0.5f)) {
        const float* base = g_cameraBinocucomAngularVelocity1.Get();
        pitchSpeed = gadget->field_A10 * base[0] * kDegToRad;
        yawSpeed = gadget->field_A10 * base[1] * kDegToRad;
        angularVelocity.x = std::clamp(angularVelocity.x, -pitchSpeed, pitchSpeed);
        angularVelocity.y = std::clamp(angularVelocity.y, -yawSpeed, yawSpeed);
        fullStickTime = 0.0f;
    }
    const float* damping = g_cameraBinocucomAngularDamping.Get();
    angularVelocity.x = ApproachExp(angularVelocity.x, pitchInput * pitchSpeed, damping[0], dt);
    angularVelocity.y = ApproachExp(angularVelocity.y, -(yawInput * yawSpeed), damping[1], dt);

    // No pitching further past the limits.
    const float pitch = std::asin(std::clamp(view.zAxis.y, -1.0f, 1.0f)) * kRadToDeg;
    if (pitch < float(g_cameraBinocucomMinPitchAngle))
        angularVelocity.x = std::min(angularVelocity.x, 0.0f);
    else if (pitch > float(g_cameraBinocucomMaxPitchAngle))
        angularVelocity.x = std::max(angularVelocity.x, 0.0f);

    // Yaw about the world up axis, pitch about the view's own x axis.
    const ape::Vec3 eye = view.translation;
    ape::Matrix34 rotation;
    ape::Matrix34RotationY(angularVelocity.y * dt, rotation);
    ape::Matrix34 turned = view;
    ape::Matrix34MulRotationKeepTranslation(turned, view, rotation);
    view.xAxis = turned.xAxis;
    view.yAxis = turned.yAxis;
    view.zAxis = turned.zAxis;
    ape::Matrix34RotationX(angularVelocity.x * dt, rotation);
    ape::Matrix34PreMultiply(view, rotation);
    view.translation = headBone >= 0 ? player->BoneTransform(headBone, true, true).translation : eye;

    // Zoom.
    const float zoomScaleRate = g_cameraBinocucomFOVScale;
    if (zoomInput > 0.3f) {
        if (fov > fovMin) {
            zoomFlags |= kZoom_In;
            fov *= 1.0f - zoomInput * zoomScaleRate;
        }
    } else if (zoomInput < -0.3f && fov < fovMax) {
        zoomFlags |= kZoom_Out;
        fov *= 1.0f - zoomInput * zoomScaleRate;
    }
    fov = std::max(fovMin, std::min(fov, fovMax));
}

// @func 0x0010D9A0 BinocucomCameraMode::Deactivate
// PC: the normal camera, which starts behind the player, keeps the binocucom's
// direction also where the player does not turn with it (on ropes, poles and
// rails); the console's swings round behind him there.
void BinocucomCameraMode::Deactivate()
{
    camera->fov = savedFov;
    if (BinocucomTurnsPlayer(player))
        return;
    for (int i = 0; i < camera->modeCount; ++i) {
        if (camera->modes[i]->GetType() == kCamMode_Default)
            static_cast<DefaultCameraMode*>(camera->modes[i])->StartToward(view.zAxis);
    }
}

// @func 0x0010C680 BinocucomCameraMode::FindTargetInView
Entity* BinocucomCameraMode::FindTargetInView(float maxAngle) const
{
    const ape::Matrix34& view = camera->transform;
    ape::Vec3 forward = view.zAxis;
    ape::Vec3Normalize(forward);
    const ape::Vec3& eye = view.translation;
    const auto* targeting = static_cast<const components::TargetingComponent*>(photoComponent);

    Entity* best = nullptr;
    float bestAngle = 3.4028235e38f;
    for (Entity* candidate = targeting->NextTarget(0, nullptr); candidate;
         candidate = targeting->NextTarget(0, candidate)) {
        constexpr uint32_t kViewableTypes = 0x0C;   // type bits 2 and 3
        if (!(candidate->typeBits[0] & kViewableTypes))
            continue;
        const ape::Vec3 center = candidate->GetCenter();
        ape::Vec3 toward = {center.x - eye.x, center.y - eye.y, center.z - eye.z, 0.0f};
        const float distanceSq = toward.x * toward.x + toward.y * toward.y + toward.z * toward.z;
        if (std::fabs(distanceSq) < 1e-05f || !HasLineOfSight(camera, candidate, nullptr))
            continue;
        const float inverse = 1.0f / std::sqrt(distanceSq);
        toward = {toward.x * inverse, toward.y * inverse, toward.z * inverse, 0.0f};
        const float angle = ape::AngleFromCosine(ape::Vec3Dot(toward, forward));
        if (maxAngle > 0.0f && angle >= maxAngle)
            continue;
        if (angle < bestAngle) {
            bestAngle = angle;
            best = candidate;
        }
    }
    return best;
}

// @func 0x0010C970 BinocucomCameraMode::ProbeReticle
bool BinocucomCameraMode::ProbeReticle()
{
    target = nullptr;
    collisionDistance = 0.0f;
    const entity::EntityComponent* gadget = entity::EntityGadget(player);

    // Ray from the eye through the reticle (its z is the clip depth).
    const float* reticle = components::g_binocucomReticleOffset.Get();
    const float screen[2] = {reticle[0], reticle[1]};
    constexpr float kDegToRad = 0.017453292f;
    const ape::Vec3 through = ScreenPointToWorld(view, fov * kDegToRad, reticle[2], screen);
    const ape::Vec3& eye = view.translation;
    ape::Vec3 direction{through.x - eye.x, through.y - eye.y, through.z - eye.z, 0.0f};
    ape::Vec3Normalize(direction);
    const float range = float(g_cameraBinocucomCollisionRange);
    const ape::Vec3 end{eye.x + direction.x * range, eye.y + direction.y * range, eye.z + direction.z * range,
                        0.0f};

    constexpr int kMaxHits = 32;
    physics::RayHit hits[kMaxHits];
    const int count = physics::CastRayAll(eye, end, hits, kMaxHits, 0);   // nearest first
    Entity* found = nullptr;
    for (int i = 0; i < count && !found; ++i) {
        const physics::RayHit& hit = hits[i];
        constexpr uint32_t kFirstIgnoredLayer = 16;
        if (!hit.body || hit.collisionLayer >= kFirstIgnoredLayer)
            continue;
        if (hit.entity && static_cast<const void*>(hit.entity) == static_cast<const void*>(gadget))
            continue;
        if (hit.entity) {
            collisionDistance = hit.fraction * range;
            found = hit.entity;
        } else if (static_cast<const physics::WorldObject*>(hit.body)->Type() == physics::ObjectType::Body &&
                   collisionDistance == 0.0f) {
            collisionDistance = hit.fraction * range;   // the first solid surface
        }
    }
    target = found;
    if (found) {
        const ape::Vec3& at = found->transform.translation;
        const float dx = at.x - eye.x, dy = at.y - eye.y, dz = at.z - eye.z;
        collisionDistance = std::sqrt(dx * dx + dy * dy + dz * dz);
    }
    return found != nullptr;
}

// @func 0x0010CF90 BinocucomCameraMode::Update
void BinocucomCameraMode::Update(float dt, CameraViewState& out)
{
    out.transform = view;
    out.fov = fov;
    ProbeReticle();
    out.focusDistance = ApproachExp(focusDistance, collisionDistance, float(g_cameraBinocucomDOFInterp), dt);
    focusDistance = collisionDistance;

    if (!(zoomFlags & kZoom_Restart))
        return;
    zoomFlags &= ~kZoom_Restart;
    auto* gadget = static_cast<components::BinocucomComponent*>(entity::EntityGadget(player));
    // field_A18: auto-aim cone (full angle) on opening the view; off when not positive.
    if (!gadget || !(gadget->field_A18 > 0.0f))
        return;
    photoComponent->Update(0.0f);   // refresh the photo targets
    Entity* aimAt = FindTargetInView(gadget->field_A18 * 0.5f);
    if (!aimAt)
        return;
    const ape::Vec3 center = aimAt->GetCenter();
    const ape::Vec3 toward{center.x - out.transform.translation.x, center.y - out.transform.translation.y,
                           center.z - out.transform.translation.z, 0.0f};
    if (!(toward.x * toward.x + toward.y * toward.y + toward.z * toward.z > 0.01f))
        return;
    LookAlong(toward, view);
    out.transform.xAxis = view.xAxis;
    out.transform.yAxis = view.yAxis;
    out.transform.zAxis = view.zAxis;
    out.transform.translation = view.translation;
}

// @func 0x0010D9B0 BinocucomCameraMode::HoldZoom
bool BinocucomCameraMode::HoldZoom(bool hold)
{
    if (hold) {
        ++zoomHolds;
        zoomFlags &= 0x3FFF;
    } else if (zoomHolds > 0) {
        --zoomHolds;
    }
    return zoomHolds > 0;
}


// ===========================================================================
// Vehicle
// ===========================================================================

void VehicleChaseSettings::LoadTuningDefaults()
{
    fov = g_cameraVehicleFOV;
    const float* look = g_cameraVehicleLocalLookAtOffset.Get();
    localLookAtOffset = { look[0], look[1], look[2], localLookAtOffset.pad };
    horzInputRotScalar = g_cameraVehicleHorzInputRotScalar;
    horzInputRotInterp = g_cameraVehicleHorzInputRotInterp;
    lookAtXZInterp = g_cameraVehicleLookAtXZInterp;
    lookAtYUpInterp = g_cameraVehicleLookAtYUpInterp;
    lookAtYDownInterp = g_cameraVehicleLookAtYDownInterp;
    gimbalRadius = g_cameraVehicleGimbalRadius;
    vertGimbalMin = g_cameraVehicleVertGimbalMin;
    vertGimbalMax = g_cameraVehicleVertGimbalMax;
    vertGimbalRestShift = g_cameraVehicleVertGimbalRestShift;
    const float* offset = g_cameraVehicleGimbalOffset.Get();
    gimbalOffset = { offset[0], offset[1], offset[2], gimbalOffset.pad };
    vertInputRotScalar = g_cameraVehicleVertInputRotScalar;
    vertInputRotAccelInterp = g_cameraVehicleVertInputRotAccelInterp;
    vertInputRotVelInterp = g_cameraVehicleVertInputRotVelInterp;
    gimbalReturnInterp = g_cameraVehicleGimbalReturnInterp;
    colRadius = g_cameraVehicleColRadius;
    colFractHS = g_cameraVehicleColFractHS;
    colInterp = g_cameraVehicleColInterp;
    colConeMin = g_cameraVehicleColConeMin;
    colMomentMax = g_cameraVehicleColMomentMax;
    colRetract = g_cameraVehicleColRetract;
}

// @func 0x0010DA30 VehicleCameraMode::LoadTargetSettings
void VehicleCameraMode::LoadTargetSettings()
{
    const VehicleCameraDesc* desc = (target && IsVehicleEntity(target)) ? VehicleCameraData(target) : nullptr;
    if (!desc) {
        settings.LoadTuningDefaults();
        return;
    }
    constexpr float kDegToRad = 0.017453292f;
    VehicleChaseSettings& t = settings;
    t.fov = desc->fov;
    t.localLookAtOffset = desc->localLookAtOffset;
    float* const values20[] = { &t.horzInputRotScalar, &t.horzInputRotInterp, &t.lookAtXZInterp,
                                &t.lookAtYUpInterp, &t.lookAtYDownInterp, &t.gimbalRadius, &t.vertGimbalMin,
                                &t.vertGimbalMax, &t.vertGimbalRestShift };
    for (int i = 0; i < 9; ++i)
        *values20[i] = desc->values20[i];
    t.gimbalOffset = desc->gimbalOffset;
    float* const values60[] = { &t.vertInputRotScalar, &t.vertInputRotAccelInterp, &t.vertInputRotVelInterp,
                                &t.gimbalReturnInterp, &t.colRadius, &t.colFractHS, &t.colInterp, &t.colConeMin,
                                &t.colMomentMax, &t.colRetract, &t.headingReturnMinTimeDefault,
                                &t.headingReturnMinTimeFwd, &t.headingReturnMinTimeReverse,
                                &t.headingReturnLowMaxRotSpeed, &t.headingReturnHighMaxRotSpeed };
    for (int i = 0; i < 15; ++i)
        *values60[i] = desc->values60[i];
    t.headingReturnLowSin = ape::FastSin(desc->headingReturnLowAngle * kDegToRad);
    t.headingReturnHighSin = ape::FastSin(desc->headingReturnHighAngle * kDegToRad);
    t.headingReturnFullSpeedElapsedTime = desc->headingReturnFullSpeedElapsedTime;
}

// @func 0x0010DD60 VehicleCameraMode::SetTarget
void VehicleCameraMode::SetTarget(Entity* entity)
{
    AssignEntity(target, entity);
    if (entity)
        LoadTargetSettings();
}

// @func 0x00111200 VehicleCameraMode::Activate
void VehicleCameraMode::Activate()
{
    flags1E4 |= 0x80000000u;
    AddHavokEntityToWorld(body);
    StopHavokEntity(body);
}

// @func 0x0010E9A4 VehicleCameraMode::~VehicleCameraMode
// @func 0x0010EAD0 VehicleCameraMode::~VehicleCameraMode (deleting)
VehicleCameraMode::~VehicleCameraMode()
{
    AssignEntity(target, nullptr);
    DestroyPhantom(phantom);
    phantom = nullptr;
    if (body)
        DestroyHavokEntity(body);
}

// @func 0x0010EB20 VehicleCameraMode::EaseFlagged
void VehicleCameraMode::EaseFlagged(float goal, float rate, float dt, uint32_t* dirtyBits, uint32_t bit, float& value)
{
    uint32_t& word = dirtyBits[bit >> 5];
    const uint32_t mask = 1u << (bit & 31);
    if (!(word & mask))
        return;
    if (std::fabs(value - goal) < 1e-05f)
        word &= ~mask;
    else
        value = ApproachExp(value, goal, rate, dt);
}

// @func 0x0010EBE8 VehicleCameraMode::EaseFlagged
void VehicleCameraMode::EaseFlagged(float rate, float dt, uint32_t* dirtyBits, uint32_t bit, ape::Vec3& value,
                                    const ape::Vec3& goal)
{
    uint32_t& word = dirtyBits[bit >> 5];
    const uint32_t mask = 1u << (bit & 31);
    if (!(word & mask))
        return;
    if (std::fabs(value.x - goal.x) >= 1e-05f || std::fabs(value.y - goal.y) >= 1e-05f ||
        std::fabs(value.z - goal.z) >= 1e-05f) {
        ape::Vec3 eased;
        ApproachExp3(eased, rate, dt, value, goal);
        SetXYZ(value, eased);
    } else {
        word &= ~mask;
    }
}

// @func 0x0010DE30 VehicleCameraMode::VehicleCameraMode
// Both settings blocks start from the tuning variables (the heading return
// angles kept as sines); a vehicle target replaces the live ones with its
// definition's. The collision phantom and body are spheres of colRadius in
// the vehicle's collision group on layer 16, so the camera never collides
// with its own vehicle.
// NOTE: the console builds the body as an hkpCharacterRigidBody (mass 1,
// friction 1e-5, no speed limit) and then sets the rigid body's +0x90
// (0x0091D69C) to 0, read here as the restitution.
VehicleCameraMode::VehicleCameraMode(GameCamera* owner, Entity* vehicle) : CameraMode(owner)
{
    constexpr float kDegToRad = 0.017453292f;
    for (VehicleChaseSettings* block : {&settings, &goalSettings}) {
        block->LoadTuningDefaults();
        block->headingReturnMinTimeDefault = g_cameraVehicleHeadingReturnMinTimeDefault;
        block->headingReturnMinTimeFwd = g_cameraVehicleHeadingReturnMinTimeFwd;
        block->headingReturnMinTimeReverse = g_cameraVehicleHeadingReturnMinTimeReverse;
        block->headingReturnLowMaxRotSpeed = g_cameraVehicleHeadingReturnLowMaxRotSpeed;
        block->headingReturnHighMaxRotSpeed = g_cameraVehicleHeadingReturnHighMaxRotSpeed;
        block->headingReturnLowSin = ape::FastSin(g_cameraVehicleHeadingReturnLowAngle * kDegToRad);
        block->headingReturnHighSin = ape::FastSin(g_cameraVehicleHeadingReturnHighAngle * kDegToRad);
        block->headingReturnFullSpeedElapsedTime = g_cameraVehicleHeadingReturnFullSpeedElapsedTime;
    }
    flags1E4 = (flags1E4 | kFlag_Restart) & ~kFlag_Collided;

    if (vehicle && IsVehicleEntity(vehicle)) {
        easingBits = 0;
        SetTarget(vehicle);
    }

    const uint32_t filter = physics::MakeFilterInfo(16, VehicleCameraCollisionGroup(vehicle));
    phantom = CreateSpherePhantom(settings.colRadius, filter);
    body = CreateCameraCollisionBody(settings.colRadius, filter, {0.0f, 0.0f, 0.0f, 0.0f});
}

// @func 0x0010EDD8 VehicleCameraMode::Update
// First stage: the view starts as the camera body's view (looking from the
// body at the followed point; kept in bodyView for the last stage), every
// flagged setting eases toward its goal, and the followed point eases toward
// the look-at offset placed in the vehicle's heading frame (separate rates
// across, up and down). After a restart everything snaps: the followed
// point to its goal, the camera onto the gimbal at rest. Without stick input
// while going forward the camera keeps looking from where it is now;
// otherwise from the old direction. A target that is no longer a live
// vehicle is dropped.
void VehicleCameraMode::Update(float dt, CameraViewState& view)
{
    view.fov = 50.0f;
    view.transform = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 0}};
    if (!target)
        return;
    if (!IsVehicleEntity(target) || !target->IsAlive()) {
        AssignEntity(target, nullptr);
        return;
    }

    if (!(flags1E4 & kFlag_Restart)) {
        const ape::Vec3 position = HavokEntityPosition(body);
        const ape::Vec3 toFocus = Normalized(
            {position.x - lookAt.x, position.y - lookAt.y, position.z - lookAt.z, 0.0f});
        LookAlong({-toFocus.x, -toFocus.y, -toFocus.z, 0.0f}, view.transform);
        SetXYZ(view.transform.translation, position);
    }
    bodyView = view.transform;

    // Live settings toward their goals (bit i for the i-th value).
    const float rate = g_cameraVehicleInterp;
    VehicleChaseSettings& s = settings;
    const VehicleChaseSettings& g = goalSettings;
    EaseFlagged(g.fov, rate, dt, &easingBits, 0, s.fov);
    EaseFlagged(rate, dt, &easingBits, 1, s.localLookAtOffset, g.localLookAtOffset);
    float* const live1[] = {&s.horzInputRotScalar, &s.horzInputRotInterp, &s.lookAtXZInterp, &s.lookAtYUpInterp,
                            &s.lookAtYDownInterp, &s.gimbalRadius, &s.vertGimbalMin, &s.vertGimbalMax,
                            &s.vertGimbalRestShift};
    const float goal1[] = {g.horzInputRotScalar, g.horzInputRotInterp, g.lookAtXZInterp, g.lookAtYUpInterp,
                           g.lookAtYDownInterp, g.gimbalRadius, g.vertGimbalMin, g.vertGimbalMax,
                           g.vertGimbalRestShift};
    for (uint32_t i = 0; i < 9; ++i)
        EaseFlagged(goal1[i], rate, dt, &easingBits, 2 + i, *live1[i]);
    EaseFlagged(rate, dt, &easingBits, 11, s.gimbalOffset, g.gimbalOffset);
    float* const live2[] = {&s.vertInputRotScalar, &s.vertInputRotAccelInterp, &s.vertInputRotVelInterp,
                            &s.gimbalReturnInterp, &s.colRadius, &s.colFractHS, &s.colInterp, &s.colConeMin,
                            &s.colMomentMax, &s.colRetract, &s.headingReturnMinTimeDefault,
                            &s.headingReturnMinTimeFwd, &s.headingReturnMinTimeReverse,
                            &s.headingReturnLowMaxRotSpeed, &s.headingReturnHighMaxRotSpeed, &s.headingReturnLowSin,
                            &s.headingReturnHighSin, &s.headingReturnFullSpeedElapsedTime};
    const float goal2[] = {g.vertInputRotScalar, g.vertInputRotAccelInterp, g.vertInputRotVelInterp,
                           g.gimbalReturnInterp, g.colRadius, g.colFractHS, g.colInterp, g.colConeMin,
                           g.colMomentMax, g.colRetract, g.headingReturnMinTimeDefault, g.headingReturnMinTimeFwd,
                           g.headingReturnMinTimeReverse, g.headingReturnLowMaxRotSpeed,
                           g.headingReturnHighMaxRotSpeed, g.headingReturnLowSin, g.headingReturnHighSin,
                           g.headingReturnFullSpeedElapsedTime};
    for (uint32_t i = 0; i < 18; ++i)
        EaseFlagged(goal2[i], rate, dt, &easingBits, 12 + i, *live2[i]);
    view.fov = s.fov;

    // The vehicle's heading frame (its forward flattened), at its centre of
    // mass, carries the look-at offset.
    const ape::Matrix34 vehicleFrame = target->transform;
    const ape::Vec3 velocity = target->GetVelocity();
    const ape::Vec3& forward = vehicleFrame.zAxis;
    const bool notForward = velocity.x * forward.x + velocity.y * forward.y + velocity.z * forward.z <= 0.0f;
    ape::Matrix34 heading = vehicleFrame;
    heading.translation = {0.0f, 0.0f, 0.0f, 0.0f};
    heading.zAxis.y = 0.0f;
    LookAlong(heading.zAxis, heading);
    const ape::Vec3 center = static_cast<objects::VehicleEntity*>(target)->GetCenterOfMass();
    SetXYZ(heading.translation, center);
    SetXYZ(lookAtGoal, s.localLookAtOffset);
    Matrix34TransformPointInPlace(lookAtGoal, heading);

    if (flags1E4 & kFlag_Restart) {
        SetXYZ(lookAt, lookAtGoal);
        headingSpeed = 0.0f;
        pitchSpeed = 0.0f;
        pitchSmoothed = 0.0f;
        pitch = 0.0f;
        const float angle = (s.vertGimbalRestShift - 1.0f) * 1.5707964f;
        const float up = s.gimbalRadius * ape::FastSin(angle);
        const float behind = -(s.gimbalRadius * ape::FastCos(angle));
        gimbalLocal = {0.0f, up, behind, gimbalLocal.pad};
        ape::Vec3 eye = {0.0f, up, behind, 0.0f};
        Matrix34TransformPointInPlace(eye, heading);
        SetXYZ(cameraPosition, eye);
        LookAlong({lookAt.x - eye.x, lookAt.y - eye.y, lookAt.z - eye.z, 0.0f}, view.transform);
        SetXYZ(back, ScaledVec(view.transform.zAxis, -1.0f));
    } else {
        const ape::Vec3 followed = lookAt;
        ape::Vec3 eased;
        ApproachExp3(eased, s.lookAtXZInterp, dt, followed, lookAtGoal);
        SetXYZ(lookAt, eased);
        const float yRate = lookAtGoal.y >= followed.y ? s.lookAtYUpInterp : s.lookAtYDownInterp;
        lookAt.y = ApproachExp(followed.y, lookAtGoal.y, yRate, dt);
    }

    bool freeLook = true;
    if (target->classBits & 1u) {
        // NOTE: the console subtracts analog 24 from each stick axis, past
        // the pad's analog count (always 0 here).
        void* pad = PlayerPad(target);
        const float turn = PadAxis(pad, 2) - PadAxis(pad, 24);
        const float tilt = PadAxis(pad, 3) - PadAxis(pad, 24);
        freeLook = !notForward && turn == 0.0f && tilt == 0.0f;
    }
    if (freeLook) {
        LookAlong({lookAt.x - cameraPosition.x, lookAt.y - cameraPosition.y, lookAt.z - cameraPosition.z, 0.0f},
                  view.transform);
        SetXYZ(back, ScaledVec(view.transform.zAxis, -1.0f));
    } else {
        LookAlong(ScaledVec(back, -1.0f), view.transform);
    }
    SetXYZ(view.transform.translation,
           {lookAt.x + back.x * s.gimbalRadius, lookAt.y + back.y * s.gimbalRadius,
            lookAt.z + back.z * s.gimbalRadius, 0.0f});

    if (flags1E4 & kFlag_Restart) {
        flags1E4 &= ~kFlag_Restart;
        SetHavokEntityPosition(body, view.transform.translation);
        bodyView = view.transform;
    }
}

// @func 0x0010F990 VehicleCameraMode::UpdateStage2
// Turns the gimbal. Horizontally the right stick drives headingSpeed (an
// eased, squared response); once the stick has been left alone longer than
// the heading return time for the way the vehicle moves (standing, forward,
// reversing; negative never returns) the camera instead swings back behind
// the vehicle, no faster than a speed that grows with the vehicle's pitch
// and over headingReturnFullSpeedElapsedTime. While the phantom cast is
// hitting something, turning further into the hit stops. Vertically the
// stick drives the pitch within the gimbal limits, and the pitch eases back
// to rest while driving forward untouched. The camera ends up gimbalRadius
// from the followed point, facing it.
void VehicleCameraMode::UpdateStage2(float dt, CameraViewState& view)
{
    if (!target)
        return;
    constexpr float kDegToRad = 0.017453292f;
    const VehicleChaseSettings& s = settings;

    float turn = 0.0f;
    float tilt = 0.0f;
    if (target->classBits & 1u) {
        void* pad = PlayerPad(target);
        const uint32_t options = g_game ? g_game->settings.flags : 0;
        turn = PadAxis(pad, 2) - PadAxis(pad, 24);
        if (options & GameSettings::kFlag_InvertCameraX)
            turn = -turn;
        tilt = PadAxis(pad, 3) - PadAxis(pad, 24);
        if (options & GameSettings::kFlag_InvertCameraY)
            tilt = -tilt;
    }

    // The camera's heading frame: right, world up, flattened forward.
    const ape::Vec3 worldUp = {0.0f, 1.0f, 0.0f, 0.0f};
    const ape::Vec3 right = Normalized(Cross(worldUp, ScaledVec(back, -1.0f)));
    const ape::Vec3 flatForward = Cross(right, worldUp);

    const ape::Vec3 velocity = target->GetVelocity();
    const ape::Vec3& vehicleForward = target->transform.zAxis;
    const bool notForward = velocity.x * vehicleForward.x + velocity.y * vehicleForward.y +
                                velocity.z * vehicleForward.z <= 0.0f;
    const float speedSq = velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z;
    const float returnAfter = speedSq > 1.0f
                                  ? (notForward ? s.headingReturnMinTimeReverse : s.headingReturnMinTimeFwd)
                                  : s.headingReturnMinTimeDefault;

    if (!(flags1E4 & kFlag_Collided) && std::fabs(turn) < 0.1f && std::fabs(tilt) < 0.1f)
        idleTime += dt;
    else
        idleTime = 0.0f;

    float turnRadians;
    if (returnAfter >= 0.0f && returnAfter < idleTime) {
        // Swing back behind the vehicle.
        returnTime += dt;
        const ape::Vec3 side = Normalized(Cross(worldUp, vehicleForward));
        const ape::Vec3 behindAxis = Cross(side, worldUp);
        const float cosine = std::clamp(flatForward.x * behindAxis.x + flatForward.y * behindAxis.y +
                                            flatForward.z * behindAxis.z, -1.0f, 1.0f);
        const float angle = crt::ACosF(cosine);
        const float pitchBlend = std::clamp((std::fabs(vehicleForward.y) - s.headingReturnLowSin) /
                                                (s.headingReturnHighSin - s.headingReturnLowSin), 0.0f, 1.0f);
        const float ramp = std::clamp(returnTime / s.headingReturnFullSpeedElapsedTime, 0.0f, 1.0f);
        const float maxSpeed = s.headingReturnLowMaxRotSpeed * (1.0f - pitchBlend) +
                               s.headingReturnHighMaxRotSpeed * pitchBlend;
        const float step = std::min(ramp * maxSpeed * dt, angle);
        const float sideOf = flatForward.z * behindAxis.x - flatForward.x * behindAxis.z;
        const float sign = float((sideOf > 1e-05f) - (sideOf < -1e-05f));
        turnRadians = step * sign;
    } else {
        returnTime = 0.0f;
        headingSpeed = ApproachExp(headingSpeed, -(turn * std::fabs(turn)) * s.horzInputRotScalar * dt,
                                   s.horzInputRotInterp, dt);
        if (flags1E4 & kFlag_Collided) {
            // Stop turning toward the side the hits came from.
            const ape::Vec3 flatNormal = Cross(Cross(worldUp, hitNormal), worldUp);
            const float flatSq = flatNormal.x * flatNormal.x + flatNormal.y * flatNormal.y +
                                 flatNormal.z * flatNormal.z;
            if (flatSq > 0.0001f) {
                const ape::Vec3 n = ScaledVec(flatNormal, 1.0f / std::sqrt(flatSq));
                const ape::Vec3 lateral = Normalized(Cross(worldUp, back));
                const float sign = float((turn * std::fabs(turn) > 1e-05f) - (turn * std::fabs(turn) < -1e-05f));
                if (sign * (lateral.x * n.x + lateral.y * n.y + lateral.z * n.z) > 0.01f)
                    headingSpeed = 0.0f;
            }
        }
        turnRadians = headingSpeed * kDegToRad;
    }

    ape::Matrix34 rotation;
    ape::MatrixAxisAngle(turnRadians, rotation, worldUp);
    const ape::Vec3 turned = {rotation.xAxis.x * back.x + rotation.yAxis.x * back.y + rotation.zAxis.x * back.z,
                              rotation.xAxis.y * back.x + rotation.yAxis.y * back.y + rotation.zAxis.y * back.z,
                              rotation.xAxis.z * back.x + rotation.yAxis.z * back.y + rotation.zAxis.z * back.z,
                              0.0f};
    const ape::Vec3 horizontalEye = {lookAt.x + turned.x * s.gimbalRadius, lookAt.y + turned.y * s.gimbalRadius,
                                     lookAt.z + turned.z * s.gimbalRadius, 0.0f};

    // Pitch: stick driven, or back to rest while driving forward untouched.
    const float tiltInput = tilt * std::fabs(tilt);
    float wanted;
    if (speedSq > 0.1f && !notForward && turn == 0.0f && tilt == 0.0f) {
        pitchSpeed = 0.0f;
        wanted = ApproachExp(pitch, tiltInput, s.gimbalReturnInterp, dt);
    } else {
        pitchSpeed = ApproachExp(pitchSpeed, tiltInput * s.vertInputRotScalar, s.vertInputRotAccelInterp, dt);
        wanted = pitch + pitchSpeed * dt;
    }
    pitch = std::max(s.vertGimbalMin, std::min(wanted, s.vertGimbalMax));
    pitchSmoothed = ApproachExp(pitchSmoothed, pitch, s.vertInputRotVelInterp, dt);

    const float angle = (pitchSmoothed - 1.0f + s.vertGimbalRestShift) * 1.5707964f;
    const float up = s.gimbalRadius * ape::FastSin(angle);
    const float behind = -(s.gimbalRadius * ape::FastCos(angle));
    gimbalLocal = {0.0f, up, behind, gimbalLocal.pad};
    // NOTE: the gimbal offset is placed in the heading frame from before
    // this frame's turn, as on the console.
    const ape::Vec3 gimbal = {worldUp.x * up + flatForward.x * behind, worldUp.y * up + flatForward.y * behind,
                              worldUp.z * up + flatForward.z * behind, 0.0f};
    const ape::Vec3 eye = {horizontalEye.x + gimbal.x, horizontalEye.y + gimbal.y, horizontalEye.z + gimbal.z, 0.0f};
    LookAlong({lookAt.x - eye.x, lookAt.y - eye.y, lookAt.z - eye.z, 0.0f}, view.transform);

    SetXYZ(back, ScaledVec(view.transform.zAxis, -1.0f));
    const ape::Vec3 position = {lookAt.x + back.x * s.gimbalRadius, lookAt.y + back.y * s.gimbalRadius,
                                lookAt.z + back.z * s.gimbalRadius, 0.0f};
    SetXYZ(view.transform.translation, position);
    SetXYZ(cameraPosition, position);
}

// @func 0x001104B8 VehicleCameraMode::Collide
// Sweeps the phantom (radius colRadius) from the look-at goal to the view
// position and works through the hits, nearest first. For each hit point
// the closest point of the sweep segment is found; when the hit is closer
// to the segment than colRadius:
//   * beyond colFractHS along the segment, the camera is pushed straight
//     off the hit (these pushes are averaged and eased in at colInterp);
//   * nearer the start, the segment is bent away from the hit, harder near
//     the start (colConeMin at the start, the lever capped at colMomentMax)
//     and pulled in by colRetract; these bends are averaged and never point
//     back toward the look-at point.
// A bend with a sideways part stops the stick turn. hitNormal receives the
// mean hit normal. Without hits nothing moves and false is returned.
bool VehicleCameraMode::Collide(float dt, CameraViewState& view)
{
    const VehicleChaseSettings& s = settings;
    if (s.colRadius == 0.0f || !target)
        return false;

    ape::Vec3& eye = view.transform.translation;
    const ape::Vec3 from = lookAtGoal;
    std::vector<physics::ShapeCastResult> hits;
    auto* sweep = static_cast<physics::Phantom*>(static_cast<physics::WorldObject*>(phantom));
    if (sweep)
        sweep->LinearCastAll(from, eye, hits);
    hitNormal = {0.0f, 0.0f, 0.0f, hitNormal.pad};
    if (hits.empty())
        return false;

    ape::Vec3 push = {0.0f, 0.0f, 0.0f, 0.0f};
    ape::Vec3 bend = {0.0f, 0.0f, 0.0f, 0.0f};
    int pushes = 0;
    int bends = 0;
    for (const physics::ShapeCastResult& hit : hits) {
        hitNormal = {hitNormal.x + hit.normal.x, hitNormal.y + hit.normal.y, hitNormal.z + hit.normal.z,
                     hitNormal.pad};
        const ape::Vec3 segment = {eye.x - from.x, eye.y - from.y, eye.z - from.z, 0.0f};
        const float length = ape::Vec3Length(segment);
        const ape::Vec3 dir = length > 0.0f ? ScaledVec(segment, 1.0f / length) : ape::Vec3{back.x, back.y, back.z, 0.0f};
        const ape::Vec3 closest = ClosestPointOnSegment(from, eye, hit.position);
        const float along = dir.x * (closest.x - from.x) + dir.y * (closest.y - from.y) + dir.z * (closest.z - from.z);
        const float fraction = length > 0.0f ? along / length : 0.0f;
        const ape::Vec3 away = {closest.x - hit.position.x, closest.y - hit.position.y, closest.z - hit.position.z,
                                0.0f};
        const float distance = ape::Vec3Length(away);
        if (distance >= s.colRadius)
            continue;
        if (fraction >= s.colFractHS) {
            const float depth = s.colRadius - distance;
            const ape::Vec3 n = ScaledVec(away, 1.0f / distance);
            push = {push.x + closest.x + n.x * depth - eye.x, push.y + closest.y + n.y * depth - eye.y,
                    push.z + closest.z + n.z * depth - eye.z, 0.0f};
            ++pushes;
            continue;
        }
        const ape::Vec3 n = distance > 0.0f ? ScaledVec(away, 1.0f / distance) : dir;
        const float cone = fraction * (1.0f - s.colConeMin) + s.colConeMin;
        const float lever = std::min(fraction > 0.0f ? 1.0f / fraction : 1e8f, s.colMomentMax);
        const float amount = (s.colRadius - distance) * cone * lever;
        bend = {bend.x + amount * (n.x + s.colRetract * dir.x), bend.y + amount * (n.y + s.colRetract * dir.y),
                bend.z + amount * (n.z + s.colRetract * dir.z), 0.0f};
        const float backward = dir.x * bend.x + dir.y * bend.y + dir.z * bend.z;
        if (backward < 0.0f)
            bend = {bend.x - dir.x * backward, bend.y - dir.y * backward, bend.z - dir.z * backward, 0.0f};
        ++bends;
    }
    const ape::Vec3 meanNormal = Normalized(hitNormal);
    SetXYZ(hitNormal, meanNormal);
    if (pushes)
        push = ScaledVec(push, 1.0f / float(pushes));
    if (bends)
        bend = ScaledVec(bend, 1.0f / float(bends));

    // Sideways part of the bend, seen from the followed point.
    const float dx = eye.x - lookAt.x;
    const float dz = eye.z - lookAt.z;
    const float horizontal = std::sqrt(dx * dx + dz * dz);
    if (horizontal > 0.0f) {
        ape::Matrix34 toLocal;
        ape::MatrixAxisAngle(-crt::ATan2F(dz, dx), toLocal, {0.0f, 1.0f, 0.0f, 0.0f});
        const float sideways = toLocal.xAxis.z * bend.x + toLocal.zAxis.z * bend.z;
        if (crt::ATan2F(sideways, horizontal) != 0.0f)
            headingSpeed = 0.0f;
    }

    ape::Vec3 eased;
    ApproachExp3(eased, s.colInterp, dt, pushOffset, push);
    SetXYZ(pushOffset, eased);
    eye.x += pushOffset.x + bend.x;
    eye.y += pushOffset.y + bend.y;
    eye.z += pushOffset.z + bend.z;
    return true;
}

// @func 0x00110E08 VehicleCameraMode::UpdateStage3
// Keeps the wanted view out of the level, then gives the camera body the
// velocity that carries it from its view to the wanted position within this
// frame (none for tiny steps or frames). The player sees the body's view.
// NOTE: for a player's vehicle the console eases the stored velocity toward
// the new one while the sticks rest and nothing was hit, but the new value
// is already stored at that point, so the easing changes nothing; it is
// left out.
void VehicleCameraMode::UpdateStage3(float dt, CameraViewState& view)
{
    if (!target)
        return;
    if (Collide(dt, view))
        flags1E4 |= kFlag_Collided;
    else
        flags1E4 &= ~kFlag_Collided;
    const ape::Vec3& wanted = view.transform.translation;
    SetXYZ(cameraPosition, wanted);

    const ape::Vec3 step = {wanted.x - bodyView.translation.x, wanted.y - bodyView.translation.y,
                            wanted.z - bodyView.translation.z, 0.0f};
    const bool moves = std::fabs(step.x) >= 0.01f || std::fabs(step.y) >= 0.01f || std::fabs(step.z) >= 0.01f;
    if (dt >= 0.001f && moves)
        bodyVelocity = {step.x / dt, step.y / dt, step.z / dt, bodyVelocity.pad};
    else
        bodyVelocity = {0.0f, 0.0f, 0.0f, bodyVelocity.pad};
    SetHavokEntityVelocity(body, {bodyVelocity.x, bodyVelocity.y, bodyVelocity.z, 0.0f});

    SetXYZ(view.transform.xAxis, bodyView.xAxis);
    SetXYZ(view.transform.yAxis, bodyView.yAxis);
    SetXYZ(view.transform.zAxis, bodyView.zAxis);
    SetXYZ(view.transform.translation, bodyView.translation);
}

// ===========================================================================
// Havok vehicle
// ===========================================================================

// @func 0x00111410 HavokVehicleCameraMode::HavokVehicleCameraMode
HavokVehicleCameraMode::HavokVehicleCameraMode(GameCamera* owner, Entity* vehicle) : CameraMode(owner)
{
    sets[1].speed = 50.0f;
    sets[1].angularRelaxation = 4.5f;
    // NOTE: a non-vehicle is only reported (by name) on the console and
    // followed anyway.
    if (vehicle && IsVehicleEntity(vehicle)) {
        const auto* def = static_cast<const objects::VehicleDef*>(vehicle->def);
        for (int i = 0; i < 2; ++i) {
            const objects::VehicleHavokCameraGroup& group = def->camera.havok[i];
            FollowSet& set = sets[i];
            set.position = group.field_00;
            set.lookAt = group.field_10;
            set.fov = group.field_20;
            set.speed = group.field_24;
            set.velocityInfluence = group.field_28;
            set.angularRelaxation = group.field_2C;
        }
        transform = vehicle->transform;
    }
    SetTarget(vehicle);
}

// @func 0x00111840 HavokVehicleCameraMode::~HavokVehicleCameraMode
// @func 0x001118C8 HavokVehicleCameraMode::~HavokVehicleCameraMode (deleting)
HavokVehicleCameraMode::~HavokVehicleCameraMode()
{
    AssignEntity(target, nullptr);
}

// @func 0x001119A8 HavokVehicleCameraMode::Update
// A follow camera turning about the world up only: the heading eases toward
// the vehicle's forward direction (pulled toward its travel direction by
// velocityInfluence) at angularRelaxation, every set value is blended
// between the slow and the fast set by the vehicle's speed, and position and
// look-at point are placed in the heading's frame around the vehicle. The
// view looks from the position to the look-at point. A target that is no
// longer a live vehicle is dropped.
// NOTE: the console hands the vehicle's last transform, velocities and the
// frame time to Havok's hkp1dAngularFollowCam; this is the port's own
// follow camera with the same parameters.
void HavokVehicleCameraMode::Update(float dt, CameraViewState& view)
{
    view.transform = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 0}};
    view.fov = 50.0f;
    if (!target || !IsVehicleEntity(target) || !target->IsAlive()) {
        AssignEntity(target, nullptr);
        return;
    }

    const ape::Vec3 velocity = target->GetVelocity();
    const float speed = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);
    const float span = sets[1].speed - sets[0].speed;
    const float t = span > 1e-05f ? std::clamp((speed - sets[0].speed) / span, 0.0f, 1.0f) : 0.0f;
    auto mix = [t](float a, float b) { return a + (b - a) * t; };
    auto mixVec = [t](const ape::Vec3& a, const ape::Vec3& b) {
        return ape::Vec3{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, 0.0f};
    };
    const ape::Vec3 position = mixVec(sets[0].position, sets[1].position);
    const ape::Vec3 lookAt = mixVec(sets[0].lookAt, sets[1].lookAt);
    const float fov = mix(sets[0].fov, sets[1].fov);
    const float influence = mix(sets[0].velocityInfluence, sets[1].velocityInfluence);
    const float relaxation = mix(sets[0].angularRelaxation, sets[1].angularRelaxation);

    // Wanted heading: the forward axis flattened onto the ground, bent
    // toward the flattened travel direction.
    const ape::Vec3& forward = transform.zAxis;
    float dirX = forward.x;
    float dirZ = forward.z;
    if (speed > 1e-03f) {
        const float k = std::clamp(influence * std::min(speed / std::max(sets[1].speed, 1e-03f), 1.0f), 0.0f, 1.0f);
        dirX += (velocity.x / speed - dirX) * k;
        dirZ += (velocity.z / speed - dirZ) * k;
    }
    if (dirX * dirX + dirZ * dirZ > 1e-08f) {
        const float wanted = std::atan2(dirX, dirZ);
        if (!headingValid) {
            heading = wanted;
            headingValid = true;
        } else {
            const float delta = std::remainder(wanted - heading, 6.2831855f);
            heading += delta * std::min(relaxation * dt, 1.0f);
        }
    }

    const ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};
    const ape::Vec3 camForward{std::sin(heading), 0.0f, std::cos(heading), 0.0f};
    const ape::Vec3 camRight = Cross(up, camForward);
    const ape::Vec3& base = transform.translation;
    auto place = [&](const ape::Vec3& p) {
        return ape::Vec3{base.x + camRight.x * p.x + up.x * p.y + camForward.x * p.z,
                         base.y + camRight.y * p.x + up.y * p.y + camForward.y * p.z,
                         base.z + camRight.z * p.x + up.z * p.y + camForward.z * p.z, 0.0f};
    };
    const ape::Vec3 eye = place(position);
    const ape::Vec3 focus = place(lookAt);

    const ape::Vec3 look{focus.x - eye.x, focus.y - eye.y, focus.z - eye.z, 0.0f};
    if (std::fabs(look.x) >= 1e-05f || std::fabs(look.y) >= 1e-05f || std::fabs(look.z) >= 1e-05f) {
        const ape::Vec3 z = Normalized(look);
        const ape::Vec3 x = Normalized(Cross(up, z));
        view.transform.zAxis = z;
        view.transform.xAxis = x;
        view.transform.yAxis = Cross(z, x);
    }
    SetXYZ(view.transform.translation, eye);
    view.fov = fov;
    transform = target->transform;
}

// @func 0x0011135C HavokVehicleCameraMode::SetTarget
void HavokVehicleCameraMode::SetTarget(Entity* entity)
{
    AssignEntity(target, entity);
}

// ===========================================================================
// Track
// ===========================================================================

// @func 0x00749888 TrackCameraMode::~TrackCameraMode
// @func 0x00749904 TrackCameraMode::~TrackCameraMode (deleting)
TrackCameraMode::~TrackCameraMode()
{
    AssignEntity(target, nullptr);
}

// @func 0x0074D09C TrackCameraMode::TrackCameraMode
TrackCameraMode::TrackCameraMode(GameCamera* owner, Entity* follow, const ape::Vec3& offset, const float rotation[2],
                                 float fieldOfView, bool invert)
    : CameraMode(owner)
{
    targetOffsetPos = {offset.x, offset.y, offset.z, 0.0f};
    offsetPos = targetOffsetPos;
    targetOffsetRot[0] = offsetRot[0] = rotation[0];
    targetOffsetRot[1] = offsetRot[1] = rotation[1];
    targetFov = fov = fieldOfView;
    target = nullptr;
    sideOffset = 0.0f;
    upOffset = 0.0f;
    invertDir = invert;
    SetTarget(follow);
}

// @func 0x001138D8 TrackCameraMode::SetTarget
void TrackCameraMode::SetTarget(Entity* entity)
{
    AssignEntity(target, entity);
}

// @func 0x001139C0 TrackCameraMode::Update
// NOTE: the console passes the frame time where the approach helpers take
// their rate and Camera.Track.Interp where they take the frame time; kept.
void TrackCameraMode::Update(float dt, CameraViewState& view)
{
    if (!target || !target->IsAlive())
        return;

    const float interp = g_cameraTrackInterp;
    ApproachExp3(offsetPos, dt, interp, offsetPos, targetOffsetPos);
    ApproachExp2(offsetRot, dt, interp, offsetRot, targetOffsetRot);
    fov = ApproachExp(fov, targetFov, dt, interp);

    // The tracked frame: at the target, along its spline when it climbs one.
    ape::Matrix34 base = frame;
    base.translation = {target->Position().x, target->Position().y, target->Position().z, base.translation.pad};
    float t = 0.0f;
    if (target->HasTypeBit(3)) {
        if (ape::world::ApeSplineInstance* spline = CharacterAttachedSpline(target, &t)) {
            spline->Evaluate(t, base.translation, base.zAxis, false);
            if (invertDir)
                base.zAxis = {-base.zAxis.x, -base.zAxis.y, -base.zAxis.z, base.zAxis.pad};
        }
    }

    // Square the frame up around its z axis: x level with the world's up,
    // else perpendicular to the old x axis, else to the old z axis.
    constexpr float kEpsilon = 1e-5f;
    const ape::Vec3 z = base.zAxis;
    const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};
    ape::Vec3 x = Cross(up, z);
    ape::Vec3 y;
    float length = ape::Vec3Length(x);
    if (length >= kEpsilon) {
        x = ScaledVec(x, 1.0f / length);
        y = Cross(z, x);
    } else {
        y = Cross(z, frame.xAxis);
        length = ape::Vec3Length(y);
        if (length >= kEpsilon) {
            y = ScaledVec(y, 1.0f / length);
            x = Cross(y, z);
        } else {
            const ape::Vec3 back = {-frame.zAxis.x, -frame.zAxis.y, -frame.zAxis.z, 0.0f};
            x = Cross(back, z);
            x = ScaledVec(x, 1.0f / ape::Vec3Length(x));
            y = Cross(z, x);
        }
    }
    base.xAxis = {x.x, x.y, x.z, base.xAxis.pad};
    base.yAxis = {y.x, y.y, y.z, base.yAxis.pad};

    // The camera: the offset carried into the frame, the extra offsets, then
    // the offset rotations.
    const ape::Vec3 offset = {x.x * offsetPos.x + y.x * offsetPos.y + z.x * offsetPos.z,
                              x.y * offsetPos.x + y.y * offsetPos.y + z.y * offsetPos.z,
                              x.z * offsetPos.x + y.z * offsetPos.y + z.z * offsetPos.z, 0.0f};
    ape::Matrix34 camera = base;
    camera.translation.x = base.translation.x + x.x * sideOffset + offset.x;
    camera.translation.y = base.translation.y + x.y * sideOffset + upOffset + offset.y;
    camera.translation.z = base.translation.z + x.z * sideOffset + offset.z;
    ape::Matrix34 rotation;
    ape::Matrix34RotationY(offsetRot[1], rotation);
    ape::Matrix34PreMultiply(camera, rotation);
    ape::Matrix34RotationX(offsetRot[0], rotation);
    ape::Matrix34PreMultiply(camera, rotation);

    view.transform.xAxis = {camera.xAxis.x, camera.xAxis.y, camera.xAxis.z, view.transform.xAxis.pad};
    view.transform.yAxis = {camera.yAxis.x, camera.yAxis.y, camera.yAxis.z, view.transform.yAxis.pad};
    view.transform.zAxis = {camera.zAxis.x, camera.zAxis.y, camera.zAxis.z, view.transform.zAxis.pad};
    view.transform.translation = {camera.translation.x, camera.translation.y, camera.translation.z,
                                  view.transform.translation.pad};
    view.fov = fov;
    view.focusDistance = ape::Vec3Length(offset);

    sideOffset = DampedApproach(sideOffset, 0.0f, dt, g_cameraTrackOffsetXDamping.Get(), nullptr);
    upOffset = DampedApproach(upOffset, 0.0f, dt, g_cameraTrackOffsetYDamping.Get(), nullptr);
    frame = base;
}

// @func 0x00114130 TrackCameraMode::GetDebugText
const char* TrackCameraMode::GetDebugText()
{
    constexpr float kRadToDeg = 57.295776f;
    return ape::TempFormat("Target: %s\nOffsetPos: {%5.2f,%5.2f,%5.2f}\nOffsetRot: {%5.2f,%5.2f}\nInvertDir: %d",
                           target ? EntityName(target) : "<none>", offsetPos.x, offsetPos.y, offsetPos.z,
                           offsetRot[0] * kRadToDeg, offsetRot[1] * kRadToDeg, invertDir ? 1 : 0);
}

// ===========================================================================
// Orbit
// ===========================================================================

// @func 0x00114298 OrbitCameraMode::OrbitCameraMode
OrbitCameraMode::OrbitCameraMode(GameCamera* owner, Entity* entity, OrbitStyle orbitStyle)
    : CameraMode(owner), style(orbitStyle)
{
    constexpr float kDegToRad = 0.017453292f;
    const float* limit = g_cameraOrbitModeStandardGimbalLimit.Get();
    gimbalLimit = { limit[0] * kDegToRad, limit[1] * kDegToRad, limit[2] * kDegToRad, 0.0f };
    yaw = entity ? crt::ATan2F(entity->transform.zAxis.x, entity->transform.zAxis.z) : 0.0f;
    pitch = gimbalLimit.z;

    const bool sprint = orbitStyle == kOrbit_Sprint;
    const float* offset = (sprint ? g_cameraOrbitModeSprintGimbalOffset : g_cameraOrbitModeStandardGimbalOffset).Get();
    gimbalOffset = { offset[0], offset[1], offset[2], 0.0f };
    radius = sprint ? g_cameraOrbitModeSprintRadius : g_cameraOrbitModeStandardRadius;
    fov = sprint ? g_cameraOrbitModeSprintFOV : g_cameraOrbitModeStandardFOV;
    snap = true;
    AssignEntity(target, entity);
}

// @func 0x001144D0 OrbitCameraMode::~OrbitCameraMode
// @func 0x0011454C OrbitCameraMode::~OrbitCameraMode (deleting)
OrbitCameraMode::~OrbitCameraMode()
{
    AssignEntity(target, nullptr);
}

// @func 0x00114208 OrbitCameraMode::SetTarget
void OrbitCameraMode::SetTarget(Entity* entity)
{
    AssignEntity(target, entity);
}

namespace {

// @func 0x00748C50 OrbitFloor
// Rounds toward minus infinity (floats past 2^23 are already whole).
float OrbitFloor(float value)
{
    return std::floor(value);
}

// @func 0x00748CD0 OrbitTuningComponent
// Component `index` of a three-component tuning value.
float OrbitTuningComponent(const ape::TuningVec3& tuning, int index)
{
    return tuning.Get()[index];
}

// Wraps an angle into [0, 2pi).
float OrbitWrapTwoPi(float angle)
{
    constexpr float kTwoPi = 6.2831855f;
    return angle - OrbitFloor(angle / kTwoPi) * kTwoPi;
}

// Coefficients of a damped spring pulling toward zero: a = -k x - d v.
struct OrbitSpring {
    float stiffness;
    float damping;
    float Accel(float x, float v) const { return -stiffness * x - damping * v; }
};

// One fourth-order Runge-Kutta step of a damped spring that pulls the
// displacement `x` (velocity `v`) toward zero. Returns the new displacement
// and updates v.
float OrbitStepSpringAxis(float x, float& v, float dt, const OrbitSpring& spring)
{
    const float h = dt * 0.5f;
    const float x1 = x, v1 = v, a1 = spring.Accel(x1, v1);
    const float x2 = x + v1 * h, v2 = v + a1 * h, a2 = spring.Accel(x2, v2);
    const float x3 = x + v2 * h, v3 = v + a2 * h, a3 = spring.Accel(x3, v3);
    const float x4 = x + v3 * dt, v4 = v + a3 * dt, a4 = spring.Accel(x4, v4);
    v = v + dt * ((a1 + 2.0f * (a2 + a3) + a4) / 6.0f);
    return x + dt * ((v1 + 2.0f * (v2 + v3) + v4) / 6.0f);
}

// @func 0x00748D88 OrbitStepSpring2
// The spring step for a 2D displacement (both axes share the coefficients).
void OrbitStepSpring2(float outPos[2], float velocity[2], const float pos[2], float dt, const OrbitSpring& spring)
{
    for (int i = 0; i < 2; ++i)
        outPos[i] = OrbitStepSpringAxis(pos[i], velocity[i], dt, spring);
}

// @func 0x00748F18 OrbitStepSpring1
// The spring step for a scalar displacement.
void OrbitStepSpring1(float& outPos, float& velocity, float pos, float dt, const OrbitSpring& spring)
{
    outPos = OrbitStepSpringAxis(pos, velocity, dt, spring);
}

} // namespace

// @func 0x00114650 OrbitCameraMode::Update
void OrbitCameraMode::Update(float dt, CameraViewState& view)
{
    if (!target || !target->IsAlive()) {
        SetTarget(nullptr);
        return;
    }
    constexpr float kPi = 3.1415927f;
    constexpr float kTwoPi = 6.2831855f;
    constexpr float kDegToRad = 0.017453292f;

    // Right stick of the player who controls the target; the buttons toggle
    // bit 26 (0x2000) and cycle the style (0x800).
    float input[2] = {0.0f, 0.0f};   // yaw, pitch
    if (target->classBits & 1u) {
        void* pad = PlayerPad(target);
        // NOTE: the console subtracts analog 24 from both axes; that index is
        // past the last analog and always reads 0.
        input[0] = PadAxis(pad, 2);
        input[1] = PadAxis(pad, 3);
        const uint32_t options = g_game ? g_game->settings.flags : 0;
        if (options & GameSettings::kFlag_InvertCameraX)
            input[0] = -input[0];
        if (options & GameSettings::kFlag_InvertCameraY)
            input[1] = -input[1];
        if (PadButtonPressed(pad, 0x2000u))
            toggle26 = !toggle26;
        if (PadButtonPressed(pad, 0x800u))
            style = OrbitStyle((style + 1) % 2);
    }

    // With the stick at rest a moving target swings the camera back behind
    // it (yaw only while it moves fast enough; pitch to the style's default).
    const float joyMin = g_cameraOrbitRotJoyMin;
    if (std::fabs(input[0]) >= joyMin || std::fabs(input[1]) >= joyMin) {
        returning[0] = returning[1] = false;
    } else {
        const ape::Vec3 velocity = target->GetVelocity();
        if (std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z) >= g_cameraOrbitRotVelMin) {
            restAngle[0] = OrbitWrapTwoPi(crt::ATan2F(velocity.x, velocity.z));
            const ape::TuningVec3& restLimit = style == kOrbit_Sprint ? g_cameraOrbitModeSprintGimbalLimit
                                                                      : g_cameraOrbitModeStandardGimbalLimit;
            restAngle[1] = OrbitTuningComponent(restLimit, 2) * kDegToRad;
            returning[0] = returning[1] = true;
        } else {
            returning[0] = false;
        }
    }

    const ape::Vec3 position = target->GetLocatorPosition(nullptr);

    // Look-ahead point in the character's heading frame (world up, facing
    // flattened onto the ground). The held height follows the character
    // unless it is in the air.
    const float* styleLookAhead = (style == kOrbit_Sprint ? g_cameraOrbitModeSprintLookAhead
                                                          : g_cameraOrbitModeStandardLookAhead).Get();
    ape::Vec3 lookAheadTarget = {0.0f, styleLookAhead[1], 0.0f, 0.0f};
    if (target->HasTypeBit(3)) {
        bool airborne = false;
        if (target->GetState(0) == 1) {
            uint32_t stateFlags = 0;
            if (const uint8_t* data = target->StateData(0))
                std::memcpy(&stateFlags, data + 0x30, sizeof(stateFlags));
            // NOTE: state data flag and class bits 0x100000/0x200000 as in the
            // follow camera; their meaning is unknown.
            airborne = (stateFlags & 0x80000000u) && target->GetState(1) != 2 &&
                       !(target->classBits & 0x100000u) && !(target->classBits & 0x200000u);
        }
        if (!airborne)
            referenceY = position.y;

        const ape::Vec3 worldUp = {0.0f, 1.0f, 0.0f, 0.0f};
        const ape::Matrix34& frame = target->transform;
        ape::Vec3 side;
        // Upright enough: flatten the facing; tipped over (wall, ceiling):
        // the body's up axis gives the heading instead.
        if (ape::AngleFromCosine(std::fabs(frame.yAxis.y)) < 0.7853982f)
            ape::Vec3Cross(side, worldUp, frame.zAxis);
        else
            ape::Vec3Cross(side, worldUp, frame.yAxis);
        ape::Vec3Normalize(side);
        ape::Vec3 forward;
        ape::Vec3Cross(forward, side, worldUp);
        lookAheadTarget = {side.x * styleLookAhead[0] + styleLookAhead[1] * worldUp.x + forward.x * styleLookAhead[2],
                           side.y * styleLookAhead[0] + styleLookAhead[1] * worldUp.y + forward.y * styleLookAhead[2],
                           side.z * styleLookAhead[0] + styleLookAhead[1] * worldUp.z + forward.z * styleLookAhead[2],
                           0.0f};
    }

    const float* soft = (style == kOrbit_Sprint ? g_cameraOrbitModeSprintYLimitSoft
                                                : g_cameraOrbitModeStandardYLimitSoft).Get();
    const float focusY = position.y + std::clamp(referenceY - position.y, soft[0], soft[1]);

    if (snap) {
        focus = {position.x, focusY, position.z, focus.pad};
        xzOffset[0] = xzOffset[1] = 0.0f;
        xzVelocity[0] = xzVelocity[1] = 0.0f;
        yOffset = yVelocity = 0.0f;
        lookAhead = lookAheadTarget;
        const float* limit = (style == kOrbit_Sprint ? g_cameraOrbitModeSprintGimbalLimit
                                                     : g_cameraOrbitModeStandardGimbalLimit).Get();
        gimbalLimit = {limit[0] * kDegToRad, limit[1] * kDegToRad, limit[2] * kDegToRad, 0.0f};
        pitch = std::clamp(pitch, gimbalLimit.x, gimbalLimit.y);
        angularVelocity[0] = angularVelocity[1] = 0.0f;
        restAngle[0] = restAngle[1] = 0.0f;
        const float* offset = (style == kOrbit_Sprint ? g_cameraOrbitModeSprintGimbalOffset
                                                      : g_cameraOrbitModeStandardGimbalOffset).Get();
        gimbalOffset = {offset[0], offset[1], offset[2], 0.0f};
        radius = style == kOrbit_Sprint ? g_cameraOrbitModeSprintRadius : g_cameraOrbitModeStandardRadius;
        fov = style == kOrbit_Sprint ? g_cameraOrbitModeSprintFOV : g_cameraOrbitModeStandardFOV;
        snap = false;
        returning[0] = returning[1] = false;
    } else {
        // Focus trails the target on springs: x/z around the target, y
        // around the held height, then kept inside the hard height band.
        const bool sprintNow = style == kOrbit_Sprint;
        const OrbitSpring xzSpring = {sprintNow ? float(g_cameraOrbitModeSprintXZSpring) : float(g_cameraOrbitModeStandardXZSpring),
                                      sprintNow ? float(g_cameraOrbitModeSprintXZDamping) : float(g_cameraOrbitModeStandardXZDamping)};
        const float xzStart[2] = {focus.x - position.x, focus.z - position.z};
        OrbitStepSpring2(xzOffset, xzVelocity, xzStart, dt, xzSpring);
        const OrbitSpring ySpring = {g_cameraOrbitYSpring, g_cameraOrbitYDamping};
        OrbitStepSpring1(yOffset, yVelocity, focus.y - focusY, dt, ySpring);
        focus.x = position.x + xzOffset[0];
        focus.y = focusY + yOffset;
        focus.z = position.z + xzOffset[1];
        const float* hardNow = (sprintNow ? g_cameraOrbitModeSprintYLimitHard : g_cameraOrbitModeStandardYLimitHard).Get();
        focus.y = position.y + std::clamp(focus.y - position.y, hardNow[0], hardNow[1]);

        const float* limit = (sprintNow ? g_cameraOrbitModeSprintGimbalLimit : g_cameraOrbitModeStandardGimbalLimit).Get();
        const ape::Vec3 limitTarget = {limit[0] * kDegToRad, limit[1] * kDegToRad, limit[2] * kDegToRad, 0.0f};
        const float* interpLimit = g_cameraOrbitInterpLimit.Get();
        ape::Vec3 eased;
        ApproachWithProfile3(dt, eased, gimbalLimit, limitTarget, {interpLimit[0], interpLimit[1], interpLimit[2]}, nullptr);
        gimbalLimit = {eased.x, eased.y, eased.z, gimbalLimit.pad};

        // Yaw and pitch: stick acceleration, or a spring back to the rest
        // angle, with damping and a top speed.
        float* angles[2] = {&yaw, &pitch};
        const float* retSpring = g_cameraOrbitRotRetSpring.Get();
        const float* rotDamping = g_cameraOrbitRotDamping.Get();
        const float* rotAccel = g_cameraOrbitRotAccel.Get();
        const float* rotVelMax = g_cameraOrbitRotVelMax.Get();
        for (int axis = 0; axis < 2; ++axis) {
            float& angle = *angles[axis];
            float& velocity = angularVelocity[axis];
            // NOTE: the console passes dt as the rate and the damping as the
            // time to ApproachExp (swapped arguments); kept as is.
            if (returning[axis]) {
                float diff = restAngle[axis] - angle;
                if (diff > kPi)
                    diff -= kTwoPi;
                else if (diff < -kPi)
                    diff += kTwoPi;
                velocity += diff * retSpring[axis] * dt;
                velocity = ApproachExp(velocity, 0.0f, dt, rotDamping[axis]);
            } else if (std::fabs(input[axis]) >= joyMin) {
                velocity += input[axis] * (rotAccel[axis] * kDegToRad) * dt;
            } else {
                velocity = ApproachExp(velocity, 0.0f, dt, rotDamping[axis]);
            }
            const float maxSpeed = rotVelMax[axis] * kDegToRad;
            velocity = std::clamp(velocity, -maxSpeed, maxSpeed);
            angle = OrbitWrapTwoPi(angle + velocity * dt);
            if (axis == 1) {
                if (angle > kPi)
                    angle -= kTwoPi;
                const float limited = std::clamp(angle, gimbalLimit.x, gimbalLimit.y);
                if (limited != angle) {
                    velocity = 0.0f;
                    angle = limited;
                }
            }
        }

        // Offset, radius, field of view and look-ahead ease to the style's.
        const float* offset = (sprintNow ? g_cameraOrbitModeSprintGimbalOffset : g_cameraOrbitModeStandardGimbalOffset).Get();
        const ape::Vec3 offsetTarget = {offset[0], offset[1], offset[2], 0.0f};
        const float* interpOffset = g_cameraOrbitInterpOffset.Get();
        ApproachWithProfile3(dt, eased, gimbalOffset, offsetTarget, {interpOffset[0], interpOffset[1], interpOffset[2]}, nullptr);
        gimbalOffset = {eased.x, eased.y, eased.z, gimbalOffset.pad};
        const float* interpRad = g_cameraOrbitInterpRad.Get();
        radius = ApproachWithProfile(radius, sprintNow ? g_cameraOrbitModeSprintRadius : g_cameraOrbitModeStandardRadius, dt,
                                     {interpRad[0], interpRad[1], interpRad[2]}, nullptr);
        const float* interpFov = g_cameraOrbitInterpFOV.Get();
        fov = ApproachWithProfile(fov, sprintNow ? g_cameraOrbitModeSprintFOV : g_cameraOrbitModeStandardFOV, dt,
                                  {interpFov[0], interpFov[1], interpFov[2]}, nullptr);
        const float* interpLookAhead = g_cameraOrbitInterpLookAhd.Get();
        ApproachWithProfile3(dt, eased, lookAhead, lookAheadTarget,
                             {interpLookAhead[0], interpLookAhead[1], interpLookAhead[2]}, nullptr);
        lookAhead = {eased.x, eased.y, eased.z, lookAhead.pad};
    }

    // Camera: `radius` behind along -z, pitched about x, moved by the gimbal
    // offset, turned by yaw about y, around the focus; looking at the focus
    // plus the look-ahead with the world up.
    ape::Vec3 eye = {0.0f, 0.0f, -radius, 0.0f};
    ape::Matrix34 rotation;
    ape::Matrix34RotationX(pitch, rotation);
    ape::Matrix34TransformPointInPlace(eye, rotation);
    eye = {eye.x + gimbalOffset.x, eye.y + gimbalOffset.y, eye.z + gimbalOffset.z, 0.0f};
    ape::Matrix34RotationY(yaw, rotation);
    ape::Matrix34TransformPointInPlace(eye, rotation);
    eye = {focus.x + eye.x, focus.y + eye.y, focus.z + eye.z, 0.0f};

    const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};
    ape::Vec3 forward = {focus.x + lookAhead.x - eye.x, focus.y + lookAhead.y - eye.y, focus.z + lookAhead.z - eye.z, 0.0f};
    ape::Vec3Normalize(forward);
    ape::Vec3 side;
    ape::Vec3Cross(side, up, forward);
    ape::Vec3Normalize(side);
    ape::Vec3 cameraUp;
    ape::Vec3Cross(cameraUp, forward, side);
    view.transform.xAxis = {side.x, side.y, side.z, view.transform.xAxis.pad};
    view.transform.yAxis = {cameraUp.x, cameraUp.y, cameraUp.z, view.transform.yAxis.pad};
    view.transform.zAxis = {forward.x, forward.y, forward.z, view.transform.zAxis.pad};
    view.transform.translation = {eye.x, eye.y, eye.z, view.transform.translation.pad};
    view.fov = fov;
}

// ===========================================================================
// Strafe
// ===========================================================================

void StrafeSettings::LoadDefaults(float cameraHeight)
{
    interp = g_cameraStrafeInterp;
    fovInterp = g_cameraFovInterpInterp;
    fov = g_cameraStrafeFOV;
    const float* adjust = g_cameraStrafePosAdjust.Get();
    posAdjust = { adjust[0], adjust[1], adjust[2], 0.0f };
    gimbalRadius = g_cameraStrafeGimbalRadius;
    angleHome = g_cameraStrafeAngleHome;
    angleMin = g_cameraStrafeAngleMin;
    angleMax = g_cameraStrafeAngleMax;
    height = cameraHeight;
}

// @func 0x00115900 StrafeSettings::BlendToward
void StrafeSettings::BlendToward(float dt, const StrafeSettings& to)
{
    constexpr float kEpsilon = 1e-05f;
    auto approach = [dt](float& value, float goal, float rate) {
        if (std::fabs(value - goal) >= kEpsilon)
            value = ApproachExp(value, goal, rate, dt);
    };
    approach(fov, to.fov, to.fovInterp);
    if (std::fabs(posAdjust.x - to.posAdjust.x) >= kEpsilon || std::fabs(posAdjust.y - to.posAdjust.y) >= kEpsilon ||
        std::fabs(posAdjust.z - to.posAdjust.z) >= kEpsilon) {
        ape::Vec3 eased;
        ApproachExp3(eased, to.interp, dt, posAdjust, to.posAdjust);
        SetXYZ(posAdjust, eased);
    }
    approach(gimbalRadius, to.gimbalRadius, to.interp);
    approach(angleHome, to.angleHome, to.interp);
    approach(angleMin, to.angleMin, to.interp);
    approach(angleMax, to.angleMax, to.interp);
    height = to.height;
}

// @func 0x00115B90 StrafeCameraMode::StrafeCameraMode
StrafeCameraMode::StrafeCameraMode(float height, GameCamera* owner, Entity* subjectEntity, Entity* opponentEntity)
    : CameraMode(owner)
{
    current.LoadDefaults(height);
    target.LoadDefaults(height);
    AssignEntity(subject, subjectEntity);
    AssignEntity(opponent, opponentEntity);
}

// @func 0x00115D2C StrafeCameraMode::~StrafeCameraMode
// @func 0x00115DE0 StrafeCameraMode::~StrafeCameraMode (deleting)
StrafeCameraMode::~StrafeCameraMode()
{
    AssignEntity(opponent, nullptr);
    AssignEntity(subject, nullptr);
}

// @func 0x00115B0C StrafeCameraMode::SetSubject
void StrafeCameraMode::SetSubject(Entity* entity)
{
    AssignEntity(subject, entity);
}

// @func 0x00115EB0 StrafeCameraMode::Tick
bool StrafeCameraMode::Tick(float dt, CameraViewState& view)
{
    current.BlendToward(dt, target);
    Update(dt, view);
    UpdateStage2(dt, view);
    UpdateStage3(dt, view);
    return true;
}

// @func 0x00115FB0 StrafeCameraMode::Update
// Looks from the subject towards the opponent across the ground: an upright
// frame at the subject (at the mode's height), tilted down by angleHome,
// placed at the subject's focus point plus the position adjustment and
// pulled back by the gimbal radius.
void StrafeCameraMode::Update(float /*dt*/, CameraViewState& view)
{
    const bool bothAlive = subject && subject->IsAlive() && opponent && opponent->IsAlive();
    if (!bothAlive) {
        // Without both entities alive the stored transform is shown.
        SetXYZ(view.transform.xAxis, transform.xAxis);
        SetXYZ(view.transform.yAxis, transform.yAxis);
        SetXYZ(view.transform.zAxis, transform.zAxis);
        SetXYZ(view.transform.translation, transform.translation);
        return;
    }
    const ape::Vec3& from = subject->Position();
    const ape::Vec3& to = opponent->Position();
    // Level direction to the opponent; the current view direction (or +z)
    // when they stand on top of each other.
    ape::Vec3 forward = {to.x - from.x, 0.0f, to.z - from.z, 0.0f};
    auto tiny = [](const ape::Vec3& v) { return std::fabs(v.x * v.x + v.z * v.z + v.y * v.y) < 1e-05f; };
    if (tiny(forward))
        forward = {view.transform.zAxis.x, 0.0f, view.transform.zAxis.z, 0.0f};
    if (tiny(forward))
        forward = {0.0f, 0.0f, 1.0f, 0.0f};
    const float inv = 1.0f / std::sqrt(forward.y * forward.y + forward.x * forward.x + forward.z * forward.z);
    forward = {forward.x * inv, forward.y * inv, forward.z * inv, 0.0f};
    const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};
    const ape::Vec3 side = {up.y * forward.z - up.z * forward.y, up.z * forward.x - up.x * forward.z,
                            up.x * forward.y - up.y * forward.x, 0.0f};
    ape::Matrix34 frame;
    frame.xAxis = side;
    frame.yAxis = up;
    frame.zAxis = forward;
    frame.translation = {from.x, current.height, from.z, 0.0f};

    SetXYZ(view.transform.xAxis, frame.xAxis);
    SetXYZ(view.transform.yAxis, frame.yAxis);
    SetXYZ(view.transform.zAxis, frame.zAxis);
    SetXYZ(view.transform.translation, frame.translation);
    ape::Matrix34 tilt;
    ape::Matrix34RotationX(current.angleHome * 0.01745329238474369f, tilt);
    ape::Matrix34PreMultiply(view.transform, tilt);

    const ape::Vec3 focus = subject->GetLocatorPosition(&frame);
    const ape::Vec3& adjust = current.posAdjust;
    const ape::Vec3 offset = {adjust.x * side.x + adjust.y * up.x + adjust.z * forward.x,
                              adjust.x * side.y + adjust.y * up.y + adjust.z * forward.y,
                              adjust.x * side.z + adjust.y * up.z + adjust.z * forward.z, 0.0f};
    const ape::Vec3& back = view.transform.zAxis;
    const float radius = current.gimbalRadius;
    view.transform.translation.x = focus.x + offset.x - back.x * radius;
    view.transform.translation.y = focus.y + offset.y - back.y * radius;
    view.transform.translation.z = focus.z + offset.z - back.z * radius;
    view.fov = current.fov;
}

} // namespace camera
} // namespace sly
