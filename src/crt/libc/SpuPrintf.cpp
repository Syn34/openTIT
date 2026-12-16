// openTIT - the SPU printf server, PC version. See SpuPrintf.h.
#include "crt/libc/SpuPrintf.h"

#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <set>
#include <thread>

namespace crt {

namespace {

constexpr size_t kLineSize = 0x400;   // the server's text buffer

// One posted request and its answer.
struct Request {
    SpuPrintfStore store;
    uint32_t argsOffset = 0;
    bool answered = false;
    int result = 0;
};

// The server's state (the console keeps it in one static block guarded by
// the "_lc_spf" lightweight mutex).
struct Server {
    std::mutex lock;                 // "_lc_spf"
    bool running = false;
    SpuPrintfHandler handler = nullptr;
    std::set<uint32_t> groups;       // attached SPU thread groups
    std::set<uint32_t> threads;      // attached SPU threads
    // Event queue.
    std::mutex queueLock;
    std::condition_variable queueSignal;
    std::condition_variable answerSignal;
    std::deque<Request*> queue;
    bool quit = false;
    std::thread thread;
    char line[kLineSize] = {};
};

Server& GetServer()
{
    static Server s_server;
    return s_server;
}

// @func 0x00726588 SpuPrintfLock
// The lock serialising initialise, finalise, attach and detach (created on
// first use; the console creates the lightweight mutex "_lc_spf" here).
std::mutex& SpuPrintfLock()
{
    return GetServer().lock;
}

// @func 0x0072642C SpuPrintfDefaultHandler
// Writes the text to the console (the console's TTY channel 2).
int SpuPrintfDefaultHandler(const char* text)
{
    const size_t length = std::strlen(text);
    std::fwrite(text, 1, length, stdout);
    std::fflush(stdout);
    return int(length);
}

// @func 0x00726474 SpuPrintfServerThread
// "_SPU_printf_server": takes requests until told to quit; each is formatted
// into the server's line buffer, answered with its length (the console's
// mailbox write to the SPU) and passed to the handler.
void SpuPrintfServerThread()
{
    Server& server = GetServer();
    for (;;) {
        Request* request = nullptr;
        {
            std::unique_lock<std::mutex> guard(server.queueLock);
            server.queueSignal.wait(guard, [&server] { return server.quit || !server.queue.empty(); });
            if (server.queue.empty())
                return;   // quit
            request = server.queue.front();
            server.queue.pop_front();
        }
        const int length = FormatSpuPrintf(server.line, sizeof server.line, request->store, request->argsOffset);
        {
            std::lock_guard<std::mutex> guard(server.queueLock);
            request->result = length;
            request->answered = true;
        }
        server.answerSignal.notify_all();
        if (length >= 0)
            server.handler(server.line);
    }
}

} // namespace

// @func 0x007265F0 SpuPrintfInitialize
// Starts the server thread with `handler` (null = the default output).
// NOTE: `priority` is the console's PPU thread priority; host threads run
// at the default priority.
int SpuPrintfInitialize(int priority, SpuPrintfHandler handler)
{
    (void)priority;
    Server& server = GetServer();
    std::lock_guard<std::mutex> guard(SpuPrintfLock());
    if (server.running)
        return kSpuPrintf_Busy;
    server.handler = handler ? handler : SpuPrintfDefaultHandler;
    {
        std::lock_guard<std::mutex> queueGuard(server.queueLock);
        server.quit = false;
        server.queue.clear();
    }
    server.thread = std::thread(SpuPrintfServerThread);
    server.running = true;
    return 0;
}

// @func 0x00726314 SpuPrintfFinalize
// Tells the server thread to quit, waits for it and drops every attachment.
int SpuPrintfFinalize()
{
    Server& server = GetServer();
    std::lock_guard<std::mutex> guard(SpuPrintfLock());
    if (!server.running)
        return kSpuPrintf_NotRunning;
    {
        std::lock_guard<std::mutex> queueGuard(server.queueLock);
        server.quit = true;
    }
    server.queueSignal.notify_all();
    if (server.thread.joinable())
        server.thread.join();
    {
        // Requests nobody will serve any more fail.
        std::lock_guard<std::mutex> queueGuard(server.queueLock);
        for (Request* request : server.queue) {
            request->result = kSpuPrintf_NotRunning;
            request->answered = true;
        }
        server.queue.clear();
    }
    server.answerSignal.notify_all();
    server.groups.clear();
    server.threads.clear();
    server.running = false;
    return 0;
}

// @func 0x00725FC0 SpuPrintfAttachGroup
int SpuPrintfAttachGroup(uint32_t group)
{
    Server& server = GetServer();
    std::lock_guard<std::mutex> guard(SpuPrintfLock());
    if (!server.running)
        return kSpuPrintf_NotRunning;
    return server.groups.insert(group).second ? 0 : kSpuPrintf_Busy;
}

// @func 0x00726094 SpuPrintfAttachThread
int SpuPrintfAttachThread(uint32_t thread)
{
    Server& server = GetServer();
    std::lock_guard<std::mutex> guard(SpuPrintfLock());
    if (!server.running)
        return kSpuPrintf_NotRunning;
    return server.threads.insert(thread).second ? 0 : kSpuPrintf_Busy;
}

// @func 0x0072616C SpuPrintfDetachGroup
int SpuPrintfDetachGroup(uint32_t group)
{
    Server& server = GetServer();
    std::lock_guard<std::mutex> guard(SpuPrintfLock());
    if (!server.running)
        return kSpuPrintf_NotRunning;
    return server.groups.erase(group) ? 0 : kSpuPrintf_NotRunning;
}

// @func 0x0072623C SpuPrintfDetachThread
int SpuPrintfDetachThread(uint32_t thread)
{
    Server& server = GetServer();
    std::lock_guard<std::mutex> guard(SpuPrintfLock());
    if (!server.running)
        return kSpuPrintf_NotRunning;
    return server.threads.erase(thread) ? 0 : kSpuPrintf_NotRunning;
}

// The client side (the console's spu_printf on the SPU): queues the request
// and blocks until the server answers.
int SpuPrintfPost(uint32_t group, uint32_t thread, const SpuPrintfStore& store, uint32_t argsOffset)
{
    Server& server = GetServer();
    {
        std::lock_guard<std::mutex> guard(SpuPrintfLock());
        if (!server.running)
            return kSpuPrintf_NotRunning;
        if (!server.threads.count(thread) && !server.groups.count(group))
            return kSpuPrintf_Invalid;
    }
    Request request;
    request.store = store;
    request.argsOffset = argsOffset;
    std::unique_lock<std::mutex> guard(server.queueLock);
    if (server.quit)
        return kSpuPrintf_NotRunning;
    server.queue.push_back(&request);
    server.queueSignal.notify_one();
    server.answerSignal.wait(guard, [&request] { return request.answered; });
    return request.result;
}

} // namespace crt
