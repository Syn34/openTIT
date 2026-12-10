// openTIT - read access to the objects of a loaded Havok packfile.
//
// HkLoadResource (HavokPackfile.cpp) keeps the console file image and its
// fix-up tables. The animation objects are converted to native structures
// there; other users (the physics resource manager, sly/physics) read the
// console objects field by field through this small view: an object is a
// place in the image, fields are read at their console offsets (4-byte
// pointers, big-endian) and pointers are followed through the fix-ups.
#pragma once

#include <cstdint>

namespace sly {
namespace anim {

class HkPackfileResource;

// A console object (or any place) inside a loaded packfile.
struct HkObjectView {
    const HkPackfileResource* file = nullptr;
    int section = -1;
    uint32_t offset = 0;

    bool Valid() const { return file && section >= 0; }
    // The view `bytes` further on (array elements, embedded members).
    HkObjectView At(uint32_t bytes) const { return {file, section, offset + bytes}; }

    // Class name from the virtual fix-ups ("" when not an object start).
    const char* ClassName() const;
    uint32_t U32(uint32_t field) const;
    uint16_t U16(uint32_t field) const;
    uint8_t U8(uint32_t field) const;
    int32_t I32(uint32_t field) const { return int32_t(U32(field)); }
    float F32(uint32_t field) const;
    // The object a pointer field leads to (invalid for null pointers).
    HkObjectView Pointer(uint32_t field) const;
    // A char* / hkStringPtr field (null when unset).
    const char* String(uint32_t field) const;
    // An hkArray field: its element storage and its size.
    HkObjectView ArrayData(uint32_t field) const { return Pointer(field); }
    int32_t ArraySize(uint32_t field) const;
};

// hkRootLevelContainer::findObjectByType on a loaded resource: the first
// root variant of the class (invalid when there is none).
HkObjectView HkResourceFindObject(void* resource, const char* className);
// Frees a resource made by HkLoadResource and everything built from it.
void HkDeleteResource(void* resource);

} // namespace anim
} // namespace sly
