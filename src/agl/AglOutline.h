// openTIT - Ink outlines of the cel-shaded meshes.
//
// Sly's characters and props are drawn with a dark ink line along their
// silhouettes. The mesh files carry, per submesh, a compact edge list
// ("OUTL" chunks): quantised vertex positions and, for every mesh edge, the
// two edge vertices and the third vertex of each adjacent triangle. Each
// frame the renderer queues one job per outlined submesh that is close
// enough to the camera; the job finds the silhouette edges against the
// object-space camera position and writes line geometry into a double
// buffered vertex buffer, which the outline pass then draws with the
// "LineOutline" material.
//
// On the console the silhouette search ran as SPU jobs and the draw command
// generation too; the PPU only queued the work. The port keeps the queue
// (AglOutlineJob) and runs both as CPU jobs.
#pragma once

#include "agl/AglPrimitives.h"
#include "agl/AglTypes.h"
#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"

#include <atomic>
#include <cstdint>

namespace ape::iff { struct IffReader; }
namespace ape::world { struct ApeDrawParams; }

namespace agl {

class AglMaterial;
class AglTopology;

// One mesh edge of an edge set, packed into five bytes: the four vertex
// indices (edge start, edge end, and the far vertex of each adjacent
// triangle) keep their high eight bits in bytes 0..3 and their low two bits
// in byte 4 (two bits per index, index 0 in the lowest bits). Indices are
// therefore limited to 10 bits.
struct AglOutlineEdge {
    uint8_t high[4];
    uint8_t low;

    uint16_t Index(int i) const { return uint16_t((high[i] << 2) | ((low >> (2 * i)) & 3)); }
};
static_assert(sizeof(AglOutlineEdge) == 5, "outline edges are 5 bytes");

// The edges of one piece of a submesh ("OUTB" chunk, 0x18 bytes).
struct AglOutlineEdgeSet {
    uint16_t vertexCount = 0;         // +0x00 "numVerts"
    int16_t* positions = nullptr;     // +0x04 3 x int16 per vertex, scaled by the batch's vertScale
    uint16_t edgeCount = 0;           // +0x08 "numEdges"
    AglOutlineEdge* edges = nullptr;  // +0x0C
    uint8_t* boneIndices = nullptr;   // +0x10 skinned sets: 4 bone indices per vertex ("OUTO")
    uint8_t* boneWeights = nullptr;   // +0x14 skinned sets: 4 weights per vertex ("OUTW")
};

// The outline data of one submesh ("OUTL" chunk, 0x14 bytes).
struct AglOutlineBatch {
    AglOutlineEdgeSet* edgeSets = nullptr;  // +0x00
    // +0x04: distance from the camera at which the line starts to fade
    // (over 10 units). 15 by default; character materials ("SlyCharacter",
    // "SlyCharacter2") take it from their float constant 4.
    float fadeStart = 15.0f;
    float vertScale = 1.0f;           // +0x08 "vertScale" of the quantised positions
    uint16_t edgeSetCount = 0;        // +0x0C sets read so far
    uint16_t edgeSetCapacity = 0;     // +0x0E "numBatches"
    bool skinned = false;             // +0x10 bit 7 "isSkinned"
};

// Batches of all submeshes of a topology, shared between topology copies
// (0x0C bytes, reference counted).
struct AglOutlineData {
    int16_t refCount = 0;             // +0x00
    uint32_t batchCount = 0;          // +0x04
    AglOutlineBatch** batches = nullptr;   // +0x08 one per submesh, EngineConfig +0x1F4 entries

    // Frees every batch and edge set and the data itself.
    static void Destroy(AglOutlineData* data);
};

// Counted reference to an AglOutlineData.
class AglOutlineDataRef {
public:
    AglOutlineDataRef() = default;
    ~AglOutlineDataRef();
    AglOutlineDataRef(const AglOutlineDataRef&) = delete;
    AglOutlineDataRef& operator=(const AglOutlineDataRef&) = delete;
    // Takes a reference to 'data' and drops the previous one.
    AglOutlineDataRef& operator=(AglOutlineData* data);

    AglOutlineData* Get() const { return m_data; }
    AglOutlineData* operator->() const { return m_data; }

private:
    AglOutlineData* m_data = nullptr;
};

// The outline of a topology (AglTopology::outline, 0x10 bytes): its edge
// data and the line style.
struct AglOutline {
    AglOutlineDataRef data;                  // +0x00
    AglTopology* topology = nullptr;         // +0x04
    uint8_t color[4] = {0x19, 0x19, 0x19, 0xFF};   // +0x08 RGBA, a dark grey by default
    float width = 7.25f;                     // +0x0C line width close to the camera
};

// Creates the (empty) outline of 'topology'.
AglOutline* CreateOutline(AglTopology* topology);
// Frees an outline created by CreateOutline (the topology's destructor).
void DestroyOutline(AglOutline* outline);

// Double buffered vertex buffer the outline jobs write their lines into
// (0x200 bytes on the console). Vertices are four normalised int16 (8 bytes).
struct AglOutlineGeometry {
    AglVertexDecl decl;                // +0x00
    AglMemBlock vertices[2];           // +0x80
    uint32_t vertexBytes = 0;          // +0xA0 bytes per buffer (EngineConfig +0x1EC * 16)
    uint32_t vertexCapacity = 0;       // +0xA4 vertices per buffer
    uint32_t stride = 8;               // +0xA8
    uint32_t minFreeBytes = 0;         // +0xAC lowest free space seen at the end of a frame
    uint32_t frame = 0;                // +0xB0 buffer in use
    uint8_t* base = nullptr;           // +0xB4 start of the buffer in use
    uint8_t* cursor = nullptr;         // +0xB8 next free byte
    // +0x100: end of the buffer in use. The jobs reserve space by moving it
    // down atomically (Reserve).
    std::atomic<uint8_t*> end{nullptr};

    // Starts writing into the other buffer (start of a render frame).
    void Flip();
    // Records the free space left and stops writing (end of a render frame).
    void Close();
    // Room for 'count' vertices of this frame (null when the buffer is
    // full); 'first' becomes the number of the first one.
    int16_t* Reserve(uint32_t count, uint32_t& first);
};

// Per-batch outline work of one frame. On the console this was the 0x50
// byte SPU job descriptor plus the 0x160 byte job data block; the job
// filled in the per-set vertex counts.
struct AglOutlineJob {
    static constexpr int kMaxEdgeSets = 16;

    const AglOutlineBatch* batch = nullptr;
    ape::Vec3 cameraPos;               // camera position in object space
    uint16_t boneCount = 0;            // skinned batches: the draw's bone palette
    const float* bones = nullptr;      // 3x4 matrices
    AglOutlineGeometry* geometry = nullptr;
    // Results per edge set (the console marks unused entries with 0xFFFF).
    struct SetOutput {
        float vertScale = 1.0f;        // of the quantised positions; the lines are written at half of it
        uint16_t lineCount = 0;        // silhouette edges found
        uint32_t firstVertex = 0;      // two vertices per line
    };
    SetOutput sets[kMaxEdgeSets];
    uint16_t edgeSetCount = 0;         // job data +0x100
    ape::Matrix34 world;               // job data +0x110
    uint8_t color[4] = {};             // job data +0x150 RGBA
    float thickness = 0.0f;            // job data +0x154 width after the distance fade
};

// The outline draw jobs of one pass (0x1C bytes on the console): the job
// data blocks with lines are gathered and handed out in runs.
struct AglOutlineDrawBatch {
    AglOutlineJob* const* jobs = nullptr;    // the elements of the run being gathered
    uint32_t count = 0;
};

// What QueueOutline passes on for one draw of an outlined topology.
struct AglOutlineRequest {
    const AglOutline* outline = nullptr;   // +0x00
    uint8_t boneCount = 0;                 // +0x04
    const float* bones = nullptr;          // +0x08 copy of the palette in frame memory
    ape::Matrix34 world;                   // +0x10
    ape::Vec3 viewPos;                     // +0x80 object origin in camera space
    ape::Vec3 cameraPos;                   // +0x90 camera position in world space
};

// The outline renderer state (the function-local static object at
// 0x011DE300 on the console, guard 0x011DE480).
class AglOutlineSystem {
public:
    AglOutlineSystem();

    // Shared material, geometry buffers and job list (InitOutlines).
    void Init();
    // Frees what Init created (renderer shutdown).
    void Shutdown();
    // Queues the outline jobs of one draw of 'outline' (0x004FDBB8).
    void Queue(const AglOutline* outline, const ape::world::ApeDrawParams& params);
    // Queues a job for every batch of 'data' that is in range (0x004FD2E0).
    void QueueBatches(const AglOutlineData& data, const AglOutlineRequest& request);
    // Waits for the outline jobs, then draws their lines (0x00517048).
    void Draw();
    // Waits until the jobs that build the outline draw commands are done
    // (0x005244A8).
    void WaitForDrawJobs();
    // Render frame start / end of the geometry buffer.
    void BeginFrame();
    void EndFrame();

    // Outlines are queued only while set. SlyApp::field_0B (no command line
    // switch sets it) clears it for the whole run; the motion trail mask turns it off around its draw.
    bool enabled = true;                         // +0x00
    // +0x04: an array of 0xA0-byte elements. NOTE: only created and
    // emptied; no reader is known.
    ape::ApeArrayBase field_04{0xA0};
    // +0x18: jobs queued this frame (at most 256).
    ape::ApeTArray<AglOutlineJob*> jobs;
    AglOutlineGeometry* geometry = nullptr;      // +0x1C null when the buffers could not be allocated
    AglMaterial* material = nullptr;             // +0x20 "LineOutline"
    std::atomic<uint32_t> pendingJobs{0};        // +0x80 outline jobs still running
    std::atomic<uint32_t> pendingDrawJobs{0};    // +0x100 draw command jobs still running

    static constexpr uint16_t kMaxJobs = 0x100;

private:
    // Draws the generated lines (0x00516CD0).
    void DrawLines();
    // Hands every job that found lines to a draw job (0x00516970).
    void StartDrawJobs();
    // Starts the draw job of one run of outlines (0x0051669C).
    void StartDrawJob(const AglOutlineDrawBatch& batch);
};

AglOutlineSystem& GetOutlineSystem();

// Registers the outline chunk handlers and sets up the outline renderer.
bool InitOutlines();

// Chunk handlers of the outline data.
int OutlineChunkHandler(ape::iff::IffReader* reader, void* arg);         // "OUTL" (topology)
int OutlineHeaderChunkHandler(ape::iff::IffReader* reader, void* arg);   // "OTLH" (batch)
int OutlineEdgeSetChunkHandler(ape::iff::IffReader* reader, void* arg);  // "OUTB" (batch)
int OutlineSetHeaderChunkHandler(ape::iff::IffReader* reader, void* arg);   // "OUTA" (edge set)
int OutlineVertexChunkHandler(ape::iff::IffReader* reader, void* arg);   // "OUTV" (edge set)
int OutlineEdgesChunkHandler(ape::iff::IffReader* reader, void* arg);    // "OUTE" (edge set)
int OutlineBoneIndexChunkHandler(ape::iff::IffReader* reader, void* arg);   // "OUTO" (edge set)
int OutlineBoneWeightChunkHandler(ape::iff::IffReader* reader, void* arg);  // "OUTW" (edge set)

} // namespace agl
