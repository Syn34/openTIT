#include "ape/file/FiosArena.h"

#include <algorithm>
#include <cstring>

namespace ape::fios {

namespace {
constexpr uint32_t kMinPageSize = 0x1000;
constexpr uint32_t kArenaAllocFlags = 0x102;  // added to the caller's flags for every page
}

// @func 0x0060D4F0 fios::arena::init
void PageArena::Init(Allocator* allocator, uint32_t flags, uint32_t pageSize)
{
    m_allocator = allocator;
    m_flags = flags | kArenaAllocFlags;
    m_pageSize = std::max(pageSize, kMinPageSize);
    m_pages = nullptr;
    m_pageCount = 0;
    m_copyCount = 0;
}

// @func 0x0060D5B0 fios::arena::~arena
PageArena::~PageArena()
{
    Release();
}

// @func 0x0060D520 fios::arena::release
void PageArena::Release()
{
    while (Page* page = m_pages) {
        m_pages = page->next;
        m_allocator->Free(page, m_flags, 0);
    }
    m_pageCount = 0;
    m_copyCount = 0;
}

// @func 0x0060D5B4 fios::arena::copy
void* PageArena::Copy(const void* data, uint32_t size, uint32_t alignment)
{
    // The page header (rounded up to the alignment) plus the bytes must fit in a page.
    const size_t header = std::max<size_t>(sizeof(Page), kHeaderBytes);
    if (!m_allocator || size_t(size) + alignment + header > m_pageSize)
        return nullptr;
    for (;;) {
        for (Page* page = m_pages; page; page = page->next) {
            const uintptr_t start = reinterpret_cast<uintptr_t>(page);
            const uintptr_t at = (start + page->used + alignment - 1) & ~uintptr_t(alignment - 1);
            if (at + size > start + m_pageSize)
                continue;
            page->used = uint32_t(at + size - start);
            ++m_copyCount;
            std::memcpy(reinterpret_cast<void*>(at), data, size);
            return reinterpret_cast<void*>(at);
        }
        auto* page = static_cast<Page*>(m_allocator->Allocate(m_pageSize, m_flags, 0));
        if (!page)
            return nullptr;
        page->used = uint32_t(header);
        page->next = m_pages;
        m_pages = page;
        ++m_pageCount;
    }
}

} // namespace ape::fios
