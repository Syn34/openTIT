// openTIT - Which build this is.
#pragma once

namespace plat {

// The commit the sources were at ("unknown" without Git), with a "+" when they were changed
// since.
const char* GetBuildCommit();
// Date and time of the build.
const char* GetBuildDate();

} // namespace plat
