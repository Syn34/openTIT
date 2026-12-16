// Dynamic obstacles (see NavObstacles.h).
#include "middleware/navpower/NavObstacles.h"

#include "middleware/navpower/NavRound8.h"

namespace navpower::obstacles {

// @func 0x00686378 ObstacleQueue::QueueCreate
refs::RefPtr ObstacleQueue::QueueCreate(const small::Vec3& position, const Rotation& rotation,
                                        const small::Vec3& extents,
                                        const ObstacleSettings& settings) {
    // Fresh, empty handle block: one reference for the request, one for the caller.
    auto* block = static_cast<refs::RefBlock*>(
        r8::Memory().Allocate(sizeof(refs::RefBlock), r8::g_rangeCategory));
    block->object_0 = nullptr;
    block->refsAndFlags_4 = 2 * refs::RefBlock::kCountUnit;

    auto* request = static_cast<ObstacleRequest*>(pool_0->Take());
    request->position_0 = position;
    request->rotation_C = rotation;
    request->extents_1C = extents;
    request->settings_28 = settings;
    request->handle_48.block = block;

    // Append before the ring head.
    ObstacleRequest* head = sentinel_8;
    request->next_50 = head;
    request->prev_54 = head->prev_54;
    head->prev_54->next_50 = request;
    head->prev_54 = request;

    return refs::RefPtr{block};
}

// @func 0x0068535C ObstacleQueue::Cancel
void ObstacleQueue::Cancel(const refs::RefPtr& handle) {
    ObstacleRequest* const head = sentinel_8;
    for (ObstacleRequest* request = head->next_50; request != head; request = request->next_50) {
        if (request->handle_48.block != handle.block) continue;
        if (request->handle_48.block) refs::DropReference(request->handle_48.block);
        request->handle_48.block = nullptr;
        request->prev_54->next_50 = request->next_50;
        request->next_50->prev_54 = request->prev_54;
        pool_0->Give(request);
        return;
    }
}

}  // namespace navpower::obstacles
