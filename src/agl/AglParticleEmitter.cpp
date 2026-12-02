// openTIT - Agl particle emitters (0x00500548-0x00508054, the template
// part at 0x0079CA4C, 0x0079D280 and 0x007A08A4-0x007A0C10).
#include "agl/AglParticleEmitter.h"

#include "agl/AglRenderThread.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "agl/AglState.h"
#include "agl/gpu/CommandList.h"

#include "ape/memory/ApeBucketAlloc.h"
#include "ape/memory/ApeTFreeList.h"
#include "ape/spline/ApeSpline.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace agl {

namespace {

// Particles are retired this long before their lifetime is up.
constexpr float kRetireMargin = 0.01f;
// A bounced particle is moved on by one 60 Hz frame of its new velocity.
constexpr float kBounceStep = 1.0f / 60.0f;

float RandomUnit()
{
    return ape::RandomUnit(ape::g_gameRandom);
}

// A value scaled down by a random fraction of 'variance'.
float Vary(float value, float variance)
{
    return value * (1.0f - variance * RandomUnit());
}

float Dot3(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// Row-vector transform of a point / a direction by an affine matrix.
void TransformPoint(const ape::Matrix34& m, const float in[3], float out[3])
{
    const float x = in[0], y = in[1], z = in[2];
    out[0] = m.xAxis.x * x + m.yAxis.x * y + m.zAxis.x * z + m.translation.x;
    out[1] = m.xAxis.y * x + m.yAxis.y * y + m.zAxis.y * z + m.translation.y;
    out[2] = m.xAxis.z * x + m.yAxis.z * y + m.zAxis.z * z + m.translation.z;
}

void TransformVector(const ape::Matrix34& m, const float in[3], float out[3])
{
    const float x = in[0], y = in[1], z = in[2];
    out[0] = m.xAxis.x * x + m.yAxis.x * y + m.zAxis.x * z;
    out[1] = m.xAxis.y * x + m.yAxis.y * y + m.zAxis.y * z;
    out[2] = m.xAxis.z * x + m.yAxis.z * y + m.zAxis.z * z;
}

// Colour of the particles before fading and lighting. NOTE: the console
// reads the engine colour at 0x01164CA0, assumed opaque white (see
// sly/levels/NOTES.md).
constexpr uint8_t kParticleBaseTint[4] = { 0xFF, 0xFF, 0xFF, 0xFF };

void CopyXYZ(ape::Vec3& out, const ape::Vec3& in)
{
    out.x = in.x;
    out.y = in.y;
    out.z = in.z;
}

uint8_t ToByte(float value)
{
    return static_cast<uint8_t>(static_cast<int>(value));
}

} // namespace

// --- properties reference ------------------------------------------------------------------

// @func 0x0079CB94 AglEmitPropertiesRef::operator=
AglEmitPropertiesRef& AglEmitPropertiesRef::operator=(AglEmitProperties* props)
{
    if (m_props != props) {
        AglEmitProperties* previous = m_props;
        m_props = props;
        if (props)
            props->AddRef();
        if (previous)
            previous->Release();
    }
    return *this;
}

// @func 0x0079CA4C AglEmitPropertiesRef::~AglEmitPropertiesRef
AglEmitPropertiesRef::~AglEmitPropertiesRef()
{
    if (m_props)
        m_props->Release();
}

// --- particle ring -------------------------------------------------------------------------

AglParticle* AglParticleRing::Push()
{
    if (IsFull())
        return nullptr;
    ++count;
    AglParticle* particle = head;
    head = Next(head);
    return particle;
}

void AglParticleRing::PopOldest()
{
    --count;
    tail = Next(tail);
}

// --- AglEmitter ----------------------------------------------------------------------------

// @func 0x00500798 AglEmitter::AglEmitter
// @func 0x005008D8 AglEmitter::AglEmitter (second constructor entry)
AglEmitter::AglEmitter(AglEmitProperties* props)
{
    m_props = props;
    UpdateBlendFlag();
    m_flags |= kFlag_BurstStarted | kFlag_FirstUpdate | kFlag_UpdateIfDrawn;
    // Bursts need both a duration and a delay; a bursting emitter starts
    // waiting with one particle owed.
    const bool bursts = props->burstDuration != 0.0f && props->burstDelay != 0.0f;
    SetBurstState(bursts ? kBurst_Waiting : kBurst_None);
    if (GetBurstState() != kBurst_None)
        m_emitAccum = 1.0f;
    field_44 = nullptr;
}

// @func 0x00500548 AglEmitter::~AglEmitter
// @func 0x0050059C AglEmitter::~AglEmitter (deleting)
AglEmitter::~AglEmitter()
{
    m_props = nullptr;
}

void AglEmitter::UpdateBlendFlag()
{
    AglEmitProperties* props = m_props.Get();
    if (!props || props->emitsMeshes)
        return;
    const bool additive = props->material->GetBlendMode() == AglMaterial::kBlend_Additive;
    m_flags = uint8_t((m_flags & ~0x06) | (additive ? kFlag_AdditiveBlend : 0));
}

// @func 0x00500714 AglEmitter::SetProperties
void AglEmitter::SetProperties(AglEmitProperties* props)
{
    m_props = props;
    UpdateBlendFlag();
}

// @func 0x00500FB4 AglEmitter::MarkDrawn
void AglEmitter::MarkDrawn()
{
    m_lastDrawnFrame = GetFrame();
}

// @func 0x007A08A4 AglEmitter::BuildDrawJob
bool AglEmitter::BuildDrawJob(const ape::Matrix34* /*matrix*/, const AglLight* /*light*/,
                              uint32_t /*arg*/, void* /*job*/)
{
    return false;
}

// @func 0x00500908 AglEmitter::Update
void AglEmitter::Update(float dt)
{
    const AglEmitProperties& props = *m_props.Get();
    const float step = dt * m_timeScale;
    const bool continuous = (props.flags2A & kEmitFlag_Continuous) != 0;
    m_flags &= ~kFlag_FirstUpdate;
    m_time += step;

    float emitted = 0.0f;
    switch (GetBurstState()) {
    case kBurst_Active: {
        const float remaining = m_burstTimer;
        const bool justStarted = (m_flags & kFlag_BurstStarted) != 0;
        m_flags &= ~kFlag_BurstStarted;
        m_burstTimer = remaining - step;
        if (m_burstTimer <= 0.0f) {
            // The burst is over: wait for the next one, emitting what is
            // left of a burst that began and ended within this step.
            SetBurstState(kBurst_Waiting);
            m_burstTimer = Vary(props.burstDelay, props.burstDelayVariance);
            if (justStarted && continuous)
                emitted = Vary(remaining * props.emitRate, props.emitRateVariance);
        } else if (continuous) {
            emitted = Vary(step * props.emitRate, props.emitRateVariance);
        }
        break;
    }
    case kBurst_Waiting:
        m_burstTimer -= step;
        if (m_burstTimer <= 0.0f) {
            SetBurstState(kBurst_Active);
            m_flags |= kFlag_BurstStarted;
            m_burstTimer = Vary(props.burstDuration, props.burstDurationVariance);
        }
        break;
    default:
        if (continuous)
            emitted = Vary(step * props.emitRate, props.emitRateVariance);
        break;
    }
    m_emitAccum += emitted;

    // Track the transform's velocity (new particles inherit it); it is
    // only measured while particles are alive.
    if (m_transform) {
        const float position[3] = { m_transform->translation.x, m_transform->translation.y,
                                    m_transform->translation.z };
        float velocity[3] = {};
        if (GetParticleCount() != 0) {
            const float invStep = 1.0f / step;
            for (int i = 0; i < 3; ++i)
                velocity[i] = (position[i] - m_prevPosition[i]) * invStep;
        }
        std::memcpy(m_velocity, velocity, sizeof(m_velocity));
        std::memcpy(m_prevPosition, position, sizeof(m_prevPosition));
    }
}

// --- AglTEmitter ---------------------------------------------------------------------------

AglTEmitter::AglTEmitter(AglEmitProperties* props) : AglEmitter(props)
{
    auto& pool = ape::ApeTListAllocator<AglParticleRing>::GetAllocator();
    AglParticleRing* ring = pool.New();
    if (ring) {
        const uint32_t capacity = props->GetParticleCapacity();
        auto* particles = static_cast<AglParticle*>(ape::BucketAlloc(capacity * sizeof(AglParticle)));
        ring->begin = particles;
        ring->end = particles + capacity;
        ring->head = particles;
        ring->tail = particles;
        ring->capacity = capacity;
        ring->count = 0;
    }
    m_ring = ring;
}

// @func 0x007A08CC AglTEmitter::~AglTEmitter
// @func 0x007A0A58 AglTEmitter::~AglTEmitter (deleting)
AglTEmitter::~AglTEmitter()
{
    if (m_ring) {
        ape::BucketFree(m_ring->begin, m_ring->capacity * sizeof(AglParticle));
        ape::ApeTListAllocator<AglParticleRing>::GetAllocator().Delete(m_ring);
        m_ring = nullptr;
    }
}

// @func 0x007A08AC AglTEmitter::GetParticleCount
int AglTEmitter::GetParticleCount() const
{
    return static_cast<int>(m_ring->count);
}

// @func 0x007A08BC AglTEmitter::GetLiveParticleCount
int AglTEmitter::GetLiveParticleCount() const
{
    return static_cast<int>(m_ring->count);
}

// @func 0x0079D280 AglTEmitter::Spawn
AglParticle* AglTEmitter::Spawn(float timeOffset)
{
    AglParticle* particle = m_ring->Push();
    if (!particle)
        return nullptr;
    const AglEmitProperties& props = *m_props.Get();

    float position[3] = {};
    float velocity[3] = {};
    if (props.velocity)
        props.velocity->Emit(position, velocity);

    if (m_transform) {
        // Emit from the transform; a particle emitted part way into the step
        // starts behind the moving emitter and inherits some of its motion.
        float world[3];
        TransformPoint(*m_transform, position, world);
        for (int i = 0; i < 3; ++i)
            position[i] = world[i] - m_velocity[i] * timeOffset;
        float worldVelocity[3];
        TransformVector(*m_transform, velocity, worldVelocity);
        for (int i = 0; i < 3; ++i)
            velocity[i] = worldVelocity[i] + m_velocity[i] * props.field_40;
    }

    const float lifeRandom = RandomUnit();
    float sizeScale = 1.0f;
    if (props.size)
        sizeScale = 1.0f - props.size->variance * RandomUnit();
    float spinScale = 1.0f;
    float startAngle = 0.0f;
    if (const AglRotationProperty* rotation = props.rotation) {
        spinScale = 1.0f - rotation->variance * RandomUnit();
        if (rotation->randomDirection && RandomUnit() > 0.5f)
            spinScale = -spinScale;
        startAngle = RandomUnit() * rotation->initialAngleRange;
    }
    const float lifeScale = 1.0f - props.ttlVariance * lifeRandom;

    std::memcpy(particle->position, position, sizeof(position));
    particle->birthTime = m_time;
    std::memcpy(particle->velocity, velocity, sizeof(velocity));
    particle->lifeRate = ToByte((1.0f / lifeScale) * 127.0f);
    particle->sizeScale = ToByte(sizeScale * 255.0f);
    particle->spinScale = static_cast<int8_t>(static_cast<int>(spinScale * 127.0f));
    particle->startAngle = ToByte(startAngle * 127.0f);
    RandomUnit();
    particle->seed = ape::g_gameRandom.seed;
    return particle;
}

void AglTEmitter::Prewarm()
{
    // One particle per (lifetime / maxParticles), the oldest first.
    const AglEmitProperties& props = *m_props.Get();
    const float interval = props.ttl / static_cast<float>(props.maxParticles);
    m_time -= interval;
    while (!m_ring->IsFull()) {
        m_time += interval;
        Spawn(0.0f);
    }
}

void AglTEmitter::RetireExpired()
{
    const float ttl = m_props->ttl;
    while (const AglParticle* oldest = m_ring->Oldest()) {
        if (m_time - oldest->birthTime + kRetireMargin < ttl)
            break;
        m_ring->PopOldest();
    }
}

void AglTEmitter::EmitAccumulated(float dt)
{
    const float owed = m_emitAccum;
    if (owed < 1.0f)
        return;
    const float spacing = dt / owed;
    float offset = 0.0f;
    do {
        Spawn(offset);
        offset += spacing;
        m_emitAccum -= 1.0f;
    } while (m_emitAccum >= 1.0f);
}

// @func 0x007A0C10 AglTEmitter::Update
void AglTEmitter::Update(float dt)
{
    if ((m_flags & kFlag_FirstUpdate) && (m_props->flags2A & kEmitFlag_Prewarm))
        Prewarm();
    AglEmitter::Update(dt);
    RetireExpired();
    EmitAccumulated(dt);
}

// --- AglParticleEmitter --------------------------------------------------------------------

// @func 0x00500FD0 AglParticleEmitter::~AglParticleEmitter
// @func 0x00501158 AglParticleEmitter::~AglParticleEmitter (deleting)
AglParticleEmitter::~AglParticleEmitter() = default;

// @func 0x00506340 AglParticleEmitter::Update
void AglParticleEmitter::Update(float dt)
{
    // Emitters that were not drawn since the frame being rendered sleep,
    // unless their properties ask to be updated regardless.
    if ((m_flags & kFlag_UpdateIfDrawn) && !(m_props->flags2A & kEmitFlag_AlwaysUpdate) &&
        m_lastDrawnFrame < GetRenderFrame())
        return;
    AglTEmitter::Update(dt);
}

// @func 0x00507E68 AglParticleEmitter::Clone
AglEmitter* AglParticleEmitter::Clone() const
{
    auto* clone = new AglParticleEmitter(m_props.Get());
    clone->field_44 = field_44;
    return clone;
}

// @func 0x00508054 AglParticleEmitter::Destroy
void AglParticleEmitter::Destroy()
{
    delete this;
}

// TODO(0x00507B18 AglParticleEmitter::Draw)
// Picks the sprite or mesh path, builds the draw packet, evaluates the
// particles (0x00506598) and runs the builder of the packet's alignment
// (0x005019B8..0x005043B0, meshes 0x00505518/0x00505740).
bool AglParticleEmitter::Draw(const ape::Matrix34* /*matrix*/, const AglLight* /*light*/,
                              uint32_t /*arg*/, void* /*target*/)
{
    return false;
}

// @func 0x005012A4 AglParticleEmitter::UploadObjectViewProjection
void AglParticleEmitter::UploadObjectViewProjection(const ape::Matrix34& matrix) const
{
    static const ape::Matrix34 kIdentity = { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f },
                                             { 0.0f, 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f } };
    const ape::Matrix34& object = m_transform ? kIdentity : matrix;
    const ape::Matrix44& p = GetRenderingView()->viewProj;
    const ape::Vec3* rows[4] = { &object.xAxis, &object.yAxis, &object.zAxis, &object.translation };
    float m[4][4];
    for (int i = 0; i < 4; ++i) {
        // The axes are directions, the translation row is a point.
        const ape::Vec3& r = *rows[i];
        const float w = i == 3 ? 1.0f : 0.0f;
        m[i][0] = r.x * p.rows[0].x + r.y * p.rows[1].x + r.z * p.rows[2].x + w * p.rows[3].x;
        m[i][1] = r.x * p.rows[0].y + r.y * p.rows[1].y + r.z * p.rows[2].y + w * p.rows[3].y;
        m[i][2] = r.x * p.rows[0].z + r.y * p.rows[1].z + r.z * p.rows[2].z + w * p.rows[3].z;
        m[i][3] = r.x * p.rows[0].w + r.y * p.rows[1].w + r.z * p.rows[2].w + w * p.rows[3].w;
    }
    // Uploaded as columns.
    float columns[16];
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            columns[c * 4 + r] = m[r][c];
    Cmd().SetVertexProgramConstants(0, 16, columns);
}

// @func 0x0050129C AglParticleEmitter::CanBuildParticles
bool AglParticleEmitter::CanBuildParticles(int /*count*/) const
{
    return true;
}

// @func 0x00505D50 AglParticleEmitter::EvaluatePosition
void AglParticleEmitter::EvaluatePosition(const AglParticle& particle, float age, float invTtl,
                                          float out[3]) const
{
    const AglEmitProperties& props = *m_props.Get();
    float offset[3] = {};
    if (props.path) {
        // Along the path, by the fraction of the lifetime elapsed.
        ape::Vec3 point = {};
        props.path->spline.EvaluatePosition(age * invTtl, point, 0u, false);
        offset[0] = point.x;
        offset[1] = point.y;
        offset[2] = point.z;
    } else {
        // Ballistic: the motion (velocity and force) starts after the
        // force's delay. NOTE: the console reads the force unconditionally.
        const AglForceProperty* force = props.force;
        const float t = std::max(age - (force ? force->delay : 0.0f), 0.0f);
        const float halfT2 = 0.5f * t * t;
        for (int i = 0; i < 3; ++i)
            offset[i] = particle.velocity[i] * t + (force ? force->force[i] * halfT2 : 0.0f);
    }
    for (int i = 0; i < 3; ++i)
        out[i] = particle.position[i] + offset[i];
}

// @func 0x00505C30 AglParticleEmitter::Bounce
void AglParticleEmitter::Bounce(AglParticle& particle, const float position[3], float bounce,
                                const float plane[4]) const
{
    const float age = m_time - particle.birthTime;
    static const float kNoForce[3] = {};
    const float* force = m_props->force ? m_props->force->force : kNoForce;

    // Current velocity, reflected off the plane and damped.
    float velocity[3];
    for (int i = 0; i < 3; ++i)
        velocity[i] = particle.velocity[i] + force[i] * age;
    const float d = -2.0f * Dot3(plane, velocity);
    float reflected[3];
    for (int i = 0; i < 3; ++i)
        reflected[i] = bounce * (velocity[i] + plane[i] * d);

    // Re-base the trajectory so that it passes the current position (moved
    // on by a frame) with the reflected velocity at the current age.
    const float halfAge2 = 0.5f * age * age;
    for (int i = 0; i < 3; ++i) {
        particle.velocity[i] = reflected[i] - force[i] * age;
        const float travelled = age * particle.velocity[i] + halfAge2 * force[i];
        particle.position[i] = position[i] - travelled + reflected[i] * kBounceStep;
    }
}

// @func 0x00505E90 AglParticleEmitter::Collide
void AglParticleEmitter::Collide()
{
    const AglEmitProperties& props = *m_props.Get();
    const AglCollisionProperty* collision = props.collision;
    if (collision->count == 0 || !m_transform)
        return;
    AglParticle* particle = m_ring->Oldest();
    if (!particle)
        return;
    do {
        const float age = m_time - particle->birthTime;
        for (uint32_t i = 0; i < collision->count; ++i) {
            const float* plane = collision->planes[i];
            float position[3];
            EvaluatePosition(*particle, age, props.invTtl, position);
            if (Dot3(plane, position) + plane[3] < 0.0f)
                Bounce(*particle, position, collision->bounce, plane);
        }
        particle = m_ring->Next(particle);
    } while (particle != m_ring->head);
}

// --- emitter draw queue --------------------------------------------------------------------

namespace {
AglEmitterDrawQueue g_emitterDrawQueue;
bool g_singleSpriteEmitterList = false;   // 0x010F0A41
} // namespace

AglEmitterDrawQueue& GetEmitterDrawQueue()
{
    return g_emitterDrawQueue;
}

void SetSingleSpriteEmitterList(bool single)
{
    g_singleSpriteEmitterList = single;
}

// @func 0x00527FEC QueueEmitterDraw
void QueueEmitterDraw(AglEmitter* emitter, const ape::Matrix34& matrix, const AglLight* light, int sortKey)
{
    AglEmitterDrawQueue& queue = g_emitterDrawQueue;
    AglEmitterDrawListId list = kEmitterList_Meshes;
    if (!emitter->GetProperties()->emitsMeshes) {
        const bool additive = (emitter->GetFlags() & AglEmitter::kFlag_AdditiveBlend) != 0;
        list = (g_singleSpriteEmitterList || additive) ? kEmitterList_Additive : kEmitterList_Blended;
    }
    // NOTE: the console does not check the capacities.
    if (queue.entryCount >= AglEmitterDrawQueue::kMaxEntries ||
        queue.listCount[list] >= AglEmitterDrawQueue::kMaxEntries)
        return;

    AglEmitterDrawEntry& entry = queue.entries[queue.entryCount++];
    CopyXYZ(entry.matrix.xAxis, matrix.xAxis);
    CopyXYZ(entry.matrix.yAxis, matrix.yAxis);
    CopyXYZ(entry.matrix.zAxis, matrix.zAxis);
    CopyXYZ(entry.matrix.translation, matrix.translation);
    entry.emitter = emitter;
    entry.light = light;
    entry.field_48 = 0;
    entry.sortKey = -sortKey;
    queue.lists[list][queue.listCount[list]++] = { -sortKey, &entry };
}

// @func 0x00500D40 ApplyLightTint
void ApplyLightTint(uint8_t tint[4], const ape::Matrix34& matrix, const AglLight& light)
{
    const float position[3] = { matrix.translation.x, matrix.translation.y, matrix.translation.z };
    float color[3] = { light.ambient[0], light.ambient[1], light.ambient[2] };
    for (uint8_t i = 0; i < light.lightCount; ++i) {
        float scale = 1.0f;
        if (light.type[i] == 2) {
            float delta[3];
            for (int k = 0; k < 3; ++k)
                delta[k] = light.position[i][k] - position[k];
            const float distance = std::sqrt(Dot3(delta, delta));
            const float* atten = light.attenuation[i];
            scale = std::max(atten[3] / (atten[1] * distance + atten[0]), 0.0f);
        }
        for (int k = 0; k < 3; ++k)
            color[k] += light.color[i][k] * scale;
    }
    for (int k = 0; k < 3; ++k) {
        const uint32_t level = static_cast<uint8_t>(static_cast<int>(std::clamp(color[k], 0.0f, 1.0f) * 255.0f));
        tint[k] = static_cast<uint8_t>((tint[k] * level) >> 8);
    }
    tint[3] = static_cast<uint8_t>((tint[3] * 255u) >> 8);
}

// @func 0x00506050 AglParticleEmitter::BuildDrawPacket
bool AglParticleEmitter::BuildDrawPacket(AglParticleDrawPacket& packet, const ape::Matrix34& matrix,
                                         const AglLight* light, uint32_t arg)
{
    if (!m_ring->Oldest())
        return false;
    const AglEmitProperties& props = *m_props.Get();

    uint8_t tint[4];
    std::memcpy(tint, kParticleBaseTint, sizeof(tint));
    if (!m_transform) {
        // Particles in object space fade out towards the emitter's far
        // distance (view space z, negative in front of the camera).
        const ape::Matrix34& view = GetRenderingView()->view;
        float viewPos[3];
        const float origin[3] = { matrix.translation.x, matrix.translation.y, matrix.translation.z };
        TransformPoint(view, origin, viewPos);
        const float fade = std::clamp((viewPos[2] - props.emitterFarCull) / props.emitterFadeDist, 0.0f, 1.0f);
        tint[3] = ToByte(fade * 255.0f);
    }
    if (tint[3] == 0)
        return false;

    if (props.collision)
        Collide();
    if (!m_transform && light)
        ApplyLightTint(tint, matrix, *light);

    CopyXYZ(packet.matrix.xAxis, matrix.xAxis);
    CopyXYZ(packet.matrix.yAxis, matrix.yAxis);
    CopyXYZ(packet.matrix.zAxis, matrix.zAxis);
    CopyXYZ(packet.matrix.translation, matrix.translation);
    packet.aspect[0] = props.aspect[0];
    packet.aspect[1] = props.aspect[1];
    packet.materialParams[0] = props.materialParams[0];
    packet.materialParams[1] = props.materialParams[1];
    packet.invTtl = props.invTtl;
    packet.particleNearCull = props.particleNearCull;
    packet.particleFarCull = props.particleFarCull;
    packet.color = props.color;
    packet.force = props.force;
    packet.size = props.size;
    packet.texAnim = props.texAnim;
    packet.rotation = props.rotation;
    packet.job = nullptr;
    std::memcpy(packet.tint, tint, sizeof(tint));
    packet.field_78 = arg;
    packet.drawnCount = 0;
    packet.alignment = props.alignment;
    packet.emitsMeshes = props.emitsMeshes;
    return true;
}

} // namespace agl
