// openTIT - Names for the log.
//
// The game's files refer to nearly everything by the hash of its name. To make messages
// readable, the port remembers the names it comes across (files of the archive, texts in the
// compiled XML files, names stored in scene files) and looks hashes up in them.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace ape {

void RememberName(std::string_view name);
// Every name-like text in a block of data (zero terminated strings).
void RememberNamesIn(const uint8_t* data, size_t size);
// 'Name' when it is known, else the hash as 0x12345678.
std::string NameOfHash(uint32_t hash);

// Logs once that something the game asks for by name is not there: "Not in the loaded files: <what> <name>".
// `detail` may say who asks or what is used instead.
void ReportNotLoaded(const char* what, uint32_t nameHash, const std::string& detail = std::string());

} // namespace ape
