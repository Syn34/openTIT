// openTIT - AVLMulti<KeyType, ItemType>: the AVL tree of ApeAVL.h with
// duplicate keys allowed.
//
// Items added under a key that is already present are chained to that key's
// tree node (+0x14 on the console): the node keeps the newest item and the
// item it held moves into a new link appended at the end of the chain.
// Removal takes a key and the item to remove. Nodes come from the bucket
// allocator (0x18 bytes on the console) rather than a free list.
//
// NOTE: the template's original name is unknown. The one instantiation in
// the executable (float keys, pointer items) is used by the alter ego
// entity's screen events (0x0017A3F0); its Add is inlined there.
#pragma once

#include "ape/memory/ApeBucketAlloc.h"

#include <cstdint>

namespace ape {

template <class KeyType, class ItemType>
class AVLMulti {
public:
    struct Node {
        int16_t balance;   // height(right) - height(left)
        int16_t height;    // 1 for a leaf
        KeyType key;
        ItemType item;     // newest item of the key
        Node* left;
        Node* right;
        Node* next;        // older items of the same key
    };

    explicit AVLMulti(bool autoBalance = true) : m_balance(autoBalance) {}
    ~AVLMulti() { Clear(); }
    AVLMulti(const AVLMulti&) = delete;
    AVLMulti& operator=(const AVLMulti&) = delete;

    void Add(KeyType key, ItemType item);
    bool Contains(KeyType key) const { return Search(key, m_root); }
    // Whether the subtree rooted at 'node' holds 'key'. NOTE: the console
    // function also takes an item reference that it never writes.
    bool Search(KeyType key, const Node* node) const;
    // The tree node of 'key' (walk node->next for the older items), or null.
    Node* Find(KeyType key) const;
    // Removes one 'item' stored under 'key'; true when the tree shrank.
    bool Remove(KeyType key, ItemType item);
    void Clear();

    uint32_t Count() const { return m_count; }
    Node* Root() const { return m_root; }

private:
    static Node* NewNode(KeyType key, ItemType item);
    static void FreeNode(Node* node) { BucketFree(node, sizeof(Node)); }
    void Insert(KeyType key, ItemType item, Node*& slot);
    void RemoveFrom(Node*& slot, KeyType key, ItemType item, bool& removed);
    void ReplaceWithPredecessor(Node*& target, Node*& slot, bool& removed);
    void RotateRight(Node*& slot);
    void RotateLeft(Node*& slot);
    void Rebalance(Node*& slot);
    static void UpdateHeight(Node* node);
    static void FreeSubtree(Node* node);

    Node* m_root = nullptr;   // +0x00
    uint32_t m_count = 0;     // +0x04
    bool m_balance;           // +0x08
};

// ---------------------------------------------------------------------------

template <class K, class I>
typename AVLMulti<K, I>::Node* AVLMulti<K, I>::NewNode(K key, I item)
{
    Node* node = static_cast<Node*>(BucketAlloc(sizeof(Node)));
    if (node) {
        node->balance = 0;
        node->height = 1;
        node->key = key;
        node->item = item;
        node->left = nullptr;
        node->right = nullptr;
        node->next = nullptr;
    }
    return node;
}

template <class K, class I>
void AVLMulti<K, I>::UpdateHeight(Node* node)
{
    if (!node)
        return;
    const int16_t hl = node->left ? node->left->height : 0;
    const int16_t hr = node->right ? node->right->height : 0;
    node->height = (int16_t)((hl > hr ? hl : hr) + 1);
    node->balance = (int16_t)(hr - hl);
}

template <class K, class I>
void AVLMulti<K, I>::Rebalance(Node*& slot)
{
    UpdateHeight(slot);
    Node* node = slot;
    if (!node)
        return;
    if (node->balance > 1 && node->right) {
        if (node->right->balance < 0)
            RotateRight(node->right);   // right-left case
        RotateLeft(slot);
    }
    node = slot;
    if (node && node->balance < -1 && node->left) {
        if (node->left->balance > 0)
            RotateLeft(node->left);     // left-right case
        RotateRight(slot);
    }
}

template <class K, class I>
void AVLMulti<K, I>::RotateRight(Node*& slot)
{
    Node* top = slot;
    Node* pivot = top->left;
    slot = pivot;
    if (!pivot)
        return;
    top->left = pivot->right;
    pivot->right = top;
    UpdateHeight(pivot->left);
    UpdateHeight(pivot->right);
    UpdateHeight(pivot);
}

template <class K, class I>
void AVLMulti<K, I>::RotateLeft(Node*& slot)
{
    Node* top = slot;
    Node* pivot = top->right;
    slot = pivot;
    if (!pivot)
        return;
    top->right = pivot->left;
    pivot->left = top;
    UpdateHeight(pivot->left);
    UpdateHeight(pivot->right);
    UpdateHeight(pivot);
}

template <class K, class I>
void AVLMulti<K, I>::Insert(K key, I item, Node*& slot)
{
    Node* node = slot;
    if (key < node->key) {
        if (!node->left)
            node->left = NewNode(key, item);
        else
            Insert(key, item, node->left);
    } else if (key > node->key) {
        if (!node->right)
            node->right = NewNode(key, item);
        else
            Insert(key, item, node->right);
    } else if (Node* link = NewNode(key, node->item)) {
        // Same key: the node takes the new item, its previous item goes to
        // the end of the chain.
        Node* last = node;
        while (last->next)
            last = last->next;
        last->next = link;
        node->item = item;
    }
    if (m_balance)
        Rebalance(slot);
}

template <class K, class I>
void AVLMulti<K, I>::Add(K key, I item)
{
    ++m_count;
    if (!m_root)
        m_root = NewNode(key, item);
    else
        Insert(key, item, m_root);
}

template <class K, class I>
bool AVLMulti<K, I>::Search(K key, const Node* node) const
{
    while (node) {
        if (node->key == key)
            return true;
        node = (key < node->key) ? node->left : node->right;
    }
    return false;
}

template <class K, class I>
typename AVLMulti<K, I>::Node* AVLMulti<K, I>::Find(K key) const
{
    Node* node = m_root;
    while (node) {
        if (node->key == key)
            return node;
        node = (key < node->key) ? node->left : node->right;
    }
    return nullptr;
}

// Unlinks the right-most node below 'slot' and moves its key and item into
// 'target'. NOTE: like the console, the predecessor's chain of older items
// is not carried over.
template <class K, class I>
void AVLMulti<K, I>::ReplaceWithPredecessor(Node*& target, Node*& slot, bool& removed)
{
    Node* node = slot;
    if (!node->right) {
        target->key = node->key;
        target->item = node->item;
        slot = node->left;
        FreeNode(node);
        removed = true;
        return;
    }
    ReplaceWithPredecessor(target, node->right, removed);
    if (removed && m_balance)
        Rebalance(slot);
}

template <class K, class I>
void AVLMulti<K, I>::RemoveFrom(Node*& slot, K key, I item, bool& removed)
{
    Node* node = slot;
    if (!node) {
        removed = false;
        return;
    }
    if (key < node->key) {
        RemoveFrom(node->left, key, item, removed);
        if (removed && m_balance)
            Rebalance(slot);
        return;
    }
    if (key > node->key) {
        RemoveFrom(node->right, key, item, removed);
        if (removed && m_balance)
            Rebalance(slot);
        return;
    }

    // Find the item among the key's items (a null item stands for the
    // newest one). Removing a chained item leaves the tree as it is
    // ('removed' is not touched).
    Node* previous = nullptr;
    Node* link = node;
    while (link && item && link->item != item) {
        previous = link;
        link = link->next;
    }
    if (!link)
        return;
    if (previous) {
        previous->next = link->next;
        FreeNode(link);
        return;
    }
    if (Node* older = node->next) {
        // The node's own item goes: the next older one takes its place.
        node->next = older->next;
        node->item = older->item;
        FreeNode(older);
        return;
    }

    // Last item of the key: remove the tree node.
    if (!node->right) {
        removed = true;
        slot = node->left;
        FreeNode(node);
        Rebalance(slot);
    } else if (!node->left) {
        removed = true;
        slot = node->right;
        FreeNode(node);
        Rebalance(slot);
    } else {
        ReplaceWithPredecessor(slot, node->left, removed);
        if (removed && m_balance) {
            Rebalance(slot->left);
            Rebalance(slot);
        }
    }
}

template <class K, class I>
bool AVLMulti<K, I>::Remove(K key, I item)
{
    bool removed = false;
    RemoveFrom(m_root, key, item, removed);
    if (removed && m_count)
        --m_count;
    return removed;
}

template <class K, class I>
void AVLMulti<K, I>::FreeSubtree(Node* node)
{
    if (!node)
        return;
    FreeSubtree(node->left);
    FreeSubtree(node->right);
    for (Node* link = node->next; link;) {
        Node* next = link->next;
        FreeNode(link);
        link = next;
    }
    FreeNode(node);
}

template <class K, class I>
void AVLMulti<K, I>::Clear()
{
    FreeSubtree(m_root);
    m_root = nullptr;
    m_count = 0;
}

} // namespace ape
