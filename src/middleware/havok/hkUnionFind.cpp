#include "middleware/havok/hkUnionFind.h"

#include <algorithm>
#include <utility>

namespace hk {

UnionFind::UnionFind(std::vector<int>& parents, int numNodes) : m_parents(parents), m_numNodes(numNodes)
{
    if (static_cast<int>(m_parents.size()) < numNodes)
        m_parents.resize(numNodes);
    std::fill(m_parents.begin(), m_parents.begin() + numNodes, -1);
}

int UnionFind::find(int node)
{
    int root = node;
    while (m_parents[root] >= 0)
        root = m_parents[root];
    while (m_parents[node] >= 0) {
        const int next = m_parents[node];
        m_parents[node] = root;
        node = next;
    }
    return root;
}

void UnionFind::addEdge(int a, int b)
{
    int ra = find(a);
    int rb = find(b);
    if (ra == rb)
        return;
    if (rb < ra)
        std::swap(ra, rb);
    m_parents[ra] += m_parents[rb];
    m_parents[rb] = ra;
}

// @func 0x00A7ADB0 hkUnionFind::assignGroups
// The console returns an hkResult for the size array's growth; a vector cannot fail here.
void UnionFind::assignGroups(std::vector<int>& sizeOfGroups)
{
    // Point every node straight at its root.
    for (int i = 0; i < m_numNodes; ++i) {
        if (m_parents[i] >= 0)
            m_parents[i] = find(i);
    }
    // Roots come before their members, so a member's root already holds its group id.
    int nextGroup = 0;
    for (int i = 0; i < m_numNodes; ++i) {
        const int parent = m_parents[i];
        if (parent >= 0) {
            m_parents[i] = m_parents[parent];
        } else {
            sizeOfGroups.push_back(-parent);
            m_parents[i] = nextGroup++;
        }
    }
}

// @func 0x00A7AB40 hkUnionFind::reindex
void UnionFind::reindex(const std::vector<int>& oldToNew, int numNewGroups, std::vector<int>& sizeOfGroups)
{
    for (int i = 0; i < m_numNodes; ++i)
        m_parents[i] = oldToNew[m_parents[i]];

    std::vector<int> newSizes(numNewGroups, 0);
    for (std::size_t group = 0; group < sizeOfGroups.size(); ++group)
        newSizes[oldToNew[group]] += sizeOfGroups[group];
    sizeOfGroups = std::move(newSizes);
}

// @func 0x00A7A7E8 hkUnionFind::moveBiggestGroupToIndexZero
int UnionFind::moveBiggestGroupToIndexZero(std::vector<int>& sizeOfGroups)
{
    if (sizeOfGroups.size() < 2)
        return 0;
    int biggest = 0;
    for (std::size_t group = 1; group < sizeOfGroups.size(); ++group) {
        if (sizeOfGroups[group] > sizeOfGroups[biggest])
            biggest = static_cast<int>(group);
    }
    if (biggest == 0)
        return 0;
    std::swap(sizeOfGroups[0], sizeOfGroups[biggest]);
    for (int i = 0; i < m_numNodes; ++i) {
        if (m_parents[i] == 0)
            m_parents[i] = biggest;
        else if (m_parents[i] == biggest)
            m_parents[i] = 0;
    }
    return biggest;
}

} // namespace hk
