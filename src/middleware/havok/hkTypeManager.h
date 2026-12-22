// hkTypeManager: the type descriptions of the data world (hkDataWorld). A type is a
// chain from the outermost kind (pointer, array, tuple) down to a terminal (byte, real,
// int, string, class). Class types are found by name.
#pragma once
#include <cstdint>
#include <deque>
#include <unordered_map>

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

    // Creates the built-in types (void, int, real, string, byte and the nameless class).
    TypeManager();
    // Frees the class names the map owns.
    ~TypeManager();
    TypeManager(const TypeManager&) = delete;
    TypeManager& operator=(const TypeManager&) = delete;

    // The types used by binary tagfiles (hkLegacyType): a basic kind plus array / tuple flags.
    enum LegacyType : int {
        LEGACY_VOID = 0, LEGACY_BYTE, LEGACY_INT, LEGACY_REAL, LEGACY_VEC4, LEGACY_VEC8, LEGACY_VEC12,
        LEGACY_VEC16, LEGACY_OBJECT, LEGACY_STRUCT, LEGACY_CSTRING,
        LEGACY_BASIC_MASK = 0xF, LEGACY_ARRAY = 0x10, LEGACY_TUPLE = 0x20,
    };

    // Every distinct type exists once: the functions below return the existing one or add it.
    // A kind without a parent: Void, Byte, Real, Int or CString.
    const Type* getSubType(SubType kind) const { return m_builtin[kind]; }
    const Type* makeArray(const Type* element);
    const Type* makePointer(const Type* target);
    const Type* makeTuple(const Type* element, int size);
    // The class type `name`, registered on first use.
    const Type* addClass(const char* name);
    // The type a binary tagfile member describes; `className` for objects and structs (null:
    // the nameless class), `tupleSize` with LEGACY_TUPLE.
    const Type* getType(int legacyType, const char* className, int tupleSize);
    // This manager's equal of a type that may belong to another one.
    const Type* copyType(const Type* type);
    // Drops a type and every type built on it; they stay readable as Invalid.
    void removeType(const Type* type);

    // The class type registered under `name`, or null.
    Type* getClass(const char* name) const;
    // Registers the class type `oldName` under `newName` instead (the map owns its key
    // strings). Nothing happens when `oldName` is unknown or `newName` is taken.
    void renameClass(const char* oldName, const char* newName);

private:
    static std::uint32_t hashType(const Type* type);
    const Type* intern(const Type& type);
    Type* newType(const Type& type);
    const char* registerClassName(const char* name, Type* type);

    Type* m_builtin[CString + 1] = {};                          // +0x0C
    Type* m_namelessClass = nullptr;                            // +0x08
    CachedStringMap m_classMap;                                 // +0x34
    std::unordered_multimap<std::uint32_t, Type*> m_typeHash;   // +0x44
    std::deque<Type> m_types;                                   // +0x50 (a free list on the console)
};

} // namespace hk
