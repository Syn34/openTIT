// hkReferencedObject batch reference updates.
#pragma once

namespace hk {

class ReferencedObject;

// Drops one reference from each of `count` objects whose pointers are `stride` bytes
// apart starting at `objects` (an array of pointers, or a pointer member inside an
// array of records). Uncounted (packfile) objects are skipped.
void removeReferences(const ReferencedObject* const* objects, int count, int stride);

} // namespace hk
