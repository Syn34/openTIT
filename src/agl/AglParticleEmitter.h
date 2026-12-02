// openTIT - Agl particle emitters: the live particles of one emitter
// instance, driven by its AglEmitProperties.
//
// Three console classes form the emitter:
//   AglEmitter          (vtable 0x00B232D8) emission clock, bursts, the
//                       emitter's own motion; abstract.
//   AglTEmitter         (vtable 0x00B23308) adds the ring buffer of
//                       particles, spawning and retiring them. Its code lies
//                       with the template instantiations (0x0079D280,
//                       0x007A08A4..), so it is most likely a class template
//                       over the particle type.
//   AglParticleEmitter  (vtable 0x00B23338) the concrete emitter the world's
//                       emitter instances create: update culling, collision,
//                       drawing.
//
// A particle is not simulated step by step: it keeps its start position,
// start velocity and emission time, and its current state is evaluated from
// its age (velocity, constant force, path spline). Only collision rewrites
// the start values so that the trajectory continues reflected.
#pragma once

#include "agl/AglParticleProps.h"
#include "ape/math/ApeMath.h"

#include <cstdint>

namespace agl {

struct AglLight;

// Bits of AglEmitProperties::flags2A used by the emitters.
// NOTE: names from their use in the emitter code.
enum AglEmitPropertyFlags : uint8_t {
    kEmitFlag_Continuous   = 0x10,   // emits at emitRate (set by default)
    kEmitFlag_AlwaysUpdate = 0x20,   // updates even when not drawn recently
    kEmitFlag_Prewarm      = 0x40,   // starts with a full set of particles
    // The particles are emitted in world space from the instance's world
    // matrix (record flag 0x04); otherwise they live in object space.
    kEmitFlag_WorldSpace   = 0x80,
};

// Holds a reference on emitter properties (inline helpers on the console:
// assignment 0x0079CB94, destructor 0x0079CA4C).
class AglEmitPropertiesRef {
public:
    AglEmitPropertiesRef() = default;
    ~AglEmitPropertiesRef();
    AglEmitPropertiesRef(const AglEmitPropertiesRef&) = delete;
    AglEmitPropertiesRef& operator=(const AglEmitPropertiesRef&) = delete;

    AglEmitPropertiesRef& operator=(AglEmitProperties* props);
    AglEmitProperties* Get() const { return m_props; }
    AglEmitProperties* operator->() const { return m_props; }
    explicit operator bool() const { return m_props != nullptr; }

private:
    AglEmitProperties* m_props = nullptr;
};

// One particle (0x24 bytes).
struct AglParticle {
    float position[3];          // +0x00 position at emission
    float birthTime;            // +0x0C emitter clock at emission
    float velocity[3];          // +0x10 velocity at emission
    uint8_t lifeRate;           // +0x1C 127 / life scale (life scale = 1 - ttlVariance * random)
    uint8_t sizeScale;          // +0x1D 255 * size scale
    int8_t spinScale;           // +0x1E 127 * rotation rate scale, the sign gives the direction
    uint8_t startAngle;         // +0x1F 127 * initial angle (turns)
    uint32_t seed;              // +0x20 per-particle random seed
};

// Ring buffer of particles (0x18 bytes, pooled in 0x400 element blocks on
// the console at 0x011DE4B4). New particles are written at the head, the
// oldest live particle is at the tail.
struct AglParticleRing {
    AglParticle* begin = nullptr;   // +0x00
    AglParticle* end = nullptr;     // +0x04
    AglParticle* head = nullptr;    // +0x08 next slot to write
    AglParticle* tail = nullptr;    // +0x0C oldest live particle
    uint32_t capacity = 0;          // +0x10
    uint32_t count = 0;             // +0x14

    AglParticle* Next(AglParticle* particle) const
    {
        AglParticle* next = particle + 1;
        return next < end ? next : begin;
    }
    AglParticle* Oldest() const { return count ? tail : nullptr; }
    bool IsFull() const { return count == capacity; }
    // Claims the slot at the head (null when full).
    AglParticle* Push();
    void PopOldest();
};

// Per-draw description of an emitter handed to the particle builders (0x90
// bytes, allocated from the frame scratch stack on the console).
struct AglParticleDrawPacket {
    ape::Matrix34 matrix;                       // +0x00 object matrix (w not written)
    float aspect[2];                            // +0x40 props aspect
    float materialParams[2];                    // +0x48 props materialParams
    float invTtl;                               // +0x50
    float particleNearCull;                     // +0x54
    float particleFarCull;                      // +0x58
    const AglColorProperty* color;              // +0x5C
    const AglForceProperty* force;              // +0x60
    const AglSizeProperty* size;                // +0x64
    const AglTexAnimProperty* texAnim;          // +0x68
    const AglRotationProperty* rotation;        // +0x6C
    void* job;                                  // +0x70 SPU job record (0x0050809C)
    uint8_t tint[4];                            // +0x74 RGBA
    uint32_t field_78;                          // +0x78 caller value, meaning unknown
    uint32_t drawnCount;                        // +0x7C particles built (filled by the builder)
    uint8_t alignment;                          // +0x80 props alignment (selects the builder)
    bool emitsMeshes;                           // +0x81
};

class AglEmitter {
public:
    explicit AglEmitter(AglEmitProperties* props);
    virtual ~AglEmitter();
    AglEmitter(const AglEmitter&) = delete;
    AglEmitter& operator=(const AglEmitter&) = delete;

    // Slot 2: advances the emission clock by dt seconds (scaled by
    // timeScale), runs the burst cycle, accumulates the number of particles
    // to emit and tracks the motion of the transform.
    virtual void Update(float dt);
    // Slot 3. NOTE: the draw path (0x00507B18) is not ported; the arguments
    // are the object matrix, its lights and two values passed through.
    virtual bool Draw(const ape::Matrix34* matrix, const AglLight* light, uint32_t arg, void* target) = 0;
    // Slot 4: SPU job record for the particle builders (0x0050809C on the
    // concrete class); none by default.
    virtual bool BuildDrawJob(const ape::Matrix34* matrix, const AglLight* light, uint32_t arg, void* job);
    // Slot 5: a new emitter of the same kind on the same properties.
    virtual AglEmitter* Clone() const = 0;
    // Slot 6: destroys the emitter.
    virtual void Destroy() = 0;
    // Slots 7 and 8: number of live particles (two identical getters on
    // the console). NOTE: the second one's purpose is unknown.
    virtual int GetParticleCount() const = 0;
    virtual int GetLiveParticleCount() const = 0;

    // Replaces the properties.
    void SetProperties(AglEmitProperties* props);
    // Records that the emitter was drawn this frame (update culling).
    void MarkDrawn();

    AglEmitProperties* GetProperties() const { return m_props.Get(); }
    uint8_t GetFlags() const { return m_flags; }
    // Clears kFlag_UpdateIfDrawn: the emitter runs whether drawn or not.
    void SetAlwaysUpdate() { m_flags &= ~kFlag_UpdateIfDrawn; }
    // World transform the particles are emitted from; null when the particles
    // live in the space of the object matrix passed to Draw.
    void SetTransform(const ape::Matrix34* transform) { m_transform = transform; }
    // Follows 'transform' from its current position on (no velocity jump).
    void AttachTransform(const ape::Matrix34* transform)
    {
        m_transform = transform;
        if (transform) {
            m_prevPosition[0] = transform->translation.x;
            m_prevPosition[1] = transform->translation.y;
            m_prevPosition[2] = transform->translation.z;
        }
    }

    // Bits of m_flags.
    enum Flags : uint8_t {
        kFlag_AdditiveBlend  = 0x02,   // the sprite material uses blend mode 3
        kFlag_BurstMask      = 0x18,   // BurstState << 3
        kFlag_BurstStarted   = 0x20,   // a burst began during the last update
        kFlag_FirstUpdate    = 0x40,   // cleared by the first Update
        kFlag_UpdateIfDrawn  = 0x80,   // skip updates while not drawn
    };
    enum BurstState : uint8_t {
        kBurst_None = 0,      // continuous emission
        kBurst_Active = 1,
        kBurst_Waiting = 2,
    };

protected:
    BurstState GetBurstState() const { return BurstState((m_flags & kFlag_BurstMask) >> 3); }
    void SetBurstState(BurstState state)
    {
        m_flags = uint8_t((m_flags & ~kFlag_BurstMask) | (state << 3));
    }
    void UpdateBlendFlag();

    AglEmitPropertiesRef m_props;                // +0x04
    float m_time = 0.0f;                         // +0x08 emission clock
    float m_timeScale = 1.0f;                    // +0x0C
    float m_emitAccum = 0.0f;                    // +0x10 particles owed
    float m_burstTimer = 0.0f;                   // +0x14 time left in the burst state
    const ape::Matrix34* m_transform = nullptr;  // +0x18
    uint32_t m_lastDrawnFrame = 0;               // +0x1C
    float m_prevPosition[3] = {};                // +0x20 transform translation at the last update
    float m_velocity[3] = {};                    // +0x30 transform velocity
    uint8_t m_flags = 0;                         // +0x40
    // +0x44: copied by Clone and read by the draw path as {data, count16}.
    // NOTE: purpose unknown.
    void* field_44 = nullptr;
};

class AglTEmitter : public AglEmitter {
public:
    explicit AglTEmitter(AglEmitProperties* props);
    ~AglTEmitter() override;

    void Update(float dt) override;
    int GetParticleCount() const override;
    int GetLiveParticleCount() const override;

protected:
    // Emits one particle 'timeOffset' seconds into the last step (it is
    // moved back along the transform's motion); null when the ring is full.
    AglParticle* Spawn(float timeOffset);
    // Fills the ring with particles spread over one lifetime.
    void Prewarm();
    // Drops the particles older than the lifetime.
    void RetireExpired();
    // Emits the accumulated whole particles, spread over the step.
    void EmitAccumulated(float dt);

    AglParticleRing* m_ring = nullptr;           // +0x48
};

class AglParticleEmitter final : public AglTEmitter {
public:
    explicit AglParticleEmitter(AglEmitProperties* props) : AglTEmitter(props) {}
    ~AglParticleEmitter() override;

    void Update(float dt) override;
    bool Draw(const ape::Matrix34* matrix, const AglLight* light, uint32_t arg, void* target) override;
    AglEmitter* Clone() const override;
    void Destroy() override;

    // Fills a draw packet: object matrix, the property objects the builders
    // evaluate, the tint (distance fade and lighting when the particles
    // live in object space). Also runs the collision planes. False when
    // there is nothing to draw.
    bool BuildDrawPacket(AglParticleDrawPacket& packet, const ape::Matrix34& matrix,
                         const AglLight* light, uint32_t arg);

    // Vertex constants 0-3: the particles' object matrix (identity when they
    // are emitted in world space) times the view projection of the view
    // being drawn.
    void UploadObjectViewProjection(const ape::Matrix34& matrix) const;
    // Asked before a sprite builder runs. NOTE: always true on the console
    // (vertex space is presumably checked by the builders).
    bool CanBuildParticles(int count) const;

private:
    // Position of a particle at 'age' seconds (path spline, or velocity and
    // the delayed constant force).
    void EvaluatePosition(const AglParticle& particle, float age, float invTtl, float out[3]) const;
    // Reflects a particle off a collision plane at its current position.
    void Bounce(AglParticle& particle, const float position[3], float bounce, const float plane[4]) const;
    // Tests every live particle against the collision planes.
    void Collide();
};

// Emitters queued for drawing in the current frame: a pool of draw entries
// (0x010E0630, count 0x010ECE30) and three lists of (sort key, entry) pairs
// (count at +0x1400 of each). The sort key is negated so that sorting the
// lists ascending draws far emitters first.
struct AglEmitterDrawEntry {
    ape::Matrix34 matrix;                // +0x00 object matrix of the instance
    AglEmitter* emitter;                 // +0x40
    const AglLight* light;               // +0x44
    uint32_t field_48;                   // +0x48 0 when queued (set by the frame pass)
    int32_t sortKey;                     // +0x4C negated distance key
};
struct AglEmitterDrawRef {
    int32_t sortKey;
    AglEmitterDrawEntry* entry;
};
enum AglEmitterDrawListId {
    kEmitterList_Additive = 0,   // 0x010ECE34: sprites with additive blending
    kEmitterList_Blended = 1,    // 0x010EE238: other sprites
    kEmitterList_Meshes = 2,     // 0x010EF63C: mesh particles
    kEmitterListCount
};
struct AglEmitterDrawQueue {
    static constexpr uint32_t kMaxEntries = 640;
    AglEmitterDrawEntry entries[kMaxEntries];
    uint32_t entryCount = 0;
    AglEmitterDrawRef lists[kEmitterListCount][kMaxEntries];
    uint32_t listCount[kEmitterListCount] = {};
};
AglEmitterDrawQueue& GetEmitterDrawQueue();
// Queues an emitter for drawing with the instance's matrix and lights;
// 'sortKey' grows with the distance to the camera.
void QueueEmitterDraw(AglEmitter* emitter, const ape::Matrix34& matrix, const AglLight* light, int sortKey);
// Level switch that sends every sprite emitter to the additive list
// (0x010F0A41, set with the level's AI switches).
void SetSingleSpriteEmitterList(bool single);

// Multiplies an RGBA tint by the light reaching 'position' (ambient plus
// the local lights, point lights attenuated by distance), each channel
// clamped to [0, 1].
void ApplyLightTint(uint8_t tint[4], const ape::Matrix34& matrix, const AglLight& light);

} // namespace agl
