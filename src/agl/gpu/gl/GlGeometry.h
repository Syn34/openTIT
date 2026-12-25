// openTIT - Vertices and indices of the GL backend.
//
// The game draws from its own memory and never says when it changed. A range
// is sent through a stream buffer the first time it is drawn; when a later
// frame draws it again with the same contents it moves into a buffer of its
// own, and from then on only its fingerprint is taken (see ContentWatch).
#pragma once

#include "agl/gpu/CommandList.h"
#include "agl/gpu/GpuTypes.h"
#include "agl/gpu/gl/GlFunctions.h"
#include "agl/gpu/gl/GlTextures.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <tuple>

namespace agl::gpu::gl {

struct VertexStream {
    uint8_t size = 0;             // components, 0 = off
    uint8_t stride = 0;
    VertexAttribType type = VertexAttribType::Float;
    GpuPtr memory;                // null for the vertices of inline draws
};

// A GL buffer filled front to back; it starts over with fresh memory when full.
class StreamBuffer {
public:
    void Create(GLenum target);
    // Copies the data in (the buffer stays bound); returns its offset.
    GLintptr Append(const void* data, size_t bytes);
    void Bind() const { g_gl.BindBuffer(m_target, m_buffer); }
    void Destroy();

private:
    GLenum m_target = 0;
    GLuint m_buffer = 0;
    GLsizeiptr m_capacity = 0;
    GLintptr m_used = 0;
};

// Indices ready to draw: widened to 32 bits, primitive restarts as ~0.
struct IndexRange {
    GLintptr offset = 0;          // in the index buffer that is bound now
    uint32_t count = 0;
    uint32_t lowest = 0;          // range of vertices they use
    uint32_t highest = 0;
};

// Attributes no mesh uses: the rows of an instance's matrix and its colour (GlMaterials.cpp).
constexpr GLuint kInstanceAttributes[cmd::kInstanceConstants] = { 4, 5, 6, 10, 11 };

struct GeometryStats {
    uint64_t bytesStreamed = 0;
    uint32_t staticRanges = 0;    // ranges that have a buffer of their own
    uint32_t staticDraws = 0;     // times one was used
};

class GeometryCache {
public:
    static constexpr uint32_t kRestart = 0xFFFFFFFFu;

    void Create();
    void Destroy();
    // Ranges are looked at again once per frame.
    // NOTE: memory rewritten between two draws of one frame is not noticed
    // for ranges that kept still until then.
    void NextFrame();

    // Points the vertex attributes at vertices [first, first + count) of the
    // streams, or at the vertices at 'inlineData'. Returns a bit per
    // attribute in use.
    uint32_t BindVertices(const std::array<VertexStream, kMaxVertexAttributes>& streams, uint32_t first, uint32_t count,
                          const uint8_t* inlineData);

    // Points the attributes of the instances (kInstanceAttributes) at the constants of a DrawInstances
    // command, and takes them away again.
    void BindInstances(const float* constants, uint32_t count);
    void UnbindInstances();

    // Binds the indices of a draw; quads become two triangles each. False
    // when they name no vertex. 'restartIndex' null: no primitive restart.
    bool BindIndices(const cmd::DrawIndexed& draw, const uint32_t* restartIndex, IndexRange& out);

    // Binds the indices 0, 1, 2, 0, 2, 3, .. that draw 'count' vertices as quads.
    void BindQuadIndices(uint32_t count, IndexRange& out);

    const GeometryStats& GetStats() const { return m_stats; }

private:
    // What is done to the memory before GL gets it.
    enum class Form : uint8_t { AsIs, Packed111110, Indices16, Indices32 };
    // Address, size in bytes, distance between elements, form and a number
    // for the options of index conversions.
    using Key = std::tuple<const uint8_t*, size_t, uint32_t, Form, uint64_t>;
    struct Range {
        GLuint buffer = 0;        // 0: still streamed
        uint64_t hash = 0;
        uint32_t checkedFrame = 0;
        ContentWatch watch;
        uint32_t usedFrame = 0;
        uint32_t changes = 0;     // times it was found changed
        IndexRange indices;
    };

    enum class Use { Stream, Fill, Ready };
    // Looks a range up: send it through the stream, fill its new buffer
    // (bound to 'target') or use that as it is.
    Use Look(GLenum target, const Key& key, Range*& range);
    // Binds the buffer that holds the vertices and returns their offset.
    GLintptr Place(const uint8_t* data, size_t bytes, uint32_t stride, uint32_t count, Form form);
    // Where unchecked data goes: the stream or the range's own buffer.
    GLintptr Store(StreamBuffer& stream, GLenum target, Use use, const void* data, size_t bytes);

    StreamBuffer m_vertices;
    StreamBuffer m_indices;
    std::map<Key, Range> m_ranges;
    uint32_t m_frame = 1;
    GeometryStats m_stats;
};

} // namespace agl::gpu::gl
