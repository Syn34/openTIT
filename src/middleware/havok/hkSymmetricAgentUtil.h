// Helpers for hkpSymmetricAgent<T>: run an agent with the bodies swapped and turn its
// results back round.
#pragma once
#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkForwarders.h"

namespace hk {

// Casting A along the path against B is casting B along the reversed path against A:
// `cast(reversedInput, castCollector, startCollector)` runs with flip collectors.
template <class Cast>
void castWithBodiesSwapped(const LinearCastCollisionInput& input, CdPointCollector& collector,
                           CdPointCollector* startCollector, Cast&& cast)
{
    LinearCastCollisionInput reversed = input;
    reversed.m_path = Vector4{} - input.m_path;
    SymmetricAgentFlipCastCollector flippedCast(input.m_path, collector);
    if (startCollector) {
        SymmetricAgentFlipCollector flippedStart(*startCollector);
        cast(static_cast<const LinearCastCollisionInput&>(reversed), static_cast<CdPointCollector&>(flippedCast),
             static_cast<CdPointCollector*>(&flippedStart));
    } else {
        cast(static_cast<const LinearCastCollisionInput&>(reversed), static_cast<CdPointCollector&>(flippedCast),
             static_cast<CdPointCollector*>(nullptr));
    }
}

} // namespace hk
