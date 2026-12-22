// openTIT - What the log gets when the program crashes or stops moving.
//
// A crash (access violation, division by zero, uncaught exception, abort) writes the kind of
// error, the registers and the calls that led to it, and shows a message box where there are
// windows. The calls are "module+offset" lines; tools/resolve_crash.py turns those of the
// program into function names and lines with the symbols kept from the build.
#pragma once

namespace plat {

// Call from main(), on the main thread.
void InstallCrashReport();

// The main thread says it is still moving. When it has not done so for a while the log gets
// the calls it is in, once per stop. The first call starts the watch; calls of other threads do
// nothing.
void Heartbeat();
// While one lives, standing still is fine (message boxes, waiting for the user).
class WatchPause {
public:
    WatchPause();
    ~WatchPause();
    WatchPause(const WatchPause&) = delete;
    WatchPause& operator=(const WatchPause&) = delete;
};

// Names the calling thread in crash reports.
void NameThread(const char* name);

// For trying the reports out: fails the way the environment variable OPENTIT_FAULT says (read,
// call, stack, throw, abort, divide, thread, hang), if it is set.
void FailOnRequest();

} // namespace plat
