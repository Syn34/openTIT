// openTIT - Render node table shared by the world objects and the renderer.
#include "ape/world/ApeRenderNode.h"
#include "ape/world/ApeProcAnim.h"

#include "ape/world/ApeObj.h"

#include <cstring>
#include <initializer_list>

namespace ape::world {

ApeRenderNodeTable* g_renderNodeTable = nullptr;

ApeRenderNode* GetRenderNodeOf(const ApeObj& obj)
{
    if (obj.GetRenderNodeIndex() == kNoRenderNode || !g_renderNodeTable)
        return nullptr;
    return &g_renderNodeTable->nodes[obj.GetRenderNodeIndex()];
}

// @func 0x0057BE98 GetRenderNodeBounds
ApeRenderNodeBounds* GetRenderNodeBounds(const ApeRenderNode* node)
{
    ApeRenderNodeTable& table = *g_renderNodeTable;
    return &table.bounds[node - table.nodes];
}

void ReleaseRenderNode(uint16_t index)
{
    ApeRenderNodeTable& table = *g_renderNodeTable;
    ApeRenderNode& node = table.nodes[index];
    node.owner->SetRenderNodeIndex(kNoRenderNode);

    if (node.field_80) {
        node.field_80 = nullptr;
        if (node.field_84 && table.freeBlock)
            table.freeBlock(node.field_84);
    }
    node.field_84 = nullptr;
    if (node.field_88 && table.freeBlock)
        table.freeBlock(node.field_88);

    const uint16_t last = uint16_t(table.count - 1);
    if (index == last) {
        std::memset(&node, 0, sizeof(node));
        std::memset(&table.bounds[index], 0, sizeof(table.bounds[index]));
    } else {
        const size_t moved = size_t(last - index);
        std::memmove(&table.nodes[index], &table.nodes[index + 1], moved * sizeof(ApeRenderNode));
        std::memmove(&table.bounds[index], &table.bounds[index + 1], moved * sizeof(ApeRenderNodeBounds));
        for (uint16_t i = index; i < last; ++i)
            table.nodes[i].owner->SetRenderNodeIndex(i);
    }
    --table.count;
}

// @func 0x0057CDB8 ClearRenderNodeRefs
void ClearRenderNodeRefs(ApeRenderNode* node)
{
    // The channel times (the first three words) start over.
    for (ApeProcAnimChannels* channels : { node->field_80, node->field_84 }) {
        if (channels)
            channels->time[0] = channels->time[1] = channels->time[2] = 0.0f;
    }
    // The spline part starts over from the beginning of its path.
    if (node->field_88)
        node->field_88->param = 0.0f;
}

} // namespace ape::world
