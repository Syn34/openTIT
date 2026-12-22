// openTIT - Which build this is (see BuildInfo.h).
#include "platform/BuildInfo.h"

// Written by tools/build_commit.cmake whenever the commit changes.
#if __has_include("opentit_commit.h")
#include "opentit_commit.h"
#else
#define OPENTIT_COMMIT "unknown"
#endif

namespace plat {

const char* GetBuildCommit() { return OPENTIT_COMMIT; }
const char* GetBuildDate() { return __DATE__ " " __TIME__; }

} // namespace plat
