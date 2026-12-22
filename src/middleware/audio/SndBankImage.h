// Sound bank files (.bnk) are big-endian images the library uses in place. This turns such
// an image into host byte order, once, before the library registers it.
#pragma once

#include <cstddef>

namespace snd {

// Bytes of the whole file image, from its directory of chunks; 0 when it is no bank file.
// Works on images in either byte order.
size_t BankImageSize(const void* file);

// Converts the headers, tables, grains and records of a bank image; sample data stays as it
// is (the mixer reads the console's formats). True when the image is ready for the library,
// false when it is damaged or not a bank. Images already in host order are left alone.
bool PrepareBankImage(void* file);

}  // namespace snd
