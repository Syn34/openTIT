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
#include <cstring>
#include <new>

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

// The silhouette search of one job. NOTE: this was an SPU program on the
// console, which is not part of the PPU binary; until a CPU version exists
// every edge set reports no vertices.
void GenerateOutlineGeometry(AglOutlineJob& job)
{
    for (uint16_t i = 0; i < job.edgeSetCount; ++i)
        job.sets[i].vertexCount = 0;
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
            job->sets[s].vertexCount = 0;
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

// Sets up the line pass: the LineOutline programs, vertex constant 6 =
// {0.05, 0, 1 / zNear, (zNear - zFar) / (zNear * zFar)} of the view being
// drawn; the render state is forgotten after. (The console also binds the
// geometry buffer's vertex layout here; on the PC a draw of the buffer
// would pass the layout itself, see DrawInlineVertices.)
// NOTE: the console then starts SPU jobs (0x00516970 / 0x0051669C) that
// write one line draw per generated edge set into the command buffer; the
// PC generates no outline geometry yet (GenerateOutlineGeometry), so there
// is nothing to draw.
// @func 0x00516CD0 DrawOutlineLines
void AglOutlineSystem::DrawLines()
{
    if (jobs.Count() == 0 || !material || !geometry)
        return;
    BindTechniquePrograms(material->shaderClass->GetTechnique(0));
    const AglRenderTarget* view = GetRenderingView();
    const float zNear = view ? view->zNear : 1.0f;
    const float zFar = view ? view->zFar : 100.0f;
    const float depthParams[4] = { 0.05f, 0.0f, 1.0f / zNear, (zNear - zFar) / (zNear * zFar) };
    Cmd().SetVertexProgramConstants(6, 4, depthParams);
    CommitFragmentProgram();
    pendingDrawJobs.store(0);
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
    const uint32_t classHash = material->shaderClass->GetNameHash();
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
