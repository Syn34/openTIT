// openTIT - Choosing the folder of the game's files (see GameSetup.h).
#include "sly/GameSetup.h"

#include "agl/gpu/gl/GlDevice.h"
#include "ape/file/GameFolder.h"
#include "platform/Platform.h"
#include "platform/UserFiles.h"
#include "platform/Window.h"
#include "sly/SetupScreen.h"
#include "sly/SlySystemPoll.h"

#include <cstring>
#include <filesystem>
#include <string>

namespace sly {

namespace {

const char* const kFolderSetting = "GameFolder";

bool PathExists(const std::string& path)
{
    std::error_code ec;
    return std::filesystem::exists(plat::HostPath(path), ec);
}

// Takes the first argument that is a path rather than a switch, or a switch's value, out of
// the arguments.
std::string TakePathArgument(int& argc, char** argv)
{
    static const char* const kSwitchesWithValue = "beghjlqBEGHJLQ";
    for (int i = 1; i < argc; ++i) {
        const char* const arg = argv[i];
        // The game takes "/l" for "-l", but "/home/..." is a path.
        const bool isSwitch = arg[0] == '-' || (arg[0] == '/' && !PathExists(arg));
        if (isSwitch) {
            if (arg[1] && !arg[2] && std::strchr(kSwitchesWithValue, arg[1]))
                ++i;
            continue;
        }
        if (!arg[0])
            continue;
        const std::string path = arg;
        for (int k = i; k + 1 < argc; ++k)
            argv[k] = argv[k + 1];
        --argc;
        return path;
    }
    return std::string();
}

void ShowScreen(const SetupScreenText& text)
{
    int width = 0, height = 0;
    plat::GetWindowPixelSize(&width, &height);
    if (width <= 0 || height <= 0)
        return;   // minimised
    const std::vector<uint8_t> pixels = DrawSetupScreen(width, height, text);
    agl::gpu::gl::ShowImage(pixels.data(), width, height);
}

SetupScreenText DropText(const std::string& problem)
{
    SetupScreenText text;
    text.heading = "Drag your Sly 4 disc image or game folder here";
    text.body = "Drop it anywhere on this window. A disc image (.iso), the disc's folder, PS3_GAME, USRDIR or the file Sly4.psarc will all do.";
    text.problem = problem;
    text.footer = "Your game files stay where they are. Nothing is copied or changed, and you only do this once.";
    return text;
}

// Shows the setup screen until a good folder was dropped. False when the user closed the window.
bool AskForFolder(std::string problem, ape::file::GameFolder& folder)
{
    plat::Log(plat::LogLevel::Info, "Setup screen: waiting for the game's folder. %s\n", problem.c_str());
    plat::AcceptDroppedFiles(true);
    bool closed = false;
    int shownWidth = 0, shownHeight = 0;
    uint64_t shownAt = 0;
    while (!folder.usable) {
        if (!PollSystemState()) {
            closed = true;
            break;
        }
        const std::string dropped = plat::TakeDroppedFile();
        if (!dropped.empty()) {
            plat::Log(plat::LogLevel::Info, "Setup screen: '%s' was dropped\n", dropped.c_str());
            SetupScreenText text = DropText("");
            text.heading = "Checking your game files...";
            ShowScreen(text);
            folder = ape::file::FindGameFolder(dropped);
            problem = folder.problem;
            if (!problem.empty())
                plat::Log(plat::LogLevel::Error, "Setup screen: %s\n", problem.c_str());
            shownAt = 0;
            continue;
        }
        // Again when the window changed, and now and then in case it was covered.
        int width = 0, height = 0;
        plat::GetWindowPixelSize(&width, &height);
        const uint64_t now = plat::GetSystemTimeUsec();
        if (width != shownWidth || height != shownHeight || shownAt == 0 || now - shownAt > 1000000) {
            ShowScreen(DropText(problem));
            shownWidth = width;
            shownHeight = height;
            shownAt = now;
        }
        plat::SleepUsec(15000);
    }
    plat::AcceptDroppedFiles(false);
    return !closed;
}

} // namespace

bool ChooseGameFolder(int& argc, char** argv, bool hasWindowSystem)
{
    using ape::file::FindGameFolder;
    using ape::file::GameFolder;

    if (hasWindowSystem && !plat::OpenGameWindow(plat::kGameWindowTitle, 1280, 720)) {
        plat::ShowErrorMessage("openTIT needs a graphics card and driver with OpenGL 3.3, which could not be started. "
                               "Updating the graphics driver may help.");
        return false;
    }

    GameFolder folder;
    bool save = false;
    const std::string argument = TakePathArgument(argc, argv);
    const std::string environment = plat::GetEnvironment("OPENTIT_DATA");
    if (!argument.empty()) {
        folder = FindGameFolder(argument);
        save = true;
    } else if (!environment.empty()) {
        folder = FindGameFolder(environment);
    } else {
        const std::string saved = plat::ReadSetting(kFolderSetting);
        std::string problem;
        if (!saved.empty()) {
            folder = FindGameFolder(saved);
            if (!folder.usable)
                problem = folder.problem.find("does not exist") == std::string::npos ? folder.problem
                                            : "The game is no longer in " + saved + ". Drop its folder here again.";
        }
        // The program may have been put next to PS3_GAME, or into the game's own folder.
        for (const std::string& start : { plat::GetProgramFolder(), std::string("./") }) {
            for (const char* below : { "Sly4.psarc", "USRDIR/Sly4.psarc", "PS3_GAME/USRDIR/Sly4.psarc" }) {
                if (folder.usable)
                    break;
                const std::string archive = plat::FindHostPath(start, below);
                if (PathExists(archive)) {
                    folder = FindGameFolder(archive);
                    problem = folder.problem;
                }
            }
        }
        if (!folder.usable)
            folder.problem = problem;
    }

    if (!folder.usable && hasWindowSystem) {
        if (!AskForFolder(folder.problem, folder))
            return false;
        save = true;
    }
    if (!folder.usable) {
        plat::Log(plat::LogLevel::Error, "The game's files are missing. %s\n", folder.problem.c_str());
        return true;   // headless: the engine still starts, on files that are not there
    }
    plat::Log(plat::LogLevel::Info, "Game folder: %s\n", folder.root.c_str());
    plat::SetDataRoot(folder.root);
    if (save)
        plat::WriteSetting(kFolderSetting, folder.root);
    if (hasWindowSystem) {
        SetupScreenText text = DropText("");
        text.heading = "Starting the game...";
        text.body.clear();
        text.footer.clear();
        ShowScreen(text);
    }
    return true;
}

} // namespace sly
