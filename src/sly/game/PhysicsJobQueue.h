// openTIT - The physics job queue and its worker threads.
//
// On PS3 the game gives Havok a job queue served by a pool of SPU threads
// (hkSpuUtil on the engine's SPURS instance, an hkSpuJobThreadPool of six
// SPUs and an hkJobQueue the physics world registers its job types with).
// It is built when a level is entered and torn down when it is left.
//
// The PC equivalent is a plain pool of worker threads draining a FIFO of
// jobs, with a wait for the queue to go idle.
#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace hk {
class JobQueue;
class CpuJobThreadPool;
}

namespace sly {

class PhysicsJobQueue {
public:
    // The console runs the physics jobs on six SPUs.
    static constexpr int kConsoleWorkers = 6;

    explicit PhysicsJobQueue(int workerCount);
    ~PhysicsJobQueue();

    PhysicsJobQueue(const PhysicsJobQueue&) = delete;
    PhysicsJobQueue& operator=(const PhysicsJobQueue&) = delete;

    void Push(std::function<void()> job);
    // Blocks until every pushed job has finished.
    void WaitIdle();
    int WorkerCount() const { return int(m_workers.size()); }

private:
    void Run();

    std::mutex m_lock;
    std::condition_variable m_wake;
    std::condition_variable m_idle;
    std::deque<std::function<void()>> m_jobs;
    int m_busy = 0;
    bool m_quit = false;
    std::vector<std::thread> m_workers;
};

// The level's queue (0x00F64C94), null outside levels.
PhysicsJobQueue* GetPhysicsJobQueue();
// The level's Havok job queue (0x00F64C94 on the console) and the pool that
// serves it (0x00F64C90); null outside levels.
hk::JobQueue* GetHavokJobQueue();
hk::CpuJobThreadPool* GetHavokJobThreadPool();
// Level entry: the worker pool and queue (0x00341A78).
void SetUpPhysicsJobQueue();
// Level exit: queue and pool go away (0x00341D5C).
void ShutDownPhysicsJobQueue();

} // namespace sly
