#pragma once

#include "../namespace.h"
#include "../singleton.h"
#include "../dynarray.h"
#include "../str.h"
#include <typeinfo>

COID_NAMESPACE_BEGIN

////////////////////////////////////////////////////////////////////////////////
///Struct types streamed as Luau native vectors instead of tables
///
/// A registered struct is written by fmtstream_lua_capi (Luau bindings) as a
/// vector built from its members named x, y, z (and w with LUA_VECTOR_SIZE 4),
/// other members are an error. Reading accepts a vector or a table with the
/// member fields. LuaJIT bindings ignore the registry.
///
/// Doesn't depend on Lua, so libraries can register their types from static
/// initializers in headers (glm float3 in ot/glm/glm_meta.h) regardless of the
/// include order or the scripting backend.
/// @note vector components are float, register only types that fit
class luau_vector_registry
{
public:
    static luau_vector_registry& get() {
        return PROCWIDE_SINGLETON(luau_vector_registry);
    }

    ///Register a struct type
    /// @param type_name metastream's type name of the struct: typeid(T).name()
    void register_vector(const token& type_name) {
        if (!is_vector(type_name))
            *_names.add() = type_name;
    }

    template <class T>
    void register_vector() {
        register_vector(token(typeid(T).name()));
    }

    bool is_vector(const token& type_name) const {
        for (const charstr& n : _names)
            if (n == type_name)
                return true;
        return false;
    }

private:
    dynarray<charstr> _names;
};

COID_NAMESPACE_END
