// openTIT - The rope entity (see RopeEntity.h).
#include "sly/entity/RopeEntity.h"

#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/memory/ApeMem.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeTags.h"
#include "sly/entity/ActorDefs.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/Character.h"
#include "sly/components/ComponentHooks.h"
#include "ape/math/ApeMath.h"
#include "sly/game/SlyGame.h"
#include "sly/game/SplineKinds.h"
#include "sly/objects/ChainTuning.h"
#include "sly/objects/EntityPlacements.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sly {
namespace entity {

namespace {
constexpr int kCallbackList_Transform = 0;   // game world callback list of the queued transforms

const ape::Vec3 kZero = {0.0f, 0.0f, 0.0f, 0.0f};   // 0x01164B40
const ape::Vec3 kUp = {0.0f, 1.0f, 0.0f, 0.0f};     // 0x01164B60
const ape::Vec3 kXAxis = {1.0f, 0.0f, 0.0f, 0.0f};  // first row of 0x01164B50

// Spline type names (0x00F65F1C), indexed by EntityDefRope::SplineType().
const char* const kSplineTypeNames[] = {"",      "Path",  "Rail",   "Point", "Pole",  "Chain",
                                        "Rope",  "Zipline", "Swing", "Hang",  "Grind", "Spring",
                                        "Sidle", "Track", "Vehicle", "Stealth", "Crawl"};
// Value of the spline's "Type" tag per spline type (0x00AEB58B).
const uint8_t kSplineTagType[] = {0, 1, 2, 3, 4, 15, 16, 5, 6, 7, 8, 9, 10, 17, 18, 19, 12};

constexpr uint32_t kTagTableType = ape::NameHash("SplineDyn");   // NOTE: tag table type of run-time splines
constexpr uint32_t kTag_Type = ape::NameHash("Type");
constexpr uint32_t kTag_Raycast = ape::NameHash("Raycast");
constexpr uint32_t kTag_89962D6F = ape::NameHash("NoJump");  // NOTE: names unknown for the next three
constexpr uint32_t kTag_8B3AAEC9 = ape::NameHash("oneWay");
constexpr uint32_t kTag_A78B0427 = ape::NameHash("NoRespawn");
constexpr uint32_t kTag_Surface = ape::NameHash("Surface");  // NOTE: carries the rope's surface type

ape::Vec3 Sub(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }
ape::Vec3 Scale(const ape::Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s, 0.0f}; }
float Dot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}

// World position of a point given in an object's space, after bringing the
// object's world transform up to date.
ape::Vec3 ObjectPointToWorld(ape::world::ApeObj* object, const ape::Vec3& local)
{
    (object->GetParent() ? object->GetRoot() : object)->UpdateWorld(false, false);
    const ape::Matrix34& m = object->GetWorld();
    return {local.x * m.xAxis.x + local.y * m.yAxis.x + local.z * m.zAxis.x + m.translation.x,
            local.x * m.xAxis.y + local.y * m.yAxis.y + local.z * m.zAxis.y + m.translation.y,
            local.x * m.xAxis.z + local.y * m.yAxis.z + local.z * m.zAxis.z + m.translation.z, 0.0f};
}

// Which of the definition's `count` prototypes segment `i` (of `segments`)
// uses. The console evaluates it once more for the free end, so the random
// pattern draws segments + 1 numbers.
int SegmentPrototype(int pattern, int count, int i, int segments)
{
    if (count <= 0)
        return 0;
    switch (pattern) {
    case EntityDefRope::kPattern_Loop:
        return i % count;
    case EntityDefRope::kPattern_Hold:
        return std::min(i, count - 1);
    case EntityDefRope::kPattern_PingPong: {
        const int period = std::max(2 * count - 2, 1);
        const int step = i % period;
        return step < count ? step : period - step;
    }
    case EntityDefRope::kPattern_Stretch:
        return int(float(i) * float(count) / float(segments));
    case EntityDefRope::kPattern_EndCap: {
        if (i == 0)
            return 0;
        if (i == segments - 1)
            return count - 1;
        const int first = std::min(count - 1, 1);
        const int last = std::max(count - 2, 0);
        return first + int(float(i - 1) * float(last - first) / float(segments - 2));
    }
    case EntityDefRope::kPattern_Tile: {
        // Distance from the nearer end (unsigned on the console, so the
        // free end past the last segment counts from the start).
        const uint32_t fromEnd = uint32_t(segments - i - 1);
        const uint32_t nearer = std::min(uint32_t(i), fromEnd);
        return int(std::min(nearer, uint32_t(count - 1)));
    }
    case EntityDefRope::kPattern_Random:
        return ape::RandomInt(ape::g_gameRandom, 0, count - 1);
    default:
        return 0;
    }
}
} // namespace

// @func 0x001B9EB8 RopeEntity::RopeEntity
RopeEntity::RopeEntity(const objects::RopeInstanceDesc& desc)
    : Entity(desc), startOffset(desc.field_90), endOffset(desc.field_A0), renderObject(desc.field_B0)
{
    ropeFlags = uint16_t((ropeFlags & ~(kRope_Anchored | kRope_2000 | kRope_1000 | kRope_SharedObject)) |
                         kRope_8000 | kRope_Pending | ((desc.field_B8 & 1) ? kRope_1000 : 0));
    const auto* ropeDef = static_cast<const EntityDefRope*>(def);
    if (!ropeDef || ropeDef->SegmentDefCount() == 0)
        return;

    // The start: the description's position, or the start offset on the
    // source object.
    ape::Vec3 start = {desc.transform.translation.x, desc.transform.translation.y, desc.transform.translation.z,
                       0.0f};
    if (desc.sourceObject)
        start = ObjectPointToWorld(desc.sourceObject, startOffset);

    // The end: the end object's point (the rope keeps that object and marks
    // it as its own unless another rope already did).
    ape::Vec3 end = kZero;
    if (renderObject) {
        renderObject->AddRef();
        const bool claimed = reinterpret_cast<uintptr_t>(renderObject->field_114) == kObjectTag &&
                             renderObject->field_118;
        if (!claimed) {
            renderObject->field_118 = this;
            renderObject->field_114 = reinterpret_cast<void*>(uintptr_t(kObjectTag));
        }
        end = ObjectPointToWorld(renderObject, endOffset);
        ropeFlags |= kRope_Anchored;
    }

    // Segment count: the description's, else enough segments to span an
    // anchored rope, else the definition's (or the tuning default) hanging
    // straight down.
    const float segmentLength = ropeDef->segmentLength;
    const int32_t descCount = int32_t(desc.field_B4);
    int count;
    if (ropeFlags & kRope_Anchored) {
        if (descCount > 0) {
            count = descCount;
        } else {
            const float distance = std::sqrt(Dot(Sub(end, start), Sub(end, start)));
            count = std::max(int(distance / segmentLength + 0.5f), 1);
        }
    } else {
        count = descCount > 0 ? descCount
                              : (ropeDef->numSegments > 0 ? ropeDef->numSegments : objects::g_ropeNSegsDefault.Get());
        end = Sub(start, Scale(kUp, float(uint16_t(count)) * segmentLength));
    }
    segmentCount = uint16_t(count);
    if (desc.sourceObject)
        Position() = {(start.x + end.x) * 0.5f, (start.y + end.y) * 0.5f, (start.z + end.z) * 0.5f,
                      Position().pad};

    const size_t segmentBytes = (size_t(segmentCount) + 1) * sizeof(Segment);
    segments = static_cast<Segment*>(ape::MemAlloc(segmentBytes, ape::kMemClass_Default, 16));
    std::memset(static_cast<void*>(segments), 0, segmentBytes);

    // The spline the rope is drawn along: "Spline_<type>_<name>", one point
    // per segment end, tangents left alone.
    const uint8_t splineType = ropeDef->SplineType();
    char splineName[0x110];
    std::snprintf(splineName, sizeof(splineName), "Spline_%s_%s",
                  splineType < sizeof(kSplineTypeNames) / sizeof(kSplineTypeNames[0]) ? kSplineTypeNames[splineType]
                                                                                       : "",
                  desc.name ? desc.name : "");
    ape::world::ApeSplineDefHeader header{};
    ape::StrNCopy(header.name, splineName, 0x1F);
    header.flags |= 2;
    header.numPoints = uint16_t(segmentCount + 1);
    splineDef = ape::world::ApeTDefList<ape::world::ApeSplineDef>::Create();
    splineDef->InitFromHeader(header);

    // The rope's frame: Y along the rope towards the start, X across it
    // (world up, else the entity's object, else world X), Z completing it.
    const float handleLength = objects::g_ropeSplineHandleLen.Get() * segmentLength;
    ape::Vec3 along = Sub(start, end);
    if (Dot(along, along) < 1e-5f)
        along = kUp;
    ape::Vec3 across = Cross(along, kUp);
    if (Dot(across, across) < 1e-5f) {
        if (!object) {
            across = kXAxis;
        } else {
            across = Cross(kUp, object->GetWorld().zAxis);
            if (Dot(across, across) < 1e-5f)
                across = Cross(kUp, Scale(object->GetWorld().yAxis, -1.0f));
        }
    }
    ape::Matrix34 frame;
    frame.xAxis = across;
    frame.yAxis = along;
    frame.zAxis = Cross(across, along);
    frame.translation = start;
    ape::Matrix34NormalizeAxes(frame);
    const float step = Dot(frame.yAxis, Sub(frame.translation, end)) / float(segmentCount);

    ape::SplinePoint* points = splineDef->m_spline.GetPoints();
    for (uint32_t i = 0; i <= segmentCount; ++i) {
        const int prototype = SegmentPrototype(ropeDef->Pattern(), ropeDef->SegmentDefCount(), int(i), segmentCount);
        Segment& segment = segments[i];
        segment.xAxis = frame.xAxis;
        segment.axis = frame.yAxis;
        segment.zAxis = frame.zAxis;
        segment.position = frame.translation;
        if (i < segmentCount) {
            segment.object = ape::world::CreateGeomInstance(ropeDef->segmentDefs[prototype], false);
            if (segment.object) {
                segment.object->SetName(ape::TempFormat("%s_S%02d", desc.name, i), true);
                segment.object->SetLocalTransform(frame);
            }
        }
        ape::SplinePoint& point = points[i];
        point.position = frame.translation;
        point.inTangent = i != 0 ? Scale(frame.yAxis, handleLength) : kZero;
        point.outTangent = i < segmentCount ? Scale(frame.yAxis, -handleLength) : kZero;
        frame.translation = Sub(frame.translation, Scale(frame.yAxis, step));
    }
    splineDef->UpdateBounds(false);
    splineDef->m_spline.SetLength(float(segmentCount) * segmentLength);

    // The spline instance, tagged with the rope's spline settings.
    const TagParam tags[6] = {
        {kTag_Type, splineType < sizeof(kSplineTagType) ? kSplineTagType[splineType] : 0u, 0},
        {kTag_Raycast, desc.field_BC ? 1u : 0u, 0},
        {kTag_89962D6F, desc.field_B9, 0},
        {kTag_8B3AAEC9, desc.field_BB, 0},
        {kTag_A78B0427, desc.field_BA, 0},
        {kTag_Surface, ropeDef->SurfaceType(), 0},
    };
    ape::world::ApeTagData* tagData = CreateTagData(ape::HashNameNoCase(splineName), kTagTableType, 6, tags);
    spline = CreateSplineInstance(splineDef, tagData);
    if (tagData)
        tagData->Release();
    if (spline) {
        spline->field_114 = reinterpret_cast<void*>(uintptr_t(kObjectTag));
        spline->field_118 = this;
    }
}

// @func 0x001BD540 RopeEntity::RecloneSpline
void RopeEntity::RecloneSpline()
{
    ape::world::ApeObj* old = spline;
    spline = old->Clone(5);
    if (old)
        old->Release();
    if (spline) {
        static_cast<ape::world::ApeSplineInstance*>(spline)->SetKind(uint8_t(SplineKindOf(*spline)));
        spline->field_118 = this;
        spline->field_114 = reinterpret_cast<void*>(uintptr_t(kObjectTag));
    }
}

// @func 0x001BB9B0 RopeEntity::~RopeEntity
// @func 0x001BBBC8 RopeEntity::~RopeEntity (deleting)
RopeEntity::~RopeEntity()
{
    if (splineDef) {
        if (spline)
            spline->Release();
        spline = nullptr;
        splineDef->Release();
        splineDef = nullptr;
        for (uint16_t i = 0; i < segmentCount; ++i) {
            if (segments[i].object)
                segments[i].object->Release();
            segments[i].object = nullptr;
        }
        ape::MemFree(segments, 0);
        if (renderObject) {
            if (!(ropeFlags & kRope_SharedObject)) {
                if (ape::world::ApeObj* parent = renderObject->GetParent())
                    parent->DetachChild(renderObject);
                // Forget the rope as the object's owner.
                const bool tagged = reinterpret_cast<uintptr_t>(renderObject->field_114) == kObjectTag;
                if (tagged && renderObject->field_118 == this) {
                    renderObject->field_118 = nullptr;
                    renderObject->field_114 = reinterpret_cast<void*>(uintptr_t(kObjectTag));
                }
            }
            renderObject->Release();
        }
    }
    if (solver) {
        ape::MemFree(solver->nodes, 0);
        delete solver;
    }
    if (g_game)
        g_game->RemoveCallback(kCallbackList_Transform, this, this);
}

// @func 0x001BD10C RopeEntity::PostUpdate
bool RopeEntity::PostUpdate(float dt)
{
    if (objects::g_ropeUpdateMode.Get() & 3)
        Simulate(dt);
    ropeFlags &= ~kRope_Pending;
    return true;
}

// @func 0x001BBC10 RopeEntity::Release
bool RopeEntity::Release(bool kill)
{
    return Entity::Release(kill);
}

// @func 0x001BD168 RopeEntity::UpdateTransform
// NOTE: the console first waits for the solver job (busy word 0x01042500);
// the port's solver runs synchronously.
void RopeEntity::UpdateTransform(float dt)
{
    (void)dt;
    if (objects::g_ropeUpdateMode.Get() == 3)
        ApplySolver();
}

// @func 0x001BD1E0 RopeEntity::SetVisible
void RopeEntity::SetVisible(bool visible, bool immediate, bool children, bool components)
{
    Entity::SetVisible(visible, immediate, children, components);
    for (uint16_t i = 0; i < segmentCount; ++i)
        if (segments[i].object)
            segments[i].object->SetVisible(visible, immediate);
}

// @func 0x001BD2B0 RopeEntity::SetSegmentsSlot13
void RopeEntity::SetSegmentsSlot13(uint8_t value, bool recurse)
{
    for (uint16_t i = 0; i < segmentCount; ++i)
        if (segments[i].object)
            segments[i].object->VirtualSlot13(value, recurse);
}

// @func 0x001BD370 RopeEntity::PushSegment
void RopeEntity::PushSegment(const ape::Vec3& impulse, float along)
{
    const int index = std::min(int(along * float(segmentCount) + 0.5f), int(segmentCount) - 1);
    Segment& segment = segments[index];
    const ape::Vec3& axis = segment.axis;
    const float alongAxis = axis.x * impulse.x + axis.y * impulse.y + axis.z * impulse.z;
    segment.push.x += impulse.x - axis.x * alongAxis;
    segment.push.y += impulse.y - axis.y * alongAxis;
    segment.push.z += impulse.z - axis.z * alongAxis;
}

// @func 0x001BD450 RopeEntity::SetRopeObjectVisible
void RopeEntity::SetRopeObjectVisible(bool visible)
{
    if (spline)
        spline->SetVisible(visible, false);
}

// @func 0x001BD4A0 RopeEntity::IsRopeObjectVisible
bool RopeEntity::IsRopeObjectVisible() const
{
    return spline && spline->IsVisible();
}

// @func 0x001BD4CC RopeEntity::SetRenderObjectVisible
void RopeEntity::SetRenderObjectVisible(bool visible)
{
    if (renderObject)
        renderObject->SetVisible(visible, true);
}

// @func 0x001BD51C RopeEntity::SegmentAt
RopeEntity::Segment& RopeEntity::SegmentAt(int index)
{
    return segments[index];
}

namespace {
// One sub step loop of the rope solver over `job` (0x001BC0F0; the console
// copies the nodes into a scratch buffer, the port works in place). Springs
// along each segment (stiffer when stretched or compressed as tuned) with
// damping along the segment, then gravity and wind, pinned ends held,
// semi-implicit integration with world damping, and the node directions
// and distances refreshed for the next step.
// @func 0x001BC0F0 StepRopeSolver
void StepRopeSolver(RopeEntity::SolverJob& job)
{
    using Node = RopeEntity::SolverNode;
    Node* nodes = job.nodes;
    const uint32_t count = job.segmentCount;
    for (uint32_t step = 0; step < job.steps; ++step) {
        for (uint32_t i = 0; i < count; ++i) {
            Node& a = nodes[i];
            Node& b = nodes[i + 1];
            const ape::Vec3& dir = a.direction;
            const float stretch = Dot(Sub(b.position, a.position), dir) - job.segmentLength;
            const float spring = stretch * (stretch >= 0.0f ? job.springStretched : job.springCompressed);
            const float closing = Dot(Sub(b.velocity, a.velocity), dir);
            const ape::Vec3 damping = Scale(dir, closing * job.dampingLocal);
            const float massA = a.Mass();
            const float massB = b.Mass();
            a.force = {a.force.x + dir.x * spring + damping.x * massA, a.force.y + dir.y * spring + damping.y * massA,
                       a.force.z + dir.z * spring + damping.z * massA, massA};
            b.force = {b.force.x - dir.x * spring - damping.x * massB, b.force.y - dir.y * spring - damping.y * massB,
                       b.force.z - dir.z * spring - damping.z * massB, massB};
        }
        for (uint32_t i = 0; i <= count; ++i) {
            Node& n = nodes[i];
            const float mass = n.Mass();
            n.force.x += job.gravity.x * mass + job.wind.x;
            n.force.y += job.gravity.y * mass + job.wind.y;
            n.force.z += job.gravity.z * mass + job.wind.z;
        }
        if (job.startPinned)
            nodes[0].force = {0.0f, 0.0f, 0.0f, 1.0f};
        if (job.endPinned)
            nodes[count].force = {0.0f, 0.0f, 0.0f, 1.0f};
        for (uint32_t i = 0; i <= count; ++i) {
            Node& n = nodes[i];
            const float invMass = 1.0f / n.Mass();
            ape::Vec3 v = {n.velocity.x + n.force.x * invMass, n.velocity.y + n.force.y * invMass,
                           n.velocity.z + n.force.z * invMass, n.velocity.pad};
            v.x -= v.x * job.dampingWorld;
            v.y -= v.y * job.dampingWorld;
            v.z -= v.z * job.dampingWorld;
            n.velocity = v;
            n.force.x = n.force.y = n.force.z = 0.0f;
            n.position.x += v.x * job.stepTime;
            n.position.y += v.y * job.stepTime;
            n.position.z += v.z * job.stepTime;
        }
        for (uint32_t i = 0; i < count; ++i) {
            ape::Vec3 d = Sub(nodes[i + 1].position, nodes[i].position);
            const float length = std::sqrt(Dot(d, d));
            if (length >= 1e-5f)
                d = Scale(d, 1.0f / length);
            nodes[i].direction = {d.x, d.y, d.z, length};
        }
    }
}

// @func 0x00456F98 StartRopeSolverJob
// The console sends the job block to the SPU rope solver program (the
// waiting caller or the queued UpdateTransform picks the result up). The PC
// runs the same sub step loop on the calling thread.
void StartRopeSolverJob(RopeEntity::SolverJob& job)
{
    StepRopeSolver(job);
}

// Rider weight added to the nodes either side of a character on the rope.
constexpr float kRiderMass = 100.0f;
// Character states that let a rider shake the rope: on a spline (layer 0)
// and moving along it (layer 1). NOTE: names of the states are guesses.
constexpr uint8_t kCharState_OnSpline = 3;
constexpr uint8_t kCharSubState_Moving = 2;
} // namespace

// @func 0x001BC5C8 RopeEntity::Simulate
// NOTE: the console builds the job on the frame stack each frame and runs it
// on the PPU (mode 1) or as an SPU job (2: waited for, 3: taken over by the
// queued UpdateTransform); the port always solves at once.
void RopeEntity::Simulate(float dt)
{
    if (dt < 1e-5f || !splineDef)
        return;
    const auto* ropeDef = static_cast<const EntityDefRope*>(def);

    // Characters riding the rope: where along it (in segments), -1 if not.
    const int playerCount = g_game->localPlayerCount;
    float riderAt[SlyGame::kMaxPlayers];
    int riders = 0;
    for (int p = 0; p < playerCount; ++p) {
        riderAt[p] = -1.0f;
        auto* character = static_cast<Character*>(g_game->Player(p).character);
        if (!character || !character->HasTypeBit(3) || character->GetState(0) != kCharState_OnSpline)
            continue;
        float t = 0.0f;
        if (character->AttachedSpline(&t, nullptr, nullptr) != spline)
            continue;
        riderAt[p] = t * float(segmentCount);
        ++riders;
    }

    const int32_t mode = objects::g_ropeUpdateMode.Get();
    // Mode bit 2: idle ropes (no rider, no update requested) sleep.
    if ((mode & 4) && !(ropeFlags & kRope_Pending) && riders == 0)
        return;

    if (!solver)
        solver = new SolverJob();
    SolverJob& job = *solver;
    if (!job.nodes || job.segmentCount != segmentCount) {
        ape::MemFree(job.nodes, 0);
        job.nodes = static_cast<SolverNode*>(
            ape::MemAlloc((size_t(segmentCount) + 1) * sizeof(SolverNode), ape::kMemClass_Default, 16));
    }
    std::memset(static_cast<void*>(job.nodes), 0, (size_t(segmentCount) + 1) * sizeof(SolverNode));
    job.segmentCount = segmentCount;
    job.steps = uint32_t(std::max(int(dt * float(objects::g_ropeSolverFreqMin.Get()) + 0.5f), 1));
    job.startPinned = (ropeFlags & kRope_StartPinned) != 0;
    job.endPinned = (ropeFlags & kRope_Anchored) != 0;
    job.stepTime = dt / float(job.steps);
    job.segmentLength = ropeDef->segmentLength;
    job.springStretched = ropeDef->springRetract;
    job.springCompressed = ropeDef->springExtend;
    job.dampingLocal = ropeDef->dampingLocal;
    job.dampingWorld = ropeDef->dampingWorld;
    for (uint32_t i = 0; i <= segmentCount; ++i) {
        SolverNode& node = job.nodes[i];
        node.position = segments[i].position;
        node.velocity = segments[i].push;
        node.direction = {-segments[i].axis.x, -segments[i].axis.y, -segments[i].axis.z, 1.0f};
        node.force.pad = ropeDef->segmentMass;
    }

    ape::Vec3 gravity = kZero;
    if (!(ropeFlags & kRope_NoGravity))
        gravity = Scale(components::PhysicsWorldGravity(), objects::g_ropeGravityScalar.Get());
    job.gravity = Scale(gravity, job.stepTime);

    // Riders weigh the rope down and shake it with their footsteps (their
    // facing times the footstep scalar, flipped while bit 0x20000000 is
    // set), or with their weight when not walking along it.
    const float* footstep = objects::g_ropeFootstepScalar.Get();
    for (int p = 0; p < playerCount; ++p) {
        const float at = riderAt[p];
        if (!(at >= 0.0f))
            continue;
        const int index = int(at);
        const float frac = at - float(index);
        const float near = 1.0f - frac;
        auto* character = static_cast<Character*>(g_game->Player(p).character);
        job.nodes[index].Mass() += near * kRiderMass;
        if (uint32_t(index) < segmentCount)
            job.nodes[index + 1].Mass() += frac * kRiderMass;
        if (!(character->classBits & 0x30000000u))
            continue;
        ape::Vec3 impulse;
        if (character->GetState(0) == kCharState_OnSpline && character->GetState(1) == kCharSubState_Moving) {
            const float sign = (character->classBits & 0x20000000u) ? -1.0f : 1.0f;
            impulse = Scale(character->transform.xAxis, footstep[1] * sign);
        } else {
            impulse = Scale(gravity, footstep[0]);
        }
        SolverNode& a = job.nodes[index];
        const float wa = near * kRiderMass / a.Mass();
        a.velocity = {a.velocity.x + impulse.x * wa, a.velocity.y + impulse.y * wa, a.velocity.z + impulse.z * wa, 0.0f};
        if (uint32_t(index) < segmentCount) {
            SolverNode& b = job.nodes[index + 1];
            const float wb = frac * kRiderMass / b.Mass();
            b.velocity = {b.velocity.x + impulse.x * wb, b.velocity.y + impulse.y * wb, b.velocity.z + impulse.z * wb,
                          b.velocity.pad};
        }
    }

    // Pinned ends move straight to where their holder is.
    if (ropeFlags & kRope_StartPinned) {
        const ape::Matrix34& holder = object ? object->GetWorld() : transform;
        ape::Vec3 target;
        ape::Matrix34TransformPoint(target, startOffset, holder);
        job.nodes[0].velocity = Scale(Sub(target, job.nodes[0].position), 1.0f / dt);
    }
    if ((ropeFlags & kRope_Anchored) && renderObject) {
        ape::Vec3 target;
        ape::Matrix34TransformPoint(target, endOffset, renderObject->GetWorld());
        SolverNode& end = job.nodes[segmentCount];
        end.velocity = Scale(Sub(target, end.position), 1.0f / dt);
    }

    // Wind: a sum of three sines of the game time, blowing along the wind
    // heading.
    const float time = g_game->TimeInState(0);
    const float* freq = objects::g_ropeWindFreq.Get();
    const float* magnitude = objects::g_ropeWindMagnitude.Get();
    float strength = 0.0f;
    for (int i = 0; i < 3; ++i)
        strength += magnitude[i] * (ape::FastSin(time * freq[i]) * 0.5f + 0.5f);
    const float heading = objects::g_ropeWindHeading.Get() * 0.017453292f;
    job.wind = {ape::FastCos(heading) * strength * job.stepTime, 0.0f, ape::FastSin(heading) * strength * job.stepTime,
                0.0f};

    // Mode 1 solves on the game thread, modes 2 and 3 start the solver job.
    if ((mode & 3) == 1)
        StepRopeSolver(job);
    else
        StartRopeSolverJob(job);
    if ((mode & 3) == 3)
        g_game->AddCallback(kCallbackList_Transform, reinterpret_cast<void*>(&RopeQueuedUpdateTransform), this, this);
    else
        ApplySolver();
}

// @func 0x001BBC40 RopeEntity::ApplySolver
void RopeEntity::ApplySolver()
{
    if (!solver || !solver->nodes)
        return;
    const auto* ropeDef = static_cast<const EntityDefRope*>(def);
    const SolverNode* nodes = solver->nodes;
    ape::SplinePoint* points = splineDef->m_spline.GetPoints();
    const float handle = objects::g_ropeSplineHandleLen.Get();
    float length = 0.0f;
    for (uint32_t i = 0; i <= segmentCount; ++i) {
        const SolverNode& node = nodes[i];
        Segment& segment = segments[i];
        segment.position = {node.position.x, node.position.y, node.position.z, segment.position.pad};
        segment.push = {node.velocity.x, node.velocity.y, node.velocity.z, segment.push.pad};
        if (i < segmentCount) {
            // Rebuild the frame around the new direction, keeping the old Z.
            segment.axis = {-node.direction.x, -node.direction.y, -node.direction.z, segment.axis.pad};
            segment.xAxis = Cross(segment.axis, segment.zAxis);
            segment.zAxis = Cross(segment.xAxis, segment.axis);
            ape::Matrix34& frame = *reinterpret_cast<ape::Matrix34*>(&segment);
            ape::Matrix34NormalizeAxes(frame);
            // The geometry hangs from the top, inset by the thickness and
            // half the spacing, stretched to the node distance.
            ape::Matrix34 local;
            local.xAxis = segment.xAxis;
            local.yAxis = segment.axis;
            local.zAxis = segment.zAxis;
            local.translation = Sub(Sub(segment.position, Scale(segment.zAxis, ropeDef->thickness)),
                                    Scale(segment.axis, ropeDef->spacingHalf));
            segment.object->SetLocalTransform(local);
            const ape::Vec3 scale = {ropeDef->segmentScale.x,
                                     ropeDef->segmentScale.y * const_cast<SolverNode&>(node).Length() / ropeDef->segmentLength,
                                     ropeDef->segmentScale.z, 0.0f};
            segment.object->SetScale(scale, false);
        }
        ape::SplinePoint& point = points[i];
        point.position = node.position;
        if (i != 0) {
            const SolverNode& prev = nodes[i - 1];
            point.inTangent = Scale(prev.direction, -prev.direction.pad * handle);
        } else {
            point.inTangent = kZero;
        }
        point.outTangent = i < segmentCount ? Scale(node.direction, node.direction.pad * handle) : kZero;
        length += node.direction.pad;
    }
    splineDef->m_spline.SetLength(length);
    splineDef->UpdateBounds(true);
    if (object) {
        const ape::Vec3& a = segments[0].position;
        const ape::Vec3& b = segments[segmentCount].position;
        Position() = {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f, Position().pad};
    }
}

// @func 0x001BD614 RopeQueuedUpdateTransform
void RopeQueuedUpdateTransform(void* owner, Entity* rope, float dt)
{
    (void)owner;
    rope->UpdateTransform(dt);
}

} // namespace entity
} // namespace sly
