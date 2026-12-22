// hkp3AxisSweep; see hk3AxisSweep.h.
#include "middleware/havok/hk3AxisSweep.h"

#include <algorithm>
#include <functional>
#include <map>
#include <set>

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkCollidable.h"

namespace hk {

namespace {

constexpr float kMax16 = 65532.0f;        // largest start coordinate
constexpr float kMax32 = 2147352576.0f;   // the same in the 32-bit frame
constexpr int k32To16Shift = 15;

float component(const Vector4& v, int axis) { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; }
void setComponent(Vector4& v, int axis, float value) { (axis == 0 ? v.x : axis == 1 ? v.y : v.z) = value; }

Vector4 inverseOf(const Vector4& v) { return {1.0f / v.x, 1.0f / v.y, 1.0f / v.z, 0.0f}; }
Vector4 xyz(const Vector4& v) { return {v.x, v.y, v.z, 0.0f}; }

// (position + offset) * scale, kept inside 0..limit.
float toGrid(float position, float offset, float scale, float limit)
{
    return std::clamp((position + offset) * scale, 0.0f, limit);
}

} // namespace

// Collects the pairs that begin and end while points change places. A pair that does
// both within one update never really changed, and is dropped.
class ThreeAxisSweep::PairChanges {
public:
    void began(TypedBroadPhaseHandle* a, TypedBroadPhaseHandle* b) { note(a, b, +1); }
    void ended(TypedBroadPhaseHandle* a, TypedBroadPhaseHandle* b) { note(a, b, -1); }

    void report(Pairs& newPairs, Pairs& delPairs) const
    {
        for (const BroadPhaseHandlePair& pair : m_order) {
            const int change = m_change.at(key(pair.a, pair.b));
            if (change > 0)
                newPairs.push_back(pair);
            else if (change < 0)
                delPairs.push_back(pair);
        }
    }

private:
    using Key = std::pair<TypedBroadPhaseHandle*, TypedBroadPhaseHandle*>;
    static Key key(TypedBroadPhaseHandle* a, TypedBroadPhaseHandle* b)
    {
        return std::less<TypedBroadPhaseHandle*>()(a, b) ? Key(a, b) : Key(b, a);
    }
    void note(TypedBroadPhaseHandle* a, TypedBroadPhaseHandle* b, int change)
    {
        const auto [entry, isNew] = m_change.try_emplace(key(a, b), 0);
        if (isNew)
            m_order.push_back({a, b});
        entry->second += change;
    }

    std::map<Key, int> m_change;
    Pairs m_order;
};

// --- set-up -----------------------------------------------------------------------------------

// @func 0x008752D8 hkp3AxisSweep::hkp3AxisSweep (create function)
ThreeAxisSweep::ThreeAxisSweep(const Vector4& worldMin, const Vector4& worldMax)
    : BroadPhaseBase(0, 0xE0, 0x101B), m_worldMin(worldMin), m_worldMax(worldMax), m_nodes(1)
{
    const Vector4 size = xyz(worldMax - worldMin);
    const Vector4 offsetLow = xyz(worldMin * -1.0f);
    const Vector4 scale = inverseOf(size) * kMax32;
    set32BitOffsetAndScale(offsetLow, offsetLow + inverseOf(scale), scale);
}

// @func 0x0086AAD8 hkp3AxisSweep::~hkp3AxisSweep
// @func 0x0086BA40 hkp3AxisSweep::~hkp3AxisSweep (deleting)
ThreeAxisSweep::~ThreeAxisSweep() = default;

// The 32-bit frame is given; the coarser one of the lists follows from it.
// @func 0x00868400 hkp3AxisSweep::set32BitOffsetAndScale
void ThreeAxisSweep::set32BitOffsetAndScale(const Vector4& offsetLow, const Vector4& offsetHigh, const Vector4& scale)
{
    m_offsetLow32 = offsetLow;
    m_offsetHigh32 = offsetHigh;
    m_scale32 = scale;
    const Vector4 size = xyz(m_worldMax - m_worldMin);
    m_offsetLow16 = xyz(offsetLow);
    m_offsetHigh16 = m_offsetLow16 + size * (1.0f / kMax16);
    m_scale16 = inverseOf(size) * kMax16;
}

const BroadPhaseAabbCacheQueries* ThreeAxisSweep::getCapabilityDelegate(std::uint32_t capability) const
{
    constexpr std::uint32_t kCapabilities = 0x101B;
    return (kCapabilities & capability) ? this : nullptr;
}

void ThreeAxisSweep::getExtents(Vector4& worldMinOut, Vector4& worldMaxOut) const
{
    worldMinOut = m_offsetLow32;
    worldMaxOut = m_offsetHigh32;
}

// @func 0x00868318 hkp3AxisSweep::getContentAabb
void ThreeAxisSweep::getContentAabb(Vector4& minOut, Vector4& maxOut) const
{
    minOut = m_offsetLow16 * -1.0f;
    maxOut = minOut + inverseOf(m_scale16) * kMax16;
}

// --- coordinates --------------------------------------------------------------------------------

ThreeAxisSweep::QuantizedBox ThreeAxisSweep::quantize(const Aabb& aabb) const
{
    QuantizedBox box;
    for (int i = 0; i < 3; ++i) {
        const float scale = component(m_scale16, i);
        box.min[i] = std::uint16_t(int(toGrid(component(aabb.min, i), component(m_offsetLow16, i), scale, kMax16)) & ~1);
        box.max[i] = std::uint16_t(int(toGrid(component(aabb.max, i), component(m_offsetHigh16, i), scale, kMax16)) | 1);
    }
    return box;
}

ThreeAxisSweep::QuantizedBox ThreeAxisSweep::quantize(const BoundingVolumeData& aabb)
{
    QuantizedBox box;
    for (int i = 0; i < 3; ++i) {
        box.min[i] = std::uint16_t((aabb.min[i] >> k32To16Shift) & 0xFFFE);
        const std::uint32_t max = aabb.max[i] >> k32To16Shift;
        box.max[i] = std::uint16_t(max == 0xFFFF ? max : (max + 1) | 1);   // rounded up
    }
    return box;
}

BoundingVolumeData ThreeAxisSweep::toInteger(const Aabb& aabb) const
{
    BoundingVolumeData box{};
    for (int i = 0; i < 3; ++i) {
        const float scale = component(m_scale32, i);
        box.min[i] = std::uint32_t(toGrid(component(aabb.min, i), component(m_offsetLow32, i), scale, kMax32));
        box.max[i] = std::uint32_t(toGrid(component(aabb.max, i), component(m_offsetHigh32, i), scale, kMax32));
    }
    return box;
}

Aabb ThreeAxisSweep::boxOf(const Node& node) const
{
    Aabb box;
    for (int i = 0; i < 3; ++i) {
        const float unit = 1.0f / component(m_scale16, i);
        setComponent(box.min, i, float(m_axes[i][node.min[i]].value) * unit - component(m_offsetLow16, i));
        setComponent(box.max, i, float(m_axes[i][node.max[i]].value) * unit - component(m_offsetLow16, i));
    }
    return box;
}

// @func 0x0086C670 hkp3AxisSweep::getAabb
void ThreeAxisSweep::getAabb(const TypedBroadPhaseHandle& object, Aabb& aabbOut) const
{
    aabbOut = boxOf(m_nodes[object.id]);
}

// @func 0x0086C878 hkp3AxisSweep::getAllAabbs
void ThreeAxisSweep::getAllAabbs(std::vector<Aabb>& out) const
{
    out.clear();
    for (std::size_t i = 1; i < m_nodes.size(); ++i)
        out.push_back(boxOf(m_nodes[i]));
}

// The list positions order just like the coordinates do.
bool ThreeAxisSweep::overlap(const Node& a, const Node& b)
{
    for (int i = 0; i < 3; ++i) {
        if (a.min[i] > b.max[i] || b.min[i] > a.max[i])
            return false;
    }
    return true;
}

// @func 0x00868268 hkp3AxisSweep::areAabbsOverlapping
bool ThreeAxisSweep::areAabbsOverlapping(const TypedBroadPhaseHandle& a, const TypedBroadPhaseHandle& b) const
{
    return overlap(m_nodes[a.id], m_nodes[b.id]);
}

// --- objects --------------------------------------------------------------------------------------

void ThreeAxisSweep::renumberPoints(int axis, std::size_t first)
{
    for (std::size_t i = first; i < m_axes[axis].size(); ++i)
        pointIndex(m_axes[axis][i], axis) = std::uint16_t(i);
}

void ThreeAxisSweep::insert(TypedBroadPhaseHandle* object, const QuantizedBox& box)
{
    object->id = std::uint32_t(m_nodes.size());
    m_nodes.emplace_back();
    m_nodes.back().handle = object;
    for (int axis = 0; axis < 3; ++axis) {
        Axis& list = m_axes[axis];
        const EndPoint min{box.min[axis], std::uint16_t(object->id)};
        const EndPoint max{box.max[axis], std::uint16_t(object->id)};
        const auto at = list.insert(std::lower_bound(list.begin(), list.end(), min), min);
        const std::size_t first = std::size_t(at - list.begin());
        list.insert(std::lower_bound(at, list.end(), max), max);
        renumberPoints(axis, first);
    }
}

// A few objects are inserted one by one, a large batch is appended and sorted in once.
// @func 0x0086AD48 hkAlgorithm::quickSortRecursive (hkpBpEndPoint, by value)
// @func 0x0086B398 hkAlgorithm::quickSortRecursive (hkpBpEndPoint, by value and node)
void ThreeAxisSweep::addQuantized(TypedBroadPhaseHandle* const* objects, const QuantizedBox* boxes, int numObjects,
                                  Pairs& newPairs)
{
    constexpr int kBatchThreshold = 8;
    if (numObjects < kBatchThreshold) {
        for (int i = 0; i < numObjects; ++i)
            insert(objects[i], boxes[i]);
    } else {
        for (int i = 0; i < numObjects; ++i) {
            const auto id = std::uint16_t(m_nodes.size());
            objects[i]->id = id;
            m_nodes.emplace_back();
            m_nodes.back().handle = objects[i];
            for (int axis = 0; axis < 3; ++axis) {
                m_axes[axis].push_back({boxes[i].min[axis], id});
                m_axes[axis].push_back({boxes[i].max[axis], id});
            }
        }
        for (int axis = 0; axis < 3; ++axis) {
            std::sort(m_axes[axis].begin(), m_axes[axis].end());
            renumberPoints(axis);
        }
    }
    // Each new object against everything numbered before it.
    for (int i = 0; i < numObjects; ++i) {
        const Node& node = m_nodes[objects[i]->id];
        for (std::uint32_t other = 1; other < objects[i]->id; ++other) {
            if (overlap(node, m_nodes[other]))
                newPairs.push_back({objects[i], m_nodes[other].handle});
        }
    }
}

// @func 0x00868120 hkp3AxisSweep::addObject
void ThreeAxisSweep::addObject(TypedBroadPhaseHandle* object, const Aabb& aabb, Pairs& newPairs)
{
    addObject(object, toInteger(aabb), newPairs);
}

// @func 0x0086E350 hkp3AxisSweep::addObject (integer box)
void ThreeAxisSweep::addObject(TypedBroadPhaseHandle* object, const BoundingVolumeData& aabb, Pairs& newPairs)
{
    const QuantizedBox box = quantize(aabb);
    addQuantized(&object, &box, 1, newPairs);
}

// @func 0x00870218 hkp3AxisSweep::addObjects
void ThreeAxisSweep::addObjects(TypedBroadPhaseHandle* const* objects, const Aabb* aabbs, int numObjects,
                                Pairs& newPairs)
{
    std::vector<QuantizedBox> boxes;
    for (int i = 0; i < numObjects; ++i)
        boxes.push_back(quantize(aabbs[i]));
    addQuantized(objects, boxes.data(), numObjects, newPairs);
}

// @func 0x0086F440 hkp3AxisSweep::removeObject
void ThreeAxisSweep::removeObject(TypedBroadPhaseHandle* object, Pairs& delPairs)
{
    removeObjects(&object, 1, delPairs);
}

// The last objects take over the ids of the removed ones.
// @func 0x00873CB0 hkp3AxisSweep::removeObjects
void ThreeAxisSweep::removeObjects(TypedBroadPhaseHandle* const* objects, int numObjects, Pairs& delPairs)
{
    // 0: kept, else removed
    std::vector<std::uint8_t> removed(m_nodes.size(), 0);
    for (int i = 0; i < numObjects; ++i) {
        const std::uint32_t id = objects[i]->id;
        removed[id] = 1;
        for (std::uint32_t other = 1; other < m_nodes.size(); ++other) {
            if (!removed[other] && overlap(m_nodes[id], m_nodes[other]))
                delPairs.push_back({objects[i], m_nodes[other].handle});
        }
    }

    std::vector<std::uint16_t> newId(m_nodes.size());
    for (std::size_t i = 0; i < newId.size(); ++i)
        newId[i] = std::uint16_t(i);
    for (int i = 0; i < numObjects; ++i) {
        std::uint32_t last = std::uint32_t(m_nodes.size()) - 1;
        const std::uint32_t hole = objects[i]->id;
        if (hole != last) {
            m_nodes[hole] = m_nodes[last];
            m_nodes[hole].handle->id = hole;
            for (std::uint16_t& id : newId) {
                if (id == last)
                    id = std::uint16_t(hole);
            }
        }
        m_nodes.pop_back();
        objects[i]->id = 0;
    }
    for (int axis = 0; axis < 3; ++axis) {
        Axis& list = m_axes[axis];
        list.erase(std::remove_if(list.begin(), list.end(),
                                  [&](const EndPoint& point) { return removed[point.node] != 0; }),
                   list.end());
        for (EndPoint& point : list)
            point.node = newId[point.node];
        renumberPoints(axis);
    }
}

void ThreeAxisSweep::movePoint(int axis, std::uint16_t index, std::uint16_t newValue, PairChanges& changes)
{
    Axis& list = m_axes[axis];
    EndPoint point = list[index];
    const bool goingDown = newValue < point.value;
    point.value = newValue;
    const int step = goingDown ? -1 : 1;
    for (;;) {
        const int next = int(index) + step;
        if (next < 0 || next >= int(list.size()) || !(goingDown ? point < list[next] : list[next] < point))
            break;
        const EndPoint passed = list[next];
        Node& mover = m_nodes[point.node];
        Node& other = m_nodes[passed.node];
        // A start passing an end (or the other way round) opens or closes an overlap.
        const bool opens = passed.isMax() != point.isMax() && passed.isMax() == goingDown;
        const bool closes = passed.isMax() != point.isMax() && !opens;
        if (closes && &mover != &other && overlap(mover, other))
            changes.ended(mover.handle, other.handle);
        list[index] = passed;
        pointIndex(passed, axis) = index;
        index = std::uint16_t(next);
        pointIndex(point, axis) = index;
        if (opens && &mover != &other && overlap(mover, other))
            changes.began(mover.handle, other.handle);
    }
    list[index] = point;
}

void ThreeAxisSweep::updateQuantized(TypedBroadPhaseHandle* const* objects, const QuantizedBox* boxes, int numObjects,
                                     Pairs& newPairs, Pairs& delPairs)
{
    PairChanges changes;
    for (int i = 0; i < numObjects; ++i) {
        const std::uint32_t id = objects[i]->id;
        for (int axis = 0; axis < 3; ++axis) {
            const QuantizedBox& box = boxes[i];
            const auto moveMin = [&] { movePoint(axis, m_nodes[id].min[axis], box.min[axis], changes); };
            const auto moveMax = [&] { movePoint(axis, m_nodes[id].max[axis], box.max[axis], changes); };
            // In an order that never turns the box inside out.
            if (box.min[axis] < m_axes[axis][m_nodes[id].min[axis]].value) {
                moveMin();
                moveMax();
            } else {
                moveMax();
                moveMin();
            }
        }
    }
    changes.report(newPairs, delPairs);
}

// @func 0x00872360 hkp3AxisSweep::updateAabbs
void ThreeAxisSweep::updateAabbs(TypedBroadPhaseHandle* const* objects, const Aabb* aabbs, int numObjects,
                                 Pairs& newPairs, Pairs& delPairs)
{
    std::vector<QuantizedBox> boxes;
    for (int i = 0; i < numObjects; ++i)
        boxes.push_back(quantize(aabbs[i]));
    updateQuantized(objects, boxes.data(), numObjects, newPairs, delPairs);
}

// @func 0x0086CB58 hkp3AxisSweep::updateAabbsUint32
void ThreeAxisSweep::updateAabbs(TypedBroadPhaseHandle* const* objects, const BoundingVolumeData* aabbs,
                                 int numObjects, Pairs& newPairs, Pairs& delPairs)
{
    std::vector<QuantizedBox> boxes;
    for (int i = 0; i < numObjects; ++i)
        boxes.push_back(quantize(aabbs[i]));
    updateQuantized(objects, boxes.data(), numObjects, newPairs, delPairs);
}

// Everything moves by the same whole number of grid cells, so the order stays; only
// objects pushed against the edge of the grid can come to overlap others.
// @func 0x00875A78 hkp3AxisSweep::shiftAllObjects
void ThreeAxisSweep::shiftAllObjects(const Vector4& shiftDistance, Vector4& effectiveShiftDistanceOut,
                                     Pairs& newPairs)
{
    std::set<std::pair<std::size_t, std::size_t>> hadPairs;
    const auto forEachPair = [this](auto&& fn) {
        for (std::size_t a = 1; a < m_nodes.size(); ++a) {
            for (std::size_t b = a + 1; b < m_nodes.size(); ++b) {
                if (overlap(m_nodes[a], m_nodes[b]))
                    fn(a, b);
            }
        }
    };
    forEachPair([&](std::size_t a, std::size_t b) { hadPairs.insert({a, b}); });

    bool clamped = false;
    effectiveShiftDistanceOut = Vector4{};
    for (int axis = 0; axis < 3; ++axis) {
        const float scale = component(m_scale16, axis);
        const int cells = int(component(shiftDistance, axis) * scale) & ~1;   // starts stay even
        setComponent(effectiveShiftDistanceOut, axis, float(cells) / scale);
        for (EndPoint& point : m_axes[axis]) {
            const int isMax = point.value & 1;
            const int moved = int(point.value) + cells;
            const int inside = std::clamp(moved, isMax, int(kMax16) + isMax);
            clamped |= inside != moved;
            point.value = std::uint16_t(inside);
        }
        std::sort(m_axes[axis].begin(), m_axes[axis].end());
        renumberPoints(axis);
    }
    if (clamped) {
        forEachPair([&](std::size_t a, std::size_t b) {
            if (!hadPairs.count({a, b}))
                newPairs.push_back({m_nodes[a].handle, m_nodes[b].handle});
        });
    }
}

// Shifting the covered world one way is shifting the objects the other way and
// correcting the frame by what they really moved.
// @func 0x0086854C hkp3AxisSweep::shiftBroadPhase
void ThreeAxisSweep::shiftBroadPhase(const Vector4& shiftDistance, Vector4& effectiveShiftDistanceOut, Pairs& newPairs)
{
    Vector4 objectShift;
    shiftAllObjects(shiftDistance * -1.0f, objectShift, newPairs);
    m_offsetLow16 = m_offsetLow16 + objectShift;
    m_offsetHigh16 = m_offsetLow16 + inverseOf(m_scale16);
    m_offsetLow32 = m_offsetLow32 + objectShift;
    m_offsetHigh32 = m_offsetLow32 + inverseOf(m_scale32);
    effectiveShiftDistanceOut = objectShift * -1.0f;
}

// @func 0x0086BCF8 hkp3AxisSweep::defragment
void ThreeAxisSweep::defragment()
{
    std::vector<Node> sorted(1);
    std::vector<std::uint16_t> newId(m_nodes.size(), 0);
    for (const EndPoint& point : m_axes[0]) {
        if (point.isMax())
            continue;
        newId[point.node] = std::uint16_t(sorted.size());
        sorted.push_back(m_nodes[point.node]);
        sorted.back().handle->id = newId[point.node];
    }
    m_nodes = std::move(sorted);
    m_nodes.shrink_to_fit();
    for (int axis = 0; axis < 3; ++axis) {
        for (EndPoint& point : m_axes[axis])
            point.node = newId[point.node];
        std::sort(m_axes[axis].begin(), m_axes[axis].end());
        m_axes[axis].shrink_to_fit();
        renumberPoints(axis);
    }
}

// --- queries --------------------------------------------------------------------------------------

template <class Visit>
void ThreeAxisSweep::visitOverlaps(const QuantizedBox& box, Visit&& visit) const
{
    // The starts up to the box's far side along x are the only candidates.
    for (const EndPoint& point : m_axes[0]) {
        if (point.value > box.max[0])
            break;
        if (point.isMax())
            continue;
        const Node& node = m_nodes[point.node];
        bool touches = true;
        for (int i = 0; i < 3 && touches; ++i)
            touches = m_axes[i][node.min[i]].value <= box.max[i] && box.min[i] <= m_axes[i][node.max[i]].value;
        if (touches)
            visit(point.node);
    }
}

// @func 0x0086EF50 hkp3AxisSweep::reQuerySingleObject
void ThreeAxisSweep::reQuerySingleObject(const TypedBroadPhaseHandle& object, Pairs& pairs) const
{
    const Node& node = m_nodes[object.id];
    for (std::uint32_t other = 1; other < m_nodes.size(); ++other) {
        if (other != object.id && overlap(node, m_nodes[other]))
            pairs.push_back({node.handle, m_nodes[other].handle});
    }
}

// @func 0x00879F50 hkp3AxisSweep::querySingleAabb
void ThreeAxisSweep::querySingleAabb(const Aabb& aabb, Pairs& pairs) const
{
    visitOverlaps(quantize(aabb), [&](std::uint16_t node) { pairs.push_back({nullptr, m_nodes[node].handle}); });
}

// @func 0x008795D8 hkp3AxisSweep::querySingleAabb (collector)
void ThreeAxisSweep::querySingleAabb(const Aabb& aabb, BroadPhaseHandleCollector& collector) const
{
    Pairs found;
    querySingleAabb(aabb, found);
    for (const BroadPhaseHandlePair& pair : found)
        collector.addBroadPhaseHandle(pair.b, 0);
}

// The console walks the three lists along the segment, keeping count of which boxes it is
// in; sorting the boxes by where the segment enters them visits them in the same order.
void ThreeAxisSweep::sweep(const Vector4& from, const Vector4& to, const Vector4& halfExtents, int castIndex,
                           const BroadPhaseAabbCache* cache, BroadPhaseHandleCollector& collector) const
{
    struct Entry {
        float fraction;
        std::uint32_t node;
    };
    std::vector<Entry> entries;
    const auto test = [&](std::uint32_t id) {
        const Aabb box = boxOf(m_nodes[id]);
        float enter = 0.0f, leave = 1.0f;
        for (int i = 0; i < 3; ++i) {
            const float start = component(from, i);
            const float path = component(to, i) - start;
            const float lo = component(box.min, i) - component(halfExtents, i) - start;
            const float hi = component(box.max, i) + component(halfExtents, i) - start;
            if (path == 0.0f) {
                if (lo > 0.0f || hi < 0.0f)
                    return;
                continue;
            }
            enter = std::max(enter, std::min(lo / path, hi / path));
            leave = std::min(leave, std::max(lo / path, hi / path));
        }
        if (enter <= leave)
            entries.push_back({enter, id});
    };
    if (cache) {
        for (int i = 0; i < cache->numObjects; ++i)
            test(cache->objectIds[i]);
    } else {
        for (std::uint32_t id = 1; id < m_nodes.size(); ++id)
            test(id);
    }
    std::stable_sort(entries.begin(), entries.end(),
                     [](const Entry& a, const Entry& b) { return a.fraction < b.fraction; });

    float reach = 1.0f;
    for (const Entry& entry : entries) {
        if (entry.fraction > reach)
            break;
        reach = std::min(reach, collector.addBroadPhaseHandle(m_nodes[entry.node].handle, castIndex));
    }
}

// @func 0x00869A40 hkp3AxisSweep::castRay
void ThreeAxisSweep::castRay(const BroadPhaseCastRayInput& input, BroadPhaseHandleCollector& collector) const
{
    for (int cast = 0; cast < input.numCasts; ++cast)
        sweep(input.from, input.to[cast], Vector4{}, cast, input.aabbCache, collector);
}

// @func 0x00868680 hkp3AxisSweep::castAabb
void ThreeAxisSweep::castAabb(const BroadPhaseCastAabbInput& input, BroadPhaseHandleCollector& collector) const
{
    sweep(input.from, input.to, input.halfExtents, 0, input.aabbCache, collector);
}

// --- AABB cache --------------------------------------------------------------------------------------

// @func 0x00868228 hkp3AxisSweep::getAabbCacheSize
int ThreeAxisSweep::getAabbCacheSize() const
{
    return int(m_nodes.size()) * kCacheBytesPerNode + kCacheHeaderSize;
}

// @func 0x00878288 hkp3AxisSweep::calcAabbCache
void ThreeAxisSweep::calcAabbCache(const Aabb& aabb, BroadPhaseAabbCache* cacheOut) const
{
    cacheOut->numObjects = 0;
    visitOverlaps(quantize(aabb), [&](std::uint16_t node) { cacheOut->objectIds[cacheOut->numObjects++] = node; });
}

// @func 0x00877600 hkp3AxisSweep::calcAabbCache (known collidables)
void ThreeAxisSweep::calcAabbCache(const Array<Collidable*>& overlapping, BroadPhaseAabbCache* cacheOut) const
{
    cacheOut->numObjects = 0;
    for (int i = 0; i < overlapping.size(); ++i)
        cacheOut->objectIds[cacheOut->numObjects++] = overlapping[i]->m_broadPhaseId;
}

} // namespace hk
