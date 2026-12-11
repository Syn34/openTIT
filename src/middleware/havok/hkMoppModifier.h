// hkpRemoveTerminalsMoppModifier: walks a MOPP code tree and cuts out the terminals of
// a given set of shape keys. These are its hkpMoppModifier callbacks; the tree walk
// itself is done by the MOPP code.
#pragma once
#include <cstdint>

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkShapeContainer.h"

namespace hk {

// hkpMoppModifier: interface base, no state.
struct MoppModifier { virtual ~MoppModifier() = default; };

class RemoveTerminalsMoppModifier : public ReferencedObject, public MoppModifier {
public:
    // Is `key` one of the keys being removed?
    bool shouldTerminalBeRemoved(ShapeKey key) const;
    // Records a terminal found by the walk (stored shifted into the high 24 bits).
    void addTerminalRemoveInfo(ShapeKey key);
    static bool shouldTerminalBeRemovedFromBase(const MoppModifier* base, ShapeKey key);
    static void addTerminalRemoveInfoFromBase(MoppModifier* base, ShapeKey key);

private:
    Array<std::uint32_t> m_removeInfo;                       // +0x0C
    const Array<ShapeKey>* m_tempShapesToRemove = nullptr;   // +0x18, set for one walk
};

} // namespace hk
