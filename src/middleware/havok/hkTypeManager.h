// hkTypeManager: the type descriptions of the data world (hkDataWorld). A type is a
// chain from the outermost kind (pointer, array, tuple) down to a terminal (byte, real,
// int, string, class). Class types are found by name.
#pragma once
#include <cstdint>

#include "middleware/havok/hkCachedHashMap.h"

namespace hk {

class TypeManager {
public:
    enum SubType : int {
        Invalid = 0, Void, Byte, Real, Int, CString, Class, Pointer, Array, Tuple,
    };

    struct Type {
        SubType subType = Invalid;   // +0x00
        Type* parent = nullptr;      // +0x04: the type this one wraps
        union {
            int size;                // tuples: element count
            const char* name;        // classes: class name
        } extra{};                   // +0x08

        // The tuple size, or -1 for other kinds.
        // @func 0x008455B0 hkTypeManager::Type::getTupleSize
        int getTupleSize() const { return subType == Tuple ? extra.size : -1; }
        // The class name, or null for other kinds.
        // @func 0x008455CC hkTypeManager::Type::getTypeName
        const char* getTypeName() const { return subType == Class ? extra.name : nullptr; }
        // The innermost type of the chain.
        const Type* findTerminal() const;
        // Same kinds all along both chains, same class names and tuple sizes.
        static bool isEqual(const Type* a, const Type* b);
    };

    // Frees the class names the map owns. NOTE: the console also frees its type free
    // list (+0x50) and the type hash (+0x44), which the port does not model.
    ~TypeManager();

    // The class type registered under `name`, or null.
    Type* getClass(const char* name) const;
    // Registers the class type `oldName` under `newName` instead (the map owns its key
    // strings). Nothing happens when `oldName` is unknown or `newName` is taken.
    void renameClass(const char* oldName, const char* newName);

private:
    std::uint8_t m_pad[0x34];
    CachedStringMap m_classMap;      // +0x34
};

} // namespace hk
