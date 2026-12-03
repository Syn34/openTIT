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

constexpr uint32_t kTagTableType = 0xBDE4F0E8u;   // NOTE: tag table type of run-time splines
constexpr uint32_t kTag_Type = 0x0027873Au;       // "Type"
constexpr uint32_t kTag_Raycast = 0x65AF9A49u;    // "Raycast"
constexpr uint32_t kTag_89962D6F = 0x89962D6Fu;   // NOTE: names unknown for the next three
constexpr uint32_t kTag_8B3AAEC9 = 0x8B3AAEC9u;
constexpr uint32_t kTag_A78B0427 = 0xA78B0427u;
constexpr uint32_t kTag_Surface = 0xBC54788Du;    // NOTE: carries the rope's surface type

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
    if (g_game)
        g_game->RemoveCallback(kCallbackList_Transform, this, this);
}

// @func 0x001BD10C RopeEntity::PostUpdate
bool RopeEntity::PostUpdate(float dt)
{
    (void)dt;
    if (objects::g_ropeUpdateMode.Get() & 3)
        Simulate();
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

// TODO(0x001BC5C8 RopeEntity::Simulate)
void RopeEntity::Simulate() {}
// TODO(0x001BBC40 RopeEntity::ApplySolver)
void RopeEntity::ApplySolver() {}

// @func 0x001BD614 RopeQueuedUpdateTransform
void RopeQueuedUpdateTransform(void* owner, Entity* rope)
{
    (void)owner;
    rope->UpdateTransform();
}

} // namespace entity
} // namespace sly
