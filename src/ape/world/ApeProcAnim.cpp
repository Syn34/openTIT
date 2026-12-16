// openTIT - Procedural matrix animations (see ApeProcAnim.h).
#include "ape/world/ApeProcAnim.h"
#include "ape/sys/ApeJobs.h"

#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "agl/AglRenderTarget.h"
#include "ape/memory/ApeTFreeList.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeRenderNode.h"
#include "ape/world/ApeSceneSetup.h"
#include "ape/world/ApeTags.h"
#include "ape/world/ApeVisTable.h"
#include "ape/spline/ApeSpline.h"
#include "ape/world/ApeDefTypes.h"

#include <cmath>
#include <cstring>
#include <initializer_list>
#include <new>

namespace ape::world {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kTwoPi = 6.28318531f;
constexpr float kHalfPi = 1.57079633f;
constexpr float kDegToRad = 0.0174532924f;

// Brings an angle into [-pi, pi].
float WrapAngle(float angle)
{
    const float offset = angle >= 0.0f ? kPi : -kPi;
    const float shifted = angle + offset;
    const float turns = std::trunc(shifted / kTwoPi);
    return shifted - turns * kTwoPi - offset;
}

// The engine's quick sine for angles in [-pi, pi]: a parabola refined
// once.
float QuickSin(float angle)
{
    float y = angle * 1.27323954f - 0.405284735f * angle * std::fabs(angle);
    y = 0.225f * (y * std::fabs(y) - y) + y;
    return y;
}

float QuickCos(float angle)
{
    float shifted = WrapAngle(angle) + kHalfPi;
    if (shifted > kPi)
        shifted -= kTwoPi;
    return QuickSin(shifted);
}

// Moves every active channel's time on by dt according to its mode.
void AdvanceChannels(ApeProcAnimChannels& channels, float dt)
{
    for (int i = 0; i < 3; ++i) {
        if (channels.period[i] == 0.0f)
            continue;
        const float cycle = channels.period[i] + channels.delay[i];
        float& t = channels.time[i];
        switch (channels.GetMode(i)) {
        case ApeProcAnimChannels::kMode_Once:
            if (cycle == 0.0f)
                break;
            t += dt;
            if (t > cycle)
                t = cycle;
            break;
        case ApeProcAnimChannels::kMode_Loop:
            t += dt;
            while (t > cycle)
                t -= cycle;
            break;
        case ApeProcAnimChannels::kMode_Swing:
            if (channels.Reversing(i)) {
                t -= dt;
                if (t < 0.0f) {
                    t = -t;
                    channels.state[i] &= ~1u;
                }
            } else {
                t += dt;
                if (t > cycle) {
                    float over = t;
                    while (over > cycle)
                        over -= cycle;
                    t = cycle - over;
                    channels.state[i] |= 1u;
                }
            }
            break;
        }
    }
}

// The value of channel i: its base, plus the amplitude scaled by how far
// into the period the channel is (a cosine for swinging channels). A
// constant channel gives its base; 'cosine' picks the cosine used.
template <class Cosine>
float ChannelValue(const ApeProcAnimChannels& channels, int i, Cosine cosine, bool& active)
{
    active = channels.period[i] > 0.0f;
    if (!active)
        return channels.base[i];
    float u = channels.time[i] - channels.delay[i];
    if (u < 0.0f)
        u = 0.0f;
    if (channels.GetMode(i) == ApeProcAnimChannels::kMode_Swing)
        return channels.base[i] + channels.amplitude[i] * cosine(u * kTwoPi / channels.period[i]);
    return channels.base[i] + channels.amplitude[i] * u / channels.period[i];
}

} // namespace

// @func 0x0057BEE0 BindProcAnimNode
void BindProcAnimNode(ApeRenderNode& node, ApeObj& obj)
{
    const Matrix34& local = obj.GetLocal();
    node.localFrame.xAxis = { local.xAxis.x, local.xAxis.y, local.xAxis.z, node.localFrame.xAxis.pad };
    node.localFrame.yAxis = { local.yAxis.x, local.yAxis.y, local.yAxis.z, node.localFrame.yAxis.pad };
    node.localFrame.zAxis = { local.zAxis.x, local.zAxis.y, local.zAxis.z, node.localFrame.zAxis.pad };
    node.localFrame.translation = { local.translation.x, local.translation.y, local.translation.z,
                                    node.localFrame.translation.pad };
    node.owner = &obj;
    node.field_8C = &obj.m_world;
    GetRenderNodeBounds(&node)->sphere = obj.m_worldBounds;
    const Vec3& scale = obj.GetScale();
    if (std::fabs(scale.x - kWorldUnitScale.x) >= kScaleEpsilon ||
        std::fabs(scale.y - kWorldUnitScale.y) >= kScaleEpsilon ||
        std::fabs(scale.z - kWorldUnitScale.z) >= kScaleEpsilon)
        TempFormat("ProcAnim: Object has scale:%s - (%f,%f,%f)", obj.GetName(), double(scale.x), double(scale.y),
                   double(scale.z));
}

// @func 0x0057C408 AnimateProcAnim
// The rotation becomes three axis quaternions (x, then y, then z) built
// from the half angles with the quick sine; the translation uses FastCos
// for its swinging channels.
bool AnimateProcAnim(ApeRenderNode& node, float dt, Matrix34& out)
{
    out = kWorldIdentity;
    if (ApeProcAnimChannels* rotation = node.field_80) {
        AdvanceChannels(*rotation, dt);
        float half[3];
        for (int i = 0; i < 3; ++i) {
            bool active = false;
            const float value = ChannelValue(*rotation, i, QuickCos, active);
            // NOTE: a constant channel's base is used as a half angle in
            // radians as it is, as on the console.
            half[i] = active ? value * kDegToRad * 0.5f : value;
        }
        Quat axis[3];
        for (int i = 0; i < 3; ++i) {
            const float angle = WrapAngle(half[i]);
            float s = QuickSin(angle);
            float c = QuickCos(angle);
            axis[i] = { 0.0f, 0.0f, 0.0f, c };
            (&axis[i].x)[i] = s;
        }
        Quat xy;
        QuatMul(xy, axis[0], axis[1]);
        Quat q;
        QuatMul(q, xy, axis[2]);
        Matrix34FromQuat(out, q, kWorldZero);
    }
    if (ApeProcAnimChannels* translation = node.field_84) {
        AdvanceChannels(*translation, dt);
        float value[3];
        for (int i = 0; i < 3; ++i) {
            bool active = false;
            value[i] = ChannelValue(*translation, i, FastCos, active);
        }
        out.translation.x = value[0];
        out.translation.y = value[1];
        out.translation.z = value[2];
    }
    if (!node.field_88)
        return false;
    ApplySplineAnim(node, *static_cast<ApeSplineAnim*>(node.field_88), dt, out, node.field_80 != nullptr,
                    node.field_84 != nullptr);
    return true;
}

namespace {

constexpr Vec3 kUpAxis = { 0.0f, 1.0f, 0.0f, 0.0f };   // console global 0x01164B60

// The property record's spline. NOTE: evaluating it updates the spline's
// segment search start, as on the console.
ApeSpline& PathSpline(const ApeSplineProperty& path)
{
    return *const_cast<ApeSpline*>(path.spline);
}

// Turns the rotation of 'frame' by q (q applied after the current rotation)
// and clears its translation.
void TurnFrame(Matrix34& frame, const Quat& q)
{
    Quat current;
    QuatFromMatrix34(current, frame);
    Quat turned;
    QuatMul(turned, q, current);
    QuatNormalizeInPlace(turned);
    Matrix34 rotation;
    Matrix34FromQuat(rotation, turned, kWorldZero);
    frame.xAxis = { rotation.xAxis.x, rotation.xAxis.y, rotation.xAxis.z, frame.xAxis.pad };
    frame.yAxis = { rotation.yAxis.x, rotation.yAxis.y, rotation.yAxis.z, frame.yAxis.pad };
    frame.zAxis = { rotation.zAxis.x, rotation.zAxis.y, rotation.zAxis.z, frame.zAxis.pad };
    frame.translation = { rotation.translation.x, rotation.translation.y, rotation.translation.z,
                          frame.translation.pad };
}

// Points the frame's z axis along 'direction' (unit length), then turns it
// about that so its y axis comes as close to world up as it can.
void AlignFrameToPath(Matrix34& frame, const Vec3& direction)
{
    Quat q;
    QuatRotationArc(q, frame.zAxis, direction);
    TurnFrame(frame, q);
    QuatRotationArc(q, frame.yAxis, kUpAxis);
    TurnFrame(frame, q);
}

float Fraction(float value)
{
    return value - std::trunc(value);
}

// Moves the parameter on by rate * dt (laps wrap and restart the lap delay)
// and evaluates the position, with the path offset, in world space. Aligned
// frames follow the path tangent.
// @func 0x0057A770 MoveAlongPathByParam
void MoveAlongPathByParam(ApeSplineAnim& spline, float dt, float& outParam, Vec3& outPos)
{
    const ApeSplineProperty& path = *spline.followed;
    const float moved = spline.param + spline.rate * spline.speedScale * dt;
    if (moved > 1.0f)
        spline.delayLeft = spline.lapDelay;
    spline.param = Fraction(moved);
    const float t = Fraction(spline.param + spline.paramOffset);
    outParam = t;

    if (!(spline.flags & kSplineAnim_AlignToPath)) {
        Vec3 local;
        PathSpline(path).EvaluatePosition(t, local, false);
        Matrix34TransformPoint(outPos, local, path.world);
        return;
    }
    Vec3 local;
    Vec3 tangent;
    spline.segment = uint8_t(PathSpline(path).Evaluate(t, local, tangent, spline.segment, false));
    Matrix34TransformPoint(outPos, local, path.world);
    Matrix34RotateVectorInPlace(tangent, path.world);
    const float length = std::sqrt(tangent.x * tangent.x + tangent.y * tangent.y + tangent.z * tangent.z);
    if (length < 0.0001f)
        return;
    const Vec3 direction = { tangent.x / length, tangent.y / length, tangent.z / length, 0.0f };
    AlignFrameToPath(spline.transform, direction);
}

// Moves on by speed * dt along the path: searches the parameter whose
// point lies that far from the current one (the step halves when neither
// direction gets closer, down to 1/32 of the first guess dt / duration).
// Aligned frames look 0.05 ahead along the path.
// @func 0x0057AF20 MoveAlongPathByDistance
void MoveAlongPathByDistance(ApeSplineAnim& spline, float dt, float& outParam, Vec3& outPos)
{
    const ApeSplineProperty& path = *spline.followed;
    ApeSpline& curve = PathSpline(path);
    const float distance = spline.rate * spline.speedScale * dt;

    auto worldPoint = [&](float t) {
        Vec3 local;
        Vec3 world;
        curve.EvaluatePosition(t, local, false);
        Matrix34TransformPoint(world, local, path.world);
        return world;
    };
    auto error = [&](const Vec3& from, const Vec3& to) {
        const float dx = to.x - from.x;
        const float dy = to.y - from.y;
        const float dz = to.z - from.z;
        return std::fabs(std::sqrt(dx * dx + dy * dy + dz * dz) - distance);
    };

    const Vec3 start = worldPoint(spline.param);
    float step = dt / spline.duration;
    float best = spline.param;
    float bestError = 10000.0f;
    while (step > dt / (spline.duration * 32.0f)) {
        const float ahead = best + step;
        const float aheadError = error(start, worldPoint(Fraction(ahead)));
        if (aheadError < bestError) {
            best = ahead;
            bestError = aheadError;
            continue;
        }
        const float backError = error(start, worldPoint(Fraction(best + 1.0f - step)));
        if (backError < bestError && best - step > spline.param) {
            best -= step;
            bestError = backError;
            continue;
        }
        step *= 0.5f;
    }

    if (best > 1.0f)
        spline.delayLeft = spline.lapDelay;
    spline.param = Fraction(best);
    outPos = worldPoint(spline.param);

    if (spline.flags & kSplineAnim_AlignToPath) {
        // Look ahead until the path has moved (at most ten tries).
        const Vec3 here = outPos;
        float t = Fraction(spline.param + 0.05f);
        Vec3 ahead = worldPoint(t);
        Vec3 delta = { ahead.x - here.x, ahead.y - here.y, ahead.z - here.z, 0.0f };
        for (int i = 0; i < 10; ++i) {
            if (std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z) >= 0.001f)
                continue;
            t = Fraction(t + 0.05f);
            ahead = worldPoint(t);
            delta = { ahead.x - here.x, ahead.y - here.y, ahead.z - here.z, 0.0f };
        }
        const float length = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
        if (length >= 0.001f) {
            const Vec3 direction = { delta.x / length, delta.y / length, delta.z / length, 0.0f };
            AlignFrameToPath(spline.transform, direction);
        }
    }
    outParam = spline.param;
}

} // namespace

// @func 0x0057BA40 AdvanceSplineAnim
// With an aim path the frame turns, each step, by the arc from world up to
// the direction of the aim path's point at the same parameter.
// NOTE: the turn is applied on top of the previous rotation every step, as
// on the console.
void AdvanceSplineAnim(ApeSplineAnim& spline, float dt)
{
    if (!spline.followed)
        return;
    if (spline.delayLeft > 0.0f) {
        spline.delayLeft -= dt;
        return;
    }
    float t = 0.0f;
    Vec3 position;
    if (spline.flags & kSplineAnim_ConstantSpeed)
        MoveAlongPathByDistance(spline, dt, t, position);
    else
        MoveAlongPathByParam(spline, dt, t, position);

    if (const ApeSplineProperty* aim = spline.aim; aim && aim->spline) {
        Vec3 local;
        Vec3 target;
        PathSpline(*aim).EvaluatePosition(t, local, false);
        Matrix34TransformPoint(target, local, aim->world);
        Vec3 delta = { target.x - position.x, target.y - position.y, target.z - position.z, 0.0f };
        const float lengthSq = delta.x * delta.x + delta.y * delta.y + delta.z * delta.z;
        if (lengthSq != 0.0f) {
            const float inv = 1.0f / std::sqrt(lengthSq);
            const Vec3 direction = { delta.x * inv, delta.y * inv, delta.z * inv, 0.0f };
            Quat q;
            QuatRotationArc(q, kUpAxis, direction);
            TurnFrame(spline.transform, q);
        }
    }
    spline.transform.translation.x = position.x;
    spline.transform.translation.y = position.y;
    spline.transform.translation.z = position.z;
}

// @func 0x0057C110 ApplySplineAnim
// out's rotation (identity when the record has none) is followed by the
// spline frame's rotation; the spline position is added to out's
// translation (zero when the record has none).
void ApplySplineAnim(ApeRenderNode& node, ApeSplineAnim& spline, float dt, Matrix34& out, bool hasRotation,
                     bool hasTranslation)
{
    AdvanceSplineAnim(spline, dt);
    const Matrix34 rotation = hasRotation ? out : kWorldIdentity;
    const Matrix34& s = spline.transform;
    const Vec3* rows[3] = { &rotation.xAxis, &rotation.yAxis, &rotation.zAxis };
    Vec3* outRows[3] = { &out.xAxis, &out.yAxis, &out.zAxis };
    for (int i = 0; i < 3; ++i) {
        const Vec3& r = *rows[i];
        outRows[i]->x = r.x * s.xAxis.x + r.y * s.yAxis.x + r.z * s.zAxis.x;
        outRows[i]->y = r.x * s.xAxis.y + r.y * s.yAxis.y + r.z * s.zAxis.y;
        outRows[i]->z = r.x * s.xAxis.z + r.y * s.yAxis.z + r.z * s.zAxis.z;
    }
    const Vec3 base = hasTranslation ? out.translation : Vec3{ 0.0f, 0.0f, 0.0f, 0.0f };
    out.translation.x = base.x + s.translation.x;
    out.translation.y = base.y + s.translation.y;
    out.translation.z = base.z + s.translation.z;
    Matrix34PreMultiply(out, node.localFrame);
}

// ---------------------------------------------------------------------------
// Tags
// ---------------------------------------------------------------------------

namespace {

// Tag set ids (console globals 0x00F88948 / 0x00F8894C / 0x00F88950).
// NOTE: the names of the first two sets are unknown.
constexpr uint32_t kTagSet_Rotation = 0xD044899Au;
constexpr uint32_t kTagSet_Translation = 0x805F94EDu;
constexpr uint32_t kTagSet_FollowPath = 0xA4244B56u;   // "FollowPath"

constexpr uint32_t kTag_LinkRadius = 0xA350B65Fu;       // "LinkRadius"
constexpr uint32_t kTag_UpdateOffscreen = 0x9E0593D2u;  // "UpdateOffscreen"
constexpr uint32_t kTag_UpdateBounds = 0x363B25FFu;     // NOTE: name unknown (rotation set only)
constexpr uint32_t kTag_Disabled = 0x3ECC2A7Cu;         // "Disabled"

constexpr uint32_t kTag_Path = 0x00255C25u;             // "Path"
constexpr uint32_t kTag_AimPath = 0x45187468u;          // NOTE: name unknown
constexpr uint32_t kTag_StartTime = 0x273C260Fu;        // "StartTime"
constexpr uint32_t kTag_Duration = 0xB7EA3D94u;         // "Duration"
constexpr uint32_t kTag_Delay = 0x03DEC163u;            // "Delay"
constexpr uint32_t kTag_SplineFlag80 = 0x8C42E601u;     // NOTE: name unknown

constexpr float kDefaultLinkRadius = 25.0f;
constexpr float kLinkFadeBand = 5.0f;

// Keys of one channel: <axis>PingPong, Offset, Amplitude, Period,
// StartTime, Delay and RandomStart.
struct ChannelKeys {
    uint32_t pingPong, offset, amplitude, period, startTime, delay, randomStart;
};

// Rotation keys are "{X,Y,Z}Angle..." except "{X,Y,Z}RandomStart"; the
// console has the hashes precomputed.
ChannelKeys RotationKeys(int axis)
{
    static const char* const kAxis[3] = { "X", "Y", "Z" };
    const char* a = kAxis[axis];
    return { HashNameNoCase(TempFormat("%sAnglePingPong", a)), HashNameNoCase(TempFormat("%sAngleOffset", a)),
             HashNameNoCase(TempFormat("%sAngleAmplitude", a)), HashNameNoCase(TempFormat("%sAnglePeriod", a)),
             HashNameNoCase(TempFormat("%sAngleStartTime", a)), HashNameNoCase(TempFormat("%sAngleDelay", a)),
             HashNameNoCase(TempFormat("%sRandomStart", a)) };
}

// Translation keys are built at run time from "%sPos..." with the axis
// letter.
ChannelKeys TranslationKeys(int axis)
{
    static const char* const kAxis[3] = { "X", "Y", "Z" };
    const char* a = kAxis[axis];
    return { HashNameNoCase(TempFormat("%sPosPingPong", a)), HashNameNoCase(TempFormat("%sPosOffset", a)),
             HashNameNoCase(TempFormat("%sPosAmplitude", a)), HashNameNoCase(TempFormat("%sPosPeriod", a)),
             HashNameNoCase(TempFormat("%sPosStartTime", a)), HashNameNoCase(TempFormat("%sPosDelay", a)),
             HashNameNoCase(TempFormat("%sPosRandomStart", a)) };
}

// Index of the tag set 'id' in the block, -1 without it.
int FindTagSet(const ApeTagBlock& tags, uint32_t id)
{
    for (int i = 0; i < ApeTagBlock::kMaxEntries && tags.entries[i]; ++i) {
        if (tags.entries[i]->id == id)
            return i;
    }
    return -1;
}

// Value of 'key' in a packed table (keys ascending), or null.
const uint8_t* FindTagValue(const ApeTagData& table, uint32_t key)
{
    for (uint16_t i = 0; i < table.count; ++i) {
        if (table.keys[i] == key)
            return table.values + table.valueOffsets[i];
        if (table.keys[i] > key)
            break;
    }
    return nullptr;
}

template <class T>
bool ReadTag(const ApeTagData* table, uint32_t key, T& out)
{
    const uint8_t* value = table ? FindTagValue(*table, key) : nullptr;
    if (!value)
        return false;
    std::memcpy(&out, value, sizeof(T));
    return true;
}

bool ReadFlag(const ApeTagData* table, uint32_t key)
{
    uint8_t value = 0;
    return ReadTag(table, key, value) && value != 0;
}

ApeRenderNodeBounds& BoundsOf(ApeRenderNode& node)
{
    return *GetRenderNodeBounds(&node);
}

void SetBit(uint8_t& flags, uint8_t bit, bool on)
{
    flags = uint8_t(on ? flags | bit : flags & ~bit);
}

ApeProceduralMatrixAnimMgr s_manager;   // 0x01194EC4

// A zeroed block of the manager's pool.
void* AllocBlock()
{
    return s_manager.blockPool->Alloc();
}

void FreeBlock(void* block)
{
    if (s_manager.blockPool)
        s_manager.blockPool->Free(block);
}

constexpr size_t kBlockSize =
    sizeof(ApeSplineAnim) > sizeof(ApeProcAnimChannels) ? sizeof(ApeSplineAnim) : sizeof(ApeProcAnimChannels);
static_assert(sizeof(ApeProcAnimChannels) <= sizeof(ApeRenderNode::inlineChannels),
              "the inline channel storage holds one channel block");

// Reads one axis of a rotation or translation set. A channel counts when
// anything differs from the defaults (an amplitude of 360 alone does not).
// When it counts and 'checkOnly' is false the part's block is set up (all
// channels constant, looping) and the axis filled in. The rotation always
// takes the node's inline storage; the translation takes it when it is
// still free, else a pool block. The console has one function per part.
// @func 0x00593630 ParseRotationTags
// @func 0x00592DA8 ParseTranslationTags
bool ParseChannelTags(ApeRenderNode* node, const ApeTagData* set, int axis, bool checkOnly, bool rotation)
{
    const ChannelKeys keys = rotation ? RotationKeys(axis) : TranslationKeys(axis);
    float startTime = 0.0f;
    float period = 0.0f;
    float delay = 0.0f;
    float base = 0.0f;
    float amplitude = 0.0f;
    auto mode = ApeProcAnimChannels::kMode_Loop;
    if (set) {
        if (ReadFlag(set, keys.pingPong))
            mode = ApeProcAnimChannels::kMode_Swing;
        ReadTag(set, keys.offset, base);
        if (ReadTag(set, keys.amplitude, amplitude) && mode == ApeProcAnimChannels::kMode_Swing)
            amplitude *= 0.5f;
        if (ReadTag(set, keys.period, period) && period == 0.0f)
            base = 0.0f;
        ReadTag(set, keys.startTime, startTime);
        ReadTag(set, keys.delay, delay);
        if (ReadFlag(set, keys.randomStart))
            startTime = RandomUnit(g_gameRandom) * (delay + period);
    }
    const bool animated = startTime != 0.0f || period != 0.0f || delay != 0.0f || base != 0.0f ||
                          (amplitude != 0.0f && amplitude != 360.0f);
    if (!animated || checkOnly)
        return animated;

    ApeProcAnimChannels*& part = rotation ? node->field_80 : node->field_84;
    if (!part) {
        void* storage;
        if (!(node->procFlags & kRenderNode_InlineChannels)) {
            node->procFlags |= kRenderNode_InlineChannels;
            storage = node->inlineChannels;
        } else {
            storage = AllocBlock();
        }
        part = new (storage) ApeProcAnimChannels();
        for (uint8_t& state : part->state)
            state = uint8_t(ApeProcAnimChannels::kMode_Loop << 1);
    }
    part->time[axis] = startTime;
    part->period[axis] = period;
    part->delay[axis] = delay;
    part->base[axis] = base;
    part->amplitude[axis] = amplitude;
    part->state[axis] = uint8_t(mode << 1);
    return true;
}

// Reads the FollowPath set: the path (by name) is required; the node gets a
// spline block (identity frame) holding the paths' property records, start
// position, duration and lap delay.
// @func 0x00592890 ParseSplineTags
bool ParseSplineTags(ApeRenderNode* node, const ApeTagData* set, bool checkOnly)
{
    uint32_t pathName = 0;
    if (!ReadTag(set, kTag_Path, pathName))
        return false;
    ApeSplineInstance* path = ApeTInstanceList<ApeSplineInstance>::Find(pathName);
    if (!path)
        return false;
    if (checkOnly)
        return true;

    ApeSplineAnim* spline = node->field_88;
    if (!spline) {
        spline = new (AllocBlock()) ApeSplineAnim();
        spline->transform = kWorldIdentity;
        node->field_88 = spline;
    }
    ApeTArray<ApeSplineProperty>& properties = GetSplinePropertyTable();
    auto propertyOf = [&](const ApeSplineInstance* instance) -> const ApeSplineProperty* {
        const int32_t index = instance->m_propertyIndex;
        return index != -1 && uint32_t(index) < properties.Count() ? &properties[size_t(index)] : nullptr;
    };
    spline->path = path;
    spline->followed = propertyOf(path);

    uint32_t aimName = 0;
    if (ReadTag(set, kTag_AimPath, aimName)) {
        spline->aimPath = ApeTInstanceList<ApeSplineInstance>::Find(aimName);
        if (spline->aimPath)
            spline->aim = propertyOf(spline->aimPath);
    }
    ReadTag(set, kTag_StartTime, spline->param);
    ReadTag(set, kTag_Duration, spline->duration);
    if (ReadTag(set, kTag_Delay, spline->lapDelay))
        spline->delayLeft = spline->lapDelay;
    uint8_t flag80 = 0;
    if (ReadTag(set, kTag_SplineFlag80, flag80))
        SetBit(spline->flags, kSplineAnim_80, flag80 != 0);

    if (spline->duration != 0.0f) {
        const float lap = (spline->flags & kSplineAnim_ConstantSpeed) ? path->GetSplineDef()->m_spline.GetLength() : 1.0f;
        spline->rate = lap / spline->duration;
        spline->speedScale = 1.0f;
    } else {
        spline->rate = 0.0f;
        spline->speedScale = 0.0f;
    }
    return true;
}

} // namespace

// @func 0x00593DA8 ParseProcAnimTags
// The link radius is the largest one given by the three sets (25 without
// one). UpdateOffscreen and Disabled come from the first set present
// (rotation, translation, path); the bounds update follows UpdateOffscreen
// or the rotation set's key 0x363B25FF.
bool ParseProcAnimTags(ApeRenderNode* node, const ApeTagBlock* tags, bool checkOnly)
{
    if (!tags)
        return false;
    const int rotationIndex = FindTagSet(*tags, kTagSet_Rotation);
    const int translationIndex = FindTagSet(*tags, kTagSet_Translation);
    const int pathIndex = FindTagSet(*tags, kTagSet_FollowPath);
    const ApeTagData* rotation = rotationIndex >= 0 ? tags->entries[rotationIndex] : nullptr;
    const ApeTagData* translation = translationIndex >= 0 ? tags->entries[translationIndex] : nullptr;
    const ApeTagData* path = pathIndex >= 0 ? tags->entries[pathIndex] : nullptr;

    bool any = false;
    if (rotation) {
        for (int axis = 0; axis < 3; ++axis)
            any |= ParseChannelTags(node, rotation, axis, checkOnly, true);
    }
    if (translation) {
        for (int axis = 0; axis < 3; ++axis)
            any |= ParseChannelTags(node, translation, axis, checkOnly, false);
    }
    if (path)
        any |= ParseSplineTags(node, path, checkOnly);
    if (checkOnly)
        return any;

    float radius = -1.0f;
    for (const ApeTagData* set : { rotation, translation, path }) {
        float value = -1.0f;
        ReadTag(set, kTag_LinkRadius, value);
        radius = std::fmax(radius, value);
    }
    if (radius < 0.0f)
        radius = kDefaultLinkRadius;
    ApeRenderNodeBounds& bounds = BoundsOf(*node);
    bounds.linkRadius = radius;
    bounds.linkRadiusSq = radius * radius;
    bounds.fullRateRadiusSq = (radius - kLinkFadeBand) * (radius - kLinkFadeBand);

    const ApeTagData* first = rotation ? rotation : translation ? translation : path;
    const bool offscreen = ReadFlag(first, kTag_UpdateOffscreen);
    SetBit(bounds.flags1C, kRenderNodeBounds_UpdateOffscreen, offscreen);
    const bool updateBounds = offscreen || ReadFlag(rotation, kTag_UpdateBounds);
    SetBit(bounds.flags1C, kRenderNodeBounds_UpdateBounds, updateBounds);
    SetBit(node->procFlags, kRenderNode_UpdateBounds, updateBounds);
    const bool disabled = ReadFlag(rotation, kTag_Disabled) || ReadFlag(translation, kTag_Disabled) ||
                          ReadFlag(path, kTag_Disabled);
    SetBit(bounds.flags1C, kRenderNodeBounds_ProcAnimOff, disabled);
    return any;
}

// ---------------------------------------------------------------------------
// Candidates
// ---------------------------------------------------------------------------

namespace {

bool IsDrawnInstance(const ApeObj& obj)
{
    return obj.GetType() == kObjType_GeomInstance || obj.GetType() == kObjType_EmitterInstance;
}

const ApeRenderObj* AsRenderObj(const ApeObj& obj)
{
    const uint32_t type = obj.GetType();
    if (type >= kObjType_GeomInstance && type <= kObjType_CameraInstance)
        return static_cast<const ApeRenderObj*>(&obj);
    return nullptr;
}

// @func 0x005A9AA8 CollectProcAnimCandidate
// Hierarchy walk callback: appends the object when it animates.
bool CollectProcAnimCandidate(ApeObj* obj, void* arg)
{
    auto& list = *static_cast<ProcAnimCandidates*>(arg);
    if (!IsProcAnimCandidate(*obj, list.includeHidden))
        return true;
    list.groupSizes.push_back(list.groupCount == 0 ? 1 : 0);
    list.objects.push_back(obj);
    ++list.groupCount;
    return true;
}

} // namespace

// @func 0x005A9914 IsProcAnimCandidate
bool IsProcAnimCandidate(const ApeObj& obj, bool includeHidden)
{
    // NOTE: the console reads the draw mode of any object; only render
    // objects have one.
    if (const ApeRenderObj* render = AsRenderObj(obj); render && render->GetDrawMode() == 1)
        return false;
    if (!includeHidden && !obj.IsVisible())
        return false;
    const ApeTagBlock* tags = obj.GetTags();
    if (!tags)
        return false;
    if (FindTagSet(*tags, kTagSet_Rotation) < 0 && FindTagSet(*tags, kTagSet_Translation) < 0 &&
        FindTagSet(*tags, kTagSet_FollowPath) < 0)
        return false;
    return ParseProcAnimTags(nullptr, tags, true);
}

void CollectProcAnimCandidates(ApeObj& root, ProcAnimCandidates& list)
{
    list.groupCount = 0;
    const size_t first = list.objects.size();
    root.ForEachInHierarchy(&CollectProcAnimCandidate, &list, true);
    if (list.groupCount != 0)
        list.groupSizes[first] = uint8_t(list.groupCount);
}

// ---------------------------------------------------------------------------
// Manager
// ---------------------------------------------------------------------------

ApeProceduralMatrixAnimMgr& GetProcAnimManager()
{
    return s_manager;
}

namespace {

// Animates a node by dt and writes the result to its target transform
// (the spline step already places the result in the node's frame).
void RunProcAnim(ApeRenderNode& node, float dt)
{
    Matrix34 out;
    Matrix34 result;
    if (AnimateProcAnim(node, dt, out))
        result = out;
    else
        Matrix34Mul(result, out, node.localFrame);
    Matrix34& target = *node.field_8C;
    target.xAxis = { result.xAxis.x, result.xAxis.y, result.xAxis.z, target.xAxis.pad };
    target.yAxis = { result.yAxis.x, result.yAxis.y, result.yAxis.z, target.yAxis.pad };
    target.zAxis = { result.zAxis.x, result.zAxis.y, result.zAxis.z, target.zAxis.pad };
    target.translation = { result.translation.x, result.translation.y, result.translation.z,
                           target.translation.pad };
}

void ResetNode(ApeRenderNode& node, ApeRenderNodeBounds& bounds)
{
    node.field_80 = nullptr;
    node.field_84 = nullptr;
    node.field_88 = nullptr;
    node.field_8C = nullptr;
    node.owner = nullptr;
    node.root = nullptr;
    node.procFlags &= uint8_t(~(kRenderNode_Hierarchy | kRenderNode_UpdateBounds | kRenderNode_InlineChannels));
    bounds.flags1C &= uint8_t(~(kRenderNodeBounds_Hierarchy | kRenderNodeBounds_UpdateBounds |
                                kRenderNodeBounds_ProcAnimOff | kRenderNodeBounds_UpdateOffscreen |
                                kRenderNodeBounds_Simple | kRenderNodeBounds_Complex));
    bounds.linkRadius = kDefaultLinkRadius;
    bounds.linkRadiusSq = kDefaultLinkRadius * kDefaultLinkRadius;
    bounds.fullRateRadiusSq = (kDefaultLinkRadius - kLinkFadeBand) * (kDefaultLinkRadius - kLinkFadeBand);
    bounds.groupExtra = 0;
}

// The world transform of one object from its local one and its parent's
// world (null for a root).
void ComposeWorld(ApeObj& obj, const ApeObj* parent)
{
    Matrix34Mul(obj.m_world, *obj.m_pivot, obj.m_local);
    if (parent)
        Matrix34Mul(obj.m_world, obj.m_world, parent->m_world);
}

// Visits root's descendants parents first (the console walks them with a
// pending stack of ten entries).
template <class Visit>
void ForEachDescendant(ApeObj& root, Visit visit)
{
    for (ApeObj* child = root.GetFirstChild(); child; child = child->GetNextSibling()) {
        visit(*child);
        ForEachDescendant(*child, visit);
    }
}

} // namespace

// @func 0x005922A8 RefreshProcAnimHierarchy
void RefreshProcAnimHierarchy(ApeObj& root)
{
    ComposeWorld(root, nullptr);
    root.m_flags &= uint16_t(~kObjFlag_Dirty);
    root.UpdateWorldBounds();
    root.OnBoundsChanged();
    if (IsDrawnInstance(root))
        static_cast<ApeRenderObj&>(root).SyncVisRecord();
    ForEachDescendant(root, [&](ApeObj& obj) {
        ComposeWorld(obj, obj.GetParent());
        obj.m_flags &= uint16_t(~kObjFlag_Dirty);
        obj.UpdateWorldBounds();
        obj.OnBoundsChanged();
        if (IsDrawnInstance(obj))
            static_cast<ApeRenderObj&>(obj).SyncVisRecord();
    });
}

// @func 0x00597814 RefreshProcAnimHierarchyScaled
// The descendants are scaled as they are reached (so their children build
// on the scaled transform); the root is scaled last.
void RefreshProcAnimHierarchyScaled(ApeObj& root)
{
    ComposeWorld(root, nullptr);
    ForEachDescendant(root, [](ApeObj& obj) {
        ComposeWorld(obj, obj.GetParent());
        if (obj.HasScale())
            Matrix34ScaleAxes(obj.m_world, obj.GetScale());
        if (IsDrawnInstance(obj))
            static_cast<ApeRenderObj&>(obj).SyncVisRecord();
    });
    if (root.HasScale())
        Matrix34ScaleAxes(root.m_world, root.GetScale());
    if (IsDrawnInstance(root))
        static_cast<ApeRenderObj&>(root).SyncVisRecord();
}

// @func 0x005947D0 ApeProceduralMatrixAnimMgr::BuildNodes
// Every object gets the next node of the table, bound to its current local
// transform, with its tag parts and the pose for time 0. A hierarchy is one
// group led by its first node: the group start holds the hierarchy's root,
// the number of further nodes and whether any of its nodes needs the bounds
// refreshed. A lone object, or a lone child of a root (not for copies),
// drives its transform directly (a child of a root then animates in world
// space); other groups animate local transforms and refresh their root's
// hierarchy afterwards.
void ApeProceduralMatrixAnimMgr::BuildNodes(const ProcAnimCandidates& list, bool cloned)
{
    if (list.objects.empty())
        return;
    ApeRenderNodeTable& nodes = *table;
    ApeRenderNode* firstNode = nullptr;
    ApeRenderNode* groupHead = nullptr;
    bool groupUpdatesBounds = false;
    size_t built = 0;

    for (size_t i = 0; i < list.objects.size(); ++i, ++built) {
        ApeObj& obj = *list.objects[i];
        const uint8_t groupSize = list.groupSizes[i];
        // NOTE: the console does not check the spare room of the table.
        if (nodes.count >= nodes.capacity)
            break;
        const uint16_t index = nodes.count;
        obj.SetRenderNodeIndex(index);
        ApeRenderNode& node = nodes.nodes[index];
        ApeRenderNodeBounds& bounds = nodes.bounds[index];
        ResetNode(node, bounds);
        ++nodes.count;

        obj.GetRoot()->MarkDirty();
        obj.GetRoot()->UpdateWorld(false, false);
        BindProcAnimNode(node, obj);
        node.visRecord = nullptr;
        if (IsDrawnInstance(obj)) {
            const uint16_t slot = static_cast<ApeRenderObj&>(obj).m_visSlot;
            if (slot != 0xFFFF)
                node.visRecord = &GetVisTable().records[slot];
        }
        ParseProcAnimTags(&node, obj.GetTags(), false);

        // Dynamic objects animate off screen too.
        const ApeRenderObj* render = AsRenderObj(obj);
        const bool offscreen = (bounds.flags1C & kRenderNodeBounds_UpdateOffscreen) || (render && render->IsDynamic());
        SetBit(bounds.flags1C, kRenderNodeBounds_UpdateOffscreen, offscreen);
        SetBit(node.procFlags, kRenderNode_GroupStart, groupSize != 0);

        if (groupSize != 0) {
            if (groupHead) {
                SetBit(BoundsOf(*groupHead).flags1C, kRenderNodeBounds_UpdateBounds, groupUpdatesBounds);
                SetBit(groupHead->procFlags, kRenderNode_UpdateBounds, groupUpdatesBounds);
                groupUpdatesBounds = false;
            }
            groupHead = &node;
        }
        groupUpdatesBounds |= (node.procFlags & kRenderNode_UpdateBounds) != 0;

        if (!obj.GetParent() && !obj.GetFirstChild()) {
            node.root = obj.GetRoot();
            SetBit(bounds.flags1C, kRenderNodeBounds_Hierarchy, false);
            SetBit(node.procFlags, kRenderNode_Hierarchy, false);
            if (node.procFlags & kRenderNode_GroupStart)
                node.field_8C = &obj.m_local;
        } else {
            node.field_8C = &obj.m_local;
            if (groupSize != 0) {
                node.root = obj.GetRoot();
                bounds.groupExtra = uint8_t(groupSize - 1);
                const bool hierarchy = cloned || groupSize > 1;
                SetBit(bounds.flags1C, kRenderNodeBounds_Hierarchy, hierarchy);
                SetBit(node.procFlags, kRenderNode_Hierarchy, hierarchy);
                ApeObj* parent = obj.GetParent();
                if (!hierarchy && parent && !parent->GetParent() && !obj.GetFirstChild()) {
                    Matrix34Mul(node.localFrame, obj.m_local, parent->m_world);
                    node.field_8C = &obj.m_world;
                }
            }
        }

        // A path follower's frame is moved so that the path position at the
        // object's closest point lands where the object stands.
        if (ApeSplineAnim* spline = node.field_88) {
            ApeSplineInstance& path = *spline->path;
            path.GetRoot()->UpdateWorld(false, false);
            Vec3 local;
            Matrix34InvTransformPoint(local, node.localFrame.translation, path.m_world);
            const float param = path.GetSplineDef()->m_spline.FindClosestParam(local, nullptr, nullptr);
            spline->paramOffset = param;
            Vec3 onPath;
            path.EvaluatePosition(param, onPath, false);
            node.localFrame.translation.x -= onPath.x;
            node.localFrame.translation.y -= onPath.y;
            node.localFrame.translation.z -= onPath.z;
        }

        if (!firstNode)
            firstNode = &node;
        RunProcAnim(node, 0.0f);
    }
    if (groupHead) {
        SetBit(BoundsOf(*groupHead).flags1C, kRenderNodeBounds_UpdateBounds, groupUpdatesBounds);
        SetBit(groupHead->procFlags, kRenderNode_UpdateBounds, groupUpdatesBounds);
    }
    if (!firstNode)
        return;

    // Refresh the animated hierarchies and classify each group.
    for (size_t i = 0; i < built;) {
        ApeRenderNode* head = firstNode + i;
        ApeRenderNodeBounds& bounds = BoundsOf(*head);
        if ((head->procFlags & kRenderNode_GroupStart) && head->root)
            RefreshProcAnimHierarchy(*head->root);
        const uint32_t count = uint32_t(bounds.groupExtra) + 1;
        bool complex = false;
        for (uint32_t n = 0; n < count; ++n) {
            const ApeRenderNode& node = head[n];
            if (node.field_88 || (node.field_80 && node.field_84))
                complex = true;
        }
        SetBit(bounds.flags1C, kRenderNodeBounds_Simple, !complex);
        SetBit(bounds.flags1C, kRenderNodeBounds_Complex, complex);
        i += count;
    }
}

// @func 0x0059541C ApeProceduralMatrixAnimMgr::Create
// Collects the animated objects of every geometry hierarchy (visible ones
// only) and builds their nodes; the table has room for 0x200 more.
void CreateProcAnimManager()
{
    ApeProceduralMatrixAnimMgr& mgr = s_manager;
    mgr.blockPool = new ApeFreeList();
    mgr.blockPool->Init(kBlockSize, 0x20, nullptr, false);
    mgr.blockPool->SetName("void ApeProceduralMatrixAnimMgr::Create()");

    ProcAnimCandidates list;
    list.objects.reserve(6000);
    list.groupSizes.reserve(6000);
    ApeTFreeList<ApeGeomInstance>& pool = ApeTListAllocator<ApeGeomInstance>::GetAllocator();
    for (ApeFreeList::Node* n = pool.First(); n; n = n->next) {
        auto* obj = static_cast<ApeGeomInstance*>(ApeFreeList::NodeData(n));
        if (!obj->GetParent())
            CollectProcAnimCandidates(*obj, list);
    }

    auto* nodes = new ApeRenderNodeTable();
    nodes->capacity = uint16_t(list.objects.size() + 0x200);
    nodes->nodes = new ApeRenderNode[nodes->capacity]();
    nodes->bounds = new ApeRenderNodeBounds[nodes->capacity]();
    nodes->count = 0;
    nodes->freeBlock = &FreeBlock;
    mgr.table = nodes;
    g_renderNodeTable = nodes;

    mgr.BuildNodes(list, false);
}

// @func 0x00596770 ApeProceduralMatrixAnimMgr::Destroy
// Releases the nodes from the last one down (their blocks go back to the
// pool), then the table and the pool.
void DestroyProcAnimManager()
{
    ApeProceduralMatrixAnimMgr& mgr = s_manager;
    if (ApeRenderNodeTable* nodes = mgr.table) {
        while (nodes->count != 0)
            ReleaseRenderNode(nodes->nodes[nodes->count - 1].owner->GetRenderNodeIndex());
        delete[] nodes->nodes;
        delete[] nodes->bounds;
        delete nodes;
        mgr.table = nullptr;
        if (g_renderNodeTable == nodes)
            g_renderNodeTable = nullptr;
    }
    mgr.pending.clear();
    if (mgr.blockPool) {
        delete mgr.blockPool;
        mgr.blockPool = nullptr;
    }
}

namespace {

// What the advance job reads: the manager, the frame's time step and the
// view (the console job gets the camera position and near plane).
struct ProcAnimAdvanceParams {
    ApeProceduralMatrixAnimMgr* manager;
    float dt;
    const agl::AglRenderTarget* view;
};

void AdvanceProcAnimKernel(const JobDescriptor& job)
{
    const auto& params = *static_cast<const ProcAnimAdvanceParams*>(job.buffers[0].data);
    ApeProceduralMatrixAnimMgr& mgr = *params.manager;
    ApeRenderNodeTable* nodes = mgr.table;
    const float dt = params.dt;
    const agl::AglRenderTarget* view = params.view;
    for (uint32_t i = 0; i < nodes->count;) {
        ApeRenderNode& head = nodes->nodes[i];
        const ApeRenderNodeBounds& bounds = nodes->bounds[i];
        const uint32_t extra = bounds.groupExtra;
        i += extra + 1;
        if (bounds.flags1C & kRenderNodeBounds_ProcAnimOff)
            continue;
        float step = dt;
        if (!(bounds.flags1C & kRenderNodeBounds_UpdateOffscreen) && view) {
            const Vec3& eye = view->camera.translation;
            const Sphere& s = bounds.sphere;
            const float dx = s.x - eye.x;
            const float dy = s.y - eye.y;
            const float dz = s.z - eye.z;
            const float distSq = dx * dx + dy * dy + dz * dz;
            if (distSq > bounds.linkRadiusSq)
                continue;
            const Vec4& nearPlane = view->frustum.planes[4];
            if (nearPlane.x * s.x + nearPlane.y * s.y + nearPlane.z * s.z + nearPlane.w + s.w < 0.0f)
                continue;
            if (distSq > bounds.fullRateRadiusSq)
                step *= std::fmin((bounds.linkRadius - std::sqrt(distSq)) / kLinkFadeBand, 1.0f);
        }
        mgr.pending.push_back({ &head, step, extra });
    }
}

} // namespace

// @func 0x0059845C ApeProceduralMatrixAnimMgr::Advance
// The console hands the table to SPU jobs in slices of 64 nodes (extended
// to the next group start) with the camera position and near plane; the job
// program is not part of the PPU binary. Here the CPU job kernel checks every
// group and queues it for Apply with its time step: paused groups rest; unless
// they update off screen, groups out of their link radius or behind the
// near plane rest, and in the last 5 units of the radius they slow down
// (the rule the animated lights use with the same radius fields).
void AdvanceProcAnims(float dt)
{
    ApeProceduralMatrixAnimMgr& mgr = s_manager;
    if (!(GetUpdateMasks().render & (1u << mgr.updateMaskBit)))
        return;
    if (!mgr.table)
        return;
    mgr.stepPending = true;
    mgr.pending.clear();

    static const bool registered = (RegisterJobKernel(JobProgram::ProcAnim, AdvanceProcAnimKernel), true);
    (void)registered;
    const ProcAnimAdvanceParams params{ &mgr, dt, agl::GetCurrentView() };
    StartProcAnimJob(&params, nullptr);
}

namespace {

// @func 0x00597C9C ProcessProcAnimEntries
// Runs the queued groups: every node of a group animates; the group start
// then decides the follow-up: hierarchies, and groups that move their
// bounds, have their root refreshed (scaled when the bounds stay, with
// bounds otherwise); a lone object's draw record takes the new transform.
void ProcessProcAnimEntries(const std::vector<ApeProceduralMatrixAnimMgr::Entry>& entries,
                            std::vector<ApeObj*>& scaledRoots, std::vector<ApeObj*>& boundsRoots)
{
    for (const ApeProceduralMatrixAnimMgr::Entry& entry : entries) {
        ApeRenderNode& head = *entry.head;
        RunProcAnim(head, entry.dt);
        const bool updateBounds = (head.procFlags & kRenderNode_UpdateBounds) != 0;
        if (head.procFlags & kRenderNode_Hierarchy) {
            (updateBounds ? boundsRoots : scaledRoots).push_back(head.root);
        } else if (updateBounds) {
            boundsRoots.push_back(head.root);
        } else if (head.visRecord) {
            Matrix34& world = head.visRecord->world;
            const Matrix34& target = *head.field_8C;
            world.xAxis = { target.xAxis.x, target.xAxis.y, target.xAxis.z, world.xAxis.pad };
            world.yAxis = { target.yAxis.x, target.yAxis.y, target.yAxis.z, world.yAxis.pad };
            world.zAxis = { target.zAxis.x, target.zAxis.y, target.zAxis.z, world.zAxis.pad };
            world.translation = { target.translation.x, target.translation.y, target.translation.z,
                                  world.translation.pad };
        }
        for (uint32_t n = 1; n <= entry.extra; ++n)
            RunProcAnim((&head)[n], entry.dt);
    }
}

} // namespace

// @func 0x005981D4 ApeProceduralMatrixAnimMgr::Apply
// Waits for the step Advance started, runs the queued groups and refreshes
// the hierarchies they moved.
void ApplyProcAnims(float /*dt*/)
{
    ApeProceduralMatrixAnimMgr& mgr = s_manager;
    if (!mgr.table || mgr.table->count == 0)
        return;
    if (!(GetUpdateMasks().render & (1u << mgr.updateMaskBit)))
        return;
    if (!mgr.stepPending)
        return;
    mgr.stepPending = false;
    std::vector<ApeObj*> scaledRoots;
    std::vector<ApeObj*> boundsRoots;
    ProcessProcAnimEntries(mgr.pending, scaledRoots, boundsRoots);
    mgr.pending.clear();
    for (ApeObj* root : scaledRoots)
        RefreshProcAnimHierarchyScaled(*root);
    for (ApeObj* root : boundsRoots)
        RefreshProcAnimHierarchy(*root);
}

} // namespace ape::world
