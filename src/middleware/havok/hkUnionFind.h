// hkUnionFind: disjoint sets over the nodes 0..n-1 stored in a caller-owned int array.
// A root holds -(size of its set); any other node holds its parent's index. Roots are always
// the smallest index of their set. (NavPower links the same code: navpower::DisjointSets.)
#pragma once

#include <vector>

namespace hk {

class UnionFind {
public:
    // Every node starts as its own set (the array is filled with -1).
    UnionFind(std::vector<int>& parents, int numNodes);

    int find(int node);
    void addEdge(int a, int b);

    // Gives each set a group id in order of its smallest node (parents[i] becomes the group
    // of node i) and appends each group's size to sizeOfGroups.
    void assignGroups(std::vector<int>& sizeOfGroups);
    // Renumbers the groups through oldToNew and folds sizeOfGroups to numNewGroups entries.
    void reindex(const std::vector<int>& oldToNew, int numNewGroups, std::vector<int>& sizeOfGroups);
    // Swaps the largest group with group 0 (in both the nodes and sizeOfGroups); returns the
    // largest group's previous id.
    int moveBiggestGroupToIndexZero(std::vector<int>& sizeOfGroups);

private:
    std::vector<int>& m_parents;
    int m_numNodes;
};

} // namespace hk
