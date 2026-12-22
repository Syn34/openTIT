// openTIT - The physics job queue and its worker threads. See PhysicsJobQueue.h.
#include "sly/game/PhysicsJobQueue.h"

#include "middleware/havok/hkJobQueue.h"

#include <algorithm>
#include <memory>

namespace sly {

PhysicsJobQueue::PhysicsJobQueue(int workerCount)
{
    workerCount = std::max(1, workerCount);
    m_workers.reserve(size_t(workerCount));
    for (int i = 0; i < workerCount; ++i)
        m_workers.emplace_back([this] { Run(); });
}

PhysicsJobQueue::~PhysicsJobQueue()
{
    WaitIdle();
    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_quit = true;
    }
    m_wake.notify_all();
    for (std::thread& worker : m_workers)
        worker.join();
}

void PhysicsJobQueue::Push(std::function<void()> job)
{
    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_jobs.push_back(std::move(job));
    }
    m_wake.notify_one();
}

void PhysicsJobQueue::WaitIdle()
{
    std::unique_lock<std::mutex> guard(m_lock);
    m_idle.wait(guard, [this] { return m_jobs.empty() && m_busy == 0; });
}

void PhysicsJobQueue::Run()
{
    for (;;) {
        std::function<void()> job;
        {
            std::unique_lock<std::mutex> guard(m_lock);
            m_wake.wait(guard, [this] { return m_quit || !m_jobs.empty(); });
            if (m_jobs.empty())
                return;   // quitting
            job = std::move(m_jobs.front());
            m_jobs.pop_front();
            ++m_busy;
        }
        job();
        {
            std::lock_guard<std::mutex> guard(m_lock);
            --m_busy;
        }
        m_idle.notify_all();
    }
}

namespace {
std::unique_ptr<PhysicsJobQueue> g_physicsJobs;     // the worker threads
std::unique_ptr<hk::JobQueue> g_havokJobs;          // 0x00F64C94
std::unique_ptr<hk::CpuJobThreadPool> g_havokPool;  // 0x00F64C90
} // namespace

PhysicsJobQueue* GetPhysicsJobQueue() { return g_physicsJobs.get(); }
hk::JobQueue* GetHavokJobQueue() { return g_havokJobs.get(); }
hk::CpuJobThreadPool* GetHavokJobThreadPool() { return g_havokPool.get(); }

// @func 0x00341A78 SetUpPhysicsJobQueue
// One worker per spare hardware thread, at most as many as the console's
// SPUs. A step of the physics world is spread over them too
// (sly/physics/PhysicsStepJobs.h). The level's world registers its query jobs
// with the Havok queue when it is made (ResourceManager::CreateWorld).
void SetUpPhysicsJobQueue()
{
    if (g_physicsJobs)
        return;
    const int hardware = int(std::thread::hardware_concurrency());
    const int workers = std::clamp(hardware - 1, 1, PhysicsJobQueue::kConsoleWorkers);
    g_physicsJobs = std::make_unique<PhysicsJobQueue>(workers);
    g_havokPool = std::make_unique<hk::CpuJobThreadPool>(workers);
    g_havokJobs = std::make_unique<hk::JobQueue>();
}

// @func 0x00341D5C ShutDownPhysicsJobQueue
// Lets queued jobs finish, then stops the workers.
void ShutDownPhysicsJobQueue()
{
    if (g_havokPool)
        g_havokPool->waitForCompletion();
    g_havokJobs.reset();
    g_havokPool.reset();
    g_physicsJobs.reset();
}

} // namespace sly
