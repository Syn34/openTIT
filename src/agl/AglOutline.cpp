// openTIT - Ink outlines of the cel-shaded meshes (see AglOutline.h).
#include "ape/sys/ApeJobs.h"
#include "agl/AglOutline.h"

#include "agl/AglRenderQueue.h"
#include "agl/AglState.h"
#include "agl/AglDrawBucket.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"
#include "ape/core/ApeString.h"
#include "ape/core/ApeSystem.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/memory/ApeMem.h"
#include "ape/file/ApeFile.h"
#include "ape/sys/ApeIff.h"
#include "ape/world/ApeDrawParams.h"
#include "platform/Platform.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>
#include <vector>

namespace agl {

namespace {

using ape::iff::IffReader;
using ape::iff::MakeId;

// Largest vertex count of any edge set loaded (0x010DD590); the job
// buffers were sized after it.
uint16_t g_maxOutlineSetVertices = 0;

// Distances (camera space, scaled by the view zoom) of the line width
// curve: full width up to 1 unit, narrowing to kFarWidth at 8 units.
constexpr float kFullWidthDistance = 1.0f;
constexpr float kNarrowDistance = 8.0f;
constexpr float kFarWidth = 2.25f;
// Length of the fade out that starts at the batch's fade distance.
constexpr float kFadeLength = 10.0f;

// The outline vertex: four normalised int16 (8 bytes).
const AglVertexStream kOutlineStreams[] = {
    { 0, static_cast<uint8_t>(gpu::VertexAttribType::ShortNorm), 4, 0, 0, false },
    { 0, 0, 0, 0, 0, false },
};
constexpr uint32_t kOutlineStride = 8;

uint32_t RoundUp(uint32_t value, uint32_t multiple)
{
    return (value + multiple - 1) & ~(multiple - 1);
}

struct EdgePoint {
    float x, y, z;
};
EdgePoint operator-(const EdgePoint& a, const EdgePoint& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
EdgePoint Cross(const EdgePoint& a, const EdgePoint& b)
{
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
float Dot(const EdgePoint& a, const EdgePoint& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

constexpr float kShortNormScale = 1.0f / 32767.0f;

// The vertices of an edge set in object space, blended by their bones when
// the set is skinned (weights in 1/255, bones as three rows of four).
void PlaceEdgeSet(const AglOutlineJob& job, const AglOutlineEdgeSet& set, std::vector<EdgePoint>& out)
{
    out.resize(set.vertexCount);
    const float scale = job.batch->vertScale * kShortNormScale;
    const bool skinned = job.batch->skinned && set.boneIndices && set.boneWeights && job.bones && job.boneCount != 0;
    for (uint16_t v = 0; v < set.vertexCount; ++v) {
        const int16_t* q = set.positions + size_t(v) * 3;
        const float p[4] = { float(q[0]) * scale, float(q[1]) * scale, float(q[2]) * scale, 1.0f };
        if (!skinned) {
            out[v] = { p[0], p[1], p[2] };
            continue;
        }
        float placed[3] = {};
        for (int k = 0; k < 4; ++k) {
            const uint8_t weight = set.boneWeights[size_t(v) * 4 + k];
            const uint8_t bone = set.boneIndices[size_t(v) * 4 + k];
            if (weight == 0 || bone >= job.boneCount)
                continue;
            const float* rows = job.bones + size_t(bone) * 12;
            for (int r = 0; r < 3; ++r)
                placed[r] += (rows[r * 4] * p[0] + rows[r * 4 + 1] * p[1] + rows[r * 4 + 2] * p[2] + rows[r * 4 + 3]) *
                             float(weight) * (1.0f / 255.0f);
        }
        out[v] = { placed[0], placed[1], placed[2] };
    }
}

// An edge is on the silhouette when one of its triangles faces the camera
// and the other does not: the plane through the edge and the camera then has
// the far corners of both triangles on the same side.
bool OnSilhouette(const EdgePoint& start, const EdgePoint& end, const EdgePoint& farA, const EdgePoint& farB,
                  const EdgePoint& camera)
{
    const EdgePoint edge = start - end;
    const EdgePoint towards = start - camera;
    const float sideA = Dot(Cross(edge, farA - end), towards);
    const float sideB = Dot(Cross(edge, start - farB), towards);
    return sideA * sideB < 0.0f;
}

// The silhouette search of one job: the lines of every edge set go into the
// shared vertex buffer as pairs of quantised vertices at half the set's
// scale (skinned vertices may lie outside of the resting range).
void GenerateOutlineGeometry(AglOutlineJob& job)
{
    static thread_local std::vector<EdgePoint> points;
    static thread_local std::vector<uint16_t> lines;
    const EdgePoint camera = { job.cameraPos.x, job.cameraPos.y, job.cameraPos.z };

    for (uint16_t s = 0; s < job.edgeSetCount; ++s) {
        AglOutlineJob::SetOutput& output = job.sets[s];
        output.lineCount = 0;
        const AglOutlineEdgeSet& set = job.batch->edgeSets[s];
        if (!set.positions || !set.edges || !job.geometry || output.vertScale <= 0.0f)
            continue;
        PlaceEdgeSet(job, set, points);
        lines.clear();
        for (uint16_t e = 0; e < set.edgeCount; ++e) {
            const AglOutlineEdge& edge = set.edges[e];
            const uint16_t v[4] = { edge.Index(0), edge.Index(1), edge.Index(2), edge.Index(3) };
            if (std::any_of(v, v + 4, [&](uint16_t index) { return index >= set.vertexCount; }))
                continue;
            if (OnSilhouette(points[v[0]], points[v[1]], points[v[2]], points[v[3]], camera)) {
                lines.push_back(v[1]);
                lines.push_back(v[0]);
            }
        }
        if (lines.empty())
            continue;
        int16_t* out = job.geometry->Reserve(uint32_t(lines.size()), output.firstVertex);
        if (!out)
            continue;
        // PC: a pose can carry the vertices further from the instance than twice
        // the resting range (Bentley in the opening scene, whose root stays
        // behind); the range then grows with them instead of cutting them off.
        for (uint16_t index : lines) {
            const EdgePoint& p = points[index];
            const float reach = std::max({ std::fabs(p.x), std::fabs(p.y), std::fabs(p.z) });
            output.vertScale = std::max(output.vertScale, reach * 0.5f);
        }
        const float quantise = 32767.0f / (2.0f * output.vertScale);
        for (uint16_t index : lines) {
            const EdgePoint& p = points[index];
            for (float value : { p.x, p.y, p.z })
                *out++ = int16_t(std::clamp(value * quantise, -32767.0f, 32767.0f));
            *out++ = 0;
        }
        output.lineCount = uint16_t(lines.size() / 2);
    }
}

// Waits for a job counter to drop to zero (the console polled every 300 us).
void WaitForZero(const std::atomic<uint32_t>& counter)
{
    while (counter.load() != 0)
        plat::SleepUsec(300);
}

} // namespace

// --- outline data ---------------------------------------------------------------

void AglOutlineData::Destroy(AglOutlineData* data)
{
    for (uint32_t i = 0; i < data->batchCount; ++i) {
        AglOutlineBatch* batch = data->batches[i];
        if (!batch)
            continue;
        if (batch->edgeSets) {
            for (uint16_t s = 0; s < batch->edgeSetCapacity; ++s) {
                AglOutlineEdgeSet& set = batch->edgeSets[s];
                if (set.positions)
                    ape::SysFree(set.positions, 0, 0);
                if (set.edges) {
                    ape::MemFree(set.edges);
                    set.edges = nullptr;
                }
                if (set.boneIndices) {
                    ape::MemFree(set.boneIndices);
                    set.boneIndices = nullptr;
                }
                if (set.boneWeights) {
                    ape::MemFree(set.boneWeights);
                    set.boneWeights = nullptr;
                }
            }
            ape::SysFree(batch->edgeSets, 0, 0);
        }
        ape::MemFree(batch);
        data->batches[i] = nullptr;
    }
    if (data->batches) {
        ape::MemFree(data->batches);
        data->batches = nullptr;
    }
    ape::MemFree(data);
}

// @func 0x0079C47C AglOutlineDataRef::~AglOutlineDataRef
AglOutlineDataRef::~AglOutlineDataRef()
{
    if (m_data && --m_data->refCount <= 0)
        AglOutlineData::Destroy(m_data);
}

// @func 0x0079C668 AglOutlineDataRef::operator=
AglOutlineDataRef& AglOutlineDataRef::operator=(AglOutlineData* data)
{
    if (m_data == data)
        return *this;
    AglOutlineData* previous = m_data;
    m_data = data;
    if (data)
        ++data->refCount;
    if (previous && --previous->refCount <= 0)
        AglOutlineData::Destroy(previous);
    return *this;
}

// @func 0x004FD8D4 CreateOutline
AglOutline* CreateOutline(AglTopology* topology)
{
    void* storage = ape::MemAlloc(sizeof(AglOutline));
    AglOutline* outline = storage ? new (storage) AglOutline() : nullptr;
    outline->topology = topology;

    void* dataStorage = ape::MemAlloc(sizeof(AglOutlineData));
    AglOutlineData* data = dataStorage ? new (dataStorage) AglOutlineData() : nullptr;
    if (data)
        data->refCount = 1;
    const int16_t configured = int16_t(ape::g_engineConfig.field_1F4);
    const uint32_t capacity = configured > 0 ? uint32_t(configured) : 1;
    data->batchCount = 0;
    data->batches = static_cast<AglOutlineBatch**>(ape::MemAlloc(capacity * sizeof(AglOutlineBatch*)));
    std::memset(data->batches, 0, capacity * sizeof(AglOutlineBatch*));

    // The outline takes its own reference; the creation reference goes.
    outline->data = data;
    if (--data->refCount <= 0)
        AglOutlineData::Destroy(data);
    return outline;
}

void DestroyOutline(AglOutline* outline)
{
    if (!outline)
        return;
    outline->data = nullptr;
    outline->~AglOutline();
    ape::MemFree(outline);
}

// --- geometry buffer --------------------------------------------------------------

void AglOutlineGeometry::Flip()
{
    frame = (frame + 1) & 1;
    base = static_cast<uint8_t*>(vertices[frame].data);
    cursor = base;
    end.store(base + vertexBytes);
}

int16_t* AglOutlineGeometry::Reserve(uint32_t count, uint32_t& first)
{
    const ptrdiff_t bytes = ptrdiff_t(count) * stride;
    uint8_t* top = end.load();
    do {
        if (!base || top - cursor < bytes)
            return nullptr;
    } while (!end.compare_exchange_weak(top, top - bytes));
    first = uint32_t(top - bytes - base) / stride;
    return reinterpret_cast<int16_t*>(top - bytes);
}

void AglOutlineGeometry::Close()
{
    const uint32_t freeBytes = uint32_t(end.load() - cursor);
    minFreeBytes = std::min(minFreeBytes, freeBytes);
    end.store(nullptr);
    cursor = nullptr;
    base = nullptr;
}

// --- outline renderer -------------------------------------------------------------

// @func 0x004FD214 AglOutlineSystem::AglOutlineSystem
AglOutlineSystem::AglOutlineSystem() = default;

AglOutlineSystem& GetOutlineSystem()
{
    static AglOutlineSystem system;
    return system;
}

void AglOutlineSystem::Init()
{
    material = AglMaterial::Create();
    material->shaderClass = FindShaderClass(ape::HashNameNoCase("LineOutline"));

    const int32_t configured = int32_t(ape::g_engineConfig.field_1EC);
    const uint32_t units = configured != 0 ? uint32_t(configured) : 1;
    geometry = new AglOutlineGeometry();
    geometry->vertexBytes = units * 16;
    geometry->vertexCapacity = units * 2;
    geometry->stride = kOutlineStride;
    geometry->minFreeBytes = geometry->vertexBytes;
    VertexDeclInit(&geometry->decl, kOutlineStreams, kOutlineStride);
    for (AglMemBlock& block : geometry->vertices)
        MemBlockAlloc(&block, geometry->vertexBytes, 0x80, gpu::MemoryLocation::Main, 2);

    jobs.Init(kMaxJobs, nullptr, true);
    // The console also empties field_04 here (it is empty already).
    pendingJobs.store(0);
}

// @func 0x0050F9A4 AglOutlineSystem::Shutdown
void AglOutlineSystem::Shutdown()
{
    field_04.Release();   // the console only empties it (it never holds storage)
    jobs.Clear(true);
    if (geometry) {
        for (AglMemBlock& block : geometry->vertices)
            MemBlockFree(&block);
        delete geometry;
        geometry = nullptr;
    }
    // NOTE: the console releases the material without checking it, so
    // Init must have run.
    if (material) {
        material->Release();
        material = nullptr;
    }
}

// @func 0x004FDBB8 AglOutlineSystem::Queue
void AglOutlineSystem::Queue(const AglOutline* outline, const ape::world::ApeDrawParams& params)
{
    const AglRenderTarget* view = GetRenderingView();

    AglOutlineRequest request;
    request.outline = outline;
    request.world = params.matrix;
    ape::Matrix34TransformPoint(request.viewPos, params.matrix.translation, view->view);
    request.cameraPos = view->camera.translation;
    request.boneCount = params.boneCount;
    // The palette is copied: the jobs run after the caller's data is gone.
    const size_t paletteBytes = size_t(params.boneCount) * 12 * sizeof(float);
    float* bones = static_cast<float*>(FrameScratchAlloc(paletteBytes));
    if (params.boneCount != 0)
        std::memcpy(bones, params.bonePalette, paletteBytes);
    request.bones = bones;

    if (const AglOutlineData* data = outline->data.Get())
        QueueBatches(*data, request);
}

namespace {
// CPU kernel of the outline edge job: generates the geometry of each job
// record of the element array.
void OutlineEdgeKernel(const ape::JobDescriptor& descriptor)
{
    const ape::ArrayJobArgs args = ape::GetArrayJobArgs(descriptor);
    auto* jobs = static_cast<AglOutlineJob*>(const_cast<void*>(args.elements));
    for (uint32_t i = 0; i < *args.count; ++i)
        GenerateOutlineGeometry(jobs[i]);
}
} // namespace

// @func 0x004FD2E0 AglOutlineSystem::QueueBatches
void AglOutlineSystem::QueueBatches(const AglOutlineData& data, const AglOutlineRequest& request)
{
    const AglOutline& outline = *request.outline;
    const AglTopology& topology = *outline.topology;
    const float distance = -request.viewPos.z * GetViewConstants().zoom;

    for (uint32_t i = 0; i < data.batchCount; ++i) {
        const AglMaterial* partMaterial = topology.meshes[i].material;
        if (!(partMaterial->flags & AglMaterial::kFlag_20))
            continue;
        const AglOutlineBatch* batch = data.batches[i];
        if (batch->edgeSetCount == 0)
            continue;

        // The line narrows with distance and fades out past the batch's
        // fade distance.
        float width = outline.width;
        if (distance > kNarrowDistance)
            width = kFarWidth;
        else if (distance > kFullWidthDistance)
            width = kFarWidth + (width - kFarWidth) *
                    (1.0f - (distance - kFullWidthDistance) / (kNarrowDistance - kFullWidthDistance));
        const float fade = std::clamp((distance - batch->fadeStart) / kFadeLength, 0.0f, 1.0f);
        const float thickness = width * (1.0f - fade);
        if (outline.color[3] == 0 || thickness <= 0.0f)
            continue;

        auto* job = new (FrameScratchAlloc(sizeof(AglOutlineJob))) AglOutlineJob();
        job->batch = batch;
        if (batch->skinned) {
            job->boneCount = request.boneCount;
            job->bones = request.bones;
        }
        ape::Matrix34InvTransformPoint(job->cameraPos, request.cameraPos, request.world);
        job->geometry = geometry;
        // NOTE: the console's job block has room for 16 edge sets.
        job->edgeSetCount = std::min<uint16_t>(batch->edgeSetCount, AglOutlineJob::kMaxEdgeSets);
        job->world = request.world;
        std::memcpy(job->color, outline.color, sizeof(job->color));
        job->thickness = thickness;
        for (uint16_t s = 0; s < job->edgeSetCount; ++s) {
            job->sets[s].vertScale = batch->vertScale;
            job->sets[s].lineCount = 0;
        }

        if (jobs.Count() < kMaxJobs)
            jobs.PushBack(job);
        // One edge extraction job per batch; Draw waits for pendingJobs.
        static const bool registered = (ape::RegisterJobKernel(ape::JobProgram::OutlineEdges, OutlineEdgeKernel), true);
        (void)registered;
        static const uint32_t kOneJob = 1;
        static const uint32_t kJobStride = sizeof(AglOutlineJob);
        ape::StartOutlineEdgeJob(ape::ArrayJobArgs{ job, &kOneJob, &kJobStride, nullptr }, &pendingJobs);
    }
}

// @func 0x00517048 AglOutlineSystem::Draw
void AglOutlineSystem::Draw()
{
    WaitForZero(pendingJobs);
    DrawLines();
}

namespace {

// The view of an outline draw job.
struct OutlineDrawContext {
    ape::Matrix44 viewProj;
    const AglOutlineGeometry* geometry;
};

// The outline draw job: the draw state and lines of each job data block.
// Vertex constants 0-3 hold the transform to clip space, 4 the line colour
// and 5.x the scale of the vertices.
// NOTE: the console draws every end point again as a round dot 0.8 times as
// wide as the line; the port's line program closes the corners itself.
void OutlineDrawKernel(const ape::JobDescriptor& descriptor)
{
    const ape::ArrayJobArgs args = ape::GetArrayJobArgs(descriptor);
    const auto* jobs = static_cast<AglOutlineJob* const*>(args.elements);
    const auto& context = *static_cast<const OutlineDrawContext*>(args.context);
    gpu::CommandList& cmd = Cmd();

    cmd.SetStencilTestEnable(false);
    cmd.SetAlphaTestEnable(false);
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(gpu::BlendFactor::SrcAlpha, gpu::BlendFactor::OneMinusSrcAlpha,
                     gpu::BlendFactor::SrcAlpha, gpu::BlendFactor::OneMinusSrcAlpha);
    cmd.SetBlendEquation(gpu::BlendEquation::Add, gpu::BlendEquation::Add);
    BindVertexArrays(&context.geometry->decl, context.geometry->vertices[context.geometry->frame].Ptr());

    for (uint32_t i = 0; i < *args.count; ++i) {
        const AglOutlineJob& job = *jobs[i];
        ape::Matrix44 world = {};
        const ape::Vec3* const axes[4] = { &job.world.xAxis, &job.world.yAxis, &job.world.zAxis, &job.world.translation };
        for (int r = 0; r < 4; ++r)
            world.rows[r] = { axes[r]->x, axes[r]->y, axes[r]->z, r == 3 ? 1.0f : 0.0f };
        ape::Matrix44 toClip;
        ape::Matrix44Mul(toClip, world, context.viewProj);
        float constants[20];
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r)
                constants[c * 4 + r] = (&toClip.rows[r].x)[c];
        for (int c = 0; c < 4; ++c)
            constants[16 + c] = float(job.color[c]) * (1.0f / 255.0f);
        cmd.SetVertexProgramConstants(0, 20, constants);
        cmd.SetLineWidth(job.thickness);

        for (uint16_t s = 0; s < job.edgeSetCount; ++s) {
            const AglOutlineJob::SetOutput& set = job.sets[s];
            if (set.lineCount == 0)
                continue;
            const float scale[4] = { 2.0f * set.vertScale, 0.0f, 0.0f, 1.0f };
            cmd.SetVertexProgramConstants(5, 4, scale);
            cmd.DrawArrays(gpu::PrimitiveType::Lines, set.firstVertex, uint32_t(set.lineCount) * 2);
        }
    }
    cmd.SetLineWidth(1.0f);
}

} // namespace

// @func 0x0051669C AglOutlineSystem::StartDrawJob
void AglOutlineSystem::StartDrawJob(const AglOutlineDrawBatch& batch)
{
    static const bool registered = (ape::RegisterJobKernel(ape::JobProgram::OutlineDraw, OutlineDrawKernel), true);
    (void)registered;
    static const uint32_t kStride = sizeof(AglOutlineJob*);
    const OutlineDrawContext context{ GetViewConstants().viewProj, geometry };
    ape::StartOutlineDrawJob(ape::ArrayJobArgs{ batch.jobs, &batch.count, &kStride, &context }, &pendingDrawJobs);
}

// NOTE: the console starts one job per outline; the port gathers runs of
// neighbouring ones, as the job list itself serves as the element array.
// @func 0x00516970 AglOutlineSystem::StartDrawJobs
void AglOutlineSystem::StartDrawJobs()
{
    AglOutlineDrawBatch batch;
    for (uint16_t i = 0; i < jobs.Count(); ++i) {
        AglOutlineJob* const& job = jobs[i];
        const bool hasLines = std::any_of(job->sets, job->sets + job->edgeSetCount,
                                          [](const AglOutlineJob::SetOutput& set) { return set.lineCount != 0; });
        if (hasLines) {
            if (batch.count == 0)
                batch.jobs = &job;
            ++batch.count;
        }
        if (batch.count != 0 && (!hasLines || i + 1 == jobs.Count())) {
            StartDrawJob(batch);
            batch = AglOutlineDrawBatch();
        }
    }
}

// Sets up the line pass: the LineOutline programs and vertex constant 6 =
// {0.05, 0, 1 / zNear, (zNear - zFar) / (zNear * zFar)} of the view being
// drawn, then starts the jobs that draw the lines; the render state is
// forgotten after.
// @func 0x00516CD0 AglOutlineSystem::DrawLines
void AglOutlineSystem::DrawLines()
{
    if (jobs.Count() == 0 || !material || !material->shaderClass || !geometry)
        return;
    BindTechniquePrograms(material->shaderClass->GetTechnique(0));
    const AglRenderTarget* view = GetRenderingView();
    const float zNear = view ? view->zNear : 1.0f;
    const float zFar = view ? view->zFar : 100.0f;
    const float depthParams[4] = { 0.05f, 0.0f, 1.0f / zNear, (zNear - zFar) / (zNear * zFar) };
    Cmd().SetVertexProgramConstants(6, 4, depthParams);
    CommitFragmentProgram();
    pendingDrawJobs.store(0);
    StartDrawJobs();
    InvalidateRenderState();
}

// @func 0x005244A8 AglOutlineSystem::WaitForDrawJobs
void AglOutlineSystem::WaitForDrawJobs()
{
    WaitForZero(pendingDrawJobs);
}

void AglOutlineSystem::BeginFrame()
{
    if (geometry)
        geometry->Flip();
}

void AglOutlineSystem::EndFrame()
{
    if (geometry)
        geometry->Close();
    // NOTE: where the console empties the job list was not located (most
    // likely the draw command job writes the count back); the port drops the
    // frame's jobs here, after the outline pass.
    jobs.Clear();
}

// @func 0x0050D2E0 InitOutlines
bool InitOutlines()
{
    using ape::iff::RegisterChunkHandler;
    RegisterChunkHandler(MakeId('O', 'U', 'T', 'L'), OutlineChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('O', 'U', 'T', 'B'), OutlineEdgeSetChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('O', 'U', 'T', 'A'), OutlineSetHeaderChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('O', 'U', 'T', 'V'), OutlineVertexChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('O', 'U', 'T', 'E'), OutlineEdgesChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('O', 'U', 'T', 'O'), OutlineBoneIndexChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('O', 'U', 'T', 'W'), OutlineBoneWeightChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('O', 'T', 'L', 'H'), OutlineHeaderChunkHandler, 0, nullptr, 0);
    GetOutlineSystem().Init();
    return true;
}

// --- chunk handlers ------------------------------------------------------------------

// @func 0x00523C98 OutlineChunkHandler
// Adds the outline batch of the topology's next submesh and reads its
// chunks.
int OutlineChunkHandler(IffReader* reader, void* arg)
{
    auto* topology = static_cast<AglTopology*>(arg);
    if (!topology->outline)
        topology->outline = CreateOutline(topology);
    AglOutlineData* data = topology->outline->data.Get();

    // One batch per submesh; the submeshes come first in the file.
    if (!data || data->batchCount >= topology->meshCount) {
        plat::Log(plat::LogLevel::Warning, "%s: outline without a submesh skipped\n", reader->file->GetName());
        return 1;
    }
    void* storage = ape::MemAlloc(sizeof(AglOutlineBatch));
    AglOutlineBatch* batch = storage ? new (storage) AglOutlineBatch() : nullptr;
    data->batches[data->batchCount++] = batch;

    // Character materials set their own fade distance (float constant 4).
    const AglSubMesh* part = topology->meshes[data->batchCount - 1].mesh;
    const auto* material = static_cast<const AglMaterial*>(part->owner);
    const uint32_t classHash = material && material->shaderClass ? material->shaderClass->GetNameHash() : 0;
    if (classHash == ape::HashNameNoCase("SlyCharacter") || classHash == ape::HashNameNoCase("SlyCharacter2"))
        batch->fadeStart = material->constants ? material->constants[4] : 0.0f;

    reader->ParseChunks(batch);
    return 1;
}

// @func 0x00523DF4 OutlineHeaderChunkHandler
int OutlineHeaderChunkHandler(IffReader* reader, void* arg)
{
    auto* batch = static_cast<AglOutlineBatch*>(arg);
    uint8_t version = 0;
    uint16_t numBatches = 0;
    float vertScale = 0.0f;
    uint8_t isSkinned = 0;
    reader->ReadU8(&version);
    reader->ReadU16(&numBatches);
    reader->ReadFloat(&vertScale);
    reader->ReadU8(&isSkinned);
    if (numBatches == 0)
        return 1;

    batch->vertScale = vertScale;
    batch->edgeSetCount = 0;
    batch->edgeSetCapacity = numBatches;
    batch->skinned = isSkinned != 0;
    const size_t bytes = size_t(numBatches) * sizeof(AglOutlineEdgeSet);
    batch->edgeSets = static_cast<AglOutlineEdgeSet*>(ape::SysAlloc(0x10, bytes, 0, 0));
    // The file may hold fewer sets than it announces; all are looked at when they are freed.
    for (uint16_t i = 0; batch->edgeSets && i < numBatches; ++i)
        new (&batch->edgeSets[i]) AglOutlineEdgeSet();
    return 1;
}

// @func 0x00523F04 OutlineEdgeSetChunkHandler
int OutlineEdgeSetChunkHandler(IffReader* reader, void* arg)
{
    auto* batch = static_cast<AglOutlineBatch*>(arg);
    if (batch->edgeSetCount >= batch->edgeSetCapacity || !batch->edgeSets)
        return 1;   // more sets than the header announced
    AglOutlineEdgeSet* set = &batch->edgeSets[batch->edgeSetCount++];
    *set = AglOutlineEdgeSet();
    reader->ParseChunks(set);
    return 1;
}

// @func 0x00523F74 OutlineSetHeaderChunkHandler
int OutlineSetHeaderChunkHandler(IffReader* reader, void* arg)
{
    auto* set = static_cast<AglOutlineEdgeSet*>(arg);
    uint8_t version = 0;
    uint16_t numVerts = 0;
    uint16_t numEdges = 0;
    uint8_t isSkinned = 0;
    reader->ReadU8(&version);
    reader->ReadU16(&numVerts);
    reader->ReadU16(&numEdges);
    reader->ReadU8(&isSkinned);
    if (numVerts == 0 || numEdges == 0)
        return 1;

    // Buffers are padded to 8 vertices / 16 edges for the job's DMA.
    set->vertexCount = numVerts;
    const uint32_t paddedVerts = RoundUp(numVerts, 8);
    set->positions = static_cast<int16_t*>(ape::SysAlloc(0x80, paddedVerts * 3 * sizeof(int16_t), 0, 0));
    g_maxOutlineSetVertices = std::max(g_maxOutlineSetVertices, set->vertexCount);
    if (isSkinned) {
        set->boneIndices = static_cast<uint8_t*>(ape::MemAlloc(paddedVerts * 4));
        set->boneWeights = static_cast<uint8_t*>(ape::MemAlloc(paddedVerts * 4));
    }
    set->edgeCount = numEdges;
    set->edges = static_cast<AglOutlineEdge*>(ape::MemAlloc(RoundUp(numEdges, 16) * sizeof(AglOutlineEdge)));
    return 1;
}

// "OUTV": the quantised positions. The console registers the mesh index
// chunk handler (IndexChunkHandler, 0x00524108) for it, which reads the
// payload and swaps 3 x count 16-bit values when the file has the other
// byte order.
int OutlineVertexChunkHandler(IffReader* reader, void* arg)
{
    auto* set = static_cast<AglOutlineEdgeSet*>(arg);
    if (!set->positions)
        return 1;
    // Never more than the header made room for.
    reader->Read(set->positions, std::min<uint32_t>(reader->GetChunkSize(), RoundUp(set->vertexCount, 8) * 6));
    if (reader->flags & ape::iff::kIffReader_SwapArrays) {
        for (uint32_t i = 0; i < uint32_t(set->vertexCount) * 3; ++i) {
            const uint16_t v = uint16_t(set->positions[i]);
            set->positions[i] = int16_t(uint16_t((v >> 8) | (v << 8)));
        }
    }
    return 1;
}

// @func 0x005241F0 OutlineEdgesChunkHandler
// The file stores four 16-bit indices per edge; they are packed to five
// bytes (see AglOutlineEdge).
int OutlineEdgesChunkHandler(IffReader* reader, void* arg)
{
    auto* set = static_cast<AglOutlineEdgeSet*>(arg);
    if (!set->edges)
        return 1;
    const uint32_t size = std::min<uint32_t>(reader->GetChunkSize(), RoundUp(set->edgeCount, 16) * 8);
    auto* indices = static_cast<uint16_t*>(ape::MemAlloc(RoundUp(set->edgeCount, 16) * 4 * sizeof(uint16_t)));
    reader->Read(indices, size);
    if (reader->flags & ape::iff::kIffReader_SwapArrays) {
        for (uint32_t i = 0; i < uint32_t(set->edgeCount) * 4; ++i)
            indices[i] = uint16_t((indices[i] >> 8) | (indices[i] << 8));
    }
    for (uint16_t e = 0; e < set->edgeCount; ++e) {
        AglOutlineEdge& edge = set->edges[e];
        const uint16_t* src = &indices[e * 4];
        uint8_t low = 0;
        for (int k = 0; k < 4; ++k) {
            edge.high[k] = uint8_t(src[k] >> 2);
            low = uint8_t(low | ((src[k] & 3) << (2 * k)));
        }
        edge.low = low;
    }
    if (indices)
        ape::MemFree(indices);
    return 1;
}

// @func 0x00524400 OutlineBoneIndexChunkHandler
int OutlineBoneIndexChunkHandler(IffReader* reader, void* arg)
{
    auto* set = static_cast<AglOutlineEdgeSet*>(arg);
    if (set->boneIndices)
        reader->Read(set->boneIndices, std::min<uint32_t>(reader->GetChunkSize(), RoundUp(set->vertexCount, 8) * 4));
    return 1;
}

// @func 0x00524454 OutlineBoneWeightChunkHandler
int OutlineBoneWeightChunkHandler(IffReader* reader, void* arg)
{
    auto* set = static_cast<AglOutlineEdgeSet*>(arg);
    if (set->boneWeights)
        reader->Read(set->boneWeights, std::min<uint32_t>(reader->GetChunkSize(), RoundUp(set->vertexCount, 8) * 4));
    return 1;
}

} // namespace agl
