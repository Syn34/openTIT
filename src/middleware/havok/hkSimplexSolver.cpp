// hkSimplexSolver; see hkSimplexSolver.h.
#include "middleware/havok/hkSimplexSolver.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace hk {

namespace {

constexpr float kEpsilon = std::numeric_limits<float>::epsilon();

Vector4 direction(const Vector4& v) { return {v.x, v.y, v.z, 0.0f}; }

class SimplexSolver {
public:
    SimplexSolver(const SimplexSolverInput& input, SimplexSolverOutput& output) : m_input(input), m_output(output) {}

    void solve();

private:
    struct Plane {
        const SurfaceConstraintInfo* constraint = nullptr;
        SurfaceConstraintInteraction* interaction = nullptr;
    };
    static constexpr int kMaxPlanes = 4;

    static Vector4 slideOn(const SurfaceConstraintInfo& surface, const Vector4& up, const Vector4& velocity);
    void slideOnTwo(const Plane& a, const Plane& b, Vector4& velocity);
    bool cornerVelocity(const Plane& a, const Plane& b, const Plane& c, Vector4& velocity) const;
    void slideOnThree(const Plane& a, const Plane& b, const Plane& c, Vector4& velocity);
    bool isTooFast(const Vector4& velocity) const;
    // Whether a point with that velocity leaves the plane alone.
    static bool agrees(const Plane& plane, const Vector4& velocity);

    void examinePlanes();
    // Each replaces the active planes by fewer ones if those are enough; false when they are not.
    bool dropToOne();
    bool dropToTwo();
    bool dropToThree();
    void dropWorst();
    void sortPlanes();

    const SimplexSolverInput& m_input;
    SimplexSolverOutput& m_output;
    Plane m_planes[kMaxPlanes];
    int m_numPlanes = 0;
};

// The velocity of a point pushed against one plane.
Vector4 SimplexSolver::slideOn(const SurfaceConstraintInfo& surface, const Vector4& up, const Vector4& velocity)
{
    const Vector4& normal = surface.plane;
    const Vector4 relative = velocity - surface.velocity;
    const float speedSquared = relative.lengthSquared3();
    const float pressure = relative.dot3(normal);
    const float pressureSquared = pressure * pressure;
    Vector4 slide = relative - normal * pressure;
    const float friction = surface.staticFriction;
    const float extra = up.dot3(slide) > 0.0f ? surface.extraUpStaticFriction : surface.extraDownStaticFriction;

    // Static friction holds the point, or with extra friction for the way up and down perhaps only one
    // of the two directions on the slope.
    if (extra <= 0.0f) {
        if (pressureSquared * (friction * friction + 1.0f) >= speedSquared)
            return direction(surface.velocity);
    } else {
        Vector4 level = up.cross(normal);
        float along = 0.0f;   // speed on the level
        if (const float lengthSquared = level.lengthSquared3(); lengthSquared > kEpsilon) {
            level = level * (1.0f / std::sqrt(lengthSquared));
            along = slide.dot3(level);
            if (pressureSquared * friction * friction >= along * along) {
                slide = slide - level * along;
                along = 0.0f;
            }
        }
        if (speedSquared - along * along - pressureSquared
            <= pressureSquared * (extra + friction) * (extra + friction)) {
            if (along == 0.0f)
                return direction(surface.velocity);
            slide = level * along;
        }
    }

    // Dynamic friction: below one, the point loses less speed than the plane takes from it.
    if (surface.dynamicFriction < 1.0f) {
        const float slideSquared = slide.lengthSquared3();
        if (slideSquared > kEpsilon && slideSquared > speedSquared * 0.001f) {
            const float kept = std::sqrt(speedSquared / slideSquared);
            slide = slide * (kept * (1.0f - surface.dynamicFriction) + surface.dynamicFriction);
            slide = slide - normal * slide.dot3(normal);
        }
    }
    return direction(slide + surface.velocity);
}

bool SimplexSolver::isTooFast(const Vector4& velocity) const
{
    const Vector4& limit = m_input.maxSurfaceVelocity;
    return std::fabs(velocity.x) > limit.x || std::fabs(velocity.y) > limit.y || std::fabs(velocity.z) > limit.z;
}

// Along the edge between two planes. Planes that are nearly parallel, or whose edge runs away, are answered one
// after the other, the more important one last.
// @func 0x00A95CC8 hkSimplexSolver: solve2d
void SimplexSolver::slideOnTwo(const Plane& a, const Plane& b, Vector4& velocity)
{
    const SurfaceConstraintInfo& surfaceA = *a.constraint;
    const SurfaceConstraintInfo& surfaceB = *b.constraint;
    const Vector4& normalA = surfaceA.plane;
    const Vector4& normalB = surfaceB.plane;
    const Vector4 cross = normalA.cross(normalB);
    const float lengthSquared = cross.lengthSquared3();
    const float invLength = 1.0f / std::sqrt(lengthSquared);
    const Vector4 edge = cross * invLength;
    Vector4 edgeVelocity;
    if (lengthSquared >= kEpsilon) {
        edgeVelocity = (cross * (0.5f * edge.dot3(surfaceA.velocity + surfaceB.velocity))
                        + normalB.cross(edge) * normalA.dot3(surfaceA.velocity)
                        + edge.cross(normalA) * normalB.dot3(surfaceB.velocity)) * invLength;
    }
    if (lengthSquared < kEpsilon || isTooFast(edgeVelocity)) {
        a.interaction->status = b.interaction->status = SurfaceConstraintInteraction::NearlyParallel;
        const bool isAMoreImportant = surfaceA.priority > surfaceB.priority;
        const SurfaceConstraintInfo& first = isAMoreImportant ? surfaceB : surfaceA;
        const SurfaceConstraintInfo& last = isAMoreImportant ? surfaceA : surfaceB;
        velocity = slideOn(last, m_input.upVector, slideOn(first, m_input.upVector, velocity));
        return;
    }

    const Vector4 relative = velocity - edgeVelocity;
    const float speedSquared = relative.lengthSquared3();
    float along = relative.dot3(edge);
    const float upEdge = m_input.upVector.dot3(edge);
    const float extra = upEdge * along > 0.0f
                            ? surfaceA.extraUpStaticFriction + surfaceB.extraUpStaticFriction
                            : surfaceA.extraDownStaticFriction + surfaceB.extraDownStaticFriction;
    const float friction = 0.5f * (surfaceA.staticFriction + surfaceB.staticFriction + upEdge * extra);
    if (friction * friction * (speedSquared - along * along) >= along * along) {
        velocity = direction(edgeVelocity);
        return;
    }
    const float dynamicFriction = 0.5f * (surfaceA.dynamicFriction + surfaceB.dynamicFriction);
    if (dynamicFriction < 1.0f && along * along > speedSquared * 0.001f)
        along *= std::sqrt(speedSquared) / std::fabs(along) * (1.0f - dynamicFriction) + dynamicFriction;
    velocity = direction(edgeVelocity + edge * along);
}

// The velocity of the corner of three planes; false when there is no good one.
bool SimplexSolver::cornerVelocity(const Plane& a, const Plane& b, const Plane& c, Vector4& velocity) const
{
    const Vector4 bc = b.constraint->plane.cross(c.constraint->plane);
    const Vector4 ca = c.constraint->plane.cross(a.constraint->plane);
    const Vector4 ab = a.constraint->plane.cross(b.constraint->plane);
    const float determinant = bc.dot3(a.constraint->plane);
    if (std::fabs(determinant) < kEpsilon)
        return false;
    const auto speedOf = [](const Plane& plane) { return plane.constraint->plane.dot3(plane.constraint->velocity); };
    const Vector4 corner = (bc * speedOf(a) + ca * speedOf(b) + ab * speedOf(c)) * (1.0f / determinant);
    if (isTooFast(corner))
        return false;
    velocity = direction(corner);
    return true;
}

// Without a corner to rest in, the planes are answered in pairs.
void SimplexSolver::slideOnThree(const Plane& a, const Plane& b, const Plane& c, Vector4& velocity)
{
    if (cornerVelocity(a, b, c, velocity))
        return;
    for (const Plane* plane : {&a, &b, &c})
        plane->interaction->status = SurfaceConstraintInteraction::Unsolved;
    slideOnTwo(a, b, velocity);
    slideOnTwo(a, c, velocity);
    slideOnTwo(b, c, velocity);
}

bool SimplexSolver::agrees(const Plane& plane, const Vector4& velocity)
{
    constexpr float kTolerance = 0.001f;
    return plane.constraint->plane.dot3(velocity - plane.constraint->velocity) >= -kTolerance;
}

// --- the active planes ------------------------------------------------------------------------------

// The plane met last is always kept. Is it enough by itself?
bool SimplexSolver::dropToOne()
{
    const Plane last = m_planes[m_numPlanes - 1];
    const Vector4 velocity = slideOn(*last.constraint, m_input.upVector, m_input.velocity);
    for (int i = 0; i < m_numPlanes - 1; ++i)
        if (!agrees(m_planes[i], velocity))
            return false;
    m_output.velocity = velocity;
    m_planes[0] = last;
    m_numPlanes = 1;
    return true;
}

bool SimplexSolver::dropToTwo()
{
    for (int i = 0; i < 2; ++i) {
        Vector4 velocity = m_input.velocity;
        slideOnTwo(m_planes[i], m_planes[2], velocity);
        if (!agrees(m_planes[1 - i], velocity))
            continue;
        m_planes[0] = m_planes[i];
        m_planes[1] = m_planes[2];
        m_numPlanes = 2;
        return true;
    }
    return false;
}

bool SimplexSolver::dropToThree()
{
    for (int i = 0; i < 3; ++i) {
        Vector4 velocity = m_input.velocity;
        slideOnThree(m_planes[(i + 1) % 3], m_planes[(i + 2) % 3], m_planes[3], velocity);
        if (!agrees(m_planes[i], velocity))
            continue;
        m_planes[i] = m_planes[2];
        m_planes[2] = m_planes[3];   // still the last one
        m_numPlanes = 3;
        return true;
    }
    return false;
}

// No three of four planes will do: the one that made the most trouble goes, and stays out.
void SimplexSolver::dropWorst()
{
    Vector4 velocity = m_input.velocity;
    slideOnThree(m_planes[0], m_planes[1], m_planes[2], velocity);
    slideOnThree(m_planes[0], m_planes[1], m_planes[3], velocity);
    slideOnThree(m_planes[0], m_planes[2], m_planes[3], velocity);
    slideOnThree(m_planes[1], m_planes[2], m_planes[3], velocity);
    m_output.velocity = velocity;

    int worst = 0;
    for (int i = 1; i < 4; ++i)
        if (m_planes[i].interaction->status > m_planes[worst].interaction->status)
            worst = i;
    m_planes[worst] = m_planes[3];
    m_numPlanes = 3;
    for (int i = 0; i < 3; ++i)
        m_planes[i].interaction->status = SurfaceConstraintInteraction::Unused;
}

// The least important planes first, among equals the slowest surfaces. (An exchange sort, whose order of equal
// planes the results depend on.)
void SimplexSolver::sortPlanes()
{
    const auto staysBefore = [](const Plane& a, const Plane& b) {
        if (a.constraint->priority != b.constraint->priority)
            return a.constraint->priority < b.constraint->priority;
        return a.constraint->velocity.lengthSquared3() < b.constraint->velocity.lengthSquared3();
    };
    for (int i = 0; i < m_numPlanes - 1; ++i)
        for (int j = i + 1; j < m_numPlanes; ++j)
            if (!staysBefore(m_planes[i], m_planes[j]))
                std::swap(m_planes[i], m_planes[j]);
}

// Works out the velocity the active planes leave the point, and which of them it still touches with it.
void SimplexSolver::examinePlanes()
{
    for (;;) {
        switch (m_numPlanes) {
        case 1:
            m_output.velocity = slideOn(*m_planes[0].constraint, m_input.upVector, m_input.velocity);
            return;
        case 2:
            if (dropToOne())
                return;
            m_output.velocity = m_input.velocity;
            slideOnTwo(m_planes[0], m_planes[1], m_output.velocity);
            return;
        case 3: {
            if (dropToOne() || dropToTwo())
                break;
            m_output.velocity = m_input.velocity;
            Vector4 corner;
            if (!cornerVelocity(m_planes[0], m_planes[1], m_planes[2], corner))
                sortPlanes();   // the order of the pairs matters
            slideOnThree(m_planes[0], m_planes[1], m_planes[2], m_output.velocity);
            return;
        }
        case 4:
            sortPlanes();
            if (!dropToThree())
                dropWorst();
            break;
        default:
            return;
        }
    }
}

void SimplexSolver::solve()
{
    constexpr float kMinMove = 1e-4f;   // seconds
    m_output.position = m_input.position;
    m_output.velocity = m_input.velocity;
    m_output.deltaTime = 0.0f;
    m_output.planeInteractions.assign(std::size_t(m_input.numConstraints), {});

    float left = m_input.deltaTime;
    float time = 0.0f;
    while (left > 0.0f) {
        // The plane met first with the present velocity.
        int hit = -1;
        float hitTime = left;
        for (int i = 0; i < m_input.numConstraints; ++i) {
            const SurfaceConstraintInfo& constraint = m_input.constraints[i];
            const SurfaceConstraintInteraction& interaction = m_output.planeInteractions[std::size_t(i)];
            const auto isThis = [&](const Plane& plane) { return plane.constraint == &constraint; };
            if (interaction.status != SurfaceConstraintInteraction::Unused
                || std::any_of(m_planes, m_planes + m_numPlanes, isThis))
                continue;
            const float approach = -constraint.plane.dot3(m_output.velocity - constraint.velocity);
            if (approach <= 0.0f)
                continue;
            float distance = constraint.plane.dot3(m_output.position - constraint.velocity * time) + constraint.plane.w;
            if (distance < kEpsilon)
                distance = 0.0f;
            distance += interaction.penaltyDistance;
            if (distance < hitTime * approach) {
                hitTime = distance / approach;
                hit = i;
            }
        }

        if (hitTime > kMinMove) {
            time += hitTime;
            m_output.position = m_output.position + m_output.velocity * hitTime;
            for (int i = 0; i < m_numPlanes; ++i) {
                m_planes[i].interaction->surfaceTime += hitTime;
                m_planes[i].interaction->touched = true;
            }
            m_output.deltaTime = time;
            if (time > m_input.minDeltaTime)
                return;
            left -= hitTime;
        }
        if (hit < 0) {
            m_output.deltaTime = m_input.deltaTime;
            return;
        }
        SurfaceConstraintInteraction& interaction = m_output.planeInteractions[std::size_t(hit)];
        interaction.penaltyDistance = 2.0f * (interaction.penaltyDistance + kEpsilon);
        m_planes[m_numPlanes++] = {&m_input.constraints[hit], &interaction};
        examinePlanes();
    }
}

} // namespace

// @func 0x00A96BA8 hkSimplexSolverSolve
void simplexSolverSolve(const SimplexSolverInput& input, SimplexSolverOutput& output)
{
    SimplexSolver(input, output).solve();
}

} // namespace hk
