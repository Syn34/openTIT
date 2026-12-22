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
#include "ape/math/ApeMatrixOps.h"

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

// A box that hides the particles inside it (0x50 bytes): the half sizes
// and the transform from world space into the box.
struct AglParticleCullBox {
    float halfExtents[4];                       // +0x00 (the fourth value is not used)
    ape::Matrix34 worldToBox;                   // +0x10
};
// The cull boxes of an emitter ({data, count} at emitter +0x44).
struct AglParticleCullVolumes {
    const AglParticleCullBox* boxes = nullptr;
    uint16_t count = 0;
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
    struct AglParticleJob* job;                 // +0x70 job record (BuildDrawJob)
    uint8_t tint[4];                            // +0x74 RGBA
    uint32_t field_78;                          // +0x78 caller value, meaning unknown
    uint32_t drawnCount;                        // +0x7C particles built (filled by the builder)
    uint8_t alignment;                          // +0x80 props alignment (selects the builder)
    bool emitsMeshes;                           // +0x81
};

// One mesh particle built by a job.
struct AglMeshParticle {
    ape::Matrix34 world;
    float color[4];
};

// What the particle job of one emitter built (0x20 bytes on the console, where a mesh
// particle job writes one block of draw commands per mesh). Zero when nothing was built.
struct AglParticleJobOutput {
    static constexpr uint32_t kMaxMeshes = 4;
    // Sprites: the range of the shared quad index buffer.
    uint32_t firstIndex = 0;
    uint32_t indexCount = 0;
    // Mesh particles, grouped by mesh.
    AglMeshParticle* particles[kMaxMeshes] = {};
    uint32_t particleCount[kMaxMeshes] = {};
};

class AglParticleEmitter;
// Job record of one emitter (console: 0x20 bytes for sprites, 0x80 for meshes).
struct AglParticleJob {
    AglParticleEmitter* emitter = nullptr;             // +0x00
    AglParticleJobOutput* output = nullptr;            // +0x08
    const struct AglParticleCullVolumes* cull = nullptr;   // +0x0C the boxes and their count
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
    // Slot 3: draws the live particles for an instance with object matrix
    // 'matrix' and its lights. 'arg' is passed through to the draw packet;
    // 'built' is what the emitter's job built this frame, null when it had
    // none. False when there was nothing to draw.
    virtual bool Draw(const ape::Matrix34* matrix, const AglLight* light, uint32_t arg,
                      const AglParticleJobOutput* built) = 0;
    // Slot 4: prepares the draw for a particle job: fills the packet and
    // gives it a job record that writes to 'output'. False when the emitter
    // has nothing to build (the default).
    virtual bool BuildDrawJob(AglParticleDrawPacket& packet, const ape::Matrix34& matrix, const AglLight* light,
                              uint32_t arg, AglParticleJobOutput* output);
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

    // Boxes that hide the particles inside them (null for none).
    void SetCullVolumes(const struct AglParticleCullVolumes* volumes) { m_cullVolumes = volumes; }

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
    // +0x44: boxes that hide the particles inside them (copied by Clone).
    const struct AglParticleCullVolumes* m_cullVolumes = nullptr;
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
    bool Draw(const ape::Matrix34* matrix, const AglLight* light, uint32_t arg,
              const AglParticleJobOutput* built) override;
    bool BuildDrawJob(AglParticleDrawPacket& packet, const ape::Matrix34& matrix, const AglLight* light,
                      uint32_t arg, AglParticleJobOutput* output) override;
    // Body of the particle job: evaluates the particles of a prepared packet
    // and builds their quads or mesh matrices into the packet's job output.
    void RunDrawJob(AglParticleDrawPacket& packet);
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

    // --- drawing (AglParticleDraw.cpp) ---
    // Evaluates every live particle for this frame into the draw scratch
    // arrays (colour, size, texture frame, rotation, position, velocity),
    // dropping the invisible ones; sets packet.drawnCount. 'view' is the
    // world to camera transform of the view being drawn.
    void EvaluateParticles(AglParticleDrawPacket& packet, const ape::Matrix34& view,
                           const AglParticleCullVolumes* cull);
    // Draws the quads / mesh particles a job built.
    void DrawJobSprites(const ape::Matrix34& matrix, const AglParticleJobOutput& built);
    void DrawJobMeshes(const AglParticleJobOutput& built);
    // Runs the sprite builder of the packet's alignment; the quads are left
    // in the geometry's drawFirst / drawCount range.
    void BuildSprites(const AglParticleDrawPacket& packet);
    // World matrices of the evaluated mesh particles (into the scratch).
    void PlaceMeshParticles(const AglParticleDrawPacket& packet, bool alongVelocity);
    // Mesh a particle picked with its seed.
    uint32_t PickParticleMesh(uint32_t index) const;
    // Material, vertex transform and stencil set-up of sprite particles.
    void BeginSpriteDraw(const ape::Matrix34& matrix);
    // The sprite builders, one per alignment: quads facing the camera (0),
    // in the emitter's XY (1), XZ (2) or YZ (3) plane, in the XY plane of
    // the camera-yawed frame (4) or across the direction of motion (5).
    void BuildViewSprites(const AglParticleDrawPacket& packet);
    void BuildXYSprites(const AglParticleDrawPacket& packet);
    void BuildXZSprites(const AglParticleDrawPacket& packet);
    void BuildYZSprites(const AglParticleDrawPacket& packet);
    void BuildYawSprites(const AglParticleDrawPacket& packet);
    void BuildVelocitySprites(const AglParticleDrawPacket& packet);
    // Mesh particles: world matrices from the particle rotation, size and
    // position (5: turned to the direction of motion), then the draws.
    void BuildMeshParticles(const AglParticleDrawPacket& packet, const ape::Matrix44& viewProj);
    void BuildVelocityMeshParticles(const AglParticleDrawPacket& packet, const ape::Matrix44& viewProj);
    // Draws the particles grouped by the mesh each one picked.
    void DrawMeshParticles(const AglParticleDrawPacket& packet, const ape::Matrix44& viewProj);
    // Binds the vertex arrays of particle mesh 'slot' (none past the last).
    void BindParticleMesh(uint32_t slot) const;
    // Draws particle 'index' with mesh 'slot'.
    void DrawParticleMesh(uint32_t slot, uint32_t index, const ape::Matrix44& viewProj) const;
    // The same for any world matrix and colour.
    void DrawPlacedMesh(uint32_t slot, const ape::Matrix34& world, const float color[4],
                        const ape::Matrix44& viewProj) const;
};

// Per-particle values written by EvaluateParticles and read by the
// builders (static arrays at 0x010CA530..0x010DC740 on the console).
struct AglParticleDrawScratch {
    static constexpr uint32_t kMaxParticles = 512;
    float size[kMaxParticles];                  // 0x010CA530
    float uv[kMaxParticles][4];                 // 0x010CAD30 u0, u1, v0, v1
    ape::Vec4 world[kMaxParticles];             // 0x010CCD30 position (particle space)
    ape::Vec4 velocity[kMaxParticles];          // 0x010CED30
    ape::Vec4 view[kMaxParticles];              // 0x010D0D30 position in camera space
    uint32_t meshLists[4][kMaxParticles];       // 0x010D1D30 particles per extra mesh
    uint32_t meshListCount[4];                  // 0x010D3D30
    uint8_t meshPick[kMaxParticles];            // 0x010D3D40 low byte of the particle seed
    uint8_t color[kMaxParticles][4];            // 0x010D3F40 RGBA
    ape::Matrix34 rotation[kMaxParticles];      // 0x010D4740
};
AglParticleDrawScratch& GetParticleDrawScratch();

// Draws the queued sprite emitters of the lists in 'listMask' (bit 0: the
// blended list, bit 1: the additive list), far ones first, and empties those
// lists. True when any emitter was queued.
bool DrawSpriteEmitters(uint32_t listMask);
// Same for the mesh particle list.
void DrawMeshEmitters();

// Emitters queued for drawing in the current frame: a pool of draw entries
// (0x010E0630, count 0x010ECE30) and three lists of (sort key, entry) pairs
// (count at +0x1400 of each). The sort key is negated so that sorting the
// lists ascending draws far emitters first.
struct AglEmitterDrawEntry {
    ape::Matrix34 matrix;                // +0x00 object matrix of the instance
    AglEmitter* emitter;                 // +0x40
    const AglLight* light;               // +0x44
    uint32_t field_48;                   // +0x48 0 when queued; passed on to Draw
    uint32_t index;                      // +0x4C position in the queue: selects the job output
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
    // Outputs of the particle jobs by entry index (0x00F66FD8), null when no
    // job ran for the view (0x010F0A40).
    AglParticleJobOutput* jobOutputs = nullptr;
};
AglEmitterDrawQueue& GetEmitterDrawQueue();
// Queues an emitter for drawing with the instance's matrix and lights;
// 'sortKey' grows with the distance to the camera.
void QueueEmitterDraw(AglEmitter* emitter, const ape::Matrix34& matrix, const AglLight* light, int sortKey);
// Builds the particles of every queued emitter in jobs of up to 16 emitters
// (0x00528130); the list draws then only draw what the jobs built.
void StartEmitterJobs();
// Level switch that sends every sprite emitter to the additive list
// (0x010F0A41, set with the level's AI switches).
void SetSingleSpriteEmitterList(bool single);
bool IsSingleSpriteEmitterList();

// Multiplies an RGBA tint by the light reaching 'position' (ambient plus
// the local lights, point lights attenuated by distance), each channel
// clamped to [0, 1].
void ApplyLightTint(uint8_t tint[4], const ape::Matrix34& matrix, const AglLight& light);

} // namespace agl
