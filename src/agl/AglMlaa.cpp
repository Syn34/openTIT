// openTIT - morphological antialiasing pass. See AglMlaa.h.
#include "agl/AglMlaa.h"

#include "agl/AglTypes.h"
#include "agl/AglVideo.h"
#include "agl/gpu/Device.h"

#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace agl {

namespace {

constexpr uint8_t kDefaultThreshold = 0x59;   // the game's setting
constexpr uint8_t kDefaultMaxRun = 10;
constexpr uint32_t kDefaultWorkers = 4;

bool g_mlaaEnabled = true;   // 0x01163F81 (the console: once the SPU tasks are up)
std::atomic<bool> g_mlaaRequested{false};   // 0x01163FC7 (inverted: "already run this frame")

const uint8_t* PixelAt(const uint8_t* image, uint32_t pitch, uint32_t x, uint32_t y)
{
    return image + size_t(y) * pitch + size_t(x) * 4;
}

bool Differs(const uint8_t* a, const uint8_t* b, uint8_t threshold)
{
    for (int c = 0; c < 4; ++c) {
        if (std::abs(int(a[c]) - int(b[c])) > threshold)
            return true;
    }
    return false;
}

// One image seen along rows (vertical = false) or along columns: "along" is
// the run direction, "across" the direction the edges separate.
struct View {
    const uint8_t* image;
    uint32_t pitch, along, across;
    bool vertical;

    const uint8_t* At(uint32_t a, uint32_t c) const
    {
        return vertical ? PixelAt(image, pitch, c, a) : PixelAt(image, pitch, a, c);
    }
};

// Whether there is an edge between line `c` and line `c + 1` at position `a`.
bool CrossEdge(const View& v, uint32_t a, uint32_t c, uint8_t threshold)
{
    return c + 1 < v.across && Differs(v.At(a, c), v.At(a, c + 1), threshold);
}

// Whether line `c` has an edge between positions `a - 1` and `a`.
bool AlongEdge(const View& v, int64_t a, uint32_t c, uint8_t threshold)
{
    return a > 0 && a < int64_t(v.along) && Differs(v.At(uint32_t(a - 1), c), v.At(uint32_t(a), c), threshold);
}

// Height of the end of a run at boundary `a` between lines c and c + 1:
// +0.5 when the crossing edge is on line c, -0.5 when it is on line c + 1.
float EndHeight(const View& v, int64_t a, uint32_t c, uint8_t threshold)
{
    if (AlongEdge(v, a, c, threshold))
        return 0.5f;
    if (AlongEdge(v, a, c + 1, threshold))
        return -0.5f;
    return 0.0f;
}

// Silhouette height at `t` in [0, length] for a run with end heights h0, h1.
float LineHeight(float h0, float h1, float t, float length)
{
    if (h0 != 0.0f && h1 != 0.0f && (h0 > 0.0f) != (h1 > 0.0f))
        return h0 + (h1 - h0) * (t / length);           // Z shape: one straight line
    const float half = length * 0.5f;
    if (t < half)
        return h0 * (1.0f - t / half);                   // left L (or half of a U)
    return h1 * ((t - half) / half);                     // right L
}

void Blend(uint8_t* dst, const uint8_t* own, const uint8_t* other, float weight)
{
    for (int c = 0; c < 4; ++c)
        dst[c] = uint8_t(std::lround(own[c] + (int(other[c]) - int(own[c])) * weight));
}

} // namespace

MlaaHandler::~MlaaHandler()
{
    Shutdown();
}

// @func 0x0060E0B4 EdgePostMlaaHandler::Init
// The console creates the "EDGE MLAA" taskset with one task per SPU and
// carves the job descriptors out of the caller's buffer.
bool MlaaHandler::Init(uint32_t workerCount)
{
    if (!m_workers.empty())
        return false;
    m_quit = false;
    m_generation = 0;
    const uint32_t count = std::max<uint32_t>(workerCount, 1);
    for (uint32_t i = 0; i < count; ++i)
        m_workers.emplace_back([this, i] { WorkerMain(i); });
    return true;
}

// @func 0x0060E4B0 EdgePostMlaaHandler::Shutdown
void MlaaHandler::Shutdown()
{
    if (m_workers.empty())
        return;
    Wait();
    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_quit = true;
    }
    m_wake.notify_all();
    for (std::thread& worker : m_workers)
        worker.join();
    m_workers.clear();
}

// @func 0x0060DE84 EdgePostMlaaHandler::Prepare
// Every worker's job shares the image description; the band each one takes
// follows from its index (the console writes the index into each job).
void MlaaHandler::Prepare(const MlaaJob& job)
{
    Wait();
    std::lock_guard<std::mutex> guard(m_lock);
    m_job = job;
    if (!m_job.destination)
        m_job.destination = const_cast<uint8_t*>(m_job.source);
}

// @func 0x0060E01C EdgePostMlaaHandler::Kick
void MlaaHandler::Kick()
{
    if (m_workers.empty() || !m_job.source || m_job.width < 2 || m_job.height < 2)
        return;
    std::lock_guard<std::mutex> guard(m_lock);
    const size_t bytes = size_t(m_job.pitch) * m_job.height;
    m_source.assign(m_job.source, m_job.source + bytes);
    m_intermediate = m_source;
    m_busy = true;
    m_phase = 1;
    m_pending = uint32_t(m_workers.size());
    ++m_generation;
    m_wake.notify_all();
}

// @func 0x0060DFD0 EdgePostMlaaHandler::Wait
// The console polls the job's done flag with a short sleep.
void MlaaHandler::Wait()
{
    std::unique_lock<std::mutex> guard(m_lock);
    m_phaseDone.wait(guard, [this] { return !m_busy; });
}

void MlaaHandler::FinishPhase(std::unique_lock<std::mutex>& guard)
{
    if (--m_pending > 0) {
        const uint32_t phase = m_phase;
        m_phaseDone.wait(guard, [this, phase] { return m_phase != phase || m_quit; });
        return;
    }
    // Last worker out moves everyone on.
    if (m_phase == 1 && !m_job.horizontalOnly) {
        m_horizontal = m_intermediate;
        m_phase = 2;
        m_pending = uint32_t(m_workers.size());
    } else {
        // Publish the result.
        const size_t bytes = size_t(m_job.pitch) * m_job.height;
        std::memcpy(m_job.destination, m_intermediate.data(), bytes);
        m_phase = 0;
        m_busy = false;
    }
    m_phaseDone.notify_all();
}

void MlaaHandler::WorkerMain(uint32_t index)
{
    uint64_t seen = 0;
    std::unique_lock<std::mutex> guard(m_lock);
    for (;;) {
        m_wake.wait(guard, [this, seen] { return m_quit || m_generation != seen; });
        if (m_quit)
            return;
        seen = m_generation;
        for (uint32_t pass = 1; pass <= 2 && m_phase == pass; ++pass) {
            guard.unlock();
            RunPass(pass == 2, index);
            guard.lock();
            FinishPhase(guard);
        }
    }
}

// One pass over this worker's band of lines. Every pixel of the band
// gathers the blends of the runs on both of its sides, so bands never
// write each other's pixels. Edges always come from the original image; the
// horizontal pass blends original colours into the intermediate image, the
// vertical pass blends the intermediate colours into the result.
void MlaaHandler::RunPass(bool vertical, uint32_t index)
{
    const MlaaJob& job = m_job;
    const uint32_t along = vertical ? job.height : job.width;
    const uint32_t across = vertical ? job.width : job.height;
    const View edges{ m_source.data(), job.pitch, along, across, vertical };
    // The vertical pass reads the horizontal result from its snapshot, as
    // the other workers are rewriting the intermediate image.
    const uint8_t* colourImage = vertical ? m_horizontal.data() : m_source.data();
    const View colours{ colourImage, job.pitch, along, across, vertical };
    uint8_t* out = m_intermediate.data();
    auto outAt = [&](uint32_t a, uint32_t c) {
        return vertical ? out + size_t(a) * job.pitch + size_t(c) * 4 : out + size_t(c) * job.pitch + size_t(a) * 4;
    };

    const uint32_t workers = uint32_t(m_workers.size());
    const uint32_t first = uint32_t(uint64_t(across) * index / workers);
    const uint32_t last = uint32_t(uint64_t(across) * (index + 1) / workers);
    const uint32_t maxRun = job.maxRun ? job.maxRun : along;

    // Edge lines that touch the band: between c and c + 1 for c in
    // [first - 1, last - 1].
    const uint32_t lineBegin = first > 0 ? first - 1 : 0;
    for (uint32_t c = lineBegin; c < last && c + 1 < across; ++c) {
        uint32_t a = 0;
        while (a < along) {
            if (!CrossEdge(edges, a, c, job.threshold)) {
                ++a;
                continue;
            }
            uint32_t end = a;
            while (end < along && end - a < maxRun && CrossEdge(edges, end, c, job.threshold))
                ++end;
            const float length = float(end - a);
            const float h0 = EndHeight(edges, a, c, job.threshold);
            const float h1 = EndHeight(edges, end, c, job.threshold);
            if (h0 != 0.0f || h1 != 0.0f) {
                for (uint32_t i = a; i < end; ++i) {
                    const float h = LineHeight(h0, h1, float(i - a) + 0.5f, length);
                    const float weight = std::min(std::fabs(h), 0.5f);
                    if (weight <= 0.0f)
                        continue;
                    // The pixel on the side the line bulges into takes some
                    // of the other side's colour.
                    const uint32_t target = h > 0.0f ? c : c + 1;
                    const uint32_t other = h > 0.0f ? c + 1 : c;
                    if (target < first || target >= last)
                        continue;
                    Blend(outAt(i, target), colours.At(i, target), colours.At(i, other), weight);
                }
            }
            a = end;
        }
    }
}

MlaaHandler& GetMlaaHandler()
{
    static MlaaHandler s_handler;
    return s_handler;
}

void SetMlaaEnabled(bool enabled)
{
    g_mlaaEnabled = enabled;
}

bool IsMlaaEnabled()
{
    return g_mlaaEnabled;
}

void RequestFrameMlaa()
{
    g_mlaaRequested = true;
}

// @func 0x0053C8F8 ApplyMlaaToDisplayBuffer
// Once per frame (when enabled and asked for): the console waits for the
// previous frame's job, prepares the job for the display buffer just drawn
// and kicks it. On the PC the GPU does the pass on its way to the window; only a device that
// draws into plain memory has the worker threads run it, to the end, before the flip.
void ApplyMlaaToDisplayBuffer(uint32_t displayIndex)
{
    if (!g_mlaaEnabled || !g_mlaaRequested)
        return;
    g_mlaaRequested = false;
    gpu::Device* device = gpu::GetDevice();
    if (!device || device->SmoothNextFlip())
        return;
    const AglSurface* surface = GetBackBufferViews().monoColor[displayIndex & 1];
    if (!surface)
        return;
    const gpu::GpuPtr memory = surface->Ptr();
    if (memory.IsNull())
        return;
    device->WaitIdle();
    MlaaJob job;
    job.source = static_cast<const uint8_t*>(memory.data);
    job.destination = const_cast<uint8_t*>(job.source);
    job.width = surface->width;
    job.height = surface->height;
    job.pitch = surface->pitch;
    job.threshold = kDefaultThreshold;
    job.maxRun = kDefaultMaxRun;
    MlaaHandler& handler = GetMlaaHandler();
    if (!handler.IsInitialized())
        handler.Init(kDefaultWorkers);
    handler.Prepare(job);
    handler.Kick();
    handler.Wait();
}

} // namespace agl
