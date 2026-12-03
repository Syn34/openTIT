// openTIT - Effect manager walkers and camera shake queue. See FxManager.h.
#include "sly/game/FxManager.h"

#include "sly/game/FxEffects.h"

#include "agl/AglRenderThread.h"
#include "agl/AglRenderTarget.h"
#include "ape/math/ApeMath.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "sly/game/SlyGame.h"

#include <cmath>
#include <cstring>

#include "platform/Platform.h"
#include "sly/entity/Entity.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"

namespace sly {
namespace game {

bool g_fxPaused = false;
static FxManager* s_fxManager = nullptr;   // 0x00F64C38 (created by the game world, not ported)

FxManager* GetFxManager() { return s_fxManager; }

namespace {

// Draw callback of the "Effects1" bucket: nothing in this build.
// @func 0x002EF4DC FxDrawEffectsCallback
void FxDrawEffectsCallback() {}

// TODO(0x0051A79C): inserts a callback (with three arguments and a
// priority) into the named draw bucket of the renderer.
void AddDrawBucketCallback(const char* bucket, void (*callback)(), int priority)
{
    (void)bucket; (void)callback; (void)priority;
}

} // namespace

std::vector<FxOcclusionRecord*>& FxOcclusionRecords()
{
    static std::vector<FxOcclusionRecord*> records;   // 0x01068818
    return records;
}

// @func 0x002EE200 ReleaseFxOcclusionRecords
void ReleaseFxOcclusionRecords()
{
    for (FxOcclusionRecord*& record : FxOcclusionRecords()) {
        agl::QueueEndOfFrameRelease(record->query);
        delete record;
        record = nullptr;
    }
    FxOcclusionRecords().clear();
}

// @func 0x002EE304 FxManager::FxManager
FxManager::FxManager() : effects(0x80)
{
    shakes.Init(kMaxShakes, nullptr, false);
    s_fxManager = this;
    effects.SetGrowable(false);
    AddDrawBucketCallback("Effects1", &FxDrawEffectsCallback, 0);
}

// @func 0x002EE3C8 FxManager::~FxManager
FxManager::~FxManager()
{
    // NOTE: the console also releases the global array 0x0106882C (contents
    // unknown).
    ReleaseFxOcclusionRecords();
    s_fxManager = nullptr;
}

// @func 0x002EE458 FxManager::ClearShakes
void FxManager::ClearShakes()
{
    shakes.Clear();
}

// @func 0x002EF36C FxManager::UpdateEffects
void FxManager::UpdateEffects()
{
    if (g_fxPaused)
        return;
    for (int32_t i = effects.FirstIndex(); i != effects.kNone; i = effects.NextIndex(i))
        effects.At(i)->Update();
}

// @func 0x002EF4E0 FxManager::KillEffectsOn
void FxManager::KillEffectsOn(ape::world::ApeObj* object)
{
    for (int32_t i = effects.FirstIndex(); i != effects.kNone; i = effects.NextIndex(i))
        effects.At(i)->KillIfAttachedTo(object);
}

// @func 0x002EF648 FxManager::KillEntityEffects
void FxManager::KillEntityEffects(entity::Entity* entity)
{
    if (!entity)
        return;
    ape::world::ApeObj* object = entity->object;
    for (int32_t i = effects.FirstIndex(); i != effects.kNone; i = effects.NextIndex(i))
        effects.At(i)->KillIfAttachedTo(object);
}

// @func 0x002EF7B8 FxManager::SetTimeScaleOn
void FxManager::SetTimeScaleOn(ape::world::ApeObj* object, float timeScale)
{
    for (int32_t i = effects.FirstIndex(); i != effects.kNone; i = effects.NextIndex(i))
        effects.At(i)->SetValueIfAttachedTo(object, timeScale);
}

// @func 0x002EF13C FxManager::DeleteAll
void FxManager::DeleteAll()
{
    for (int32_t i = effects.FirstIndex(); i != effects.kNone; i = effects.NextIndex(i)) {
        delete effects.At(i);
        effects.At(i) = nullptr;
    }
    effects.Clear();
    shakes.Clear();
}

// @func 0x002F0E0C FxManager::Play
FxEffect* FxManager::Play(const FxEffectDesc& desc, uint32_t* handle)
{
    if (effects.Count() >= effects.Capacity())
        return nullptr;
    FxEffect* effect = nullptr;
    switch (desc.kind) {
    case kFx_ObjShake:
        effect = new FxObjShakeEffect(static_cast<const FxObjShakeDesc&>(desc));
        break;
    case kFx_Trail:
        effect = new FxTrailEffect(desc);
        break;
    case kFx_GeoDisplay:
        effect = new FxGeoDisplayEffect(desc);
        break;
    case kFx_MotionTrail:
        effect = new FxMotionTrailEffect(static_cast<const FxMotionTrailDesc&>(desc));
        break;
    case kFx_Delay:
        effect = new FxDelayEffect(static_cast<const FxDelayDesc&>(desc));
        break;
    default:
        return nullptr;
    }
    // The console takes the list node first and stores the new effect in it.
    *handle = effects.PushBack(effect);
    return effect;
}

// @func 0x002F20A4 FxManager::StopEffect
void FxManager::StopEffect(uint32_t handle)
{
    if (FxEffect** effect = effects.Get(handle))
        (*effect)->Stop();
}

// @func 0x002F2140 FxManager::AddCameraShake
void FxManager::AddCameraShake(const CameraShake& shake)
{
    if (shakes.Count() >= kMaxShakes) {
        plat::Log(plat::LogLevel::Warning,
                  "Too many active camera shakes.  Ask a programmer to increase the limit (%u)\n",
                  (unsigned)kMaxShakes);
        return;
    }
    shakes.PushBack(shake);
}

// @func 0x002EE488 FxManager::StrongestShake
void FxManager::StrongestShake(uint32_t& index, float& intensity) const
{
    index = 0;
    intensity = 0.0f;
    for (uint32_t i = 0; i < shakes.Count(); ++i) {
        const CameraShake& shake = shakes[i];
        const float elapsed = shake.values[0];
        const float duration = shake.values[1];
        const float range = shake.values[12];

        // Distance attenuation around the shake's centre, felt by the
        // first player's character.
        float strength = 1.0f;
        entity::Entity* character = g_game->Player(0).character;
        if (range > 0.0f && character) {
            const ape::Vec3 at = character->HasTypeBit(0) ? character->GetAimPoint() : character->transform.translation;
            const float dx = at.x - shake.position.x;
            const float dy = at.y - shake.position.y;
            const float dz = at.z - shake.position.z;
            const float distanceSq = dx * dx + dy * dy + dz * dz;
            if (distanceSq > range * range) {
                strength = 0.0f;
            } else if (shake.radius >= 0.0f && range - shake.radius > 0.0f) {
                const float beyond = std::sqrt(distanceSq) - shake.radius;
                if (beyond > 0.0f)
                    strength -= beyond / (range - shake.radius);
            }
        }

        float value = shake.values[2] * strength;
        const float fadeStart = shake.values[5];
        if (fadeStart < elapsed) {
            uint32_t curve = 0;
            std::memcpy(&curve, &shake.values[4], sizeof(curve));
            const float t = (elapsed - fadeStart) / (duration - fadeStart);
            float fade;
            switch (curve) {
            case kShakeFalloff_Exponential: fade = t * t; break;
            case kShakeFalloff_ToStart:
                value -= shake.values[3];
                fade = 1.0f - t;
                break;
            case kShakeFalloff_Smooth: fade = ape::FastSin(t * 3.14159265f); break;
            case kShakeFalloff_Linear: fade = t; break;
            default: fade = 0.0f; break;
            }
            fade = fade <= 1.0f ? fade : 1.0f;   // NaN gives 1
            fade = fade >= 0.0f ? fade : 0.0f;
            value *= 1.0f - fade;
            if (curve == kShakeFalloff_ToStart)
                value += shake.values[3];
        }
        if (value > intensity) {
            index = i;
            intensity = value;
        }
    }
}

// @func 0x002EE7D0 FxManager::UpdateCameraShakes
void FxManager::UpdateCameraShakes(float dt)
{
    constexpr float kDegToRad = 0.017453292f;
    constexpr float kTwoPi = 6.2831853f;
    if (shakes.Count() != 0 && g_game && g_game->mainView) {
        uint32_t index = 0;
        float intensity = 0.0f;
        StrongestShake(index, intensity);
        const CameraShake& shake = shakes[index];
        const float time = shake.values[0];
        const float pitch = shake.values[6] * kDegToRad * ape::FastSin(shake.values[9] * time * kTwoPi) * intensity;
        const float yaw = shake.values[7] * kDegToRad * ape::FastSin(shake.values[10] * time * kTwoPi) * intensity;
        const float roll = shake.values[8] * kDegToRad * ape::FastSin(shake.values[11] * time * kTwoPi) * intensity;

        // NOTE: the console's axis constants 0x01164B50/60/70 are taken to
        // be +X, +Y and +Z.
        ape::Matrix34 view = g_game->mainView->view;
        ape::Matrix34 rotation{};
        ape::MatrixAxisAngle(pitch, rotation, {1.0f, 0.0f, 0.0f, 0.0f});
        rotation.translation = {0.0f, 0.0f, 0.0f, 0.0f};
        ape::Matrix34PostMultiply(view, rotation);
        ape::MatrixAxisAngle(yaw, rotation, {0.0f, 1.0f, 0.0f, 0.0f});
        rotation.translation = {0.0f, 0.0f, 0.0f, 0.0f};
        ape::Matrix34PostMultiply(view, rotation);
        ape::MatrixAxisAngle(roll, rotation, {0.0f, 0.0f, 1.0f, 0.0f});
        rotation.translation = {0.0f, 0.0f, 0.0f, 0.0f};
        ape::Matrix34PostMultiply(view, rotation);
        g_game->mainView->SetViewMatrix(view);
    }

    // Advance the shakes; a finished one is replaced by the last.
    for (uint32_t i = 0; i < shakes.Count(); ++i) {
        shakes[i].values[0] += dt;
        if (shakes[i].values[0] < shakes[i].values[1])
            continue;
        const uint32_t last = shakes.Count() - 1u;
        if (i != last)
            shakes[i] = shakes[last];
        shakes.PopBack();
        --i;
    }
}

// @func 0x002EED60 FxManager::Update
void FxManager::Update(float dt)
{
    if (g_fxPaused)
        return;
    int32_t i = effects.FirstIndex();
    while (i != effects.kNone) {
        FxEffect*& effect = effects.At(i);
        if (effect->IsFinished()) {
            const uint32_t next = effects.Erase(effects.HandleAt(i));
            if (effect) {
                delete effect;
                effect = nullptr;
            }
            i = (effects.Count() && (next >> 16) != 0xFFFFu) ? int32_t(next >> 16) : effects.kNone;
            continue;
        }
        effect->Slot2(dt * effect->value);
        i = effects.NextIndex(i);
    }

    UpdateCameraShakes(dt);
    if (std::fabs(cameraRoll) > 1e-5f && g_game && g_game->mainView) {
        ape::Matrix34 view = g_game->mainView->view;
        ape::Matrix34 rotation{};
        ape::MatrixAxisAngle(cameraRoll * 0.017453292f, rotation, {0.0f, 0.0f, 1.0f, 0.0f});
        rotation.translation = {0.0f, 0.0f, 0.0f, 0.0f};
        ape::Matrix34PostMultiply(view, rotation);
        g_game->mainView->SetViewMatrix(view);
    }
}

// Bones that get a slow-time trail towards their child, sorted (0x00AD9700).
// NOTE: their names are not recovered.
namespace {
constexpr uint32_t kSlowTimeTrailBones[8] = {
    0x5039FCCCu, 0x5039FCD2u, 0x72CFB36Bu, 0x72CFB371u, 0xD4B8527Eu, 0xD4B85284u, 0xF74E091Du, 0xF74E0923u,
};
} // namespace

// @func 0x002F429C PlaySlowTimeTrails
// Every bone whose parent is in the trail table gets a trail ribbon from the
// parent to itself; each table bone is used once.
void PlaySlowTimeTrails(ape::world::ApeObj* object, float length, float lifetime, float alphaSpeed, float timeScale,
                        const ape::xml::Color8& color)
{
    ape::world::ApeSkeleton* skeleton = object ? object->GetSkeleton() : nullptr;
    if (!skeleton)
        return;
    uint32_t used = 0;
    for (uint32_t i = 0; i < skeleton->numBones; ++i) {
        const int16_t parent = skeleton->bones[i].def->parent;
        if (parent < 0)
            continue;
        const uint32_t parentName = skeleton->bones[parent].def->nameHash;
        for (uint32_t j = 0; j < 8; ++j) {
            if (used & (1u << j))
                continue;
            if (parentName == kSlowTimeTrailBones[j]) {
                FxTrailDesc desc;
                desc.kind = kFx_Trail;
                desc.timeScale = timeScale;
                desc.object = object;
                desc.length = length;
                desc.lifetime = lifetime;
                desc.texture = 0;   // NOTE: the caller passes no texture
                desc.wrap = 1.0f;
                desc.color[0] = color.r;
                desc.color[1] = color.g;
                desc.color[2] = color.b;
                desc.color[3] = color.a;
                desc.blendMode = 2;
                desc.bones[0] = parentName;
                desc.bones[1] = skeleton->bones[i].def->nameHash;
                desc.alphaSpeed = alphaSpeed;
                desc.pointAccelMax = -1.0f;
                desc.fadeTime = 0.05f;
                desc.frameRate = -1.0f;
                desc.objectSpace = false;
                desc.keepWhenHidden = false;
                desc.noDepthTest = false;
                desc.strips = 1;
                uint32_t handle = 0;
                if (FxManager* manager = GetFxManager())
                    manager->Play(desc, &handle);
                used |= 1u << j;
                break;
            }
            if (parentName < kSlowTimeTrailBones[j])
                break;
        }
    }
}

} // namespace game
} // namespace sly
