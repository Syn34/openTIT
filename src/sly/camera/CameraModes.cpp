// openTIT - The simpler camera modes (see CameraModes.h).
#include "sly/camera/CameraModes.h"
#include "sly/camera/FollowCameraMode.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/math/ApeMatrixOps.h"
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
#include "crt/libc/Libc.h"
#include "sly/camera/CameraHooks.h"
#include "sly/components/TargetingComponent.h"
#include "sly/game/GameMath.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/SlyGame.h"
#include "sly/tuning/CameraTuning.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/components/ComponentTuning.h"
#include "sly/components/Binocucom.h"

#include <cmath>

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
    if (probeShape) {
        HavokRemoveReference(probeShape);
        probeShape = nullptr;
    }
    if (phantomA)
        DestroyPhantom(phantomA);
    if (probeBodyB)
        DestroyHavokEntity(probeBodyB);
    if (probeBodyA)
        DestroyHavokEntity(probeBodyA);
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
    if (probeShape) {
        HavokRemoveReference(probeShape);
        probeShape = nullptr;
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
    field_A4 = 0.0f;
    return true;
}

// @func 0x0010660C DefaultCameraMode::GetDebugText
const char* DefaultCameraMode::GetDebugText()
{
    return ape::TempFormat("Target: %s\nSec Tgt: %s\nGimbal Radius: %5.2f", target ? EntityName(target) : "<none>",
                           secondaryTarget ? EntityName(secondaryTarget) : "<none>", current.gimbalRadius);
}

// TODO(0x00106B80 DefaultCameraMode::OnStep)
void DefaultCameraMode::OnStep(const void* /*info*/) {}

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

// TODO(0x00107890 ShoulderCameraMode::Update)
void ShoulderCameraMode::Update(float /*dt*/, CameraViewState& /*view*/) {}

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
    blocked = false;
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
    trackPoint.x += (wanted.x - trackPoint.x) * 0.1f;
    trackPoint.y += (wanted.y - trackPoint.y) * 0.1f;
    trackPoint.z += (wanted.z - trackPoint.z) * 0.1f;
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
                           targetSpline ? targetSpline->GetName() : "<none>", positionSpline->GetName(), t, panH,
                           panV);
}

// ===========================================================================
// Binocucom
// ===========================================================================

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
    // Unless the player has already left the binocucom stance, it turns to
    // face where the binocucom looked, keeping its up axis.
    if (entity::EntityGetState(player, 0) == 3 && entity::EntityGetState(player, 1) != 1)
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

// @func 0x0010D9A0 BinocucomCameraMode::Deactivate
void BinocucomCameraMode::Deactivate()
{
    camera->fov = savedFov;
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
        targetSettings.LoadTuningDefaults();
        return;
    }
    constexpr float kDegToRad = 0.017453292f;
    VehicleChaseSettings& t = targetSettings;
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

// ===========================================================================
// Havok vehicle
// ===========================================================================

HavokVehicleCameraMode::HavokVehicleCameraMode(GameCamera* owner) : CameraMode(owner)
{
    ConstructVehicleFollowCamera(followCamera);
}

// @func 0x00111840 HavokVehicleCameraMode::~HavokVehicleCameraMode
// @func 0x001118C8 HavokVehicleCameraMode::~HavokVehicleCameraMode (deleting)
HavokVehicleCameraMode::~HavokVehicleCameraMode()
{
    AssignEntity(target, nullptr);
    DestroyVehicleFollowCamera(followCamera);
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

// TODO(0x00114650 OrbitCameraMode::Update)
void OrbitCameraMode::Update(float /*dt*/, CameraViewState& /*view*/) {}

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
