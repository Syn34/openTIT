// openTIT - Polled trigger volumes and the two audio triggers built on them:
// ambient sound emitters and sound zones (reverb / mix state regions).
//
// A polled trigger (vtable 0x00B197D8) does not wait for physics reports: for
// sphere and box volumes it tests the audio listener position against the
// volume every frame and reports a single, entity-less enter/leave. Other
// volume shapes fall back to the normal trigger behaviour.
#pragma once

#include "ape/core/ApeString.h"
#include "sly/objects/Trigger.h"

#include <cstdint>

namespace sly { namespace audio { struct SoundName; class AudioBus; } }

namespace sly {
namespace objects {

class PolledTrigger : public TriggerBase {
public:
    explicit PolledTrigger(const TriggerInstanceDesc& desc);

    bool Update(float dt) override;
    void OnEnter(Entity* entity) override;
    void OnExit(Entity* entity) override;
    void SetEnabled(bool enabled) override;
    // Slot 78: rebuilds the phantom shape from the cached bounds (empty here).
    virtual void RebuildVolume();
    // Shared by the sound triggers' rebuilds: an AABB phantom spans the
    // inner box at the trigger's position; otherwise a shape phantom takes a
    // sphere of the inner radius or a box of the inner box's half size
    // (placed at `boxPosition`).
    void RebuildPhantomShape(float innerRadius, const ape::Vec3& innerMin, const ape::Vec3& innerMax,
                             const ape::Vec3& boxPosition);
    // Slot 79: whether a point is inside the volume.
    virtual bool IsInside(const ape::Vec3& point) const;
    // Reads the volume shape into the polling data (0x0020FFC0).
    void SetupShape();

    bool IsPolled() const { return m_shapeKind == kVolumeShape_Box || m_shapeKind == kVolumeShape_Sphere; }
    // Squared radius of a sphere volume (the audio code uses it to pick the
    // smallest volume around a sound).
    float RadiusSq() const { return m_radiusSq; }

protected:
    // One polling step shared by the audio triggers.
    void PollListener();

    int32_t m_shapeKind = kVolumeShape_None;   // 0x1AC
    float m_radiusSq = 0.0f;                   // 0x1B0
    ape::Vec3 m_boxMin{};                      // 0x1C0
    ape::Vec3 m_boxMax{};                      // 0x1D0
    bool m_inside = false;                     // 0x1E0
};

// ---------------------------------------------------------------------------
// Ambient sound
// ---------------------------------------------------------------------------
constexpr uint32_t kAttr_Sound = ape::NameHash("Sound");
constexpr uint32_t kAttr_Bank  = ape::NameHash("Bank");

class AmbientSoundTriggerDef : public TriggerDef {
public:
    AmbientSoundTriggerDef(const TriggerDefDesc& desc, uint32_t bankHash, uint32_t soundHash);
    ~AmbientSoundTriggerDef() override;
    Entity* Spawn(EntityPlacement* placement) override;
    // Re-resolves the sound reference if the banks were (re)loaded.
    void ResolveSound();

    uint32_t bank = 0;                    // 0xB0
    uint32_t sound = 0;                   // 0xB4
    audio::SoundName* soundName = nullptr;// 0xB8
};

class AmbientSoundTrigger : public PolledTrigger {
public:
    explicit AmbientSoundTrigger(const TriggerInstanceDesc& desc);
    // The destructor runs the class's own volume rebuild once more (called
    // directly on the console).
    ~AmbientSoundTrigger() override;
    void RebuildVolume() override;
    void OnSpawn() override;
    bool Update(float dt) override;
    void OnEnter(Entity* entity) override;
    void OnExit(Entity* entity) override;
    // PC: the sound stops when the player is exchanged inside (no exit then).
    void RemoveOccupant(Entity* entity) override;
    bool IsDebugDisplayed() const override;
    // Slot 80: falloff fraction of the sound (0 inside the inner volume, 1 at
    // the edge of the falloff); the audio code uses it instead of the
    // sound's distance model. Computed by the last parameter update.
    virtual float AttenuationAt(const ape::Vec3& point) const;
    // Level set-up (0x00211E40): the volume grows by the sound's falloff
    // and the inner/falloff shape is recorded (see the members below).
    void SetUpShape();
    // Level set-up (0x00211780): a sound restricted to its zone plays in the
    // smallest sound zone whose volume holds the trigger's position.
    void FindSoundVolume();

private:
    AmbientSoundTriggerDef* SoundDef() const { return static_cast<AmbientSoundTriggerDef*>(def); }
    // Emitter position, volume and spread angle (degrees, 360 = all around)
    // for the listener at `position` (overwritten with the emitter position)
    // (0x00210D80). Records the falloff fraction in m_falloff.
    void ComputeSoundParams(ape::Vec3& position, float& volume, float& spread);

    uint32_t m_voice = 0;                 // 0x1E4
    // Volume shape of the sound, filled by SetUpShape.
    float m_innerRadius = 0.0f;           // 0x1E8 sphere: full volume inside
    float m_outerRadius = 0.0f;           // 0x1EC sphere: silent beyond
    ape::Vec3 m_innerMin{3.4028235e38f, 3.4028235e38f, 3.4028235e38f, 0.0f};               // 0x1F0 box: full volume inside (local space)
    ape::Vec3 m_innerMax{-3.4028235e38f, -3.4028235e38f, -3.4028235e38f, 0.0f};               // 0x200
    ape::Vec3 m_falloffMax{};             // 0x230 box: falloff distance past m_innerMax (positive)
    ape::Vec3 m_falloffMin{};             // 0x240 box: falloff distance past m_innerMin (negative)
    ape::Vec3 m_falloffBoxMin{3.4028235e38f, 3.4028235e38f, 3.4028235e38f, 0.0f};          // 0x210 box: inner box grown by the falloff
    ape::Vec3 m_falloffBoxMax{-3.4028235e38f, -3.4028235e38f, -3.4028235e38f, 0.0f};          // 0x220
    // 0x250 where a box phantom is put by RebuildVolume (SetUpShape).
    ape::Vec3 m_boxPosition{};
    float m_falloff = 0.0f;               // 0x260 0 inside, 1 at the edge of the falloff
    // Sound zone the sound plays in (FindSoundVolume).
    audio::AudioBus* m_soundVolume = nullptr; // 0x264
};

EntityDef* CreateAmbientSoundTriggerDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                        const EntityDefDesc& loader, const EntityDef* parent);

// ---------------------------------------------------------------------------
// Sound zone
// ---------------------------------------------------------------------------
constexpr uint32_t kAttr_SoundZone = ape::NameHash("SoundZone");
constexpr uint32_t kAttr_MixState  = ape::NameHash("MixState");
// NOTE: name not recovered; the fade time used when the mix state is pushed/popped.
constexpr uint32_t kAttr_MixFade   = 0x48AD591B;

class SoundZoneTriggerDef : public TriggerDef {
public:
    SoundZoneTriggerDef(const TriggerDefDesc& desc, uint32_t zoneHash, uint32_t mixHash, float fade);
    Entity* Spawn(EntityPlacement* placement) override;
    // The member-wise destruction is TriggerDef::~TriggerDef (its copies are
    // tagged there); the deleting variant returns the block to the bucket
    // allocator.
    // @func 0x0075AECC SoundZoneTriggerDef::~SoundZoneTriggerDef (deleting)
    ~SoundZoneTriggerDef() override = default;

    uint32_t zoneName = 0;                // 0xB0
    SoundZone* zone = nullptr;            // 0xB4
    uint32_t mixStateName = 0;            // 0xB8
    MixState* mixState = nullptr;         // 0xBC
    float mixFade = 0.0f;                 // 0xC0
};

class SoundZoneTrigger : public PolledTrigger {
public:
    explicit SoundZoneTrigger(const TriggerInstanceDesc& desc);
    // Like AmbientSoundTrigger's destructor.
    ~SoundZoneTrigger() override;
    void RebuildVolume() override;
    void OnSpawn() override;
    bool Update(float dt) override;
    void OnEnter(Entity* entity) override;
    void OnExit(Entity* entity) override;
    // PC: gives the mix state back when the player is exchanged inside.
    void RemoveOccupant(Entity* entity) override;
    bool IsDebugDisplayed() const override;
    bool IsInside(const ape::Vec3& point) const override;
    // Current zone weight (0..1); sounds inside the volume are scaled by it.
    float Weight() const { return m_weight; }
    // How far outside the volume a point is for the audio occlusion: 0 or 1
    // for hard-edged volumes, 1 - fade weight for fading boxes and spheres.
    float Exclusion(const ape::Vec3& point) const;
    // Level set-up (0x00214640): the volume grows by the zone's fade
    // distance and the fade shape is recorded.
    void SetUpShape();

private:
    // The exit's effect on the zone and the mix, without leaving the list.
    void DropZone();
    SoundZoneTriggerDef* ZoneDef() const { return static_cast<SoundZoneTriggerDef*>(def); }
    // Puts this trigger at the head of the zone's active list / takes it out.
    void LinkActive();
    void UnlinkActive();
    // Zone weight for the listener at `listener` inside a fading volume
    // (0x00213870).
    float ComputeFadeWeight(const ape::Vec3& listener) const;

    float m_weight = 0.0f;                // 0x1E4
    // Fade shape, filled by SetUpShape.
    float m_innerRadius = 0.0f;           // 0x1E8 sphere: full weight inside
    float m_outerRadius = 0.0f;           // 0x1EC sphere: zero weight beyond
    ape::Vec3 m_innerMin{3.4028235e38f, 3.4028235e38f, 3.4028235e38f, 0.0f};               // 0x1F0 box: full weight inside (local space)
    ape::Vec3 m_innerMax{-3.4028235e38f, -3.4028235e38f, -3.4028235e38f, 0.0f};               // 0x200
    ape::Vec3 m_falloffMax{};             // 0x230 box: fade distance past m_innerMax (positive)
    ape::Vec3 m_falloffMin{};             // 0x240 box: fade distance past m_innerMin (negative)
    ape::Vec3 m_falloffBoxMin{3.4028235e38f, 3.4028235e38f, 3.4028235e38f, 0.0f};          // 0x210 box: inner box grown by the fade distance
    ape::Vec3 m_falloffBoxMax{-3.4028235e38f, -3.4028235e38f, -3.4028235e38f, 0.0f};          // 0x220
    // 0x250 where a box phantom is put by RebuildVolume (SetUpShape).
    ape::Vec3 m_boxPosition{};
    bool m_fades = false;                 // 0x264: the zone fades in over a distance
    bool m_linked = false;                // 0x265
    SoundZoneTrigger* m_next = nullptr;   // 0x268
    SoundZoneTrigger* m_prev = nullptr;   // 0x26C
};

EntityDef* CreateSoundZoneTriggerDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                     const EntityDefDesc& loader, const EntityDef* parent);

// "Audio.Optimization.DisableAllSoundTriggerLogic" (0x010B09E4): sound
// triggers are not spawned.
bool IsAudioDisabled();

} // namespace objects
} // namespace sly
