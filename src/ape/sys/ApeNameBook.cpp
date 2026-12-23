// openTIT - Names for the log (see ApeNameBook.h).
#include "ape/sys/ApeNameBook.h"

#include "ape/core/ApeString.h"
#include "platform/Platform.h"

#include <cstdio>
#include <mutex>
#include <set>
#include <unordered_map>

namespace ape {

namespace {

constexpr size_t kMaxNames = 300000;
constexpr size_t kMinLength = 3;
constexpr size_t kMaxLength = 80;

struct NameBook {
    std::mutex lock;
    std::unordered_map<uint32_t, std::string> names;
    std::set<std::pair<std::string, uint32_t>> reported;
};

NameBook& Book()
{
    static NameBook* const s_book = new NameBook;
    return *s_book;
}

void Add(NameBook& book, std::string_view name)
{
    if (name.size() < kMinLength || name.size() > kMaxLength || book.names.size() >= kMaxNames)
        return;
    std::string text(name);
    const uint32_t hash = HashNameNoCase(text.c_str());
    book.names.emplace(hash, std::move(text));
}

} // namespace

void RememberName(std::string_view name)
{
    NameBook& book = Book();
    std::lock_guard<std::mutex> lock(book.lock);
    Add(book, name);
}

void RememberNamesIn(const uint8_t* data, size_t size)
{
    NameBook& book = Book();
    std::lock_guard<std::mutex> lock(book.lock);
    size_t start = 0;
    for (size_t i = 0; i < size; ++i) {
        const uint8_t c = data[i];
        // Names have no spaces; numbers and sentences are of no use.
        const bool part = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                          c == '.' || c == '-' || c == '/' || c == '\\';
        if (part)
            continue;
        const bool letterFirst = i > start && ((data[start] | 0x20) >= 'a' && (data[start] | 0x20) <= 'z');
        if (c == 0 && letterFirst)
            Add(book, { reinterpret_cast<const char*>(data) + start, i - start });
        start = i + 1;
    }
}

std::string NameOfHash(uint32_t hash)
{
    NameBook& book = Book();
    std::lock_guard<std::mutex> lock(book.lock);
    const auto it = book.names.find(hash);
    if (it != book.names.end())
        return "'" + it->second + "'";
    char text[16];
    std::snprintf(text, sizeof(text), "0x%08X", hash);
    return text;
}

void ReportNotLoaded(const char* what, uint32_t nameHash, const std::string& detail)
{
    {
        NameBook& book = Book();
        std::lock_guard<std::mutex> lock(book.lock);
        if (!book.reported.emplace(what, nameHash).second)
            return;
    }
    // Every level brings the definitions of all characters and gadgets but only the models it
    // needs, so most of these are as they should be.
    plat::Log(plat::LogLevel::Info, "Not in the loaded files: %s %s%s%s\n", what, NameOfHash(nameHash).c_str(),
              detail.empty() ? "" : ", ", detail.c_str());
}

} // namespace ape
