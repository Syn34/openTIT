// The NavPower asynchronous simulation driver (system +0x40): a queue of deferred work run
// after (or as) each simulation step, optionally on a worker thread.
#include <algorithm>
#include <new>

#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall2.h"

namespace navpower::api {

namespace {
// Worker-thread body: runs the queue of the system's simulator.
// @func 0x0067C444 RunSystemAsyncQueue
void RunSystemAsyncQueue() { System().asyncSim_40->RunQueued(); }
}  // namespace

// @func 0x0067CE04 CreateAsyncSimulator
AsyncSimulator* CreateAsyncSimulator() {
    return new (r8::Memory().Allocate(sizeof(AsyncSimulator), small2::g_defaultTag)) AsyncSimulator();
}

void AsyncSimulator::operator delete(void* p) { r8::Memory().Free(p); }

// @func 0x0067C6A4 AsyncSimulator::~AsyncSimulator
// @func 0x0067C764 AsyncSimulator::~AsyncSimulator  (deleting destructor)
AsyncSimulator::~AsyncSimulator() {
    delete thread_8;  // joins the worker
    thread_8 = nullptr;
    NavLock lock;
    for (refs::TrackedHandle* handle : queue_4) delete handle;
    queue_4.clear();
}

// @func 0x0067CBD4 AsyncSimulator::SimulateAsync
void AsyncSimulator::SimulateAsync(float simTime, const replay::AsyncSimSpec* spec) {
    {
        NavLock lock;
        if (enabled_18) {
            const bool sameSettings = spec->applyThreadPriority == spec_C.applyThreadPriority &&
                                      spec->threadPriority == spec_C.threadPriority &&
                                      spec->xbox360Processor == spec_C.xbox360Processor;
            if (!sameSettings) {
                delete thread_8;
                thread_8 = nullptr;
                spec_C = *spec;
            }
            if (!thread_8) {
                thread_8 = r22::CreateAsyncSimThread({spec->applyThreadPriority, spec->threadPriority});
                if (!thread_8) async::ReportError("Unable to start asynchronous simulation\n");
            }
            if (thread_8) {
                queue_4.push_back(refs::NewValueHandle(simTime));
            }
        }
    }
    if (enabled_18 && thread_8) {
        thread_8->Kick(&RunSystemAsyncQueue, completion_1C);
        return;
    }
    // Disabled, or the worker could not be started: simulate right here.
    r23::SystemSimulate(simTime);
}

// @func 0x0067C654 AsyncSimulator::RunQueued
void AsyncSimulator::RunQueued() {
    // The lock is released while each handle runs, so the work can use the API.
    for (;;) {
        refs::TrackedHandle* handle;
        {
            NavLock lock;
            if (queue_4.empty()) return;
            handle = queue_4.front();
            queue_4.erase(queue_4.begin());
        }
        if (!handle) return;
        handle->Run();
        delete handle;
    }
}

// @func 0x0067C490 AsyncSimulator::SetCompletionCallback
void AsyncSimulator::SetCompletionCallback(CompletionCallback callback) { completion_1C = callback; }

// @func 0x0067C498 AsyncSimulator::InvokeCompletionCallback
void AsyncSimulator::InvokeCompletionCallback() const {
    if (completion_1C) completion_1C();
}

// @func 0x0067C5D0 AsyncSimulator::EnableAsyncSimulation
void AsyncSimulator::EnableAsyncSimulation(bool enable) {
    if (enable) {
        enabled_18 = true;
        return;
    }
    if (!enabled_18) return;
    RunQueued();
    enabled_18 = false;
}

// @func 0x00A773B8 AsyncSimulator::IsSimulating
bool AsyncSimulator::IsSimulating() const { return enabled_18; }

// @func 0x0067C67C AsyncSimulator::Queue
void AsyncSimulator::Queue(refs::TrackedHandle* handle) {
    NavLock lock;
    queue_4.push_back(handle);
}

// @func 0x00A773C0 AsyncSimulator::CancelPendingCreation
void AsyncSimulator::CancelPendingCreation(refs::RefBlock* block) {
    refs::TrackedHandle* found = nullptr;
    {
        NavLock lock;
        auto it = std::find_if(queue_4.rbegin(), queue_4.rend(),
                               [block](const refs::TrackedHandle* h) { return h->block_4 == block; });
        if (it == queue_4.rend()) return;
        found = *it;
        queue_4.erase(std::next(it).base());
    }
    delete found;
}

}  // namespace navpower::api
