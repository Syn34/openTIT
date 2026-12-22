// openTIT - The log file: opentit.log in the user folder.
//
// Everything given to plat::Log goes there, and on Windows also what the program prints. The
// log is meant to be sent in with a problem report, so it stays small: a message that repeats
// is counted instead of written, and the file stops growing at a fixed size. From then on only
// the last messages are kept, in memory, to be added when the program ends or crashes.
#pragma once

#include "platform/Platform.h"

#include <string>

namespace plat {

// Starts the file; the log of the run before is kept as opentit.previous.log. The first line
// names the build.
void StartLogFile();
// Adds what was held back. The file stays open for later messages.
void FinishLogFile();
// One message. `format` identifies its kind (see above), `text` is the finished message.
void WriteLogFile(LogLevel level, const char* format, const char* text);
// Text of a crash report: always written, even when the thread that crashed stopped halfway
// through a message.
void WriteCrashText(const char* text);
const std::string& GetLogFileName();

// What the program is busy with, for crash reports: `what` is one of a few fixed names ("last
// file", "level", ...).
void SetLogContext(const char* what, const std::string& value);

} // namespace plat
