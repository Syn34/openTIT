#include "middleware/navpower/NavResources.h"

#include <new>

#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSmall2.h"

namespace navpower {

namespace {

constexpr uint32_t kGetPtrMark = 0xBADBADBAu;  // order mark of an image wrapper object
constexpr uint32_t kHeaderVersion = 2;
constexpr uint32_t kUsedFlag = 1;

// Sum of the 32-bit words of the image body (as stored).
uint32_t Swapped(uint32_t word) {
    small2::ByteSwapWordInPlace(&word);
    return word;
}

// `foreign`: the image is in the other byte order (the sum is over the words as written).
uint32_t BodyChecksum(const uint32_t* image, uint32_t bytes, bool foreign) {
    const uint32_t* word = image + 6;  // body starts after the 0x18-byte header
    uint32_t sum = 0;
    for (uint32_t i = 0; i < bytes / 4; ++i) sum += foreign ? Swapped(word[i]) : word[i];
    return sum;
}

// The order marks (0 or all ones) only say whether the builder wrote for its target's byte
// order, so an image built for the PS3 claims to be in host order here. The version word
// tells the two apart; clearing the marks of such an image and of its blocks sends it
// through NavPower's own byte order conversion.
bool IsConsoleImage(const uint32_t* image) {
    return image[0] == 0xFFFFFFFFu && Swapped(image[1]) == kHeaderVersion;
}
void ClearBlockMarks(uint32_t* image) {
    auto* at = reinterpret_cast<uint8_t*>(image + 6);
    const uint8_t* const end = at + Swapped(image[2]);
    while (at + sizeof(r23::BlockReader::BlockHeader) < end) {
        auto* block = reinterpret_cast<r23::BlockReader::BlockHeader*>(at);
        const uint32_t size = Swapped(block->size_4);
        if (size >= 4) *reinterpret_cast<uint32_t*>(block + 1) = 0;
        at += sizeof *block + size;
    }
}

// NOTE: allocation category of the resource records (0x011ADD84), not modelled.
uint32_t g_resourceCategory = 0;

}  // namespace

// @func 0x00676BC4 ResourceManager::Release
void ResourceManager::Release() {
    resources_10.Release();
    if (handlers_0.entries_0) r8::Memory().Free(handlers_0.entries_0);
    handlers_0.entries_0 = nullptr;
    handlers_0.count_4 = handlers_0.capacity_8 = 0;
}

// @func 0x00676B90 ResourceManager::Init
void ResourceManager::Init() {
    handlers_0 = r22::ResourceHandlerTable{};
    handlers_0.category_C = small2::g_defaultTag;
    resources_10 = spatial::PodArray<LoadedResource*>{};
    resources_10.category = small2::g_defaultTag;
}

// @func 0x0067754C ResourceManager::AddResource
LoadedResource* ResourceManager::AddResource(void* owner, uint32_t* image, void* user) {
    if (reinterpret_cast<uintptr_t>(image) & 3) {
        async::ReportError("Binary image must have at least four byte alignment. AddResource aborted.\n");
        return nullptr;
    }
    for (int32_t i = 0; i < resources_10.count; ++i) {
        if (resources_10.data[i]->image_8 == image) {
            async::ReportError(
                "AddResource() was called on a resource which was already in use. AddResource aborted.\n");
            return nullptr;
        }
    }
    const bool consoleImage = IsConsoleImage(image);
    if (consoleImage) image[0] = 0;
    uint32_t mark = image[0];
    small2::ByteSwapWordInPlace(&mark);
    if (image[0] == kGetPtrMark || mark == kGetPtrMark) {
        async::ReportError(
            "AddResource called with NavGraphImage instead of NavGraphImage->GetPtr(). AddResource aborted.\n");
        return nullptr;
    }

    // The 0x18-byte header: order mark, version, body size, checksum, flags.
    r13::SwappableRecord18 header;
    r13::CopyInNativeOrder(reinterpret_cast<const r13::SwappableRecord18*>(image), &header);
    if (header.header.field_4 != kHeaderVersion) {
        async::ReportError(header.header.field_4 <= 0xFF
                               ? "ResourceHeader version is out of date. AddResource aborted.\n"
                               : "The binary image header is corrupted. AddResource aborted.\n");
        return nullptr;
    }
    if (header.extra_10[0] & kUsedFlag) {
        async::ReportError(
            "This resource has been used previously and cannot be added again. AddResource aborted.\n");
        return nullptr;
    }
    if (BodyChecksum(image, header.header.base_8, image[0] == 0) != header.header.field_C) {
        async::ReportError("Checksum error. AddResource aborted.\n");
        return nullptr;
    }
    if (consoleImage) ClearBlockMarks(image);  // after the checksum, which covers them
    image[4] |= kUsedFlag;  // in the image's own byte order, as the original does

    r23::BlockReader reader;
    reader.Open(image, false);
    while (reader.cursor_C < reader.end_4) {
        const r23::BlockReader::BlockHeader* block = reader.PushBlock();
        if (block->pointers64_8 != 0)
            async::ReportError(
                "Resource created using %s bit pointers is being loaded on a %s bit pointer machine. "
                "AddResource aborted.\n",
                "64", "32");
        else if (block->size_4 != 0)
            handlers_0.AddResource(owner, block->type_0, &reader, user);
        reader.Pop();
    }

    auto* record = new (r8::Memory().Allocate(sizeof(LoadedResource), g_resourceCategory)) LoadedResource;
    record->image_8 = image;
    if (resources_10.count == resources_10.capacity) {
        const int32_t capacity = resources_10.capacity ? resources_10.capacity * 2 : 1;
        auto* grown = static_cast<LoadedResource**>(
            r8::Memory().Allocate(sizeof(LoadedResource*) * uint32_t(capacity), resources_10.category));
        for (int32_t i = 0; i < resources_10.count; ++i) grown[i] = resources_10.data[i];
        if (resources_10.data) r8::Memory().Free(resources_10.data);
        resources_10.data = grown;
        resources_10.capacity = capacity;
    }
    resources_10.data[resources_10.count++] = record;
    if (reader.blocks_10.data) r8::Memory().Free(reader.blocks_10.data);
    return record;
}

// @func 0x00677AB8 AddResource
// @func 0x00677CF8 AddResource
// NOTE: with profiling enabled the original also times this call into a profiler slot.
LoadedResource* AddResource(const spaces::SharedRef& space, uint32_t* image, const replay::ResourceOffset* offset) {
    api::NavLock lock;
    replay::LogAddResource(reinterpret_cast<replay::SpaceHandle>(&space),
                           reinterpret_cast<const r8::SwappableHeader*>(image), offset);
    auto* target = const_cast<Space*>(spaces::SpaceOf(space));
    if (!target) return nullptr;
    return spaces::System()->resources_54->AddResource(target, image, const_cast<replay::ResourceOffset*>(offset));
}

// @func 0x00677C7C AddResourceInDefaultSpace
LoadedResource* AddResourceInDefaultSpace(uint32_t* image, const replay::ResourceOffset* offset) {
    return AddResource(spaces::DefaultSpaceFor("AddResource"), image, offset);
}

// @func 0x00676EF8 ResourceManager::RemoveResource
void ResourceManager::RemoveResource(void* owner, uint32_t* image) {
    auto recordOf = [&]() -> int32_t {
        for (int32_t i = 0; i < resources_10.count; ++i)
            if (resources_10.data[i]->image_8 == image) return i;
        return -1;
    };
    if (recordOf() < 0) return;

    r23::BlockReader reader;
    reader.Open(image, true);  // AddResource already brought the header into native order
    while (reader.cursor_C < reader.end_4) {
        const r23::BlockReader::BlockHeader* block = reader.PushBlock();
        if (block->pointers64_8 != 0) {
            async::ReportError(
                "Resource created using %s bit pointers is being used on a %s bit pointer machine. "
                "RemoveResource aborted.\n",
                "64", "32");
        } else if (block->size_4 != 0) {
            for (int32_t i = 0; i < handlers_0.count_4; ++i) {
                const r22::ResourceHandlerTable::Entry& entry = handlers_0.entries_0[i];
                if (entry.key != block->type_0) continue;
                if (entry.remove) entry.remove(owner, block->type_0, &reader);
                break;
            }
        }
        reader.Pop();
    }

    const int32_t index = recordOf();
    if (index >= 0) {
        delete resources_10.data[index];
        for (int32_t i = index; i + 1 < resources_10.count; ++i) resources_10.data[i] = resources_10.data[i + 1];
        --resources_10.count;
    }
    if (reader.blocks_10.data) r8::Memory().Free(reader.blocks_10.data);
}

// @func 0x006771F4 RemoveResource
// NOTE: with profiling enabled the original also times this call into a profiler slot.
void RemoveResource(const spaces::SharedRef& space, uint32_t* image) {
    api::NavLock lock;
    replay::LogRemoveResource(reinterpret_cast<replay::SpaceHandle>(&space),
                              static_cast<uint32_t>(reinterpret_cast<uintptr_t>(image)));
    auto* target = const_cast<Space*>(spaces::SpaceOf(space));
    if (!target) return;
    spaces::System()->resources_54->RemoveResource(target, image);
}

// @func 0x0067738C RemoveResourceInDefaultSpace
void RemoveResourceInDefaultSpace(uint32_t* image) { RemoveResource(spaces::DefaultSpaceFor("RemoveResource"), image); }

}  // namespace navpower
