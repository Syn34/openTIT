// openTIT - A disc image (.iso) read as if it were a folder (PC only).
//
// Once mounted, everything in the image has a path below the image's own: with
// "D:/Games/Sly 4.iso" that is "D:/Games/Sly 4.iso/PS3_GAME/USRDIR/Sly4.psarc". The functions of
// Platform.h that take host paths read those like any other file. The image is only read.
#pragma once

#include "platform/Platform.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace plat {

// Reads the image's table of contents. False when the file is not the image of a data disc.
bool MountDiscImage(const std::string& imagePath);
// True when a path lies in a mounted image, whether there is such a file or not.
bool IsInDiscImage(const std::string& path);
// What is at a path (upper and lower case do not matter); false when there is nothing.
bool FindInDiscImage(const std::string& path, HostEntry& entry);
std::vector<HostEntry> ListDiscFolder(const std::string& path);
std::unique_ptr<File> OpenDiscFile(const std::string& path);

} // namespace plat
