// NavPower resource manager: binary images handed to AddResource are validated (alignment,
// header version, checksum, single use) and their blocks dispatched to the loaders
// registered per resource type.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavArray.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavReplay.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavSpaces.h"

namespace navpower {

// A loaded resource: the image it came from (vtable 0x00F2C3A0, 0xC bytes).
struct LoadedResource : refs::DetachingHolderF2C3A0 {
    const uint32_t* image_8 = nullptr;
};

// Resource manager (NavPower system +0x54).
struct ResourceManager {
    r22::ResourceHandlerTable handlers_0;
    uint32_t pad_8[2];
    spatial::PodArray<LoadedResource*> resources_10;  // every image added so far

    // Validates `image` and hands each of its top-level blocks, with `owner` and `user`, to
    // the loader of the block's type. Returns the new resource record, or null when the
    // image was rejected (reported).
    LoadedResource* AddResource(void* owner, uint32_t* image, void* user);
};

// Public API (locked, logged for replay): adds the resource image to `space`, placed at
// `offset`. Returns the resource record, null when the space is gone or the image was
// rejected.
LoadedResource* AddResource(const spaces::SharedRef& space, uint32_t* image, const replay::ResourceOffset* offset);
// AddResource on the default space (reported when the default space was disabled).
LoadedResource* AddResourceInDefaultSpace(uint32_t* image, const replay::ResourceOffset* offset);

}  // namespace navpower
