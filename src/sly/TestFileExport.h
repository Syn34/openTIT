// openTIT - "opentit --export-test-files": copies part of the user's game files into a folder
// that can be sent in for tests.
#pragma once

namespace sly {

// Takes the switch out of the arguments; whether it was there.
bool TakeExportSwitch(int& argc, char** argv);
// Writes the archives to <game folder>/test_files and shows how far it is in the window. The
// game's folder has been chosen (sly/GameSetup). In a window the outcome stays on show until
// the user closes it. The result is the program's exit code: 0 done, 1 failed, 2 stopped.
int ExportTestFiles(bool hasWindow);

} // namespace sly
