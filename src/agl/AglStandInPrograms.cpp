// openTIT - Stand-in shader programs for runs without the shader archive.
#include "agl/AglStandInPrograms.h"

#include <cstring>
#include <vector>

namespace agl {

namespace {

bool g_enabled = false;

constexpr uint32_t kImageRevision = 6;         // the only one the Cg runtime accepts
constexpr uint32_t kInstructionBytes = 16;
constexpr uint32_t kAllAttributes = 0xFFFF;

// Assembles a program image block by block; blocks are referred to by their
// byte offset from the start of the image.
class ImageBuilder {
public:
    template <class T>
    uint32_t Add(const T* items, size_t count)
    {
        m_bytes.resize((m_bytes.size() + 15) & ~size_t(15));
        const uint32_t offset = uint32_t(m_bytes.size());
        const auto* source = reinterpret_cast<const uint8_t*>(items);
        m_bytes.insert(m_bytes.end(), source, source + sizeof(T) * count);
        return offset;
    }
    template <class T>
    T* At(uint32_t offset) { return reinterpret_cast<T*>(m_bytes.data() + offset); }

    // The finished image. Programs live as long as the process, like the
    // console's, so nothing releases it.
    gpu::CgProgram* Finish()
    {
        At<gpu::CgProgram>(0)->totalSize = uint32_t(m_bytes.size());
        auto* image = new uint64_t[(m_bytes.size() + 7) / 8];
        std::memcpy(image, m_bytes.data(), m_bytes.size());
        return reinterpret_cast<gpu::CgProgram*>(image);
    }

private:
    std::vector<uint8_t> m_bytes;
};

} // namespace

void EnableStandInPrograms()
{
    g_enabled = true;
}

bool StandInProgramsEnabled()
{
    return g_enabled;
}

gpu::CgProgram* MakeStandInVertexImage(const char* /*name*/)
{
    ImageBuilder image;
    gpu::CgProgram header{};
    header.profile = gpu::kCgProfile_VertexRsx;
    header.binaryFormatRevision = kImageRevision;
    header.ucodeSize = kInstructionBytes;
    image.Add(&header, 1);

    gpu::CgVertexProgramHeader vertex{};
    vertex.instructionCount = 1;
    vertex.registerCount = 1;
    vertex.attributeInputMask = kAllAttributes;
    const uint32_t program = image.Add(&vertex, 1);
    const uint32_t noCode[kInstructionBytes / 4] = {};
    const uint32_t ucode = image.Add(noCode, kInstructionBytes / 4);

    auto* h = image.At<gpu::CgProgram>(0);
    h->program = program;
    h->ucode = ucode;
    h->parameterArray = ucode;   // no parameters
    return image.Finish();
}

gpu::CgProgram* MakeStandInFragmentImage(const AglGlobalShaderParam* common, const AglGlobalShaderParam* extra)
{
    ImageBuilder image;
    gpu::CgProgram header{};
    header.profile = gpu::kCgProfile_FragmentRsx;
    header.binaryFormatRevision = kImageRevision;
    image.Add(&header, 1);

    gpu::CgFragmentProgramHeader fragment{};
    fragment.registerCount = 2;
    const uint32_t program = image.Add(&fragment, 1);

    // The "microcode" is just the constant slots, one after the other.
    const std::vector<uint8_t> slots(size_t(kMaxShaderParams) * kInstructionBytes, 0);
    const uint32_t ucode = image.Add(slots.data(), slots.size());

    std::vector<gpu::CgParameter> parameters;
    for (const AglGlobalShaderParam* table : { common, extra }) {
        for (const AglGlobalShaderParam* entry = table; entry && entry->name; ++entry) {
            gpu::CgEmbeddedConst copies{};
            copies.count = 1;
            copies.ucodeOffset[0] = entry->slot * kInstructionBytes;
            gpu::CgParameter p{};
            p.type = gpu::kCgType_Float4;
            p.variability = gpu::kCgVar_Uniform;
            p.resourceIndex = entry->slot;
            p.name = image.Add(entry->name, std::strlen(entry->name) + 1);
            p.embeddedConst = image.Add(&copies, 1);
            p.isReferenced = 1;
            parameters.push_back(p);
        }
    }
    const uint32_t array = image.Add(parameters.data(), parameters.size());

    auto* h = image.At<gpu::CgProgram>(0);
    h->program = program;
    h->ucode = ucode;
    h->ucodeSize = uint32_t(slots.size());
    h->parameterArray = array;
    h->parameterCount = uint32_t(parameters.size());
    return image.Finish();
}

} // namespace agl
