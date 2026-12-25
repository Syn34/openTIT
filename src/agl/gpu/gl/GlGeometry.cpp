// openTIT - Vertices and indices of the GL backend.
#if defined(OPENTIT_HAS_SDL)

#include "agl/gpu/gl/GlGeometry.h"

#include "agl/gpu/gl/GlTextures.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace agl::gpu::gl {

namespace {

constexpr GLsizeiptr kStreamBufferBytes = 8 * 1024 * 1024;
constexpr GLintptr kStreamAlignment = 16;

uint32_t ComponentBytes(VertexAttribType type)
{
    switch (type) {
    case VertexAttribType::Float: return 4;
    case VertexAttribType::ShortNorm: case VertexAttribType::Short: case VertexAttribType::Half: return 2;
    default: return 1;
    }
}

uint32_t AttributeBytes(const VertexStream& stream)
{
    return stream.type == VertexAttribType::Packed111110 ? 4u : stream.size * ComponentBytes(stream.type);
}

GLenum ComponentType(VertexAttribType type, bool& normalized)
{
    normalized = false;
    switch (type) {
    case VertexAttribType::ShortNorm: normalized = true; return GL_SHORT;
    case VertexAttribType::Short: return GL_SHORT;
    case VertexAttribType::Half: return GL_HALF_FLOAT;
    case VertexAttribType::UByteNorm: normalized = true; return GL_UNSIGNED_BYTE;
    case VertexAttribType::UByte: return GL_UNSIGNED_BYTE;
    default: return GL_FLOAT;
    }
}

// GL has no signed 11:11:10 format: three floats per vertex instead.
std::vector<float> Unpack111110(const uint8_t* data, uint32_t stride, uint32_t count)
{
    std::vector<float> unpacked(size_t(count) * 3);
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t word;
        std::memcpy(&word, data + size_t(i) * stride, 4);
        unpacked[i * 3 + 0] = std::max(float(int32_t(word << 21) >> 21) / 1023.0f, -1.0f);
        unpacked[i * 3 + 1] = std::max(float(int32_t(word << 10) >> 21) / 1023.0f, -1.0f);
        unpacked[i * 3 + 2] = std::max(float(int32_t(word) >> 22) / 511.0f, -1.0f);
    }
    return unpacked;
}

constexpr uint32_t kQuadCorners[6] = { 0, 1, 2, 0, 2, 3 };

} // namespace

// --- stream buffer --------------------------------------------------------------------

void StreamBuffer::Create(GLenum target)
{
    m_target = target;
    g_gl.GenBuffers(1, &m_buffer);
    g_gl.BindBuffer(target, m_buffer);
    g_gl.BufferData(target, kStreamBufferBytes, nullptr, GL_STREAM_DRAW);
    m_capacity = kStreamBufferBytes;
}

GLintptr StreamBuffer::Append(const void* data, size_t bytes)
{
    Bind();
    m_used = (m_used + kStreamAlignment - 1) & ~(kStreamAlignment - 1);
    if (m_used + GLintptr(bytes) > m_capacity) {
        m_capacity = std::max<GLsizeiptr>(m_capacity, GLsizeiptr(bytes));
        g_gl.BufferData(m_target, m_capacity, nullptr, GL_STREAM_DRAW);
        m_used = 0;
    }
    const GLintptr offset = m_used;
    g_gl.BufferSubData(m_target, offset, GLsizeiptr(bytes), data);
    m_used += GLintptr(bytes);
    return offset;
}

void StreamBuffer::Destroy()
{
    if (m_buffer)
        g_gl.DeleteBuffers(1, &m_buffer);
    m_buffer = 0;
}

// --- ranges ---------------------------------------------------------------------------

void GeometryCache::Create()
{
    m_vertices.Create(GL_ARRAY_BUFFER);
    m_indices.Create(GL_ELEMENT_ARRAY_BUFFER);
}

void GeometryCache::Destroy()
{
    m_vertices.Destroy();
    m_indices.Destroy();
    for (auto& [key, range] : m_ranges)
        if (range.buffer)
            g_gl.DeleteBuffers(1, &range.buffer);
    m_ranges.clear();
}

void GeometryCache::NextFrame()
{
    constexpr uint32_t kUnusedFrames = 300;
    constexpr uint32_t kSweepInterval = 64;
    ++m_frame;
    if (m_frame % kSweepInterval != 0)
        return;
    for (auto it = m_ranges.begin(); it != m_ranges.end();) {
        Range& range = it->second;
        if (m_frame - range.usedFrame <= kUnusedFrames) {
            ++it;
            continue;
        }
        if (range.buffer) {
            g_gl.DeleteBuffers(1, &range.buffer);
            --m_stats.staticRanges;
        }
        it = m_ranges.erase(it);
    }
}

GeometryCache::Use GeometryCache::Look(GLenum target, const Key& key, Range*& range)
{
    // Ranges that keep changing (particles, skinned on the CPU) are only
    // looked at again after a while.
    constexpr uint32_t kChangesOfDynamicData = 4;
    constexpr uint32_t kDynamicPause = 60;
    Range& r = m_ranges[key];
    range = &r;
    r.usedFrame = m_frame;
    if (r.checkedFrame != 0 && r.checkedFrame == m_frame) {
        if (!r.buffer)
            return Use::Stream;
        g_gl.BindBuffer(target, r.buffer);
        ++m_stats.staticDraws;
        return Use::Ready;
    }
    if (r.changes >= kChangesOfDynamicData && m_frame - r.checkedFrame < kDynamicPause)
        return Use::Stream;
    if (r.buffer && !r.watch.Due(m_frame, std::get<0>(key), std::get<1>(key))) {
        g_gl.BindBuffer(target, r.buffer);
        ++m_stats.staticDraws;
        return Use::Ready;
    }

    const uint64_t hash = HashBytes(std::get<0>(key), std::get<1>(key));
    const bool still = r.checkedFrame != 0 && r.hash == hash;
    r.changes = r.checkedFrame == 0 || still ? 0 : r.changes + 1;
    r.checkedFrame = m_frame;
    r.watch.Compared(m_frame, still);
    r.hash = hash;
    if (!still) {
        // Rewritten: back to the stream until it keeps still again.
        if (r.buffer) {
            g_gl.DeleteBuffers(1, &r.buffer);
            r.buffer = 0;
            --m_stats.staticRanges;
        }
        return Use::Stream;
    }
    if (r.buffer) {
        g_gl.BindBuffer(target, r.buffer);
        ++m_stats.staticDraws;
        return Use::Ready;
    }
    g_gl.GenBuffers(1, &r.buffer);
    g_gl.BindBuffer(target, r.buffer);
    ++m_stats.staticRanges;
    return Use::Fill;
}

GLintptr GeometryCache::Store(StreamBuffer& stream, GLenum target, Use use, const void* data, size_t bytes)
{
    if (use == Use::Fill) {
        g_gl.BufferData(target, GLsizeiptr(bytes), data, GL_STATIC_DRAW);
        return 0;
    }
    m_stats.bytesStreamed += bytes;
    return stream.Append(data, bytes);
}

// --- vertices -------------------------------------------------------------------------

GLintptr GeometryCache::Place(const uint8_t* data, size_t bytes, uint32_t stride, uint32_t count, Form form)
{
    Range* range = nullptr;
    const Use use = Look(GL_ARRAY_BUFFER, Key(data, bytes, stride, form, 0), range);
    if (use == Use::Ready)
        return 0;
    if (form == Form::Packed111110) {
        const std::vector<float> unpacked = Unpack111110(data, stride, count);
        return Store(m_vertices, GL_ARRAY_BUFFER, use, unpacked.data(), unpacked.size() * sizeof(float));
    }
    return Store(m_vertices, GL_ARRAY_BUFFER, use, data, bytes);
}

uint32_t GeometryCache::BindVertices(const std::array<VertexStream, kMaxVertexAttributes>& streams, uint32_t first,
                                     uint32_t count, const uint8_t* inlineData)
{
    const Functions& gl = g_gl;
    const uint8_t* sources[kMaxVertexAttributes] = {};
    uint32_t used = 0;
    uint32_t inlineOffset = 0;
    for (uint32_t i = 0; i < uint32_t(kMaxVertexAttributes); ++i) {
        const VertexStream& stream = streams[i];
        if (stream.size == 0 || (!inlineData && stream.memory.IsNull())) {
            gl.DisableVertexAttribArray(i);
            continue;
        }
        used |= 1u << i;
        gl.EnableVertexAttribArray(i);
        if (inlineData) {
            // The attributes of inline vertices follow each other in register order.
            sources[i] = inlineData + inlineOffset;
            inlineOffset += (AttributeBytes(stream) + 3) & ~3u;
        } else {
            sources[i] = static_cast<const uint8_t*>(stream.memory.data) + size_t(first) * stream.stride;
        }
    }

    uint32_t left = used;
    for (uint32_t i = 0; i < uint32_t(kMaxVertexAttributes); ++i) {
        if (!(left & (1u << i)))
            continue;
        const uint32_t stride = streams[i].stride;
        if (streams[i].type == VertexAttribType::Packed111110) {
            left &= ~(1u << i);
            const size_t bytes = size_t(count - 1) * stride + 4;
            GLintptr offset;
            if (inlineData) {
                const std::vector<float> unpacked = Unpack111110(sources[i], stride, count);
                offset = Store(m_vertices, GL_ARRAY_BUFFER, Use::Stream, unpacked.data(), unpacked.size() * sizeof(float));
            } else {
                offset = Place(sources[i], bytes, stride, count, Form::Packed111110);
            }
            gl.VertexAttribPointer(i, 3, GL_FLOAT, GL_FALSE, 0, reinterpret_cast<const void*>(offset));
            continue;
        }

        // The attributes that lie in the same vertices are sent once.
        uint32_t members = 0;
        const uint8_t* begin = sources[i];
        const uint8_t* end = sources[i] + AttributeBytes(streams[i]);
        for (uint32_t j = i; j < uint32_t(kMaxVertexAttributes); ++j) {
            if (!(left & (1u << j)) || streams[j].stride != stride || streams[j].type == VertexAttribType::Packed111110)
                continue;
            const uint8_t* newBegin = std::min(begin, sources[j]);
            const uint8_t* newEnd = std::max(end, sources[j] + AttributeBytes(streams[j]));
            if (j != i && size_t(newEnd - newBegin) > stride)
                continue;
            begin = newBegin;
            end = newEnd;
            members |= 1u << j;
        }
        left &= ~members;
        const size_t bytes = size_t(count - 1) * stride + size_t(end - begin);
        const GLintptr offset = inlineData ? Store(m_vertices, GL_ARRAY_BUFFER, Use::Stream, begin, bytes)
                                           : Place(begin, bytes, stride, count, Form::AsIs);
        for (uint32_t j = i; j < uint32_t(kMaxVertexAttributes); ++j) {
            if (!(members & (1u << j)))
                continue;
            bool normalized;
            const GLenum type = ComponentType(streams[j].type, normalized);
            gl.VertexAttribPointer(j, streams[j].size, type, normalized, GLsizei(stride),
                                   reinterpret_cast<const void*>(offset + (sources[j] - begin)));
        }
    }
    return used;
}

void GeometryCache::BindInstances(const float* constants, uint32_t count)
{
    constexpr size_t kRow = 4 * sizeof(float);
    constexpr size_t kStride = cmd::kInstanceConstants * kRow;
    GLintptr offset = m_vertices.Append(constants, count * kStride);
    m_stats.bytesStreamed += count * kStride;
    for (GLuint attribute : kInstanceAttributes) {
        g_gl.EnableVertexAttribArray(attribute);
        g_gl.VertexAttribPointer(attribute, 4, GL_FLOAT, GL_FALSE, GLsizei(kStride), reinterpret_cast<const void*>(offset));
        g_gl.VertexAttribDivisor(attribute, 1);
        offset += GLintptr(kRow);
    }
}

void GeometryCache::UnbindInstances()
{
    for (GLuint attribute : kInstanceAttributes) {
        g_gl.VertexAttribDivisor(attribute, 0);
        g_gl.DisableVertexAttribArray(attribute);
    }
}

// --- indices --------------------------------------------------------------------------

bool GeometryCache::BindIndices(const cmd::DrawIndexed& draw, const uint32_t* restartIndex, IndexRange& out)
{
    const bool narrow = draw.indexType == IndexType::U16;
    const bool quads = draw.primitive == PrimitiveType::Quads;
    const auto* source = static_cast<const uint8_t*>(draw.indices.data);
    const size_t bytes = size_t(draw.count) * (narrow ? 2 : 4);
    const uint64_t options = (quads ? 1u : 0u) | (restartIndex ? 2u | uint64_t(*restartIndex) << 2 : 0u);
    Range* range = nullptr;
    const Use use = Look(GL_ELEMENT_ARRAY_BUFFER,
                         Key(source, bytes, 0, narrow ? Form::Indices16 : Form::Indices32, options), range);
    if (use == Use::Ready) {
        out = range->indices;
        return out.lowest <= out.highest;
    }

    std::vector<uint32_t> indices(draw.count);
    out = IndexRange{};
    out.lowest = kRestart;
    for (uint32_t i = 0; i < draw.count; ++i) {
        uint32_t index;
        if (narrow) {
            uint16_t small;
            std::memcpy(&small, source + size_t(i) * 2, 2);
            index = small;
        } else {
            std::memcpy(&index, source + size_t(i) * 4, 4);
        }
        if (restartIndex && index == *restartIndex) {
            indices[i] = kRestart;
            continue;
        }
        indices[i] = index;
        out.lowest = std::min(out.lowest, index);
        out.highest = std::max(out.highest, index);
    }
    if (quads) {
        std::vector<uint32_t> triangles;
        triangles.reserve(size_t(draw.count) / 4 * 6);
        for (uint32_t quad = 0; quad + 4 <= draw.count; quad += 4)
            for (uint32_t corner : kQuadCorners)
                triangles.push_back(indices[quad + corner]);
        indices.swap(triangles);
    }
    out.count = uint32_t(indices.size());
    out.offset = Store(m_indices, GL_ELEMENT_ARRAY_BUFFER, use, indices.data(), indices.size() * sizeof(uint32_t));
    range->indices = out;
    return out.lowest <= out.highest;
}

void GeometryCache::BindQuadIndices(uint32_t count, IndexRange& out)
{
    std::vector<uint32_t> indices;
    indices.reserve(size_t(count) / 4 * 6);
    for (uint32_t quad = 0; quad + 4 <= count; quad += 4)
        for (uint32_t corner : kQuadCorners)
            indices.push_back(quad + corner);
    out = IndexRange{ 0, uint32_t(indices.size()), 0, count - 1 };
    out.offset = Store(m_indices, GL_ELEMENT_ARRAY_BUFFER, Use::Stream, indices.data(), indices.size() * sizeof(uint32_t));
}

} // namespace agl::gpu::gl

#endif
