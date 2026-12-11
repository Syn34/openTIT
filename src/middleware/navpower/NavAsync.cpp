#include "middleware/navpower/NavAsync.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "crt/libc/Libc.h"

namespace navpower::async {

// The original takes the creating thread's priority minus one (or 999 if that cannot be
// read), builds a mutex + condition and starts a joinable 64 KB thread; each failure is
// reported ("Unable to create mutex/condition attribute/worker thread for asynchronous
// processing.") and leaves the object not started.
// @func 0x00670664 AsyncSimThread::AsyncSimThread
AsyncSimThread::AsyncSimThread(const Config& config) {
    (void)config;  // host threads run at normal priority
    try {
        thread_ = std::thread([this] { Run(); });
        started_ = true;
    } catch (...) {
        ReportError("Unable to create worker thread for asynchronous processing.\n");
    }
}

// @func 0x0066FE78 AsyncSimThread::~AsyncSimThread
// @func 0x0066FEF4 AsyncSimThread::~AsyncSimThread  (deleting destructor)
AsyncSimThread::~AsyncSimThread() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        quit_ = true;
        kicked_ = true;
    }
    cond_.notify_one();
    if (thread_.joinable()) thread_.join();
}

// @func 0x0066FE44 AsyncSimThread::Kick
void AsyncSimThread::Kick(Callback work, Callback onDone) {
    if (!work) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        work_ = work;
        onDone_ = onDone;
        kicked_ = true;
    }
    cond_.notify_one();
}

// Thread body: sleep until kicked, run the step and its completion hook, repeat until quit.
// @func 0x006709A8 AsyncSimThread::Run
void AsyncSimThread::Run() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        cond_.wait(lock, [this] { return kicked_; });
        kicked_ = false;
        if (quit_) break;
        work_();
        if (onDone_) onDone_();
    }
}

static small3::TextSink* g_errorSink = nullptr;  // global system -> field_0C
void SetErrorSink(small3::TextSink* sink) { g_errorSink = sink; }

// @func 0x0067AB60 ReportError
void ReportError(const char* fmt, ...) {
    char buffer[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof buffer, fmt, args);
    va_end(args);
    if (g_errorSink)
        g_errorSink->Write(buffer, static_cast<int>(std::strlen(buffer)));
    else
        small3::LogPrintf("%s", buffer);
}

// Replacing the state clears the hold flags, so the counter always advances.
void TrackedState::SetState(uint32_t state) {
    uint32_t w = (word_4 & ~0xFFu) | state;
    if ((w & kHoldMask) == 0) w += kCounterStep;
    word_4 = w;
}

// Idle -> pending, linked -> linked+pending; in any other state only the counter moves
// (and only when no hold flag is set).
// @func 0x0067A260 TrackedState::Touch
void TrackedState::Touch() {
    uint32_t state = word_4 & kStateMask;
    if (state == kIdle)
        SetState(kPending);
    else if (state == kLinked)
        SetState(kLinkedPending);
    else if ((word_4 & kHoldMask) == 0)
        word_4 += kCounterStep;
}

// Only an unlinked object can be linked; a null partner still moves it to "linked".
// @func 0x0067A8C4 TrackedState::Link
void TrackedState::Link(LinkPartner* other) {
    if (link_0) return;
    if (other) {
        other->owner_4 = this;
        link_0 = other;
    }
    SetState(kLinked);
}

}  // namespace navpower::async
