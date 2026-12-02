// openTIT - The penguin minigames' actor records and shared helpers (see
// PenguinMinigames.h).
#include "sly/gameplay/PenguinMinigames.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeObj.h"
#include "sly/camera/CameraModes.h"
#include "sly/components/AnimComponent.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudPopup.h"

#include <cmath>

namespace sly {
namespace gameplay {

namespace penguin {

entity::Entity* SpawnActor(uint32_t defName, const char* placementName, const ape::Matrix34& at)
{
    entity::EntityDef* def = entity::FindEntityDef(defName);
    if (!def)
        return nullptr;
    entity::EntityPlacement local(placementName, def);
    entity::EntityPlacement* placement = entity::FindEntityPlacement(defName);
    if (placement) {
        placement->sourceObject = nullptr;
        placement->transform = at;
        placement->field_60 = ape::world::kWorldUnitScale;
        placement->def = def;
    } else {
        placement = &local;
    }
    return def->Spawn(placement);
}

void Retire(entity::Entity*& entity)
{
    if (entity)
        entity->flags2 |= entity::kEnt2_NoUpdate;
    entity = nullptr;
}

components::AnimComponent* AnimOf(entity::Entity* entity)
{
    return entity ? static_cast<components::AnimComponent*>(entity->GetCharacterComponent()) : nullptr;
}

void PlayClip(entity::Entity* entity, uint32_t clip)
{
    if (components::AnimComponent* anim = AnimOf(entity))
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, false, 0);
}

void StopLayer(entity::Entity* entity, uint32_t layer)
{
    if (components::AnimComponent* anim = AnimOf(entity))
        anim->StopLayer(layer);
}

bool ClipEnded(entity::Entity* entity)
{
    const components::AnimComponent* anim = AnimOf(entity);
    return anim && anim->IsDone(0, false) && !anim->IsLoopingLayer(0);
}

bool ClipIdle(entity::Entity* entity)
{
    const components::AnimComponent* anim = AnimOf(entity);
    return anim && (anim->IsLoopingLayer(0) || anim->IsDone(0, false));
}

float ReadStick(SlyGame* game, float& x, float& y)
{
    const uint8_t pad = game->Player(0).padIndex;
    const AppPlayer& player = GetAppRuntime().players[pad < kLocalPlayerCount ? pad : 0];
    const float rawX = player.GetAnalog(0);
    const float rawY = player.GetAnalog(1);
    // A square stick gate reaches 1 on both axes at the corners: scale by
    // the larger of |cos| and |sin| of the stick angle to get a circle.
    const float angle = std::atan2(rawY, rawX);
    const float c = std::fabs(ape::FastCos(angle));
    const float s = std::fabs(ape::FastSin(angle));
    const float scale = s < c ? c : s;
    x = rawX * scale;
    y = rawY * scale;
    const float length = std::sqrt(x * x + y * y);
    const float magnitude = length < 1.0f ? length : 1.0f;
    if (magnitude >= 1e-5f) {
        x /= length;
        y /= length;
    }
    return magnitude;
}

ape::world::ApeObj* FindPoint(uint32_t nameHash)
{
    return ape::world::FindObject(nameHash, ape::world::kObjType_PointInstance);
}

void SetScriptTransform(entity::Entity* entity, uint32_t var, uint32_t state)
{
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(entity->GetAnimScript());
    if (!script)
        return;
    if (ape::ApeAnimScriptVar* v = script->FindVar(var)) {
        if (v->GetType() == ape::AnimScriptVarType::Matrix)
            static_cast<ape::ApeAnimScriptMatrixVar*>(v)->SetMatrix(entity->transform);
    }
    script->SetStateAndUpdate(state);
}

void AimCamera(camera::FixedCameraMode* mode, uint32_t cameraName, float fov)
{
    auto* def = static_cast<ape::world::ApeCameraDef*>(ape::world::FindDef(cameraName, ape::world::kObjType_CameraDef));
    ape::Matrix34 view = ape::world::kWorldIdentity;
    if (def) {
        // Camera definitions look down -z; the camera modes along +z.
        const ape::Matrix34& m = def->m_transform;
        view.xAxis = {-m.xAxis.x, -m.xAxis.y, -m.xAxis.z, 0.0f};
        view.yAxis = m.yAxis;
        view.zAxis = {-m.zAxis.x, -m.zAxis.y, -m.zAxis.z, 0.0f};
        view.translation = m.translation;
    }
    mode->transform = view;
    // NOTE: the console reads the definition's fov even without one.
    mode->fov = (fov == -1.0f && def) ? def->m_fov : fov;
}

camera::FixedCameraMode* CreateCamera(entity::GameCamera* owner, uint32_t cameraName, float fov)
{
    auto* mode = new camera::FixedCameraMode(owner);
    AimCamera(mode, cameraName, fov);
    mode->dofEnabled = false;
    mode->dofIterations = 1;
    return mode;
}

void SetPopupVariant(hud::HudObject* popup, int32_t variant)
{
    auto* element = static_cast<hud::HudPopup*>(popup);
    element->variant = uint32_t(variant);
    element->SetScriptState(hud::HudPopup::kStateBase + uint32_t(variant));
}

namespace {
constexpr float kInv65535 = 1.0f / 65535.0f;

uint32_t RotateLeft(uint32_t v, int bits) { return (v << bits) | (v >> (32 - bits)); }

// One step of the game generator and the extra mix of its double step.
uint32_t Step(uint32_t seed) { return (RotateLeft(seed, 4) + RotateLeft(seed, 16)) ^ 0x87654321u; }
uint32_t Mix(uint32_t value) { return (RotateLeft(value, 20) + value) ^ 0x87654321u; }
} // namespace

void RandomPair(float aMin, float aMax, float& a, float bMin, float bMax, float& b)
{
    ape::RandomState& rng = ape::g_gameRandom;
    const int64_t pending = rng.value;
    const uint32_t first = Step(rng.seed);
    const uint32_t second = Mix(first);
    rng.value = second & 0xFFFF;
    rng.seed = RotateLeft(second, 16);
    a = float(pending) * kInv65535 * (aMax - aMin) + aMin;
    b = float(first & 0xFFFF) * kInv65535 * (bMax - bMin) + bMin;
}

void RandomSteps(int steps, uint16_t* out)
{
    ape::RandomState& rng = ape::g_gameRandom;
    out[0] = uint16_t(rng.value);
    uint32_t value = Step(rng.seed);
    for (int i = 1; i < steps; ++i) {
        out[i] = uint16_t(value & 0xFFFF);
        value = Mix(value);
    }
    rng.value = value & 0xFFFF;
    rng.seed = RotateLeft(value, 16);
}

int RandomIndex(int count)
{
    ape::RandomState& rng = ape::g_gameRandom;
    const int index = int(rng.seed % uint32_t(count));
    const uint32_t second = Mix(Step(rng.seed));
    rng.value = second & 0xFFFF;
    rng.seed = RotateLeft(second, 16);
    return index;
}

} // namespace penguin

// Shared by every record (inlined into each destructor on the console).
MinigameActorRecord::~MinigameActorRecord()
{
    if (entity != nullptr && (entity->flags & entity::kEnt_Alive))
        entity->flags2 |= entity::kEnt2_NoUpdate;
    entity = nullptr;
}

// @func 0x003F6848 PenguinBalanceRecord::~PenguinBalanceRecord
// @func 0x003F6888 PenguinBalanceRecord::~PenguinBalanceRecord (deleting)
PenguinBalanceRecord::~PenguinBalanceRecord() = default;

// @func 0x003FF858 PenguinDodgeRecord::~PenguinDodgeRecord
// @func 0x003FF898 PenguinDodgeRecord::~PenguinDodgeRecord (deleting)
PenguinDodgeRecord::~PenguinDodgeRecord() = default;

// @func 0x0040549C PenguinPunchRecord::~PenguinPunchRecord
// @func 0x004054DC PenguinPunchRecord::~PenguinPunchRecord (deleting)
PenguinPunchRecord::~PenguinPunchRecord() = default;

// @func 0x0040ACD4 PenguinSlingshotRecord::~PenguinSlingshotRecord
// @func 0x0040AD14 PenguinSlingshotRecord::~PenguinSlingshotRecord (deleting)
PenguinSlingshotRecord::~PenguinSlingshotRecord() = default;

// @func 0x0041310C PenguinSumoRecord::~PenguinSumoRecord
// @func 0x004131BC PenguinSumoRecord::~PenguinSumoRecord (deleting)
PenguinSumoRecord::~PenguinSumoRecord()
{
    // NOTE: the arrays' storage is released by their own ApeTArray members on
    // the console; their element type is unknown, so they stay opaque here.
    listB = nullptr;
    listA = nullptr;
}

// @func 0x0041A35C WhackPenguinRecord::~WhackPenguinRecord
// @func 0x0041A39C WhackPenguinRecord::~WhackPenguinRecord (deleting)
WhackPenguinRecord::~WhackPenguinRecord() = default;

} // namespace gameplay
} // namespace sly
