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

// Also tells whether the folder can be written to.
bool WriteReadMe(const std::string& folder)
{
    std::error_code ec;
    std::filesystem::create_directories(plat::HostPath(folder), ec);
    std::FILE* const file = plat::OpenHostFile(folder + "read me.txt", "wb");
    if (!file)
        return false;
    std::fprintf(file, "Part of the files of Sly Cooper: Thieves in Time, copied from your own game by openTIT to\r\n"
                       "test the program with real files. You can delete this folder at any time.\r\n");
    return std::fclose(file) == 0;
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

int ExportTestFiles(bool hasWindow)
{
    using namespace ape::file;
    SetupScreenText text;
    text.heading = "Collecting test files...";
    text.body = "Choosing the files. This takes a moment.";
    text.footer = "Your game files are only read, never changed. Close the window to stop.";
    if (hasWindow)
        Show(text);

    bool stopped = false;
    const auto goOn = [&] {
        stopped = stopped || (hasWindow && !PollSystemState());
        return !stopped;
    };
    const std::string archiveName = plat::FindHostPath(plat::GetDataRoot(), "Sly4.psarc");
    const std::string folder = plat::ToUtf8(OuterGameFolder(plat::GetDataRoot()) / "test_files") + "/";
    std::string why;
    const std::unique_ptr<PsarcArchive> archive =
        PsarcArchive::Open(plat::File::OpenHost(archiveName, plat::File::Mode::Read), archiveName.c_str(), &why);
    ExportResult result;
    if (!archive) {
        result.problem = "Sly4.psarc cannot be read. " + why;
    } else if (!WriteReadMe(folder)) {
        result.problem = "Nothing can be written to " + folder + ". Is the folder write protected?";
    } else {
        uint64_t shownAt = 0;
        const std::vector<int> files = ChooseTestFiles(*archive, kMaxTotal, kMaxFile, [&](size_t looked) {
            const uint64_t now = plat::GetSystemTimeUsec();
            if (hasWindow && now - shownAt > 500000) {
                shownAt = now;
                text.body = "Choosing the files (" + std::to_string(looked) + " looked at so far).";
                Show(text);
            }
            return goOn();
        });
        plat::Log(plat::LogLevel::Info, "Export: %zu files to %s\n", files.size(), folder.c_str());
        int shownPercent = -1;
        if (!stopped)
            result = ExportEntries(*archive, files, folder, "Sly4", kMaxPart, [&](const ExportProgress& p) {
                const int percent = p.bytesTotal ? int(p.bytesDone * 100 / p.bytesTotal) : 100;
                if (percent != shownPercent) {
                    shownPercent = percent;
                    char line[160];
                    std::snprintf(line, sizeof(line), "%d %%   (%.0f of %.0f MB, part %d)", percent,
                                  double(p.bytesDone) / 1e6, double(p.bytesTotal) / 1e6, p.part);
                    text.body = line;
                    if (percent % 10 == 0)
                        plat::Log(plat::LogLevel::Info, "Export: %s\n", line);
                    if (hasWindow)
                        Show(text);
                }
                return goOn();
            });
        // The log and the list of all files help as well.
        std::error_code ec;
        for (const char* name : { "opentit_files.txt", "opentit.log" })
            std::filesystem::copy_file(plat::HostPath(plat::GetUserFolder() + name), plat::HostPath(folder + name),
                                       std::filesystem::copy_options::overwrite_existing, ec);
    }

    if (stopped) {
        plat::Log(plat::LogLevel::Info, "Export: stopped by closing the window, the unfinished files were removed\n");
        return 2;
    }
    if (result.ok) {
        char line[96];
        std::snprintf(line, sizeof(line), "%zu files with %.0f MB were written to ", result.parts.size(),
                      double(result.bytes) / 1e6);
        text.heading = "Finished: the test files are ready";
        text.body = line + folder;
        text.footer = "Nothing else needs to be done. You can close this window.";
    } else {
        text.heading = "The test files could not be written";
        text.body = "What was written so far has been removed. Your game files are unchanged.";
        text.problem = result.problem;
        text.footer = "You can close this window and try again.";
    }
    plat::Log(result.ok ? plat::LogLevel::Info : plat::LogLevel::Error, "Export: %s. %s %s\n", text.heading.c_str(),
              text.body.c_str(), text.problem.c_str());
    if (hasWindow) {
        int shownWidth = 0, shownHeight = 0;
        uint64_t shownAt = 0;
        while (PollSystemState()) {
            int width = 0, height = 0;
            plat::GetWindowPixelSize(&width, &height);
            const uint64_t now = plat::GetSystemTimeUsec();
            if (width != shownWidth || height != shownHeight || now - shownAt > 1000000) {
                Show(text);
                shownWidth = width;
                shownHeight = height;
                shownAt = now;
            }
            plat::SleepUsec(30000);
        }
    }
    return result.ok ? 0 : 1;
}

} // namespace sly
