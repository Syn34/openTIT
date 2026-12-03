// openTIT - Effect manager (console pointer 0x00F64C38): running effects
// (object shakes, trails, delayed effects) in a handle list and the active
// camera shakes. Only the list walkers and the shake queue are ported
// (0x002EF36C-0x002F2294); the effect classes are not.
#pragma once

#include "ape/container/ApeTHandleList.h"
#include "ape/memory/ApeTArray.h"
#include "ape/xml/ApeXml.h"
#include "sly/gameplay/GameplayWorld.h"

#include <cstdint>
#include <vector>

namespace ape { namespace world { class ApeObj; } }
namespace agl { class AglOcclusionQuery; }
namespace sly { namespace entity { class Entity; } }

namespace sly {
namespace game {

// A running effect (base vtable 0x00B1D4D8). The effect classes themselves
// live in the effects module (vtables 0x00B1D500..) and are not ported.
class FxEffect {
public:
    // @func 0x00767A38 FxEffect::~FxEffect
    // @func 0x00767A48 FxEffect::~FxEffect (deleting)
    virtual ~FxEffect() = default;
    // Slot 2 (+0x08): per-frame step with the frame time (the delayed
    // copies record their history, object shakes queue their tick).
    // @func 0x00767A8C FxEffect::Slot2
    virtual void Slot2(float dt) { (void)dt; }
    // @func 0x00767A90 FxEffect::Update
    virtual void Update() {}                                // slot 3 (+0x0C)
    // Slot 4 (+0x10): the effect has ended (the manager drops it).
    // @func 0x00767A94 FxEffect::IsFinished
    virtual bool IsFinished() const { return finished; }
    // Slot 5 (+0x14): ends the effect.
    // @func 0x00767A9C FxEffect::Stop
    virtual void Stop() { finished = true; }
    // Ends the effect when it is attached to `object`.
    // @func 0x00767AA8 FxEffect::KillIfAttachedTo
    virtual void KillIfAttachedTo(ape::world::ApeObj* object) { (void)object; }   // slot 6 (+0x18)
    // Slot 7 (+0x1C): attached effects take `value` (+0x04) when attached to
    // `object`. The value is the owner's time scale (FxManager::SetTimeScaleOn).
    // @func 0x00767AAC FxEffect::SetValueIfAttachedTo
    virtual void SetValueIfAttachedTo(ape::world::ApeObj* object, float value) { (void)object; (void)value; }

    float value = 0.0f;       // +0x04
    bool finished = false;    // +0x08
};

// One queued camera shake (0x60 bytes). Its values: [0] elapsed time,
// [1] duration, [2] magnitude, [3] start magnitude (FxShakeFalloff
// "ToStart"), [4] fall-off curve (an FxShakeFalloff hash), [5] time the
// fall-off starts, [6..8] pitch / yaw / roll amplitudes in degrees,
// [9..11] their frequencies in Hz, [12] range around `position` (0: felt
// everywhere); `radius` is the inner radius felt at full strength.
using CameraShake = gameplay::CameraShakeParams;

struct FxEffectDesc;

// A record of the effects module with an occlusion query (0x01068818,
// array of pointers; 0x64+ bytes). NOTE: the code that creates them is not
// identified; only their release is ported.
struct FxOcclusionRecord {
    class agl::AglOcclusionQuery* query = nullptr;   // +0x00
    ape::ApeTArray<uint32_t> items;                    // +0x60 NOTE: element type unknown
};
std::vector<FxOcclusionRecord*>& FxOcclusionRecords();
// Queues every record's query for release at the end of the frame and frees
// the records (0x002EE200, level load and manager teardown).
void ReleaseFxOcclusionRecords();

class FxManager {
public:
    static constexpr int kMaxShakes = 0x10;

    // Room for 0x80 effects and 16 camera shakes; becomes the manager
    // GetFxManager returns and adds the (empty) "Effects1" draw callback.
    FxManager();
    ~FxManager();
    // Drops the queued camera shakes (0x002EE458).
    void ClearShakes();

    // Creates the effect a description asks for and keeps it in the effect
    // list; `handle` receives its handle (0x002F0E0C). Null, with the handle
    // untouched, when the list is full or the kind is unknown.
    FxEffect* Play(const FxEffectDesc& desc, uint32_t* handle);
    // Gives every effect attached to `object` a new time scale
    // (FxEffect::value; 0x002EF7B8, from the entity time scale setter).
    void SetTimeScaleOn(ape::world::ApeObj* object, float timeScale);
    // Deletes every effect and drops the queued camera shakes (0x002EF13C,
    // level unload).
    void DeleteAll();

    // Updates every effect unless effects are paused (0x002EF36C).
    void UpdateEffects();
    // Ends the effects attached to `object` (0x002EF4E0) / to an entity's
    // world object (0x002EF648).
    void KillEffectsOn(ape::world::ApeObj* object);
    void KillEntityEffects(entity::Entity* entity);
    // Stops the effect of a handle if it is still alive (0x002F20A4).
    void StopEffect(uint32_t handle);
    // Queues a camera shake (at most 16) (0x002F2140).
    void AddCameraShake(const CameraShake& shake);

    // Per-frame update (0x002EED60), skipped while effects are paused:
    // finished effects are deleted, the others step with the frame time
    // scaled by their own time scale; then the camera shakes run and the
    // camera roll (cameraRoll degrees about the view axis) is applied to
    // the main view.
    void Update(float dt);
    // Shakes the main view with the strongest queued shake (pitch, yaw and
    // roll oscillations), then advances every shake and drops the finished
    // ones (0x002EE7D0).
    void UpdateCameraShakes(float dt);
    // The strongest queued shake: its index and intensity (both 0 without
    // shakes) (0x002EE488).
    void StrongestShake(uint32_t& index, float& intensity) const;

    ape::ApeTHandleList<FxEffect*> effects;     // +0x00
    ape::ApeTArray<CameraShake> shakes;         // +0x24
    float cameraRoll = 0.0f;                    // +0x38 degrees. NOTE: nothing ported sets it
};

FxManager* GetFxManager();

// Starts the slow-time trails of `object`: one trail effect for each bone of
// its skeleton whose name is in the trail bone table (0x00AD9700), each
// bone once (0x002F429C).
// The trails are white-listed bones' ribbons with no texture, blend mode 2.
void PlaySlowTimeTrails(ape::world::ApeObj* object, float length, float lifetime, float alphaSpeed, float timeScale,
                        const ape::xml::Color8& color);
// 0x01068890: effects do not update (debug pause).
extern bool g_fxPaused;

} // namespace game
} // namespace sly
