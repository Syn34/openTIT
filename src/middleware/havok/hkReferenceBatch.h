// hkReferencedObject batch reference updates.
#pragma once

namespace hk {

class ReferencedObject;

// Drops one reference from each of `count` objects whose pointers are `stride` bytes
// apart starting at `objects` (an array of pointers, or a pointer member inside an
// array of records). Uncounted (packfile) objects are skipped.
// Adds one reference to each of `count` objects, the pointers `stride` bytes apart.
void addReferences(const ReferencedObject* const* objects, int count, int stride);
void removeReferences(const ReferencedObject* const* objects, int count, int stride);

} // namespace hk
