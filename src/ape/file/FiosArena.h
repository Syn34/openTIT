#pragma once
// FIOS page arena: small copies (directory names, paths) packed into pages taken from a
// FIOS allocator, released all at once.

#include <cstddef>
#include <cstdint>

#include "ape/file/Fios.h"

namespace ape::fios {

class PageArena {
public:
    PageArena() = default;
    ~PageArena();
    PageArena(const PageArena&) = delete;
    PageArena& operator=(const PageArena&) = delete;

    // Pages of `pageSize` bytes (at least 4 KB) from `allocator`, allocated with `flags`.
    void Init(Allocator* allocator, uint32_t flags, uint32_t pageSize);
    // Copies `size` bytes into the arena at an `alignment` boundary (a power of two); null
    // when the copy cannot fit in one page or no page could be allocated.
    void* Copy(const void* data, uint32_t size, uint32_t alignment);
    // Gives every page back to the allocator.
    void Release();

    uint32_t PageCount() const { return m_pageCount; }
    uint32_t CopyCount() const { return m_copyCount; }

private:
    struct Page {
        Page* next;
        uint32_t used;  // bytes in use, header included
    };
    static constexpr uint32_t kHeaderBytes = 8;  // the PS3 page header (next, used)

    Allocator* m_allocator = nullptr;
    uint32_t m_flags = 0;
    uint32_t m_pageSize = 0;
    Page* m_pages = nullptr;
    uint32_t m_pageCount = 0;
    uint32_t m_copyCount = 0;
};

} // namespace ape::fios
