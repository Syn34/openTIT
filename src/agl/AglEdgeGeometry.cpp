// openTIT - packed geometry of skinned meshes ("MEDG" chunks).
#include "agl/AglEdgeGeometry.h"

#include "agl/AglPrimitives.h"
#include "agl/AglRenderThread.h"
#include "agl/AglResources.h"
#include "agl/AglTypes.h"
#include "ape/file/ApeFile.h"
#include "ape/sys/ApeIff.h"
#include "platform/Platform.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace agl {

namespace {

constexpr uint32_t kBytesPerBone = 48;
constexpr uint32_t kInfluences = 4;

uint16_t BigU16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }
uint32_t BigU32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

float BigFloat(const uint8_t* p)
{
    const uint32_t bits = BigU32(p);
    float value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

// --- segment header -------------------------------------------------------------------

// The header names the formats of the two vertex streams (bytes 2 and 3), the vertex
// layout wanted from the console's job (4, 5), how triangles and bones are stored (6, 7)
// and the vertex and index counts (8, 10).
struct SegmentHeader {
    enum PositionFormat : uint8_t { kPosition_Floats = 0x00, kPosition_Packed = 0x07 };
    enum FrameFormat : uint8_t { kFrame_Normal = 0x06, kFrame_None = 0x08, kFrame_Full = 0xFF };
    static constexpr uint8_t kPackedTriangles = 3;   // high half of byte 6
    static constexpr uint8_t kNoBlendShapes = 0xFF;  // byte 5: format of the vertex deltas

    uint8_t positionFormat;
    uint8_t frameFormat;
    uint8_t deltaFormat;
    uint8_t indexFormat;
    uint32_t vertexCount;
    uint32_t indexCount;

    explicit SegmentHeader(const uint8_t* bytes)
        : positionFormat(bytes[2]), frameFormat(bytes[3]), deltaFormat(bytes[5]), indexFormat(uint8_t(bytes[6] >> 4)),
          vertexCount(BigU16(bytes + 8)), indexCount(BigU16(bytes + 10))
    {
    }
};

// --- triangles ------------------------------------------------------------------------

// Reads numbers of a few bits each, most significant bit first.
class BitReader {
public:
    BitReader(const uint8_t* data, size_t bytes) : m_data(data), m_bits(bytes * 8) {}
    bool Has(size_t bits) const { return m_bits - m_position >= bits; }
    uint32_t Read(uint32_t bits)
    {
        uint32_t value = 0;
        for (; bits != 0; --bits, ++m_position)
            value = value << 1 | (m_data[m_position / 8] >> (7 - m_position % 8) & 1u);
        return value;
    }

private:
    const uint8_t* m_data;
    size_t m_bits;
    size_t m_position = 0;
};

// Triangles are stored as a strip-like sequence. Two bits per triangle say which edge of
// the previous one it shares (one new corner) or that it stands alone (three new corners).
// Vertices are numbered in the order they first appear, so a new corner is usually the
// next unused vertex: one bit per corner. The others are written out as differences to the
// eighth last written one, less a base, in as few bits as the largest needs.
//
// Block: u16 written corners, u16 base, u16 bytes of the corner bits, u8 bits of a
// written corner, u8 0; then the corner bits, the triangle codes, the written corners.
class TriangleReader {
public:
    TriangleReader(const uint8_t* data, size_t bytes, uint32_t triangleCount)
        : m_corners(data, 0), m_codes(data, 0), m_written(data, 0)
    {
        constexpr size_t kBlockHeader = 8;
        if (bytes < kBlockHeader)
            return;
        m_writtenLeft = BigU16(data);
        m_base = BigU16(data + 2);
        m_width = data[6];
        const size_t cornerBytes = BigU16(data + 4);
        const size_t codeBytes = (size_t(triangleCount) * 2 + 7) / 8;
        const size_t writtenBytes = (size_t(m_writtenLeft) * m_width + 7) / 8;
        if (m_width > 16 || kBlockHeader + cornerBytes + codeBytes + writtenBytes > bytes)
            return;
        m_corners = BitReader(data + kBlockHeader, cornerBytes);
        m_codes = BitReader(data + kBlockHeader + cornerBytes, codeBytes);
        m_written = BitReader(data + kBlockHeader + cornerBytes + codeBytes, writtenBytes);
        m_valid = true;
    }

    // The next triangle; false at the end of the data.
    bool Next(uint32_t triangle[3])
    {
        enum Code : uint32_t { kKeepFirst = 0, kKeepSecond = 1, kSwapped = 2, kAlone = 3 };
        if (!m_valid || !m_codes.Has(2))
            return false;
        switch (m_codes.Read(2)) {
        case kKeepFirst: m_last[1] = m_last[2]; break;
        case kKeepSecond: m_last[0] = m_last[2]; break;
        case kSwapped: std::swap(m_last[0], m_last[1]); break;
        case kAlone:
            m_last[0] = NewCorner();
            m_last[1] = NewCorner();
            break;
        }
        m_last[2] = NewCorner();
        std::copy(m_last, m_last + 3, triangle);
        return m_valid;
    }

private:
    uint32_t NewCorner()
    {
        if (!m_corners.Has(1)) {
            m_valid = false;
            return 0;
        }
        if (m_corners.Read(1) == 0)
            return m_nextUnused++;
        if (m_writtenLeft == 0) {
            m_valid = false;
            return 0;
        }
        --m_writtenLeft;
        // The history starts out as zeros, which makes the first eight absolute.
        uint32_t& slot = m_history[m_numWritten++ % kHistory];
        slot += m_written.Read(m_width) - m_base;
        return slot;
    }

    static constexpr uint32_t kHistory = 8;
    BitReader m_corners;
    BitReader m_codes;
    BitReader m_written;
    uint32_t m_writtenLeft = 0;
    uint32_t m_numWritten = 0;
    uint32_t m_base = 0;
    uint32_t m_width = 0;
    uint32_t m_nextUnused = 0;
    uint32_t m_history[kHistory] = {};
    uint32_t m_last[3] = {};
    bool m_valid = false;
};

// --- vertices -------------------------------------------------------------------------

// Three signed fractions in a word: 11 bits x (lowest), 11 bits y, 10 bits z.
void ReadPacked(const uint8_t* p, float scale, float out[3])
{
    const uint32_t word = BigU32(p);
    out[0] = std::max(float(int32_t(word << 21) >> 21) / 1023.0f, -1.0f) * scale;
    out[1] = std::max(float(int32_t(word << 10) >> 21) / 1023.0f, -1.0f) * scale;
    out[2] = std::max(float(int32_t(word) >> 22) / 511.0f, -1.0f) * scale;
}

// Rounds to the nearest without a library call: this runs nine times per posed vertex.
int16_t ToShortNorm(float value)
{
    constexpr float kOffset = 32768.5f;   // makes the number positive, so that the cut is a round
    const float clamped = value < -1.0f ? -1.0f : value > 1.0f ? 1.0f : value;
    return int16_t(int32_t(clamped * 32767.0f + kOffset) - 32768);
}

void StoreDirection(const float v[3], int16_t out[4])
{
    for (int i = 0; i < 3; ++i)
        out[i] = ToShortNorm(v[i]);
    out[3] = 0;
}

// The same, turned by a matrix that may scale.
void StoreTurned(const float m[12], const float v[3], int16_t out[4])
{
    float turned[3];
    float lengthSquared = 0.0f;
    for (int i = 0; i < 3; ++i) {
        turned[i] = m[i * 4] * v[0] + m[i * 4 + 1] * v[1] + m[i * 4 + 2] * v[2];
        lengthSquared += turned[i] * turned[i];
    }
    const float inverse = lengthSquared > 1e-20f ? 1.0f / std::sqrt(lengthSquared) : 0.0f;
    for (float& t : turned)
        t *= inverse;
    StoreDirection(turned, out);
}

// --- vertex layouts -------------------------------------------------------------------

const AglVertexDecl* PosedVertexDecl(AglEdgeFrame frame)
{
    struct Layouts {
        AglVertexDecl decl[3];
        Layouts()
        {
            using Type = gpu::VertexAttribType;
            constexpr uint8_t kShort = uint8_t(Type::ShortNorm);
            const AglVertexStream position{ 0, uint8_t(Type::Float), 3, offsetof(AglPosedVertex, position), 0, false };
            const AglVertexStream color{ 3, uint8_t(Type::UByteNorm), 4, offsetof(AglPosedVertex, color), 0, false };
            const AglVertexStream uv{ 8, uint8_t(Type::Half), 2, offsetof(AglPosedVertex, texCoord), 0, false };
            const AglVertexStream normal{ 2, kShort, 3, offsetof(AglPosedVertex, normal), 0, false };
            const AglVertexStream tangent{ 14, kShort, 3, offsetof(AglPosedVertex, tangent), 0, false };
            const AglVertexStream binormal{ 15, kShort, 3, offsetof(AglPosedVertex, binormal), 0, false };
            const AglVertexStream end{};
            const AglVertexStream none[] = { position, color, uv, end };
            const AglVertexStream some[] = { position, color, uv, normal, end };
            const AglVertexStream full[] = { position, color, uv, normal, tangent, binormal, end };
            VertexDeclInit(&decl[size_t(AglEdgeFrame::None)], none, sizeof(AglPosedVertex));
            VertexDeclInit(&decl[size_t(AglEdgeFrame::Normal)], some, sizeof(AglPosedVertex));
            VertexDeclInit(&decl[size_t(AglEdgeFrame::NormalTangentBinormal)], full, sizeof(AglPosedVertex));
        }
    };
    static const Layouts layouts;
    return &layouts.decl[size_t(frame)];
}

// --- posed vertices of the frame ------------------------------------------------------

uint64_t HashPalette(const float* palette, uint32_t boneCount)
{
    uint64_t hash = 0xCBF29CE484222325u ^ boneCount;
    for (uint32_t i = 0; i < boneCount * 6; ++i) {
        uint64_t word;
        std::memcpy(&word, palette + size_t(i) * 2, sizeof word);
        hash = (hash ^ word) * 0x9E3779B97F4A7C15u;
        hash ^= hash >> 29;
    }
    return hash;
}

// Parts already posed in the frame being drawn, in memory of their own. The frame before
// may still be on its way to the GPU, so its memory rests for one frame.
class PoseCache {
public:
    const AglPosedVertex* Get(const AglMeshEdgeSet& set, const float* palette, uint32_t boneCount)
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        if (const uint32_t frame = GetRenderFrame(); frame != m_frame) {
            m_frame = frame;
            m_poses.clear();
            m_palettes.clear();
            m_current ^= 1;
            m_arenas[m_current].Rewind();
        }
        auto [known, isNew] = m_palettes.try_emplace(palette, 0);
        if (isNew)
            known->second = HashPalette(palette, boneCount);
        const AglPosedVertex*& posed = m_poses[PoseKey{ &set, known->second }];
        if (!posed) {
            AglPosedVertex* out = m_arenas[m_current].Take(set.vertices.size());
            PoseEdgeVertices(set, palette, boneCount, out);
            posed = out;
        }
        return posed;
    }

    void Clear()
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_poses.clear();
        m_palettes.clear();
        for (Arena& arena : m_arenas)
            arena = Arena();
    }

private:
    struct PoseKey {
        const AglMeshEdgeSet* set;
        uint64_t pose;
        bool operator==(const PoseKey& other) const { return set == other.set && pose == other.pose; }
    };
    struct PoseKeyHash {
        size_t operator()(const PoseKey& key) const
        {
            return size_t((reinterpret_cast<uintptr_t>(key.set) >> 4) * 0x9E3779B97F4A7C15u ^ key.pose);
        }
    };

    class Arena {
    public:
        AglPosedVertex* Take(size_t count)
        {
            constexpr size_t kBlockVertices = 0x10000;
            while (m_block < m_blocks.size() && m_blocks[m_block].size - m_used < count) {
                ++m_block;
                m_used = 0;
            }
            if (m_block == m_blocks.size()) {
                const size_t size = std::max(count, kBlockVertices);
                m_blocks.push_back({ std::unique_ptr<AglPosedVertex[]>(new AglPosedVertex[size]), size });
            }
            AglPosedVertex* vertices = &m_blocks[m_block].memory[m_used];
            m_used += count;
            return vertices;
        }
        void Rewind() { m_block = m_used = 0; }

    private:
        struct Block {
            std::unique_ptr<AglPosedVertex[]> memory;
            size_t size;
        };
        std::vector<Block> m_blocks;
        size_t m_block = 0;
        size_t m_used = 0;
    };

    std::mutex m_mutex;
    uint32_t m_frame = 0;
    std::unordered_map<const float*, uint64_t> m_palettes;
    std::unordered_map<PoseKey, const AglPosedVertex*, PoseKeyHash> m_poses;
    Arena m_arenas[2];
    int m_current = 0;
};

PoseCache& Poses()
{
    static PoseCache cache;
    return cache;
}

// Hands the unpacked part its buffers: the bind pose and the triangles.
void FillSubMeshBuffers(AglSubMesh& mesh, const AglMeshEdgeSet& set)
{
    const auto vertexCount = uint32_t(set.vertices.size());
    const auto indexCount = uint32_t(set.indices.size());
    if (vertexCount == 0 || indexCount == 0 || mesh.vertices.data)
        return;
    MemBlockAlloc(&mesh.vertices, vertexCount * uint32_t(sizeof(AglPosedVertex)), 0x80, gpu::MemoryLocation::Local, 2);
    MemBlockAlloc(&mesh.indices, indexCount * uint32_t(sizeof(uint16_t)), 0x80, gpu::MemoryLocation::Local, 2);
    if (!mesh.vertices.data || !mesh.indices.data)
        return;
    PoseEdgeVertices(set, nullptr, 0, static_cast<AglPosedVertex*>(mesh.vertices.data));
    std::memcpy(mesh.indices.data, set.indices.data(), indexCount * sizeof(uint16_t));
    mesh.AddVertexStream();
    mesh.vertexCount = vertexCount;
    mesh.indexCount = indexCount;
    mesh.field_3C = uint32_t(gpu::IndexType::U16);
    mesh.primitive = uint32_t(gpu::PrimitiveType::Triangles);
    mesh.vertexDecl = PosedVertexDecl(set.frame);
}

} // namespace

const char* UnpackEdgeSegment(const AglEdgeSegment& segment, float scale, AglMeshEdgeSet& set)
{
    const SegmentHeader header(segment.header);
    const uint32_t count = header.vertexCount;
    const size_t firstVertex = set.vertices.size();
    if (firstVertex + count > 0x10000)
        return "more vertices than 16-bit indices reach";
    if (header.indexFormat != SegmentHeader::kPackedTriangles)
        return "triangles in an unknown format";
    if (header.deltaFormat != SegmentHeader::kNoBlendShapes)
        return "blend shapes, which are not supported";

    const bool packed = header.positionFormat == SegmentHeader::kPosition_Packed;
    if (!packed && header.positionFormat != SegmentHeader::kPosition_Floats)
        return "positions in an unknown format";
    const size_t positionSize = packed ? 4 : 12;
    if (segment.positionBytes < count * positionSize)
        return "fewer positions than vertices";

    AglEdgeFrame frame;
    size_t frameSize;
    switch (header.frameFormat) {
    case SegmentHeader::kFrame_None: frame = AglEdgeFrame::None; frameSize = 0; break;
    case SegmentHeader::kFrame_Normal: frame = AglEdgeFrame::Normal; frameSize = 4; break;
    case SegmentHeader::kFrame_Full: frame = AglEdgeFrame::NormalTangentBinormal; frameSize = 12; break;
    default: return "normals in an unknown format";
    }
    if (segment.frameBytes < count * frameSize)
        return "fewer normals than vertices";
    constexpr size_t kWeightSize = kInfluences * 2;
    constexpr size_t kAttributeSize = 8;
    if (segment.weightBytes != 0 && segment.weightBytes < count * kWeightSize)
        return "fewer weights than vertices";
    if (segment.attributeBytes != 0 && segment.attributeBytes < count * kAttributeSize)
        return "fewer colours than vertices";

    std::vector<uint16_t> indices;
    indices.reserve(header.indexCount);
    TriangleReader triangles(segment.indices, segment.indexBytes, header.indexCount / 3);
    for (uint32_t i = 0; i < header.indexCount / 3; ++i) {
        uint32_t corners[3];
        if (!triangles.Next(corners))
            return "damaged triangles";
        for (uint32_t corner : corners) {
            if (corner >= count)
                return "triangles with vertices that do not exist";
            indices.push_back(uint16_t(firstVertex + corner));
        }
    }

    const uint32_t firstBones[2] = { segment.paletteOffset[0] / kBytesPerBone, segment.paletteOffset[1] / kBytesPerBone };
    const uint32_t numFirst = segment.paletteBytes[0] / kBytesPerBone;
    set.vertices.resize(firstVertex + count);
    for (uint32_t v = 0; v < count; ++v) {
        AglMeshEdgeSet::Vertex& out = set.vertices[firstVertex + v];
        out = AglMeshEdgeSet::Vertex{};
        const uint8_t* position = segment.positions + v * positionSize;
        if (packed) {
            ReadPacked(position, scale, out.position);
        } else {
            for (int i = 0; i < 3; ++i)
                out.position[i] = BigFloat(position + 4 * i);
        }
        if (frame != AglEdgeFrame::None)
            ReadPacked(segment.frames + v * frameSize, 1.0f, out.normal);
        if (frame == AglEdgeFrame::NormalTangentBinormal) {
            ReadPacked(segment.frames + v * frameSize + 4, 1.0f, out.tangent);
            ReadPacked(segment.frames + v * frameSize + 8, 1.0f, out.binormal);
        }
        if (segment.weightBytes != 0) {
            const uint8_t* pairs = segment.weights + v * kWeightSize;
            for (uint32_t i = 0; i < kInfluences; ++i) {
                const uint32_t local = pairs[i * 2 + 1];
                const uint32_t bone = local < numFirst ? firstBones[0] + local : firstBones[1] + local - numFirst;
                out.weight[i] = bone < 0x100 ? pairs[i * 2] : 0;
                out.bone[i] = uint8_t(bone);
            }
        }
        if (segment.attributeBytes != 0) {
            const uint8_t* attributes = segment.attributes + v * kAttributeSize;
            std::memcpy(out.color, attributes, sizeof out.color);
            out.texCoord[0] = BigU16(attributes + 4);
            out.texCoord[1] = BigU16(attributes + 6);
        } else {
            std::fill(std::begin(out.color), std::end(out.color), uint8_t(0xFF));
        }
    }
    set.indices.insert(set.indices.end(), indices.begin(), indices.end());
    // NOTE: the segments of a part have the same formats in every file seen.
    set.frame = firstVertex == 0 ? frame : std::min(set.frame, frame);
    return nullptr;
}

void PoseEdgeVertices(const AglMeshEdgeSet& set, const float* palette, uint32_t boneCount, AglPosedVertex* out)
{
    const AglEdgeFrame frame = set.frame;
    const size_t count = set.vertices.size();
    for (size_t v = 0; v < count; ++v) {
        const AglMeshEdgeSet::Vertex& in = set.vertices[v];
        AglPosedVertex& posed = out[v];
        std::memcpy(posed.color, in.color, sizeof posed.color);
        std::memcpy(posed.texCoord, in.texCoord, sizeof posed.texCoord);
        if (!palette || boneCount == 0) {
            std::memcpy(posed.position, in.position, sizeof posed.position);
            StoreDirection(in.normal, posed.normal);
            StoreDirection(in.tangent, posed.tangent);
            StoreDirection(in.binormal, posed.binormal);
            continue;
        }
        const auto boneOf = [&](uint32_t i) { return palette + (in.bone[i] < boneCount ? in.bone[i] : 0u) * size_t(12); };
        const float* m = boneOf(0);
        float blended[12];
        if (in.weight[0] != 255) {
            for (int k = 0; k < 12; ++k)
                blended[k] = 0.0f;
            for (uint32_t i = 0; i < kInfluences; ++i) {
                if (in.weight[i] == 0)
                    continue;
                const float weight = float(in.weight[i]) * (1.0f / 255.0f);
                const float* bone = boneOf(i);
                for (int k = 0; k < 12; ++k)
                    blended[k] += weight * bone[k];
            }
            m = blended;
        }
        const float* p = in.position;
        for (int i = 0; i < 3; ++i)
            posed.position[i] = m[i * 4] * p[0] + m[i * 4 + 1] * p[1] + m[i * 4 + 2] * p[2] + m[i * 4 + 3];
        StoreTurned(m, in.normal, posed.normal);
        if (frame == AglEdgeFrame::NormalTangentBinormal) {
            StoreTurned(m, in.tangent, posed.tangent);
            StoreTurned(m, in.binormal, posed.binormal);
        }
    }
}

// @func 0x0054A490 MeshEdgeChunkHandler
// Per segment: the sizes of its pieces, its header and the pieces themselves, each group
// filled up to 16 bytes.
int MeshEdgeChunkHandler(ape::iff::IffReader* reader, void* arg)
{
    auto* mesh = static_cast<AglSubMesh*>(arg);
    delete static_cast<AglMeshEdgeSet*>(mesh->platformData);
    auto* set = new AglMeshEdgeSet;
    mesh->platformData = set;

    uint32_t count = 0;
    reader->ReadU32(&count);
    constexpr uint32_t kSmallestSegment = 56;
    count = std::min(count, reader->GetChunkRemaining() / kSmallestSegment);

    const auto align16 = [](uint32_t size) { return (size + 15u) & ~15u; };
    std::vector<uint8_t> bytes;
    for (uint32_t s = 0; s < count; ++s) {
        uint16_t indexSizes[2], vertexSizes[6], paletteOffsets[2], paletteSizes[2], weightSizes[2];
        for (uint16_t& size : indexSizes) reader->ReadU16(&size);
        for (uint16_t& size : vertexSizes) reader->ReadU16(&size);
        for (uint16_t& offset : paletteOffsets) reader->ReadU16(&offset);
        for (uint16_t& size : paletteSizes) reader->ReadU16(&size);
        for (uint16_t& size : weightSizes) reader->ReadU16(&size);
        uint32_t attributeBytes = 0, jobOutputBytes = 0, jobScratchSize = 0;
        reader->ReadU32(&attributeBytes);
        reader->ReadU32(&jobOutputBytes);
        reader->ReadU32(&jobScratchSize);
        uint8_t header[AglEdgeSegment::kHeaderBytes] = {};
        reader->Read(header, sizeof header);

        const uint32_t sizes[5] = {
            align16(uint32_t(indexSizes[0]) + indexSizes[1]),
            align16(uint32_t(vertexSizes[0]) + vertexSizes[1] + vertexSizes[2]),
            align16(uint32_t(vertexSizes[3]) + vertexSizes[4] + vertexSizes[5]),
            uint32_t(weightSizes[0]) + weightSizes[1],
            std::min(attributeBytes, reader->GetChunkRemaining()),
        };
        const uint8_t* piece[5];
        uint32_t total = 0;
        for (uint32_t size : sizes)
            total += size;
        if (total > reader->GetChunkRemaining()) {
            plat::Log(plat::LogLevel::Warning, "%s: packed part %u ends too early\n", reader->file->GetName(),
                      unsigned(s));
            break;
        }
        bytes.assign(size_t(total) + 1, 0);
        reader->Read(bytes.data(), total);
        uint32_t at = 0;
        for (int i = 0; i < 5; ++i) {
            piece[i] = bytes.data() + at;
            at += sizes[i];
        }

        AglEdgeSegment segment;
        segment.header = header;
        segment.indices = piece[0];
        segment.indexBytes = sizes[0];
        segment.positions = piece[1];
        segment.positionBytes = sizes[1];
        segment.frames = piece[2];
        segment.frameBytes = sizes[2];
        segment.weights = piece[3];
        segment.weightBytes = sizes[3];
        segment.attributes = piece[4];
        segment.attributeBytes = sizes[4];
        std::copy(std::begin(paletteOffsets), std::end(paletteOffsets), segment.paletteOffset);
        std::copy(std::begin(paletteSizes), std::end(paletteSizes), segment.paletteBytes);
        if (const char* fault = UnpackEdgeSegment(segment, mesh->field_58, *set))
            plat::Log(plat::LogLevel::Warning, "%s: packed part %u is left out: %s\n", reader->file->GetName(),
                      unsigned(s), fault);
    }
    set->vertices.shrink_to_fit();
    FillSubMeshBuffers(*mesh, *set);
    // The triangles are in the index buffer now.
    set->indices = std::vector<uint16_t>();
    return 1;
}

// The console's draw of such a part starts a job per segment that unpacks, skins and culls
// it into a ring buffer, and draws what comes out.
// @func 0x005382C0 DrawVertices
gpu::GpuPtr DrawVertices(const AglSubMesh& mesh, const float* palette, uint32_t boneCount)
{
    const auto* set = static_cast<const AglMeshEdgeSet*>(mesh.platformData);
    if (!set || !palette || boneCount == 0 || set->vertices.size() != mesh.vertexCount ||
        mesh.vertexDecl != PosedVertexDecl(set->frame))
        return mesh.vertices.Ptr();
    gpu::GpuPtr vertices = mesh.vertices.Ptr();
    vertices.data = Poses().Get(*set, palette, boneCount);
    return vertices;
}

void ReleasePosedVertices()
{
    Poses().Clear();
}

} // namespace agl
