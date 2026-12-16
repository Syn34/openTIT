// openTIT - morphological antialiasing (the console's Edge MLAA post
// process) as a PC post-process pass over a 32-bit colour image in memory.
//
// The console ran Edge MLAA on SPUs over the finished frame: the handler
// owns a task per SPU, each job gets a band of the image, and the game
// waits for the previous frame's jobs before kicking the next ones. The PC
// handler keeps that shape with worker threads: Prepare describes the job,
// Kick starts it, Wait blocks until the image is done.
//
// The pass: an edge separates two neighbouring pixels whose colours differ
// by more than the threshold in any channel. Each run of edges along a row
// (or column) is classified by the edges that cross it at its ends (L, Z
// and U shapes); the reconstructed silhouette line gives each pixel along
// the run the fraction of the other side's colour it should take.
#pragma once

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace agl {

struct MlaaJob {
    const uint8_t* source = nullptr;   // image to analyse
    uint8_t* destination = nullptr;    // may be the source (in place)
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t pitch = 0;                // bytes per row (4-byte pixels)
    uint8_t threshold = 0;             // per channel difference that makes an edge
    uint8_t maxRun = 0;                // longest edge run treated as one shape (0 = unlimited)
    bool horizontalOnly = false;       // skip the vertical-edge pass
};

class MlaaHandler {
public:
    MlaaHandler() = default;
    ~MlaaHandler();
    MlaaHandler(const MlaaHandler&) = delete;
    MlaaHandler& operator=(const MlaaHandler&) = delete;

    // Starts `workerCount` workers (at least one). False when already up.
    bool Init(uint32_t workerCount);
    // Waits for running work and stops the workers.
    void Shutdown();
    bool IsInitialized() const { return !m_workers.empty(); }

    // Describes the next job and splits it into one band per worker.
    void Prepare(const MlaaJob& job);
    // Starts the prepared job.
    void Kick();
    // Blocks until the kicked job is done (returns at once when idle).
    void Wait();

private:
    void WorkerMain(uint32_t index);
    void RunPass(bool vertical, uint32_t index);
    void FinishPhase(std::unique_lock<std::mutex>& guard);

    std::vector<std::thread> m_workers;
    std::mutex m_lock;
    std::condition_variable m_wake;
    std::condition_variable m_phaseDone;
    MlaaJob m_job;
    std::vector<uint8_t> m_source;        // copy of the input (in-place jobs)
    std::vector<uint8_t> m_intermediate;  // pass output
    std::vector<uint8_t> m_horizontal;    // snapshot of the horizontal result (vertical pass input)
    uint64_t m_generation = 0;            // bumped by Kick
    uint32_t m_phase = 0;                 // 0 idle, 1 horizontal, 2 vertical
    uint32_t m_pending = 0;               // workers still in the phase
    bool m_busy = false;
    bool m_quit = false;
};

MlaaHandler& GetMlaaHandler();

// Runs the pass over the display surface `displayIndex` before it is shown
// (only while enabled).
void SetMlaaEnabled(bool enabled);
bool IsMlaaEnabled();
void ApplyMlaaToDisplayBuffer(uint32_t displayIndex);
// Asks for the pass on the frame being drawn (a view marked with
// AglRenderTarget::postAntialias was drawn); ApplyMlaaToDisplayBuffer runs
// it once and clears the request.
void RequestFrameMlaa();

} // namespace agl
