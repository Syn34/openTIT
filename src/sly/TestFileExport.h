// openTIT - The switches --export-test-files, --export-more-levels and --export-other-levels:
// copy part of the user's game files into a folder that can be sent in for tests.
#pragma once

namespace sly {

enum class TestFileSet {
    None,
    Start,        // the start-up, the front end and Paris
    MoreLevels,   // minigames and levels of the other episodes, nothing of the first set
    OtherLevels,  // all levels the first two sets do not have
};

// Takes the switch out of the arguments; which set it asks for.
TestFileSet TakeExportSwitch(int& argc, char** argv);
// Writes the archives of the set to <game folder>/test_files (test_files_more_levels, test_files_other_levels) and
// shows how far it is in the window. The game's folder has been chosen (sly/GameSetup). In a
// window the outcome stays on show until the user closes it. The result is the program's exit
// code: 0 done, 1 failed, 2 stopped.
int ExportTestFiles(TestFileSet set, bool hasWindow);

} // namespace sly
