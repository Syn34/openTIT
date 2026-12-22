// The collision query jobs; see hkCollisionQueryJobs.h. The console's process functions
// also write profiler markers ("TtCollQueryPairLinearCast", ...) and end by fetching the
// next job themselves; in the port the queue's worker loop does the latter.
#include "middleware/havok/hkCollisionQueryJobs.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "ape/math/ApeMath.h"
#include "middleware/havok/hkBroadPhaseListeners.h"
#include "middleware/havok/hkPairCollisionFilter.h"
#include "middleware/havok/hkSemaphoreBusyWait.h"

namespace hk::query_jobs {

namespace {

const Shape& shapeOf(const Collidable& collidable) { return *static_cast<const Shape*>(collidable.m_shape); }
const Transform& transformOf(const Collidable& collidable)
{
    return *static_cast<const Transform*>(collidable.m_motion);
}
const CollisionDispatcher::AgentFuncs& agentFuncs(const CollisionInput& input, const Collidable& a,
                                                  const Collidable& b)
{
    return input.m_dispatcher->funcsFor(shapeOf(a).m_type, shapeOf(b).m_type);
}

RayVector toRayVector(const Vector4& v) { return {{v.x, v.y, v.z, 0.0f}}; }
Vector4 toVector(const RayVector& r) { return {r.v[0], r.v[1], r.v[2], 0.0f}; }

template <class Command>
Command* commandsOf(const QueryJob& job) { return static_cast<Command*>(job.commands); }

QueryJob jobOf(const JobQueueEntry& entry)
{
    static_assert(sizeof(QueryJob) <= sizeof(entry.data), "query job too big for a queue entry");
    QueryJob job;
    std::memcpy(static_cast<void*>(&job), entry.data, sizeof job);
    return job;
}
void store(JobQueueEntry& entry, const QueryJob& job) { std::memcpy(entry.data, &job, sizeof job); }

using JobStatus = JobQueue::JobStatus;

// --- collision queries --------------------------------------------------------------------

// @func 0x008885C8 hkCpuMoppAabbQueryJob
JobStatus processMoppAabb(JobQueue&, JobQueueEntry& entry)
{
    const QueryJob job = jobOf(entry);
    std::vector<ShapeKey> hits;
    for (int i = 0; i < job.numCommands; ++i) {
        const MoppAabbCommand& command = commandsOf<MoppAabbCommand>(job)[i];
        hits.clear();
        mopp::queryAabb(*job.moppCode, command.aabb, hits);
        const std::size_t count = std::min<std::size_t>(hits.size(), kMaxMoppResults - 1);
        std::copy_n(hits.begin(), count, command.results);
        command.results[count] = kInvalidShapeKey;
    }
    return JobStatus::GotNextJob;
}

// @func 0x00888900 hkCpuPairGetClosestPointsJob
JobStatus processPairClosestPoints(JobQueue&, JobQueueEntry& entry)
{
    const QueryJob job = jobOf(entry);
    CollisionInput input = *job.input;
    input.m_tolerance = job.tolerance;
    std::vector<RootCdPoint> found;
    for (int i = 0; i < job.numCommands; ++i) {
        PairClosestPointsCommand& command = commandsOf<PairClosestPointsCommand>(job)[i];
        found.resize(std::size_t(std::max(command.resultsCapacity, 0)));
        FixedBufferCdPointCollector collector(found.data(), command.resultsCapacity);
        agentFuncs(input, *command.collidableA, *command.collidableB)
            .getClosestPoints(*command.collidableA, *command.collidableB, input, collector);

        RootCdPoint* out = command.results;
        if (std::atomic<int>* shared = command.indexIntoSharedResults) {
            // Claim room in the shared array; give it back when it does not fit.
            const int first = shared->fetch_add(collector.m_numPoints);
            if (first + collector.m_numPoints > command.resultsCapacity) {
                shared->fetch_sub(collector.m_numPoints);
                continue;
            }
            out += first;
        }
        command.numResults = collector.m_numPoints;
        std::copy_n(found.begin(), collector.m_numPoints, out);
    }
    return JobStatus::GotNextJob;
}

// The world queries' answer to a broad-phase hit: the pair's narrow phase, unless it is
// the query body itself or the filter rejects the pair.
class PairQueryCollector : public BroadPhaseHandleCollector {
public:
    PairQueryCollector(const Collidable& queryBody, const LinearCastCollisionInput& input, CdPointCollector& points)
        : m_queryBody(queryBody), m_input(input), m_points(points) {}

protected:
    const Collidable* accept(const TypedBroadPhaseHandle* handle) const
    {
        const Collidable* other = handle->collidable();
        if (!other->m_shape || other == &m_queryBody)
            return nullptr;
        return m_input.m_filter->isCollisionEnabled(m_queryBody, *other) ? other : nullptr;
    }

    const Collidable& m_queryBody;             // +0x0C
    const LinearCastCollisionInput& m_input;   // +0x20
    CdPointCollector& m_points;                // +0x08
};

class ClosestPointsBroadPhaseCollector : public PairQueryCollector {
public:
    using PairQueryCollector::PairQueryCollector;
    // @func 0x0088915C hkCpuWorldGetClosestPointsJob broad-phase collector addBroadPhaseHandle
    float addBroadPhaseHandle(const TypedBroadPhaseHandle* handle, int) override
    {
        if (const Collidable* other = accept(handle))
            agentFuncs(m_input, m_queryBody, *other).getClosestPoints(m_queryBody, *other, m_input, m_points);
        return m_points.m_earlyOutDistance;
    }
};

class LinearCastBroadPhaseCollector : public PairQueryCollector {
public:
    using PairQueryCollector::PairQueryCollector;
    // @func 0x00889660 hkCpuWorldLinearCastJob broad-phase collector addBroadPhaseHandle
    float addBroadPhaseHandle(const TypedBroadPhaseHandle* handle, int) override
    {
        if (const Collidable* other = accept(handle))
            agentFuncs(m_input, m_queryBody, *other).linearCast(m_queryBody, *other, m_input, m_points, nullptr);
        return m_points.m_earlyOutDistance;
    }
};

LinearCastCollisionInput castInputFrom(const CollisionInput& input)
{
    LinearCastCollisionInput cast;
    static_cast<CollisionInput&>(cast) = input;
    return cast;
}
void setPath(LinearCastCollisionInput& input, const Vector4& path)
{
    input.m_path = path;
    input.m_cachedPathLength = std::sqrt(path.lengthSquared3());
}

// @func 0x00889310 hkCpuWorldGetClosestPointsJob
JobStatus processWorldClosestPoints(JobQueue&, JobQueueEntry& entry)
{
    const QueryJob job = jobOf(entry);
    LinearCastCollisionInput input = castInputFrom(*job.input);
    input.m_tolerance = job.tolerance;
    // The broad phase's boxes already carry half the world's tolerance.
    const float boxTolerance = job.tolerance - 0.5f * job.input->m_tolerance;
    for (int i = 0; i < job.numCommands; ++i) {
        WorldClosestPointsCommand& command = commandsOf<WorldClosestPointsCommand>(job)[i];
        FixedBufferCdPointCollector points(command.results, command.resultsCapacity);
        ClosestPointsBroadPhaseCollector collector(*command.collidable, input, points);
        Aabb box;
        shapeOf(*command.collidable).getAabb(transformOf(*command.collidable), boxTolerance, box);
        job.broadPhase->querySingleAabb(box, collector);
        command.numResults = points.m_numPoints;
    }
    return JobStatus::GotNextJob;
}

// @func 0x00888C70 hkCpuPairLinearCastJob
JobStatus processPairLinearCast(JobQueue&, JobQueueEntry& entry)
{
    const QueryJob job = jobOf(entry);
    const LinearCastCollisionInput::CastConfig config{job.castEarlyOutDistance, job.castMaxIterations};
    LinearCastCollisionInput input = castInputFrom(*job.input);
    input.m_tolerance = job.tolerance;
    input.m_maxExtraPenetration = job.maxExtraPenetration;
    input.m_castConfig = &config;
    for (int i = 0; i < job.numCommands; ++i) {
        PairLinearCastCommand& command = commandsOf<PairLinearCastCommand>(job)[i];
        setPath(input, command.to - command.from);
        FixedBufferCdPointCollector points(command.results, command.resultsCapacity);
        FixedBufferCdPointCollector startPoints(command.startPointResults, command.startPointCapacity);
        agentFuncs(input, *command.collidableA, *command.collidableB)
            .linearCast(*command.collidableA, *command.collidableB, input, points,
                        command.startPointResults ? &startPoints : nullptr);
        command.numResults = points.m_numPoints;
        command.numStartPointResults = startPoints.m_numPoints;
    }
    return JobStatus::GotNextJob;
}

// @func 0x00889818 hkCpuWorldLinearCastJob
JobStatus processWorldLinearCast(JobQueue&, JobQueueEntry& entry)
{
    const QueryJob job = jobOf(entry);
    const LinearCastCollisionInput::CastConfig config{job.castEarlyOutDistance, job.castMaxIterations};
    LinearCastCollisionInput input = castInputFrom(*job.input);
    input.m_castConfig = &config;
    for (int i = 0; i < job.numCommands; ++i) {
        WorldLinearCastCommand& command = commandsOf<WorldLinearCastCommand>(job)[i];
        const Transform& transform = transformOf(*command.collidable);
        const Vector4 path = command.input.m_to - transform.translation;
        setPath(input, path);
        input.m_maxExtraPenetration = command.input.m_maxExtraPenetration;
        input.m_tolerance = command.input.m_startPointTolerance;

        Aabb box;
        shapeOf(*command.collidable).getAabb(transform, command.input.m_startPointTolerance, box);
        BroadPhaseCastAabbInput cast;
        cast.from = (box.min + box.max) * 0.5f;
        cast.to = cast.from + path;
        cast.halfExtents = (box.max - box.min) * 0.5f;

        FixedBufferCdPointCollector points(command.results, command.resultsCapacity);
        LinearCastBroadPhaseCollector collector(*command.collidable, input, points);
        job.broadPhase->castAabb(cast, collector);
        command.numResults = points.m_numPoints;
    }
    return JobStatus::GotNextJob;
}

// --- ray casts ----------------------------------------------------------------------------

ShapeRayCastInput rayInShape(const Vector4& from, const Vector4& to, const Transform& shapeToWorld)
{
    ShapeRayCastInput local{};
    local.m_from = toRayVector(transformedInversePos(shapeToWorld, from));
    local.m_to = toRayVector(transformedInversePos(shapeToWorld, to));
    return local;
}

// Stores one collidable's closest hit: into a free slot, or over the farthest hit kept.
bool storeClosestHit(const ShapeRayCastOutput& hit, const Collidable& collidable, WorldRayCastOutput* results,
                     int capacity, int& numResults)
{
    WorldRayCastOutput* slot;
    if (numResults < capacity) {
        slot = &results[numResults++];
    } else {
        slot = std::max_element(results, results + numResults, [](const auto& a, const auto& b) {
            return a.hitFraction < b.hitFraction;
        });
        if (numResults == 0 || hit.hitFraction >= slot->hitFraction)
            return false;
    }
    static_cast<ShapeRayCastCollectorOutput&>(*slot) = hit;
    slot->normal = rotatedDir(transformOf(collidable).rotation, hit.normal);
    std::copy(std::begin(hit.shapeKeys), std::end(hit.shapeKeys), slot->shapeKeys);
    slot->shapeKeyIndex = hit.shapeKeyIndex;
    slot->rootCollidable = &collidable;
    return true;
}

// @func 0x0088A240 hkCpuShapeRayCastJob
JobStatus processShapeRayCast(JobQueue&, JobQueueEntry& entry)
{
    const QueryJob job = jobOf(entry);
    for (int i = 0; i < job.numCommands; ++i) {
        ShapeRayCastCommand& command = commandsOf<ShapeRayCastCommand>(job)[i];
        FixedBufferRayHitCollector collector(command.results, command.resultsCapacity);
        const Vector4 from = toVector(command.rayInput.m_from);
        const Vector4 to = toVector(command.rayInput.m_to);
        for (int c = 0; c < command.numCollidables; ++c) {
            const Collidable& collidable = *command.collidables[c];
            if (!collidable.m_shape)
                continue;
            ShapeRayCastInput local = rayInShape(from, to, transformOf(collidable));
            local.m_filterInfo = command.rayInput.m_filterInfo;
            local.m_userData = command.rayInput.m_userData;
            local.m_rayShapeCollectionFilter = command.rayInput.m_rayShapeCollectionFilter;
            if (command.useCollector) {
                shapeOf(collidable).castRayWithCollector(local, collidable, collector);
                continue;
            }
            ShapeRayCastOutput output;
            if (shapeOf(collidable).castRay(local, output))
                storeClosestHit(output, collidable, command.results, command.resultsCapacity, command.numResults);
        }
        if (command.useCollector)
            command.numResults = collector.m_numOutputs;
    }
    return JobStatus::GotNextJob;
}

// Casts a world ray command against the collidables its ray passes in the broad phase.
class RayCastBroadPhaseCollector : public BroadPhaseHandleCollector {
public:
    RayCastBroadPhaseCollector(const CollisionFilter* filter, WorldRayCastCommand& command)
        : m_filter(filter), m_command(command), m_collector(command.results, command.resultsCapacity) {}

    // @func 0x0088A808 hkCpuWorldRayCastCollector::addBroadPhaseHandle
    float addBroadPhaseHandle(const TypedBroadPhaseHandle* handle, int) override
    {
        const Collidable& collidable = *handle->collidable();
        if (!collidable.m_shape || (m_filter && !m_filter->isCollisionEnabled(m_command.rayInput, collidable)))
            return m_earlyOut;

        ShapeRayCastInput local = rayInShape(toVector(m_command.rayInput.m_from), toVector(m_command.rayInput.m_to),
                                             transformOf(collidable));
        local.m_filterInfo = m_command.rayInput.m_filterInfo;
        local.m_userData = m_command.rayInput.m_userData;
        local.m_rayShapeCollectionFilter = m_command.rayInput.m_enableShapeCollectionFilter ? m_filter : nullptr;

        if (m_command.useCollector) {
            shapeOf(collidable).castRayWithCollector(local, collidable, m_collector);
            m_command.numResults = m_collector.m_numOutputs;
            m_earlyOut = m_collector.m_earlyOutHitFraction;
            return m_earlyOut;
        }

        ShapeRayCastOutput output;
        output.hitFraction = m_earlyOut;
        if (!shapeOf(collidable).castRay(local, output)
            || !storeClosestHit(output, collidable, m_command.results, m_command.resultsCapacity, m_command.numResults))
            return m_earlyOut;
        // Only a command that wants a single hit can skip what lies behind it.
        if (m_command.resultsCapacity == 1)
            m_earlyOut = m_command.stopAfterFirstHit ? 0.0f : output.hitFraction;
        return m_earlyOut;
    }

private:
    const CollisionFilter* m_filter;          // +0x04
    float m_earlyOut = 1.0f;                  // +0x08
    WorldRayCastCommand& m_command;           // +0x10
    FixedBufferRayHitCollector m_collector;   // +0x50
};

void castWorldRay(const QueryJob& job, WorldRayCastCommand& command)
{
    command.results[0] = WorldRayCastOutput{};
    command.results[0].hitFraction = 1.0f;
    const Vector4 to = toVector(command.rayInput.m_to);
    BroadPhaseCastRayInput ray;
    ray.from = toVector(command.rayInput.m_from);
    ray.to = &to;
    RayCastBroadPhaseCollector collector(job.input->m_filter, command);
    job.broadPhase->castRay(ray, collector);
}

// Bundles are only an SPU optimisation: on a CPU their rays are cast one by one.
// @func 0x0088ACA8 hkCpuWorldRayCastJob
JobStatus processWorldRayCast(JobQueue&, JobQueueEntry& entry)
{
    const QueryJob job = jobOf(entry);
    for (int i = 0; i < job.numCommands; ++i)
        castWorldRay(job, commandsOf<WorldRayCastCommand>(job)[i]);
    for (int b = 0; b < job.numBundles; ++b) {
        WorldRayCastBundleCommand& bundle = job.bundles[b];
        for (int r = 0; r < bundle.numActiveRays; ++r) {
            WorldRayCastCommand command;
            command.rayInput = bundle.rays[r];
            command.results = bundle.results[r];
            command.resultsCapacity = 1;
            command.useCollector = bundle.useCollector;
            castWorldRay(job, command);
            bundle.numResults[r] = command.numResults;
        }
    }
    return JobStatus::GotNextJob;
}

AutoRayBundleJob bundleJobOf(const JobQueueEntry& entry)
{
    static_assert(sizeof(AutoRayBundleJob) <= sizeof(entry.data), "bundle job too big for a queue entry");
    AutoRayBundleJob job;
    std::memcpy(static_cast<void*>(&job), entry.data, sizeof job);
    return job;
}

// @func 0x0088A008 hkCpuAutoRayBundleJob
JobStatus processAutoRayBundle(JobQueue&, JobQueueEntry& entry)
{
    const AutoRayBundleJob job = bundleJobOf(entry);
    job.rays->numCommandsOut = 0;
    job.rays->numBundlesOut = 0;
    if (job.rayIndices)
        job.rays->bundleIndexedRays(job.rayIndices, job.numRays);
    else
        job.rays->bundleRaysInOctant(job.octant, job.numRays);
    return JobStatus::GotNextJob;
}

// --- queue hooks ----------------------------------------------------------------------------

std::size_t commandSize(int jobType, int subType)
{
    static constexpr std::size_t kCollision[NumCollisionQueries] = {
        sizeof(MoppAabbCommand), sizeof(PairClosestPointsCommand), sizeof(WorldClosestPointsCommand),
        sizeof(PairLinearCastCommand), sizeof(WorldLinearCastCommand)};
    static constexpr std::size_t kRayCast[] = {sizeof(ShapeRayCastCommand), sizeof(WorldRayCastCommand)};
    return jobType == kCollisionQueryJobType ? kCollision[subType] : kRayCast[subType];
}

// Cuts one slice of commands off a job: `out` runs the first numCommandsPerSlice, the
// queued job keeps the rest.
int popSlice(JobQueueEntry& queued, JobQueueEntry& out)
{
    out = queued;
    QueryJob rest = jobOf(queued);
    if (rest.numCommands <= rest.numCommandsPerSlice)
        return JobQueue::kPopQueueEntry;
    QueryJob slice = rest;
    slice.numCommands = rest.numCommandsPerSlice;
    rest.commands = static_cast<std::uint8_t*>(rest.commands)
                  + std::size_t(slice.numCommands) * commandSize(queued.jobType, queued.jobSubType);
    rest.numCommands -= slice.numCommands;
    store(out, slice);
    rest.numBundles = 0;   // the first slice takes the bundles along
    store(queued, rest);
    return JobQueue::kDontPopQueueEntry;
}

// @func 0x00888190 hkpCollisionQueryJobQueueUtils::popCollisionQueryJob
int popCollisionQueryJob(JobQueue&, void*, JobQueueEntry& queued, JobQueueEntry& out)
{
    return popSlice(queued, out);
}

// @func 0x00889CA8 hkpRayCastQueryJobQueueUtils::popRayCastQueryJob
int popRayCastQueryJob(JobQueue&, void*, JobQueueEntry& queued, JobQueueEntry& out)
{
    if (queued.jobSubType == AutoRayBundle) {
        out = queued;
        return JobQueue::kPopQueueEntry;
    }
    return popSlice(queued, out);
}

void sliceDone(const Completion& completion)
{
    if (completion.openSlices->fetch_sub(1) != 1)
        return;
    if (completion.doneFlag)
        completion.doneFlag->fetch_add(1);
    if (completion.semaphore)
        completion.semaphore->release(1);
}

// The fixed-buffer collectors call their storage routine through a pointer, so that the
// SPU code can share them; both kinds of worker use the plain routines here.
void installCollectorImplementations()
{
    FixedBufferCdPointCollector::s_addCdPointImplementation = &FixedBufferCdPointCollector::storePoint;
    FixedBufferRayHitCollector::s_addRayHitImplementation = &FixedBufferRayHitCollector::storeHit;
}

constexpr int kJobFinished = 1;
constexpr int kFollowUpJobAdded = 0;

// @func 0x008883B0 hkpCollisionQueryJobQueueUtils::finishCollisionQueryJob
int finishCollisionQueryJob(JobQueue&, void*, const JobQueueEntry& entry, void*)
{
    sliceDone(jobOf(entry).completion);
    return kJobFinished;
}

// @func 0x00889DE8 hkpRayCastQueryJobQueueUtils::finishRayCastQueryJob
int finishRayCastQueryJob(JobQueue&, void*, const JobQueueEntry& entry, void* addJobOutput)
{
    if (entry.jobSubType != AutoRayBundle) {
        sliceDone(jobOf(entry).completion);
        return kJobFinished;
    }
    // The rays are sorted: cast them.
    constexpr int kCommandsPerSlice = 64;
    const AutoRayBundleJob bundling = bundleJobOf(entry);
    QueryJob cast;
    cast.completion = bundling.completion;
    cast.input = bundling.input;
    cast.broadPhase = bundling.broadPhase;
    cast.commands = bundling.rays->commandsOut;
    cast.numCommands = bundling.rays->numCommandsOut;
    cast.numCommandsPerSlice = kCommandsPerSlice;
    cast.bundles = bundling.rays->bundlesOut;
    cast.numBundles = bundling.rays->numBundlesOut;
    cast.completion.openSlices->store(cast.numSlices());

    auto& followUp = *static_cast<JobQueue::AddJobOutput*>(addJobOutput);
    followUp.job = makeEntry(WorldRayCast, cast);
    followUp.priority = JobQueue::JobPriority::Low;
    followUp.addJob = true;
    return kFollowUpJobAdded;
}

// --- ray bundling ------------------------------------------------------------------------------

struct Bundle {
    int rays[4];
    int count;
};

class BundleBuilder {
public:
    explicit BundleBuilder(const RayBundling& input)
        : m_input(input), m_minCosine(std::fabs(ape::FastCos(input.maxAngle))) {}

    void add(int ray)
    {
        const Vector4& from = m_input.from[ray];
        const Vector4& to = m_input.to[ray];
        const Vector4 direction = directionOf(ray);
        const float maxDistanceSq = (to - from).lengthSquared3() * m_input.maxRelativeDistance;
        for (Bundle& bundle : m_bundles) {
            if (bundle.count >= 4)
                continue;
            const int leader = bundle.rays[0];
            if (direction.dot3(directionOf(leader)) < m_minCosine
                || (m_input.from[leader] - from).lengthSquared3() > maxDistanceSq
                || (m_input.to[leader] - to).lengthSquared3() > maxDistanceSq)
                continue;
            bundle.rays[bundle.count++] = ray;
            return;
        }
        m_bundles.push_back({{ray, 0, 0, 0}, 1});
    }

    void write(RayBundling& out) const
    {
        out.numCommandsOut = 0;
        out.numBundlesOut = 0;
        for (const Bundle& bundle : m_bundles) {
            if (bundle.count == 1) {
                WorldRayCastCommand& command = out.commandsOut[out.numCommandsOut++];
                command = WorldRayCastCommand{};
                command.rayInput = inputFor(bundle.rays[0]);
                command.results = &m_input.results[bundle.rays[0]];
                command.resultsCapacity = 1;
                continue;
            }
            WorldRayCastBundleCommand& command = out.bundlesOut[out.numBundlesOut++];
            command = WorldRayCastBundleCommand{};
            command.numActiveRays = bundle.count;
            for (int i = 0; i < bundle.count; ++i) {
                command.rays[i] = inputFor(bundle.rays[i]);
                command.results[i] = &m_input.results[bundle.rays[i]];
            }
        }
    }

private:
    Vector4 directionOf(int ray) const
    {
        const Vector4 path = m_input.to[ray] - m_input.from[ray];
        const float lengthSq = path.lengthSquared3();
        return lengthSq > 0.0f ? path * (1.0f / std::sqrt(lengthSq)) : Vector4{};
    }
    WorldRayCastInput inputFor(int ray) const
    {
        WorldRayCastInput input;
        input.m_from = toRayVector(m_input.from[ray]);
        input.m_to = toRayVector(m_input.to[ray]);
        return input;
    }

    const RayBundling& m_input;
    float m_minCosine;
    std::vector<Bundle> m_bundles;
};

} // namespace

// @func 0x0088BAC8 hkpRayCastQueryJobQueueUtils bundle rays by index list (NOTE: name guessed)
void RayBundling::bundleIndexedRays(const int* rayIndices, int numIndices)
{
    BundleBuilder builder(*this);
    for (int i = 0; i < numIndices; ++i)
        builder.add(rayIndices[i]);
    builder.write(*this);
}

// @func 0x0088B1E0 hkpRayCastQueryJobQueueUtils bundle rays of one octant (NOTE: name guessed)
void RayBundling::bundleRaysInOctant(int octant, int numRays)
{
    BundleBuilder builder(*this);
    for (int ray = 0; ray < numRays; ++ray) {
        const Vector4 path = to[ray] - from[ray];
        if ((path.x < 0.0f) + 2 * (path.y < 0.0f) + 4 * (path.z < 0.0f) == octant)
            builder.add(ray);
    }
    builder.write(*this);
}

namespace {

// Looks at the shape first when nobody has yet.
bool mustStayOnPpu(const Collidable& collidable)
{
    if (collidable.m_forceCollideOntoPpu == Collidable::kForcePpuShapeUnchecked)
        updateShapeSizeForSpu(const_cast<Collidable&>(collidable));
    return collidable.m_forceCollideOntoPpu != 0;
}

// @func 0x00A86FF0 hkpPairLinearCastJob::setRunsOnSpuOrPpu
bool pairLinearCastsNeedPpu(const QueryJob& job)
{
    const auto* commands = commandsOf<PairLinearCastCommand>(job);
    return std::any_of(commands, commands + job.numCommands, [](const PairLinearCastCommand& command) {
        return mustStayOnPpu(*command.collidableA) || mustStayOnPpu(*command.collidableB);
    });
}

// @func 0x00A87128 hkpShapeRayCastJob::setRunsOnSpuOrPpu
bool shapeRayCastsNeedPpu(const QueryJob& job)
{
    const auto* commands = commandsOf<ShapeRayCastCommand>(job);
    return std::any_of(commands, commands + job.numCommands, [](const ShapeRayCastCommand& command) {
        return std::any_of(command.collidables, command.collidables + command.numCollidables,
                           [](const Collidable* collidable) { return mustStayOnPpu(*collidable); });
    });
}

} // namespace

JobQueueEntry makeEntry(CollisionQuery query, const QueryJob& job)
{
    JobQueueEntry entry{};
    entry.jobType = kCollisionQueryJobType;
    entry.jobSubType = query;
    QueryJob stored = job;
    if (query == PairLinearCast)
        stored.ppuOnly = pairLinearCastsNeedPpu(job);
    store(entry, stored);
    return entry;
}

JobQueueEntry makeEntry(RayCastQuery query, const QueryJob& job)
{
    JobQueueEntry entry{};
    entry.jobType = kRayCastQueryJobType;
    entry.jobSubType = query;
    QueryJob stored = job;
    if (query == ShapeRayCast)
        stored.ppuOnly = shapeRayCastsNeedPpu(job);
    store(entry, stored);
    return entry;
}

JobQueueEntry makeEntry(const AutoRayBundleJob& job)
{
    JobQueueEntry entry{};
    entry.jobType = kRayCastQueryJobType;
    entry.jobSubType = AutoRayBundle;
    std::memcpy(entry.data, &job, sizeof job);
    return entry;
}

// NOTE: the console also names the SPU program (ELF) for each job type; the port's
// workers run the CPU functions.
// @func 0x00888068 hkpCollisionQueryJobQueueUtils::registerWithJobQueue
void registerCollisionQueryJobs(JobQueue& queue)
{
    installCollectorImplementations();
    static const JobQueue::ProcessJobFunc kProcess[NumCollisionQueries] = {
        processMoppAabb, processPairClosestPoints, processWorldClosestPoints, processPairLinearCast,
        processWorldLinearCast};
    JobQueue::JobHandlerFuncs funcs;
    funcs.numProcessFuncs = NumCollisionQueries;
    funcs.processFuncs = const_cast<JobQueue::ProcessJobFunc*>(kProcess);
    funcs.popJobFunc = popCollisionQueryJob;
    funcs.finishJobFunc = finishCollisionQueryJob;
    queue.registerJobHandler(kCollisionQueryJobType, funcs);
}

// @func 0x00888104 hkpRayCastQueryJobQueueUtils::registerWithJobQueue
void registerRayCastQueryJobs(JobQueue& queue)
{
    installCollectorImplementations();
    static const JobQueue::ProcessJobFunc kProcess[NumRayCastQueries] = {processShapeRayCast, processWorldRayCast,
                                                                         processAutoRayBundle};
    JobQueue::JobHandlerFuncs funcs;
    funcs.numProcessFuncs = NumRayCastQueries;
    funcs.processFuncs = const_cast<JobQueue::ProcessJobFunc*>(kProcess);
    funcs.popJobFunc = popRayCastQueryJob;
    funcs.finishJobFunc = finishRayCastQueryJob;
    queue.registerJobHandler(kRayCastQueryJobType, funcs);
}

} // namespace hk::query_jobs
