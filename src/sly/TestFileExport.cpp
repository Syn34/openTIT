// openTIT - The test file export (see TestFileExport.h).
#include "sly/TestFileExport.h"

#include "agl/gpu/gl/GlDevice.h"
#include "ape/file/PsarcExport.h"
#include "platform/LogFile.h"
#include "platform/Platform.h"
#include "platform/UserFiles.h"
#include "platform/Window.h"
#include "sly/SetupScreen.h"
#include "sly/SlySystemPoll.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>

namespace sly {

namespace {

const char* const kSwitch = "--export-test-files";
constexpr uint64_t kMaxTotal = 3000000000ull;
constexpr uint64_t kMaxPart = 375000000ull;     // under 380 MB
constexpr uint64_t kMaxFile = 200000000ull;

void Show(const SetupScreenText& text)
{
    int width = 0, height = 0;
    plat::GetWindowPixelSize(&width, &height);
    if (width > 0 && height > 0)
        agl::gpu::gl::ShowImage(DrawSetupScreen(width, height, text).data(), width, height);
}

// The folder the user knows as the game's: the one that holds PS3_GAME.
std::filesystem::path OuterGameFolder(const std::string& dataRoot)
{
    std::filesystem::path folder = plat::HostPath(dataRoot);
    if (!folder.has_filename())
        folder = folder.parent_path();
    for (const char* inner : { "USRDIR", "PS3_GAME" }) {
        std::string name = plat::ToUtf8(folder.filename());
        for (char& c : name)
            if (c >= 'a' && c <= 'z')
                c = char(c - 'a' + 'A');
        if (name == inner && folder.has_parent_path())
            folder = folder.parent_path();
    }
    return folder;
}

} // namespace

bool TakeExportSwitch(int& argc, char** argv)
{
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], kSwitch) != 0)
            continue;
        for (int k = i; k + 1 < argc; ++k)
            argv[k] = argv[k + 1];
        --argc;
        return true;
    }
    return false;
}

void ExportTestFiles(bool hasWindow)
{
    using namespace ape::file;
    SetupScreenText text;
    text.heading = "Collecting test files...";
    text.body = "Choosing the files. This takes a moment.";
    text.footer = "Your game files are only read, never changed. Close the window to stop.";
    if (hasWindow)
        Show(text);

    const std::string archiveName = plat::FindHostPath(plat::GetDataRoot(), "Sly4.psarc");
    std::string why;
    const std::unique_ptr<PsarcArchive> archive =
        PsarcArchive::Open(plat::File::OpenHost(archiveName, plat::File::Mode::Read), archiveName.c_str(), &why);
    ExportResult result;
    std::string folder;
    if (!archive) {
        result.problem = "Sly4.psarc cannot be read. " + why;
    } else {
        const std::vector<int> files = ChooseTestFiles(*archive, kMaxTotal, kMaxFile);
        const std::string outer = plat::ToUtf8(OuterGameFolder(plat::GetDataRoot()));
        std::error_code ec;
        for (const std::string& place : { outer + "/test_files/", plat::GetUserFolder() + "test_files/" }) {
            folder = place;
            std::filesystem::create_directories(plat::HostPath(folder), ec);
            std::FILE* const probe = plat::OpenHostFile(folder + "read me.txt", "wb");
            if (!probe)
                continue;
            std::fprintf(probe, "Part of the files of Sly Cooper: Thieves in Time, copied from your own game by openTIT\r\n"
                                "to test the program. Send the .psarc files in, part 01 first: it is the most useful one.\r\n"
                                "This folder can be deleted at any time.\r\n");
            std::fclose(probe);
            break;
        }
        plat::Log(plat::LogLevel::Info, "Export: %zu files to %s\n", files.size(), folder.c_str());
        int shownPercent = -1;
        result = ExportEntries(*archive, files, folder, "Sly4", kMaxPart, [&](const ExportProgress& p) {
            const int percent = p.bytesTotal ? int(p.bytesDone * 100 / p.bytesTotal) : 100;
            if (percent == shownPercent)
                return true;
            shownPercent = percent;
            char line[160];
            std::snprintf(line, sizeof(line), "%d %%   (%.0f of %.0f MB, part %d)", percent, double(p.bytesDone) / 1e6,
                          double(p.bytesTotal) / 1e6, p.part);
            text.body = line;
            if (percent % 10 == 0)
                plat::Log(plat::LogLevel::Info, "Export: %s\n", line);
            if (!hasWindow)
                return true;
            Show(text);
            return PollSystemState();
        });
        // The log and the list of all files help as well.
        for (const char* name : { "opentit_files.txt", "opentit.log" })
            std::filesystem::copy_file(plat::HostPath(plat::GetUserFolder() + name), plat::HostPath(folder + name),
                                       std::filesystem::copy_options::overwrite_existing, ec);
    }

    if (result.ok) {
        char line[96];
        std::snprintf(line, sizeof(line), "%zu archives, %.0f MB, are in ", result.parts.size(), double(result.bytes) / 1e6);
        text.heading = "The test files are ready";
        text.body = line + folder;
        text.footer = "Send them in, part 01 first. You can close this window.";
    } else {
        text.heading = result.problem.empty() ? "Stopped" : "The test files could not be written";
        text.body.clear();
        text.problem = result.problem;
        text.footer = "You can close this window.";
    }
    plat::Log(result.ok ? plat::LogLevel::Info : plat::LogLevel::Error, "Export: %s. %s%s\n", text.heading.c_str(),
              text.body.c_str(), result.problem.c_str());
    if (!hasWindow || result.problem.empty() == !result.ok)
        return;   // nobody to show it to, or stopped by closing the window
    int width = 0, height = 0, shownWidth = -1, shownHeight = -1;
    while (PollSystemState()) {
        plat::GetWindowPixelSize(&width, &height);
        if (width != shownWidth || height != shownHeight)
            Show(text);
        shownWidth = width;
        shownHeight = height;
        plat::SleepUsec(30000);
    }
}

} // namespace sly
