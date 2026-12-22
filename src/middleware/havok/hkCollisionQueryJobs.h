// Collision queries as job-queue work (hkpCollisionQueryJobQueueUtils /
// hkpRayCastQueryJobQueueUtils): each job names an array of commands, one query per
// command, whose results go to buffers the caller provides. A job with many commands is
// handed out in slices, so several workers can share it.
#pragma once
#include <atomic>
#include <cstdint>

#include "middleware/havok/hkBroadPhaseQueries.h"
#include "middleware/havok/hkCollisionInput.h"
#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkJobQueue.h"
#include "middleware/havok/hkMoppCode.h"
#include "middleware/havok/hkWorldQueries.h"

namespace hk {

class SemaphoreBusyWait;

namespace query_jobs {

constexpr int kCollisionQueryJobType = 2;
constexpr int kRayCastQueryJobType = 3;

// How a job reports back: the number of slices still running, and what to signal once
// there is none left.
struct Completion {
    std::atomic<int>* openSlices = nullptr;   // set to numSlices() before queueing
    std::atomic<int>* doneFlag = nullptr;     // incremented when all slices are done
    SemaphoreBusyWait* semaphore = nullptr;   // released then too
};

// --- commands ---------------------------------------------------------------------------

struct MoppAabbCommand {
    Aabb aabb;                    // in the code's frame
    ShapeKey* results = nullptr;  // room for kMaxMoppResults keys; ends with the invalid key
};
constexpr int kMaxMoppResults = 0x400;

struct PairClosestPointsCommand {
    const Collidable* collidableA = nullptr;
    const Collidable* collidableB = nullptr;
    RootCdPoint* results = nullptr;
    int resultsCapacity = 0;
    int numResults = 0;                                  // out
    // When several commands share one results array: the next free entry of it.
    std::atomic<int>* indexIntoSharedResults = nullptr;
};

struct WorldClosestPointsCommand {
    const Collidable* collidable = nullptr;
    RootCdPoint* results = nullptr;
    int resultsCapacity = 0;
    int numResults = 0;   // out
};

struct PairLinearCastCommand {
    Vector4 from, to;     // how A moves
    const Collidable* collidableA = nullptr;
    const Collidable* collidableB = nullptr;
    RootCdPoint* results = nullptr;
    int resultsCapacity = 0;
    int numResults = 0;   // out
    RootCdPoint* startPointResults = nullptr;   // optional
    int startPointCapacity = 0;
    int numStartPointResults = 0;   // out
};

struct WorldLinearCastCommand {
    LinearCastInput input;
    const Collidable* collidable = nullptr;
    RootCdPoint* results = nullptr;
    int resultsCapacity = 0;
    int numResults = 0;   // out
};

// Results of the ray commands: up to resultsCapacity hits, the nearest ones when there
// are more. With useCollector every hit counts, else one per collidable.
struct ShapeRayCastCommand {
    ShapeRayCastInput rayInput;                       // world space
    const Collidable* const* collidables = nullptr;
    int numCollidables = 0;
    WorldRayCastOutput* results = nullptr;
    int resultsCapacity = 0;
    int numResults = 0;   // out
    bool useCollector = false;
};

struct WorldRayCastCommand {
    WorldRayCastInput rayInput;
    WorldRayCastOutput* results = nullptr;
    int resultsCapacity = 0;
    int numResults = 0;   // out
    bool useCollector = false;
    bool stopAfterFirstHit = false;   // any hit will do (single-result commands)
};

struct WorldRayCastBundleCommand {
    WorldRayCastInput rays[4];
    int numActiveRays = 0;
    WorldRayCastOutput* results[4] = {};   // one output per ray
    int numResults[4] = {0, 0, 0, 0};
    bool useCollector = false;
};

// --- jobs -------------------------------------------------------------------------------

// Work common to every kind of query job. What `commands` points to follows from the
// job type and subtype.
struct QueryJob {
    Completion completion;
    void* commands = nullptr;
    int numCommands = 0;
    int numCommandsPerSlice = 1;
    // Query settings; each job kind reads the ones it needs.
    const CollisionInput* input = nullptr;
    const BroadPhaseQueries* broadPhase = nullptr;
    const MoppCode* moppCode = nullptr;
    float tolerance = 0.0f;
    float maxExtraPenetration = 0.0f;
    float castEarlyOutDistance = 0.01f;
    int castMaxIterations = 20;
    // World ray casts only.
    WorldRayCastBundleCommand* bundles = nullptr;
    int numBundles = 0;

    // Set by makeEntry for the pair linear casts and shape ray casts: some collidable in the
    // commands may not go to an SPU, so on the console the job has to run on the PPU.
    // NOTE: the port's workers take either kind.
    bool ppuOnly = false;

    int numSlices() const { return numCommands <= 0 ? 1 : (numCommands - 1) / numCommandsPerSlice + 1; }
};

// Collision query job subtypes.
enum CollisionQuery : std::uint8_t {
    MoppAabb = 0,
    PairClosestPoints = 1,
    WorldClosestPoints = 2,
    PairLinearCast = 3,
    WorldLinearCast = 4,
    NumCollisionQueries
};
// Ray cast query job subtypes.
enum RayCastQuery : std::uint8_t {
    ShapeRayCast = 0,
    WorldRayCast = 1,
    AutoRayBundle = 2,   // sorts rays into bundles, then queues the world ray cast job
    NumRayCastQueries
};

// Sorts rays that start close together and run nearly parallel into bundles of up to
// four; rays left alone become ordinary commands. A ray joins a bundle when its
// direction is within maxAngle of the bundle's first ray and both its ends are nearer to
// that ray's than sqrt(maxRelativeDistance) times its length.
struct RayBundling {
    const Vector4* from = nullptr;
    const Vector4* to = nullptr;
    float maxAngle = 0.0f;
    float maxRelativeDistance = 0.0f;
    WorldRayCastOutput* results = nullptr;   // one per ray

    WorldRayCastCommand* commandsOut = nullptr;
    int numCommandsOut = 0;
    WorldRayCastBundleCommand* bundlesOut = nullptr;
    int numBundlesOut = 0;

    // The rays named by `rayIndices`.
    void bundleIndexedRays(const int* rayIndices, int numIndices);
    // Those of all rays whose direction lies in `octant` (bit i set: negative along i).
    void bundleRaysInOctant(int octant, int numRays);
};
struct AutoRayBundleJob {
    Completion completion;
    RayBundling* rays = nullptr;
    const int* rayIndices = nullptr;   // null: take the octant instead
    int numRays = 0;                   // of rayIndices, or of all rays
    int octant = 0;
    const CollisionInput* input = nullptr;
    const BroadPhaseQueries* broadPhase = nullptr;
};

// Packs a job for JobQueue::addJob and gets it back.
JobQueueEntry makeEntry(CollisionQuery query, const QueryJob& job);
JobQueueEntry makeEntry(RayCastQuery query, const QueryJob& job);
JobQueueEntry makeEntry(const AutoRayBundleJob& job);

// Installs the job types' process, split and finish functions.
void registerCollisionQueryJobs(JobQueue& queue);
void registerRayCastQueryJobs(JobQueue& queue);

} // namespace query_jobs

} // namespace hk
