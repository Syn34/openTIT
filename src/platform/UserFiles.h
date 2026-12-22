// openTIT - The program's own files: where they live and how host paths are spelled.
//
// Host paths are UTF-8 strings everywhere in this project; on Windows they are turned into
// UTF-16 at the last moment, so folders with any characters work.
//
// The settings (openTIT.ini), the log (opentit.log) and everything the game saves go into
// the "user folder": the program's own folder when it can be written to, otherwise the
// user's application data folder. The game's files are never written to.
#pragma once

#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <string>

namespace plat {

std::filesystem::path HostPath(const std::string& utf8);
std::string ToUtf8(const std::filesystem::path& path);
std::FILE* OpenHostFile(const std::string& utf8, const char* mode);
// An environment variable, empty when it is not set.
std::string GetEnvironment(const char* name);
// Replaces main()'s arguments by UTF-8 ones (Windows; nothing to do elsewhere).
void UseUtf8Arguments(int& argc, char**& argv);

// Both end with a slash. OPENTIT_USER overrides the user folder.
const std::string& GetProgramFolder();
const std::string& GetUserFolder();

// One value of the settings file; empty when it is not there.
std::string ReadSetting(const std::string& key);
bool WriteSetting(const std::string& key, const std::string& value);

// Starts opentit.log in the user folder; the log of the run before is kept as
// opentit.previous.log. Everything given to plat::Log goes there too.
void StartLogFile();
void WriteLogFile(const char* prefix, const char* fmt, va_list args);

// Has a crash written to the log and shown in a message box (Windows only).
void InstallCrashReport();

} // namespace plat
