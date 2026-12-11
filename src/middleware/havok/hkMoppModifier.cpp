// hkpRemoveTerminalsMoppModifier callbacks; see hkMoppModifier.h.
#include "middleware/havok/hkMoppModifier.h"

namespace hk {

// @func 0x008987F4 hkpRemoveTerminalsMoppModifier::shouldTerminalBeRemoved
bool RemoveTerminalsMoppModifier::shouldTerminalBeRemoved(ShapeKey key) const
{
    const Array<ShapeKey>& keys = *m_tempShapesToRemove;
    for (int i = 0; i < keys.size(); ++i) {
        if (keys[i] == key)
            return true;
    }
    return false;
}

// @func 0x00898890 hkpRemoveTerminalsMoppModifier::addTerminalRemoveInfo
void RemoveTerminalsMoppModifier::addTerminalRemoveInfo(ShapeKey key) { m_removeInfo.pushBack(key << 8); }

// @func 0x008987EC hkpRemoveTerminalsMoppModifier::shouldTerminalBeRemoved (thunk via hkpMoppModifier)
bool RemoveTerminalsMoppModifier::shouldTerminalBeRemovedFromBase(const MoppModifier* base, ShapeKey key)
{
    return static_cast<const RemoveTerminalsMoppModifier*>(base)->shouldTerminalBeRemoved(key);
}

// @func 0x00898888 hkpRemoveTerminalsMoppModifier::addTerminalRemoveInfo (thunk via hkpMoppModifier)
void RemoveTerminalsMoppModifier::addTerminalRemoveInfoFromBase(MoppModifier* base, ShapeKey key)
{
    static_cast<RemoveTerminalsMoppModifier*>(base)->addTerminalRemoveInfo(key);
}

} // namespace hk
