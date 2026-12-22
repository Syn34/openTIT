// openTIT - packed geometry of skinned meshes ("MEDG" chunks).
//
// The parts of characters and other skinned meshes have no plain vertex and index
// chunks. They are stored as geometry segments for the console's vector processors:
// compressed positions, normal frames and triangles, plus bone weights. The console
// unpacks, skins and culls every segment each time the part is drawn and hands the
// result to the ordinary (not skinned) vertex programs.
//
// Here the segments of a part are unpacked once, when it is loaded, into one vertex
// and one index list. A draw with a bone palette gets the vertices posed on the CPU,
// once per part and pose in a frame however many passes draw it; everything else sees
// the part's bind pose in its normal buffers.
#pragma once

#include "agl/AglState.h"
#include "agl/gpu/GpuTypes.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace ape::iff {
struct IffReader;
}

namespace agl {

class AglSubMesh;

// A vertex as it is sent to the GPU (static vertex programs).
struct AglPosedVertex {
    float position[3];          // attribute 0
    uint8_t color[4];           // attribute 3
    uint16_t texCoord[2];       // attribute 8, half floats
    int16_t normal[4];          // attribute 2
    int16_t tangent[4];         // attribute 14
    int16_t binormal[4];        // attribute 15
};
static_assert(sizeof(AglPosedVertex) == 44);

// What a vertex carries besides its position, colour and texture coordinate.
enum class AglEdgeFrame : uint8_t { None, Normal, NormalTangentBinormal };

// The unpacked segments of one part (AglSubMesh::platformData).
struct AglMeshEdgeSet {
    struct Vertex {
        float position[3];
        float normal[3];
        float tangent[3];
        float binormal[3];
        uint8_t bone[4];        // index into the draw's bone palette
        uint8_t weight[4];      // of 255; 0: unused
        uint8_t color[4];
        uint16_t texCoord[2];
    };
    std::vector<Vertex> vertices;
    std::vector<uint16_t> indices;      // triangle list
    AglEdgeFrame frame = AglEdgeFrame::None;
};

// One segment as it lies in the chunk; the sizes are the chunk's, the header is big-endian.
struct AglEdgeSegment {
    static constexpr size_t kHeaderBytes = 0x10;
    const uint8_t* header = nullptr;
    const uint8_t* indices = nullptr;
    size_t indexBytes = 0;
    const uint8_t* positions = nullptr;     // first vertex stream
    size_t positionBytes = 0;
    const uint8_t* frames = nullptr;        // second vertex stream
    size_t frameBytes = 0;
    const uint8_t* weights = nullptr;
    size_t weightBytes = 0;
    const uint8_t* attributes = nullptr;    // colours and texture coordinates
    size_t attributeBytes = 0;
    // The bone numbers of the weights count through two ranges of the palette (in bytes,
    // 48 per bone).
    uint16_t paletteOffset[2] = {};
    uint16_t paletteBytes[2] = {};
};

// Adds a segment to `set`. Packed positions run from -1 to 1 and are multiplied by
// `scale`. Null when it went well, else what is wrong (nothing is added then).
const char* UnpackEdgeSegment(const AglEdgeSegment& segment, float scale, AglMeshEdgeSet& set);

// Poses the vertices with a palette of 3x4 matrices (rows). They stay in their bind pose
// without one; bones past `boneCount` count as the first.
void PoseEdgeVertices(const AglMeshEdgeSet& set, const float* palette, uint32_t boneCount, AglPosedVertex* out);

// "MEDG": the segments of the submesh being loaded.
int MeshEdgeChunkHandler(ape::iff::IffReader* reader, void* arg);

// The vertices to draw a part with, laid out as its vertexDecl says: its own buffer, or
// for a packed part drawn with a palette its vertices in that pose (they last until the
// frame after the next).
gpu::GpuPtr DrawVertices(const AglSubMesh& mesh, const float* palette, uint32_t boneCount);
// Frees the posed vertices (renderer shutdown).
void ReleasePosedVertices();

} // namespace agl
