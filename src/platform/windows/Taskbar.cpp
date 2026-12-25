// openTIT - The program in the task bar of Windows, see Taskbar.h.
#if defined(_WIN32)

#include "platform/windows/Taskbar.h"

#include "platform/Platform.h"
#include "platform/UserFiles.h"
#include "platform/Window.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <initguid.h>
#include <propkey.h>
#include <propsys.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace plat::windows {

namespace {

constexpr wchar_t kIdentity[] = L"openTIT.Sly4";
constexpr char kIconFile[] = "sly4.ico";

void Put(std::vector<uint8_t>& out, uint32_t value, int bytes)
{
    for (int i = 0; i < bytes; ++i)
        out.push_back(uint8_t(value >> (8 * i)));
}

// The picture in another size: every pixel is the average of the part it covers.
std::vector<uint8_t> Resize(const uint8_t* rgba, int width, int height, int size)
{
    std::vector<uint8_t> out(size_t(size) * size * 4);
    for (int y = 0; y < size; ++y) {
        const int top = y * height / size, bottom = std::max(top + 1, (y + 1) * height / size);
        for (int x = 0; x < size; ++x) {
            const int left = x * width / size, right = std::max(left + 1, (x + 1) * width / size);
            uint32_t color[3] = {}, opacity = 0;
            for (int v = top; v < bottom; ++v) {
                for (int u = left; u < right; ++u) {
                    const uint8_t* pixel = rgba + (size_t(v) * width + u) * 4;
                    for (int i = 0; i < 3; ++i)
                        color[i] += uint32_t(pixel[i]) * pixel[3];
                    opacity += pixel[3];
                }
            }
            uint8_t* to = &out[(size_t(y) * size + x) * 4];
            for (int i = 0; i < 3; ++i)
                to[i] = opacity ? uint8_t(color[i] / opacity) : 0;
            to[3] = uint8_t(opacity / uint32_t((bottom - top) * (right - left)));
        }
    }
    return out;
}

// An icon file with the picture in the sizes the task bar and the desktop use.
std::vector<uint8_t> IconFile(const uint8_t* rgba, int width, int height)
{
    constexpr int kSizes[] = {16, 24, 32, 48, 64, 128};
    constexpr uint32_t kCount = uint32_t(std::size(kSizes));
    std::vector<uint8_t> file, images;
    Put(file, 0, 2);
    Put(file, 1, 2);   // an icon
    Put(file, kCount, 2);
    for (const int size : kSizes) {
        const uint32_t start = uint32_t(images.size());
        Put(images, 40, 4);
        Put(images, uint32_t(size), 4);
        Put(images, uint32_t(size) * 2, 4);   // the picture and its mask
        Put(images, 1, 2);
        Put(images, 32, 2);
        for (int i = 0; i < 6; ++i)
            Put(images, 0, 4);
        const std::vector<uint8_t> pixels = Resize(rgba, width, height, size);
        for (int y = size - 1; y >= 0; --y) {
            for (int x = 0; x < size; ++x) {
                const uint8_t* pixel = &pixels[(size_t(y) * size + x) * 4];
                images.insert(images.end(), {pixel[2], pixel[1], pixel[0], pixel[3]});
            }
        }
        images.insert(images.end(), size_t((size + 31) / 32) * 4 * size, 0);   // the mask: the opacity decides
        Put(file, uint32_t(size), 1);
        Put(file, uint32_t(size), 1);
        Put(file, 0, 2);
        Put(file, 1, 2);
        Put(file, 32, 2);
        Put(file, uint32_t(images.size()) - start, 4);
        Put(file, 6 + kCount * 16 + start, 4);
    }
    file.insert(file.end(), images.begin(), images.end());
    return file;
}

void SetText(IPropertyStore* store, const PROPERTYKEY& key, const std::wstring& text)
{
    PROPVARIANT value{};
    value.vt = VT_LPWSTR;
    value.pwszVal = const_cast<wchar_t*>(text.c_str());   // copied by the store
    store->SetValue(key, value);
}

} // namespace

void NameForTaskbar()
{
    SetCurrentProcessExplicitAppUserModelID(kIdentity);
}

void SetTaskbarIcon(void* window, const uint8_t* rgba, int width, int height)
{
    const std::string path = GetUserFolder() + kIconFile;
    const std::vector<uint8_t> file = IconFile(rgba, width, height);
    std::FILE* out = OpenHostFile(path, "wb");
    const bool written = out && std::fwrite(file.data(), 1, file.size(), out) == file.size();
    if (out)
        std::fclose(out);
    if (!written) {
        Log(LogLevel::Warning, "Cannot write %s: the task bar shows its own picture\n", path.c_str());
        return;
    }
    IPropertyStore* store = nullptr;
    if (FAILED(SHGetPropertyStoreForWindow(static_cast<HWND>(window), IID_PPV_ARGS(&store))) || !store)
        return;
    wchar_t program[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, program, MAX_PATH);
    std::wstring icon = HostPath(path).wstring();
    std::replace(icon.begin(), icon.end(), L'/', L'\\');
    // What a pinned button starts and shows. The identity comes last: it makes Windows read the others.
    SetText(store, PKEY_AppUserModel_RelaunchCommand, L"\"" + std::wstring(program) + L"\"");
    SetText(store, PKEY_AppUserModel_RelaunchDisplayNameResource, HostPath(kGameWindowTitle).wstring());
    SetText(store, PKEY_AppUserModel_RelaunchIconResource, icon + L",0");
    SetText(store, PKEY_AppUserModel_ID, kIdentity);
    store->Commit();
    store->Release();
}

} // namespace plat::windows

#endif
