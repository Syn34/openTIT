// hkPackfileData and hkNativeResource; see hkPackfileData.h.
#include "middleware/havok/hkPackfileData.h"

#include <cstring>
#include <memory>

#include "middleware/havok/hkMemory.h"

namespace hk {

namespace {

constexpr const char* kPostFinishAttribute = "hk.PostFinish";

// The value of the attribute: hkPostFinishAttribute.
struct PostFinishAttribute {
    void (*postFinishFunction)(void* object);
};

std::uint64_t objectKey(const void* object) { return reinterpret_cast<std::uintptr_t>(object); }

// Whether contents of class `contentsType` can be handed out as a `requestedType`.
bool isCompatible(const DefaultClassNameRegistry* registry, const char* requestedType, const char* contentsType)
{
    if (!registry || !contentsType)
        return false;
    const Class* requested = registry->getClassByName(requestedType);
    const Class* contents = registry->getClassByName(contentsType);
    return requested && contents && requested->isSuperClass(*contents);
}

std::int32_t readInt(const std::uint8_t* at)
{
    std::int32_t value;
    std::memcpy(&value, at, 4);
    return value;
}

void writePointer(std::uint8_t* at, const void* value) { std::memcpy(at, &value, sizeof value); }

} // namespace

void callPostFinish(const Class& klass, void* object)
{
    if (const void* value = klass.getAttribute(kPostFinishAttribute))
        static_cast<const PostFinishAttribute*>(static_cast<const Variant*>(value)->object)->postFinishFunction(object);
}

// ---------------------------------------------------------------------------
// hkPackfileData

// @func 0x00829F50 hkPackfileData::hkPackfileData
PackfileData::PackfileData(DefaultClassNameRegistry* classRegistry)
    : m_classRegistry(classRegistry ? classRegistry : DefaultBuiltinTypeRegistry::s_classNameRegistry)
{
    if (m_classRegistry)
        m_classRegistry->addReference();
}

// @func 0x0082A5D8 hkPackfileData::~hkPackfileData
// @func 0x0082A0E0 hkPackfileData::~hkPackfileData (deleting)
PackfileData::~PackfileData()
{
    PackfileData::callDestructors();
    m_trackedObjects.clearAndDeallocate(ContainerHeapAllocator::s_alloc);
    if (m_classRegistry)
        m_classRegistry->removeReference();
}

void PackfileData::trackObject(void* object, const char* className)
{
    m_trackedObjects.insert(ContainerHeapAllocator::s_alloc, objectKey(object), objectKey(className));
}

void* PackfileData::allocateChunk(std::size_t bytes)
{
    auto& chunk = m_chunks.emplace_back((bytes + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
    // The elements have padding, which constructing them does not clear.
    std::memset(static_cast<void*>(chunk.data()), 0, chunk.size() * sizeof chunk[0]);
    return chunk.data();
}

// @func 0x00829998 hkPackfileData::callDestructors
void PackfileData::callDestructors()
{
    // Objects nobody asked for (never finished) have nothing to clean up.
    if (m_destructContents && m_trackedTypeInfo.getSize() > 0) {
        for (int i = 0; i < m_trackedObjects.capacity(); ++i) {
            const PointerMap64::Pair& tracked = m_trackedObjects.slots()[i];
            if (tracked.key == PointerMap64::kEmptyKey)
                continue;
            const char* className = reinterpret_cast<const char*>(tracked.value);
            if (const auto* info = reinterpret_cast<const TypeInfo*>(m_trackedTypeInfo.getWithDefault(className, 0)))
                info->cleanupLoadedObject(reinterpret_cast<void*>(tracked.key));
        }
    }
    m_topLevelObject = nullptr;
    if (m_trackedObjects.capacity() > 0)
        m_trackedObjects.clear();
    m_trackedTypeInfo.clear();
}

// @func 0x00829720 hkPackfileData::getImportsExports
void PackfileData::getImportsExports(std::vector<Import>& importsOut, std::vector<Export>& exportsOut) const
{
    importsOut = m_imports;
    exportsOut = m_exports;
}

// @func 0x00829E88 hkPackfileData::getContentsTypeName
const char* PackfileData::getContentsTypeName() const
{
    if (!m_topLevelObject)
        return nullptr;
    return reinterpret_cast<const char*>(m_trackedObjects.getWithDefault(objectKey(m_topLevelObject), 0));
}

// The first call with a type registry finishes all the objects.
// @func 0x00829B40 hkPackfileData::getContentsPointer
void* PackfileData::getContentsPointer(const char* typeName, const TypeInfoRegistry* typeRegistry)
{
    if (!m_topLevelObject)
        return nullptr;
    if (typeName && !isCompatible(m_classRegistry, typeName, getContentsTypeName()))
        return nullptr;
    if (m_trackedTypeInfo.getSize() != 0 || !typeRegistry)
        return m_topLevelObject;

    bool allFinished = true;
    for (int i = 0; i < m_trackedObjects.capacity(); ++i) {
        const PointerMap64::Pair& tracked = m_trackedObjects.slots()[i];
        if (tracked.key == PointerMap64::kEmptyKey)
            continue;
        const char* className = reinterpret_cast<const char*>(tracked.value);
        if (const TypeInfo* info = typeRegistry->finishLoadedObject(reinterpret_cast<void*>(tracked.key), className))
            m_trackedTypeInfo.insert(className, reinterpret_cast<std::uintptr_t>(info));
        else
            allFinished = false;
    }
    if (!allFinished)
        return nullptr;
    for (const PostFinishObject& entry : m_postFinishObjects)
        callPostFinish(*entry.klass, entry.object);
    return m_topLevelObject;
}

// ---------------------------------------------------------------------------
// Section tables

namespace {
// Import and export tables: {offset of the pointer / object, name padded to a dword},
// closed by an offset of -1 or the end of the table.
template <typename Fn>
void forEachNamedOffset(std::uint8_t* sectionData, int begin, int end, Fn fn)
{
    std::uint8_t* table = sectionData + begin;
    const int size = end - begin;
    for (int at = 0; at < size;) {
        const std::int32_t offset = readInt(table + at);
        if (offset == -1)
            return;
        const char* name = reinterpret_cast<const char*>(table + at + 4);
        fn(name, sectionData + offset);
        at += 4 + int((std::strlen(name) + 1 + 3) & ~std::size_t(3));
    }
}
} // namespace

// @func 0x00853E10 hkPackfileSectionHeader::getExports
void PackfileSectionHeader::getExports(std::uint8_t* sectionData, std::vector<Resource::Export>& out) const
{
    forEachNamedOffset(sectionData, exportsOffset, importsOffset,
                       [&](const char* name, std::uint8_t* object) { out.push_back({name, object}); });
}

// @func 0x00853FD0 hkPackfileSectionHeader::getImports
void PackfileSectionHeader::getImports(std::uint8_t* sectionData, std::vector<Resource::Import>& out) const
{
    forEachNamedOffset(sectionData, importsOffset, endOffset, [&](const char* name, std::uint8_t* pointer) {
        out.push_back({name, reinterpret_cast<void**>(pointer)});
    });
}

// ---------------------------------------------------------------------------
// hkNativeResource

// Copies each section's data and its import / export tables into one block, applies the
// fixups that only move pointers and notes where the contents are.
bool NativeResource::copySections(const std::uint8_t* bytes, std::size_t size)
{
    PackfileHeader header;
    if (size < sizeof header)
        return false;
    std::memcpy(&header, bytes, sizeof header);
    if (header.magic[0] != PackfileHeader::kMagic0 || header.magic[1] != PackfileHeader::kMagic1 ||
        header.layoutRules[0] != sizeof(void*) || header.numSections < 0 ||
        std::size_t(header.numSections) > (size - sizeof header) / sizeof(PackfileSectionHeader))
        return false;

    std::vector<PackfileSectionHeader> stored(std::size_t(header.numSections));
    if (!stored.empty())
        std::memcpy(stored.data(), bytes + sizeof header, stored.size() * sizeof stored[0]);
    const auto align16 = [](std::size_t n) { return (n + 15) & ~std::size_t(15); };
    std::size_t total = 0;
    for (const PackfileSectionHeader& s : stored) {
        const bool ordered = s.absoluteDataStart >= 0 && 0 <= s.localFixupsOffset &&
                             s.localFixupsOffset <= s.globalFixupsOffset &&
                             s.globalFixupsOffset <= s.virtualFixupsOffset && s.virtualFixupsOffset <= s.exportsOffset &&
                             s.exportsOffset <= s.importsOffset && s.importsOffset <= s.endOffset;
        if (!ordered || std::size_t(s.absoluteDataStart) + std::size_t(s.endOffset) > size)
            return false;
        total += align16(std::size_t(s.localFixupsOffset + (s.endOffset - s.exportsOffset)));
    }
    m_memory.resize(total / sizeof(std::max_align_t) + 1);

    std::uint8_t* data = reinterpret_cast<std::uint8_t*>(m_memory.data());
    for (const PackfileSectionHeader& s : stored) {
        // The fixup tables are not kept: exports follow the data, then imports.
        Section section{s, data};
        const int dataSize = s.localFixupsOffset;
        section.header.globalFixupsOffset = dataSize;
        section.header.virtualFixupsOffset = dataSize;
        section.header.exportsOffset = dataSize;
        section.header.importsOffset = dataSize + (s.importsOffset - s.exportsOffset);
        section.header.endOffset = dataSize + (s.endOffset - s.exportsOffset);
        const std::uint8_t* from = bytes + s.absoluteDataStart;
        std::memcpy(data, from, std::size_t(dataSize));
        std::memcpy(data + dataSize, from + s.exportsOffset, std::size_t(s.endOffset - s.exportsOffset));

        // Local fixups: {offset of the pointer, offset of its target}, same section.
        for (int at = s.localFixupsOffset; at + 8 <= s.globalFixupsOffset; at += 8) {
            const std::int32_t pointer = readInt(from + at);
            if (pointer != -1)
                writePointer(data + pointer, data + readInt(from + at + 4));
        }
        m_sections.push_back(section);
        data += align16(std::size_t(section.header.endOffset));
    }

    // Global fixups: {offset of the pointer, target section, offset of the target}.
    for (std::size_t i = 0; i < stored.size(); ++i) {
        const PackfileSectionHeader& s = stored[i];
        const std::uint8_t* from = bytes + s.absoluteDataStart;
        for (int at = s.globalFixupsOffset; at + 12 <= s.virtualFixupsOffset; at += 12) {
            const std::int32_t pointer = readInt(from + at);
            if (pointer == -1)
                continue;
            const Section& target = m_sections[std::size_t(readInt(from + at + 4))];
            const bool hasData = target.header.localFixupsOffset != 0;
            writePointer(m_sections[i].data + pointer, hasData ? target.data + readInt(from + at + 8) : nullptr);
        }
    }

    // Virtual fixups: {offset of the object, section and offset of its class name}. Kept
    // as records until the objects are finished.
    for (std::size_t i = 0; i < stored.size(); ++i) {
        const PackfileSectionHeader& s = stored[i];
        const std::uint8_t* from = bytes + s.absoluteDataStart;
        for (int at = s.virtualFixupsOffset; at + 12 <= s.exportsOffset; at += 12) {
            const std::int32_t object = readInt(from + at);
            if (object == -1)
                continue;
            const Section& names = m_sections[std::size_t(readInt(from + at + 4))];
            m_objects.push_back({m_sections[i].data + object,
                                 names.header.localFixupsOffset != 0
                                     ? reinterpret_cast<const char*>(names.data + readInt(from + at + 8))
                                     : nullptr});
        }
    }

    if (header.contentsSectionIndex >= 0 && header.contentsSectionIndex < header.numSections)
        m_contents = m_sections[std::size_t(header.contentsSectionIndex)].data + header.contentsSectionOffset;
    return true;
}

void NativeResource::finishObjects(const TypeInfoRegistry& typeRegistry)
{
    struct PostFinish {
        const Class* klass;
        void* object;
    };
    std::vector<PostFinish> postFinish;
    const DefaultClassNameRegistry* classRegistry = DefaultBuiltinTypeRegistry::s_classNameRegistry;
    for (const LoadedObject& loaded : m_objects) {
        const TypeInfo* info =
            loaded.className ? typeRegistry.finishLoadedObject(loaded.object, loaded.className) : nullptr;
        if (!info)
            continue;
        m_finished.push_back({info, loaded.object});
        if (loaded.object == m_contents)
            m_contentsTypeName = info->typeName;
        const Class* klass = classRegistry ? classRegistry->getClassByName(loaded.className) : nullptr;
        if (klass && klass->getAttribute(kPostFinishAttribute))
            postFinish.push_back({klass, loaded.object});
    }
    // Only once every object is usable.
    for (const PostFinish& entry : postFinish)
        callPostFinish(*entry.klass, entry.object);
}

// @func 0x00849EC8 hkNativePackfileUtils::load (into an hkNativeResource)
NativeResource* NativeResource::load(const void* bytes, std::size_t size, const TypeInfoRegistry* typeRegistry)
{
    if (!typeRegistry)
        typeRegistry = DefaultBuiltinTypeRegistry::s_typeInfoRegistry;
    std::unique_ptr<NativeResource> resource(new NativeResource);
    if (!typeRegistry || !resource->copySections(static_cast<const std::uint8_t*>(bytes), size))
        return nullptr;
    resource->finishObjects(*typeRegistry);
    return resource.release();
}

// @func 0x0084A8F0 hkNativeResource::~hkNativeResource
// @func 0x00849C98 hkNativeResource::~hkNativeResource (deleting)
NativeResource::~NativeResource() { NativeResource::callDestructors(); }

// @func 0x00849A30 hkNativeResource::callDestructors
void NativeResource::callDestructors()
{
    if (!m_contents)
        return;
    for (const FinishedObject& finished : m_finished)
        finished.typeInfo->cleanupLoadedObject(finished.object);
    m_finished.clear();
    m_sections.clear();
    m_contents = nullptr;
    m_contentsTypeName = nullptr;
}

// @func 0x00849BA8 hkNativeResource::getImportsExports
void NativeResource::getImportsExports(std::vector<Import>& importsOut, std::vector<Export>& exportsOut) const
{
    for (const Section& section : m_sections) {
        section.header.getExports(section.data, exportsOut);
        section.header.getImports(section.data, importsOut);
    }
}

// @func 0x00849918 hkNativeResource::getContentsPointer
void* NativeResource::getContentsPointer(const char* typeName, const TypeInfoRegistry*)
{
    // Unlike hkPackfileData, a class the registry does not know is given the benefit of
    // the doubt.
    const DefaultClassNameRegistry* registry = DefaultBuiltinTypeRegistry::s_classNameRegistry;
    if (typeName && registry && m_contentsTypeName) {
        const Class* requested = registry->getClassByName(typeName);
        const Class* contents = registry->getClassByName(m_contentsTypeName);
        if (requested && contents && !requested->isSuperClass(*contents))
            return nullptr;
    }
    return m_contents;
}

} // namespace hk
