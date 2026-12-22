// hkpBoxBoxAgent3 and hkpBoxBoxCollisionDetection; see hkBoxBoxAgent3.h.
#include "middleware/havok/hkBoxBoxAgent3.h"

#include <algorithm>
#include <cmath>

#include "middleware/havok/hkAgent3Bridge.h"
#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkConstraintOwner.h"
#include "middleware/havok/hkConvexShape.h"

namespace hk {

namespace {

constexpr float kFloatEpsilon = 1.1920929e-07f;
constexpr float kSameNormalCosine = 0.95f;
constexpr float kFlatFacesCosine = 0.98f;
constexpr float kMinEdgeCross = 0.01f;
constexpr ContactPointId kNoContactPoint = 0xFFFF;

using Feature = FeaturePairCache::Point;
constexpr std::uint8_t kFirstFaceOfB = 4;
constexpr std::uint8_t kLastFace = 6;
constexpr std::uint8_t kEdgeBit = 0x80;
constexpr std::uint8_t kNegativeFaceBit = 0x08;
constexpr std::uint8_t kAxisMask = 0x07;

float get(const Vector4& v, int axis) { return (&v.x)[axis]; }
void set(Vector4& v, int axis, float value) { (&v.x)[axis] = value; }

bool isEdgePair(const Feature& feature) { return feature.featureA > kLastFace; }

// Corners are numbered by which of their coordinates are negative.
int cornerAlong(const Vector4& direction)
{
    return (direction.x < 0.0f ? 1 : 0) | (direction.y < 0.0f ? 2 : 0) | (direction.z < 0.0f ? 4 : 0);
}
Vector4 cornerPosition(int corner, const Vector4& halfExtents)
{
    return {(corner & 1) ? -halfExtents.x : halfExtents.x, (corner & 2) ? -halfExtents.y : halfExtents.y,
            (corner & 4) ? -halfExtents.z : halfExtents.z, 0.0f};
}
int cornerOf(std::uint8_t featureId) { return (featureId >> 4) & 7; }
std::uint8_t cornerId(int corner) { return std::uint8_t(corner << 4); }

bool isInside(const Vector4& point, const Vector4& halfExtents, float tolerance)
{
    return std::fabs(point.x) <= halfExtents.x + tolerance && std::fabs(point.y) <= halfExtents.y + tolerance
        && std::fabs(point.z) <= halfExtents.z + tolerance;
}

int largestAxis(const Vector4& v)
{
    int axis = v.x > v.y ? 0 : 1;
    if (v.z > get(v, axis))
        axis = 2;
    return axis;
}

// Counts, for the edges of one box, how many contact points lie on each (at most two).
class EdgeUse {
public:
    void addEdge(int axis, int corner)
    {
        int& count = m_count[axis][edgeAlong(axis, corner)];
        count = std::min(count + 1, 2);
    }
    // The three edges that meet in a corner, without the one across the contact plane.
    void addCorner(int corner, int normalAxis)
    {
        for (int axis = 0; axis < 3; ++axis) {
            if (axis != normalAxis)
                addEdge(axis, corner);
        }
    }
    // An edge with one point is where the outline of the contact area is still open.
    bool hasOpenEdge() const
    {
        for (const auto& edges : m_count) {
            for (int count : edges) {
                if (count == 1)
                    return true;
            }
        }
        return false;
    }

private:
    // The four edges along an axis, by the corner's sides of the other two axes.
    static int edgeAlong(int axis, int corner)
    {
        const int u = (corner >> ((axis + 1) % 3)) & 1, v = (corner >> ((axis + 2) % 3)) & 1;
        return u | v << 1;
    }
    int m_count[3][4] = {};
};

// hkpBoxBoxCollisionDetection: one update of a manifold.
class BoxBoxDetection {
public:
    BoxBoxDetection(const Agent3ProcessInput& input, BoxBoxManifold& manifold, ProcessCollisionOutput& output)
        : m_input(input), m_manifold(manifold), m_output(output), m_points(output.firstFreeContactPoint),
          m_transformA(bodyTransform(*input.bodyA)), m_transformB(bodyTransform(*input.bodyB)),
          m_rotation(input.aTb.rotation), m_translation(input.aTb.translation),
          m_extentsA(extentsOf(*input.bodyA)), m_extentsB(extentsOf(*input.bodyB)),
          m_tolerance(input.input->m_tolerance), m_centreInA(m_translation),
          m_centreInB(m_rotation.multiplyTransposed(m_translation))
    {
    }

    void run();

private:
    enum class AddResult { Added, TooCloseToOther, NotAdded, OppositeNormal };

    static Vector4 extentsOf(const CdBody& body)
    {
        const auto& box = *static_cast<const BoxShape*>(static_cast<const ConvexShape*>(body.m_shape));
        const float r = box.m_radius;
        return {box.m_halfExtents.x + r, box.m_halfExtents.y + r, box.m_halfExtents.z + r, 0.0f};
    }

    // Number of this manifold's points written so far; they start at m_points.
    int numWritten() const { return int(m_output.firstFreeContactPoint - m_points); }
    ContactPointId giveUpPoint(int index);

    void refreshPoints();
    bool evaluate(const Feature& feature, ContactPoint& contact, Vector4* normalInA) const;
    bool evaluateFaceA(const Feature& feature, ContactPoint& contact) const;
    bool evaluateFaceB(const Feature& feature, ContactPoint& contact) const;
    bool evaluateEdges(const Feature& feature, ContactPoint& contact, Vector4* normalInA) const;

    static constexpr int kNumAxes = 15;   // 3 faces of A, 3 of B, 3 x 3 edge pairs
    bool separationsBelow(float limit);
    Feature supportingFeature(int axis) const;
    bool isKnown(const Feature& feature) const;
    enum class Search { Nothing, KnownPoint, NewPoint };
    Search findClosestFeature(Feature& feature, ContactPoint& contact, Vector4& normalInA);

    void dropPointsFacingElsewhere();
    AddResult add(Feature& feature, const ContactPoint& contact);
    void addNeighbours();
    void checkCompleteness(int normalAxisA, int normalAxisB);

    const Agent3ProcessInput& m_input;
    BoxBoxManifold& m_manifold;
    ProcessCollisionOutput& m_output;
    ProcessCdPoint* const m_points;
    const Transform& m_transformA;
    const Transform& m_transformB;
    const Rotation& m_rotation;        // B's axes in A's frame
    const Vector4& m_translation;
    const Vector4 m_extentsA, m_extentsB;   // with the convex radius
    const float m_tolerance;
    const Vector4 m_centreInA;         // from A's centre to B's, in A's frame ...
    const Vector4 m_centreInB;         // ... and in B's
    float m_separation[kNumAxes] = {};
};

// --- features ----------------------------------------------------------------------------

// A corner of B against a face of A.
bool BoxBoxDetection::evaluateFaceA(const Feature& feature, ContactPoint& contact) const
{
    const int axis = feature.featureA;
    const float side = (feature.featureB & kNegativeFaceBit) ? -1.0f : 1.0f;
    const Vector4 corner = cornerPosition(cornerOf(feature.featureB), m_extentsB);
    const Vector4 cornerInA = m_rotation.multiply(corner) + m_translation;
    if (!isInside(cornerInA, m_extentsA, m_tolerance))
        return false;
    contact.position = transformedPos(m_transformB, corner);
    contact.separatingNormal = m_transformA.rotation.col[axis] * -side;
    contact.separatingNormal.w = side * get(cornerInA, axis) - get(m_extentsA, axis);
    return true;
}

// A corner of A against a face of B.
bool BoxBoxDetection::evaluateFaceB(const Feature& feature, ContactPoint& contact) const
{
    const int axis = feature.featureA - kFirstFaceOfB;
    const float side = (feature.featureB & kNegativeFaceBit) ? -1.0f : 1.0f;   // of A's centre: the other one
    const Vector4 corner = cornerPosition(cornerOf(feature.featureB), m_extentsA);
    const Vector4 cornerInB = m_rotation.multiplyTransposed(corner - m_translation);
    if (!isInside(cornerInB, m_extentsB, m_tolerance))
        return false;
    contact.position = transformedPos(m_transformA, corner);
    contact.separatingNormal = m_transformB.rotation.col[axis] * -side;
    contact.separatingNormal.w = -side * get(cornerInB, axis) - get(m_extentsB, axis);
    return true;
}

// Two edges: valid while their closest points are inside both.
bool BoxBoxDetection::evaluateEdges(const Feature& feature, ContactPoint& contact, Vector4* normalInA) const
{
    const int axisA = feature.featureA & kAxisMask, axisB = feature.featureB & kAxisMask;
    const Vector4 cornerA = cornerPosition(cornerOf(feature.featureA), m_extentsA);
    const Vector4 cornerB = m_rotation.multiply(cornerPosition(cornerOf(feature.featureB), m_extentsB)) + m_translation;
    // A's edge starts at its positive end, B's at its negative one.
    const float pathA = -2.0f * get(m_extentsA, axisA);
    const Vector4 pathB = m_rotation.col[axisB] * (2.0f * get(m_extentsB, axisB));
    const Vector4 between = cornerB - cornerA;

    const float lengthSqA = pathA * pathA, lengthSqB = pathB.lengthSquared3();
    const float along = pathA * get(pathB, axisA);
    const float towardsA = pathA * get(between, axisA), towardsB = pathB.dot3(between);
    const float determinant = std::fabs(lengthSqA * lengthSqB - along * along);
    const float numeratorA = lengthSqB * towardsA - along * towardsB;
    if (numeratorA <= determinant * kFloatEpsilon || numeratorA >= determinant)
        return false;
    const float fractionA = numeratorA / determinant;
    const float numeratorB = along * fractionA - towardsB;
    if (numeratorB <= lengthSqB * kFloatEpsilon || numeratorB >= lengthSqB)
        return false;

    Vector4 halfEdgeA;
    set(halfEdgeA, axisA, 0.5f * pathA);
    Vector4 normal = halfEdgeA.cross(pathB);
    const float length = std::sqrt(normal.lengthSquared3());
    if (length < kMinEdgeCross)
        return false;
    normal = normal * (1.0f / length);
    if (normal.dot3(cornerA) < 0.0f)   // out of A
        normal = normal * -1.0f;
    const float distance = between.dot3(normal);
    if (distance > m_tolerance)
        return false;

    Vector4 pointA = cornerA;
    set(pointA, axisA, get(cornerA, axisA) + pathA * fractionA);
    contact.position = transformedPos(m_transformA, pointA);
    contact.separatingNormal = m_transformA.rotation.multiply(normal) * -1.0f;
    contact.separatingNormal.w = distance;
    if (normalInA)
        *normalInA = normal * -1.0f;
    return true;
}

bool BoxBoxDetection::evaluate(const Feature& feature, ContactPoint& contact, Vector4* normalInA) const
{
    if (isEdgePair(feature))
        return evaluateEdges(feature, contact, normalInA);
    const bool faceOfB = feature.featureA >= kFirstFaceOfB;
    if (normalInA) {
        const float side = (feature.featureB & kNegativeFaceBit) ? -1.0f : 1.0f;
        if (faceOfB) {
            *normalInA = m_rotation.col[feature.featureA - kFirstFaceOfB] * -side;
        } else {
            *normalInA = Vector4{};
            set(*normalInA, feature.featureA, -side);
        }
        normalInA->w = 0.0f;
    }
    return faceOfB ? evaluateFaceB(feature, contact) : evaluateFaceA(feature, contact);
}

// --- known points --------------------------------------------------------------------------

// Takes point `index` out of the manifold and gives its id back.
ContactPointId BoxBoxDetection::giveUpPoint(int index)
{
    const Feature feature = m_manifold.m_points[index];
    if (!isEdgePair(feature))
        --m_manifold.m_faceVertexFeatureCount;
    m_input.contactMgr->removeContactPoint(feature.contactPointId, *m_output.constraintOwner);
    m_manifold.removePoint(index);
    return feature.contactPointId;
}

void BoxBoxDetection::refreshPoints()
{
    int index = 0;
    while (index < m_manifold.m_numPoints) {
        const Feature& feature = m_manifold.m_points[index];
        ProcessCdPoint& point = *m_output.firstFreeContactPoint;
        if (evaluate(feature, point.contact, nullptr)) {
            point.contactPointId = feature.contactPointId;
            ++m_output.firstFreeContactPoint;
            ++index;
        } else {
            giveUpPoint(index);
        }
    }
}

// After the boxes have turned: points whose normal is not (about) the new one go.
void BoxBoxDetection::dropPointsFacingElsewhere()
{
    const Vector4 normal = m_transformA.rotation.multiply(m_manifold.m_normalInA);
    int index = 0;
    while (index < m_manifold.m_numPoints) {
        if (m_points[index].contact.separatingNormal.dot3(normal) >= kSameNormalCosine) {
            ++index;
            continue;
        }
        m_points[index] = *(m_output.firstFreeContactPoint - 1);
        --m_output.firstFreeContactPoint;
        giveUpPoint(index);
    }
}

// --- the closest feature --------------------------------------------------------------------

// Separating axis test; fills m_separation. False as soon as an axis keeps the boxes
// further apart than `limit`.
bool BoxBoxDetection::separationsBelow(float limit)
{
    float absRotation[3][3];   // row (A's axis), column (B's axis)
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column)
            absRotation[row][column] = std::fabs(get(m_rotation.col[column], row));
    }
    bool below = true;
    for (int i = 0; i < 3; ++i) {
        float reach = get(m_extentsA, i);
        for (int j = 0; j < 3; ++j)
            reach += absRotation[i][j] * get(m_extentsB, j);
        m_separation[i] = std::fabs(get(m_centreInA, i)) - reach;
        below = below && m_separation[i] <= limit;
    }
    for (int i = 0; below && i < 3; ++i) {
        float reach = get(m_extentsB, i);
        for (int j = 0; j < 3; ++j)
            reach += absRotation[j][i] * get(m_extentsA, j);
        m_separation[3 + i] = std::fabs(get(m_centreInB, i)) - reach;
        below = below && m_separation[3 + i] <= limit;
    }
    for (int i = 0; below && i < 3; ++i) {   // A's edge axis
        const int i1 = (i + 1) % 3, i2 = (i + 2) % 3;
        for (int j = 0; j < 3; ++j) {        // B's
            const int j1 = (j + 1) % 3, j2 = (j + 2) % 3;
            const float n1 = -get(m_rotation.col[j], i2), n2 = get(m_rotation.col[j], i1);   // the cross product
            const float lengthSquared = n1 * n1 + n2 * n2;
            constexpr float kIgnored = -1e17f;
            float& separation = m_separation[6 + 3 * i + j];
            // NOTE: the console only leaves out parallel edges after the limit test, where
            // rounding could make them end the search; the port leaves them out at once.
            if (lengthSquared < 1e-6f) {
                separation = kIgnored;
                continue;
            }
            const float reach = get(m_extentsA, i1) * absRotation[i2][j] + get(m_extentsA, i2) * absRotation[i1][j]
                              + get(m_extentsB, j1) * absRotation[i][j2] + get(m_extentsB, j2) * absRotation[i][j1];
            const float distance = std::fabs(n1 * get(m_translation, i1) + n2 * get(m_translation, i2));
            separation = (distance - reach) / std::sqrt(lengthSquared);
            below = below && separation <= limit;
        }
    }
    return below;
}

// The features that are closest along separating axis `axis`.
Feature BoxBoxDetection::supportingFeature(int axis) const
{
    // Settles which corner to take when an edge or a face is parallel to the other one:
    // the one nearer to the other box's centre.
    constexpr float kTieBreak = 1e-5f;
    const auto towards = [](const Vector4& centre) {
        return Vector4{centre.x > 0.0f ? kTieBreak : -kTieBreak, centre.y > 0.0f ? kTieBreak : -kTieBreak,
                       centre.z > 0.0f ? kTieBreak : -kTieBreak, 0.0f};
    };
    Feature feature;
    if (axis < 3) {
        const bool negative = get(m_centreInA, axis) < 0.0f;
        const Vector4 axisInB{get(m_rotation.col[0], axis), get(m_rotation.col[1], axis), get(m_rotation.col[2], axis),
                              0.0f};
        const Vector4 towardsA = axisInB * (negative ? 1.0f : -1.0f) - towards(m_centreInB);
        feature.featureA = std::uint8_t(axis);
        feature.featureB = cornerId(cornerAlong(towardsA)) | (negative ? kNegativeFaceBit : 0);
    } else if (axis < 6) {
        const bool negative = get(m_centreInB, axis - 3) < 0.0f;
        const Vector4 towardsB = m_rotation.col[axis - 3] * (negative ? -1.0f : 1.0f) + towards(m_centreInA);
        feature.featureA = std::uint8_t(kFirstFaceOfB + axis - 3);
        feature.featureB = cornerId(cornerAlong(towardsB)) | (negative ? kNegativeFaceBit : 0);
    } else {
        const int axisA = (axis - 6) / 3, axisB = (axis - 6) % 3;
        Vector4 edgeA;
        set(edgeA, axisA, 1.0f);
        Vector4 normal = edgeA.cross(m_rotation.col[axisB]);   // from A to B
        if (normal.dot3(m_translation) < 0.0f)
            normal = normal * -1.0f;
        Vector4 normalInB = m_rotation.multiplyTransposed(normal);
        set(normal, axisA, 1.0f);      // A's corner is the positive end of its edge ...
        set(normalInB, axisB, 1.0f);   // ... B's the negative one of its (it is turned round below)
        feature.featureA = std::uint8_t(cornerId(cornerAlong(normal)) | axisA | kEdgeBit);
        feature.featureB = std::uint8_t(cornerId(cornerAlong(normalInB) ^ 7) | axisB);
    }
    return feature;
}

bool BoxBoxDetection::isKnown(const Feature& feature) const
{
    return std::any_of(m_manifold.m_points, m_manifold.m_points + m_manifold.m_numPoints, [&](const Feature& known) {
        return known.featureA == feature.featureA && known.featureB == feature.featureB;
    });
}

// Tries the axes from the largest separation down until one's features really face each other.
BoxBoxDetection::Search BoxBoxDetection::findClosestFeature(Feature& feature, ContactPoint& contact, Vector4& normalInA)
{
    constexpr int kMaxTries = 8;
    for (int i = 0; i < kMaxTries; ++i) {
        const int axis = int(std::max_element(m_separation, m_separation + kNumAxes) - m_separation);
        feature = supportingFeature(axis);
        const bool known = isKnown(feature);
        // A known edge pair leaves the normal alone.
        const bool valid = evaluate(feature, contact, known && isEdgePair(feature) ? nullptr : &normalInA);
        if (known)
            return Search::KnownPoint;
        if (valid)
            return Search::NewPoint;
        m_separation[axis] = -3.40282e38f;
    }
    return Search::Nothing;
}

// --- new points -----------------------------------------------------------------------------

BoxBoxDetection::AddResult BoxBoxDetection::add(Feature& feature, const ContactPoint& contact)
{
    if (!isEdgePair(feature)) {
        const float minDistanceSquared = m_tolerance * m_tolerance + kFloatEpsilon;
        for (int i = 0; i < m_manifold.m_numPoints; ++i) {
            if (!isEdgePair(m_manifold.m_points[i])
                && (contact.position - m_points[i].contact.position).lengthSquared3() <= minDistanceSquared)
                return AddResult::TooCloseToOther;
        }
    }
    if (m_manifold.m_numPoints >= FeaturePairCache::kMaxPoints)
        return AddResult::TooCloseToOther;
    const int index = m_manifold.addPoint(feature);
    if (index < 0)
        return AddResult::NotAdded;

    ProcessCdPoint& point = *m_output.firstFreeContactPoint;
    point.contact = contact;
    if (m_manifold.m_numPoints > 1 && (&point)[-1].contact.separatingNormal.dot3(contact.separatingNormal) <= 0.0f) {
        m_manifold.removePoint(index);
        return AddResult::OppositeNormal;
    }
    const ContactPointId id = m_input.contactMgr->addContactPoint(*m_input.bodyA, *m_input.bodyB, *m_input.input,
                                                                  m_output, nullptr, point.contact);
    m_manifold.m_points[index].contactPointId = id;
    if (id == kNoContactPoint) {
        m_manifold.removePoint(index);
        return AddResult::NotAdded;
    }
    point.contactPointId = id;
    ++m_output.firstFreeContactPoint;
    if (!isEdgePair(feature))
        ++m_manifold.m_faceVertexFeatureCount;
    return AddResult::Added;
}

// Two faces that lie (almost) flat on each other touch in more than one corner: tries the
// other corners of both faces.
void BoxBoxDetection::addNeighbours()
{
    const Vector4& normal = m_points[0].contact.separatingNormal;   // B to A
    const Vector4 outOfB = m_transformB.rotation.multiplyTransposed(normal);
    const Vector4 outOfA = m_transformA.rotation.multiplyTransposed(normal) * -1.0f;
    const auto absolute = [](const Vector4& v) {
        return Vector4{std::fabs(v.x), std::fabs(v.y), std::fabs(v.z), 0.0f};
    };
    const int axisA = largestAxis(absolute(outOfA)), axisB = largestAxis(absolute(outOfB));
    if (std::fabs(get(outOfA, axisA)) < kFlatFacesCosine || std::fabs(get(outOfB, axisB)) < kFlatFacesCosine)
        return;

    float closest = 1.0f;
    for (int i = 0; i < m_manifold.m_numPoints; ++i)
        closest = std::min(closest, m_points[i].contact.separatingNormal.w);

    const auto tryCorners = [&](std::uint8_t face, bool negativeFace, int firstCorner, int normalAxis) {
        // The corner opposite first, then its two neighbours, then the first one itself.
        for (int flips : {5, 3, 6, 1, 2, 4, 0}) {
            if (flips & (1 << normalAxis))
                continue;
            Feature feature;
            feature.featureA = face;
            feature.featureB = cornerId(firstCorner ^ flips) | (negativeFace ? kNegativeFaceBit : 0);
            ContactPoint contact;
            if (isKnown(feature) || !evaluate(feature, contact, nullptr)
                || contact.separatingNormal.w < closest - kFloatEpsilon)
                continue;
            add(feature, contact);
        }
    };
    tryCorners(std::uint8_t(axisA), get(m_centreInA, axisA) < 0.0f, cornerAlong(outOfB), axisB);
    tryCorners(std::uint8_t(kFirstFaceOfB + axisB), get(m_centreInB, axisB) < 0.0f, cornerAlong(outOfA), axisA);
    checkCompleteness(axisA, axisB);
}

// Four corners, or an outline without a loose end, make a complete manifold: there is
// nothing more to look for until the boxes turn or a point goes.
void BoxBoxDetection::checkCompleteness(int normalAxisA, int normalAxisB)
{
    if (m_manifold.m_faceVertexFeatureCount > 3) {
        m_manifold.m_isComplete = 1;
        return;
    }
    if (m_manifold.m_numPoints <= 2)
        return;
    EdgeUse edgesA, edgesB;
    for (int i = 0; i < m_manifold.m_numPoints; ++i) {
        const Feature& feature = m_manifold.m_points[i];
        if (isEdgePair(feature)) {
            edgesA.addEdge(feature.featureA & kAxisMask, cornerOf(feature.featureA));
            edgesB.addEdge(feature.featureB & kAxisMask, cornerOf(feature.featureB));
        } else if (feature.featureA < kFirstFaceOfB) {
            edgesB.addCorner(cornerOf(feature.featureB), normalAxisB);
        } else {
            edgesA.addCorner(cornerOf(feature.featureB), normalAxisA);
        }
    }
    m_manifold.m_isComplete = !edgesA.hasOpenEdge() && !edgesB.hasOpenEdge();
}

// --- the update -----------------------------------------------------------------------------

void BoxBoxDetection::run()
{
    refreshPoints();

    // Have the boxes turned against each other since the last search?
    bool turned = true;
    if (m_manifold.m_numPoints <= 1) {
        m_manifold.m_hasNormals = false;
    } else if (!m_manifold.m_hasNormals) {
        m_manifold.m_normalInB = m_rotation.multiplyTransposed(m_manifold.m_normalInA);
        m_manifold.m_hasNormals = true;
    } else {
        turned = m_rotation.multiply(m_manifold.m_normalInB).dot3(m_manifold.m_normalInA) < kSameNormalCosine;
    }
    if (!turned && m_manifold.m_isComplete)
        return;

    // Only something closer than the points at hand is worth a search.
    float limit = m_tolerance;
    if (m_manifold.m_numPoints > 0) {
        limit = m_points[0].contact.separatingNormal.w;
        for (int i = 1; i < m_manifold.m_numPoints; ++i)
            limit = std::min(limit, m_points[i].contact.separatingNormal.w);
        limit -= 0.05f * m_tolerance;
    }
    if (!separationsBelow(limit))
        return;

    Feature feature;
    ContactPoint contact;
    Vector4 normalInA = m_manifold.m_normalInA;
    const Search found = findClosestFeature(feature, contact, normalInA);
    if (turned) {
        if (found == Search::Nothing)
            return;
        m_manifold.m_normalInA = normalInA;
        if (m_manifold.m_hasNormals) {
            dropPointsFacingElsewhere();
            m_manifold.m_hasNormals = m_manifold.m_numPoints > 1;
            if (m_manifold.m_hasNormals)
                m_manifold.m_normalInB = m_rotation.multiplyTransposed(normalInA);
        }
    }
    if (found != Search::NewPoint)
        return;

    const AddResult result = add(feature, contact);
    if (result == AddResult::TooCloseToOther || result == AddResult::OppositeNormal || m_manifold.m_numPoints == 0)
        return;
    addNeighbours();
}

} // namespace

namespace BoxBoxAgent3 {

// NOTE: only the process function is linked into the console's PPU code; the other entry
// points are what the stream needs for it to work.
void* create(const Agent3Input&, AgentEntry* entry, void* data)
{
    Data& agent = *static_cast<Data*>(data);
    agent = Data{};
    entry->numContactPoints = 0;
    return &agent + 1;
}

void destroy(AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner,
             const CollisionDispatcher*)
{
    BoxBoxManifold& manifold = static_cast<Data*>(data)->manifold;
    for (int i = 0; i < manifold.m_numPoints; ++i)
        mgr->removeContactPoint(manifold.m_points[i].contactPointId, owner);
    manifold = BoxBoxManifold{};
    entry->numContactPoints = 0;
}

// @func 0x00A7F760 hkpBoxBoxAgent3::process
// @func 0x00A81938 hkpBoxBoxCollisionDetection::calcManifold
void* process(const Agent3ProcessInput& input, AgentEntry* entry, void* data, Vector4*, ProcessCollisionOutput& output)
{
    Data& agent = *static_cast<Data*>(data);
    BoxBoxDetection(input, agent.manifold, output).run();
    entry->numContactPoints = std::int8_t(agent.manifold.m_numPoints);
    return &agent + 1;
}

int registerAgent3(CollisionDispatcher& dispatcher, int typeA, int typeB)
{
    Agent3Funcs funcs;
    funcs.create = create;
    funcs.destroy = destroy;
    funcs.cleanup = [](AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner) {
        destroy(entry, data, mgr, owner, nullptr);
    };
    funcs.process = process;
    return dispatcher.registerAgent3(funcs, typeA, typeB);
}

} // namespace BoxBoxAgent3

} // namespace hk
