// NavPower (bfx) round 8: the asynchronous simulation worker ("BFX async sim thread"),
// the error reporter that feeds the user's error sink, and the small change-tracking
// state word kept by tracked objects.
#pragma once

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>

#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::async {

// Worker thread that runs one simulation step each time it is kicked.
// vtable 0x00F2C2D8, base 0x00F2C308.
class AsyncSimThread : public small::Base00F2C308 {
public:
    using Callback = void (*)();
    struct Config {
        bool explicitPriority;  // false: run one step above the creating thread
        int32_t priority;
    };

    explicit AsyncSimThread(const Config& config);
    ~AsyncSimThread() override;

    // Slot 2: hand the worker a step function (and an optional completion hook).
    virtual void Kick(Callback work, Callback onDone);

    bool Started() const { return started_; }

private:
    void Run();

    std::mutex mutex_;
    std::condition_variable cond_;
    std::thread thread_;
    Callback work_ = nullptr;     // field_5C
    Callback onDone_ = nullptr;   // field_60
    bool quit_ = false;           // field_64
    bool started_ = false;        // field_65
    bool kicked_ = false;         // NOTE: port-only latch so a kick is never lost
};

// printf-style error report: goes to the installed error sink, or the log if none.
void SetErrorSink(small3::TextSink* sink);
void ReportError(const char* fmt, ...);

// Change-tracking word: bits 2-3 = hold flags, bits 4-7 = lifecycle state,
// bits 8-31 = change counter bumped on every transition while no hold flag is set.
struct TrackedState;
struct LinkPartner {
    uint32_t field_0;
    TrackedState* owner_4;
};
struct TrackedState {
    LinkPartner* link_0 = nullptr;
    uint32_t word_4 = 0;

    enum : uint32_t { kStateMask = 0xF0, kHoldMask = 0x0C, kCounterStep = 0x100 };
    enum : uint32_t { kIdle = 0x00, kPending = 0x10, kLinked = 0x20, kLinkedPending = 0x30 };

    void Touch();                     // mark pending
    void Link(LinkPartner* other);    // pair with `other`, state = linked
private:
    void SetState(uint32_t state);
};

}  // namespace navpower::async
