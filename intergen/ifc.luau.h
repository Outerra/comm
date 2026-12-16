/* ***** BEGIN LICENSE BLOCK *****
 * Version: MPL 1.1/GPL 2.0/LGPL 2.1
 *
 * The contents of this file are subject to the Mozilla Public License Version
 * 1.1 (the "License"); you may not use this file except in compliance with
 * the License. You may obtain a copy of the License at
 * http://www.mozilla.org/MPL/
 *
 * Software distributed under the License is distributed on an "AS IS" basis,
 * WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License
 * for the specific language governing rights and limitations under the
 * License.
 *
 * The Original Code is COID/comm module.
 *
 * The Initial Developer of the Original Code is
 * Outerra.
 * Portions created by the Initial Developer are Copyright (C) 2013-2026
 * the Initial Developer. All Rights Reserved.
 *
 * Contributor(s):
 * Brano Kemen
 *
 * Alternatively, the contents of this file may be used under the terms of
 * either the GNU General Public License Version 2 or later (the "GPL"), or
 * the GNU Lesser General Public License Version 2.1 or later (the "LGPL"),
 * in which case the provisions of the GPL or the LGPL are applicable instead
 * of those above. If you wish to allow use of your version of this file only
 * under the terms of either the GPL or the LGPL, and not to allow others to
 * use your version of this file under the terms of the MPL, indicate your
 * decision by deleting the provisions above and replace them with the notice
 * and other provisions required by the GPL or the LGPL. If you do not delete
 * the provisions above, a recipient may use your version of this file under
 * the terms of any one of the MPL, the GPL or the LGPL.
 *
 * ***** END LICENSE BLOCK ***** */

#ifndef __INTERGEN_IFC_LUAU_H__
#define __INTERGEN_IFC_LUAU_H__

///Luau runtime of intergen script bindings, counterpart of ifc.lua.h (LuaJIT).
///Code generated with intergen -luau includes this header. Both runtimes define
/// the same ::lua namespace API, so only one of them can be used in a binary.

#ifdef __INTERGEN_IFC_LUA_H__
#error "ifc.lua.h (LuaJIT) and ifc.luau.h (Luau) can't be used together"
#endif

#define COMM_INTERGEN_LUAU 1

#include "ifc.h"
#include "../token.h"
#include "../dir.h"
#include "../log.h"
#include "../ref_i.h"
#include "../dynarray.h"
#include "../metastream/metastream.h"
#include "../binstream/filestream.h"
#include "../binstream/binstreambuf.h"

#include "../singleton.h"

#include <luau/lua.h>
#include <luau/lualib.h>
#include <luau/luacode.h>
#ifndef INTERGEN_LUAU_NO_CODEGEN
#include <luau/luacodegen.h>
#endif

#include <cstdlib>

////////////////////////////////////////////////////////////////////////////////
// coid::token helpers, the LuaJIT fork provides these in luaext.h

#define lua_totoken(L,i)    lua_toltoken(L, (i), NULL)
#define lua_pushbot(L)      (lua_pushvalue(L, 1), lua_remove(L, 1))
#define lua_isinteger(L,i)  lua_isnumber(L,i)

///Push a string, an empty token pushes nil
inline void lua_pushtoken(lua_State* L, const coid::token& t) {
    if (t.is_empty())
        lua_pushnil(L);
    else
        lua_pushlstring(L, t.ptr(), t.len());
}

///Get a string (numbers are converted in place), empty token for other types
inline coid::token lua_toltoken(lua_State* L, int idx, size_t* len) {
    size_t l = 0;
    const char* s = lua_tolstring(L, idx, &l);
    if (len)
        *len = s ? l : 0;
    return s ? coid::token(s, l) : coid::token();
}

namespace lua {
///Convert a relative stack index to an absolute one, pseudo indices are kept
inline int abs_index(lua_State* L, int idx) {
    return (idx < 0 && idx > LUA_REGISTRYINDEX) ? lua_gettop(L) + idx + 1 : idx;
}
} //namespace lua

inline void lua_getfield(lua_State* L, int idx, const coid::token& k) {
    idx = ::lua::abs_index(L, idx);
    lua_pushlstring(L, k.ptr(), k.len());
    lua_gettable(L, idx);
}

inline void lua_setfield(lua_State* L, int idx, const coid::token& k) {
    idx = ::lua::abs_index(L, idx);
    lua_pushlstring(L, k.ptr(), k.len());
    lua_insert(L, -2);
    lua_settable(L, idx);
}

inline bool lua_hasfield(lua_State* L, int idx, const coid::token& k) {
    if (!lua_istable(L, idx))
        return false;

    lua_getfield(L, idx, k);
    const bool has = !lua_isnil(L, -1);
    lua_pop(L, 1);
    return has;
}

///Push the source path and current line of the function at given level,
/// or nil if there's no line information
inline void luaL_where_ext(lua_State* L, int level) {
    lua_Debug ar;
    if (lua_getinfo(L, level, "sl", &ar) && ar.currentline > 0) {
        const char* src = ar.source;
        if (*src == '@' || *src == '=')
            ++src;
        lua_pushstring(L, src);
        lua_pushnumber(L, ar.currentline);
        return;
    }
    lua_pushnil(L);
}

////////////////////////////////////////////////////////////////////////////////
namespace lua {
int ctx_query_interface(lua_State* L);

typedef int (*class_implement_fn)(lua_State*, const coid::token&);

static constexpr coid::token_literal _lua_register_class_key = "lua::register_class";
static constexpr coid::token_literal _lua_implement_class_key = "lua::implement_class";
static constexpr coid::token_literal _lua_parent_index_key = "__index";
static constexpr coid::token_literal _lua_new_index_key = "__newindex";
static constexpr coid::token_literal _lua_member_count_key = "__memcount";
static constexpr coid::token_literal _lua_dispatcher_cptr_key = "__dispatcher_cptr";
static constexpr coid::token_literal _lua_interface_cptr_key = "__interface_cptr";
static constexpr coid::token_literal _lua_class_hash_key = "__class_hash";
static constexpr coid::token_literal _lua_context_script_path_key = "__ctx_script_path";
static constexpr coid::token_literal _lua_context_script_dir_key = "__ctx_script_dir";
static constexpr coid::token_literal _lua_implements_fn_name = "implements";
static constexpr coid::token_literal _lua_implements_as_fn_name = "implements_as";
static constexpr coid::token_literal _lua_log_key = "log";
static constexpr coid::token_literal _lua_query_interface_key = "query_interface";
static constexpr coid::token_literal _lua_include_key = "include";
static constexpr coid::token_literal _lua_rebind_events_key = "rebind_events";

const uint32 LUA_WEAK_REGISTRY_INDEX = 1;
const uint32 LUA_CPTR_HOLDER_METATABLE_INDEX = 2;
const uint32 LUA_CONTEXT_MATETABLE_INDEX = 3;
const uint32 LUA_INTERFACE_METATABLE_REGISTER_INDEX = 4;

///Userdata tag of pointer holders, scripts can't create tagged userdata
const int LUA_CPTR_HOLDER_TAG = 64;

///Pop the value on the top of the stack into a new registry reference
inline int registry_ref_pop(lua_State* L) {
    const int ref = lua_ref(L, -1);
    lua_pop(L, 1);
    return ref;
}

///Set when the state was closed, registry handles outliving it then skip Lua calls
inline bool& state_closed() {
    static bool closed = false;
    return closed;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

///Payload of the userdata that script objects use to hold C++ pointers.
///Holders are tagged userdata, scripts can move them between tables, but they
/// can neither create one nor change its contents, so the pointer and the
/// interface hash stored next to it can be trusted. Dispatchers check the hash
/// before casting the pointer, so a holder copied from an object of another
/// interface is rejected.
struct cptr_holder
{
    enum : uint32 {
        weak = 1,                       //< holder owns a strong ref of a weak object, released after gc
    };

    void* ptr;                          //< dispatcher or interface pointer
    int32 hash;                         //< hash id of the interface the pointer belongs to
    uint32 flags;
};

///Push a new pointer holder userdata on the stack
inline cptr_holder* push_cptr_holder(lua_State* L, void* ptr, int32 hash)
{
    cptr_holder* h = static_cast<cptr_holder*>(lua_newuserdatatagged(L, sizeof(cptr_holder), LUA_CPTR_HOLDER_TAG));
    h->ptr = ptr;
    h->hash = hash;
    h->flags = 0;

    lua_rawgeti(L, LUA_REGISTRYINDEX, LUA_CPTR_HOLDER_METATABLE_INDEX);
    lua_setmetatable(L, -2);
    return h;
}

///Get the pointer holder at given stack index
///@return holder, or nullptr if the value is not a holder made by push_cptr_holder
inline cptr_holder* to_cptr_holder(lua_State* L, int idx)
{
    return static_cast<cptr_holder*>(lua_touserdatatagged(L, idx, LUA_CPTR_HOLDER_TAG));
}

///Get the pointer holder stored in field key of the object table at given stack index
///@param hash interface hash the holder must belong to, 0 to accept any interface
///@return holder, or nullptr if the value is not an object table with a valid holder
inline cptr_holder* get_object_cptr_holder(lua_State* L, int idx, const coid::token& key, int32 hash)
{
    if (!lua_istable(L, idx))
        return nullptr;

    idx = abs_index(L, idx);

    //raw access, the holder must be in the object table itself, not inherited through __index
    lua_pushlstring(L, key.ptr(), key.len());
    lua_rawget(L, idx);
    cptr_holder* h = to_cptr_holder(L, -1);
    lua_pop(L, 1);

    if (!h || (hash != 0 && h->hash != hash))
        return nullptr;

    return h;
}

///Get the pointer stored in field key of the object table at given stack index
///@param hash interface hash the pointer must belong to, 0 to accept any interface
///@return pointer, or nullptr if the value is not an object of the interface
inline void* get_object_cptr(lua_State* L, int idx, const coid::token& key, int32 hash)
{
    cptr_holder* h = get_object_cptr_holder(L, idx, key, hash);
    return h ? h->ptr : nullptr;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
// Releasing weak objects
//
// Luau runs userdata destructors in the middle of a gc step, where calling the
// Lua API isn't allowed, and releasing the strong ref can destroy a dispatcher
// that releases its registry handles. The destructor only queues the object,
// the queue is processed at safe points (script loading, object creation,
// explicit gc, state close).

inline coid::dynarray<coid::ref_intrusive_base*>& pending_releases() {
    static coid::dynarray<coid::ref_intrusive_base*> pending;
    return pending;
}

inline void process_pending_releases() {
    coid::dynarray<coid::ref_intrusive_base*>& pending = pending_releases();
    coid::dynarray<coid::ref_intrusive_base*> batch;

    while (pending.size() > 0) {
        batch.swap(pending);
        for (coid::ref_intrusive_base* p : batch)
            p->decrease_strong_counter();
        batch.reset();
    }
}

inline void lua_cptr_holder_dtor(lua_State* L, void* ud) {
    cptr_holder* h = static_cast<cptr_holder*>(ud);
    if (h && (h->flags & cptr_holder::weak) && h->ptr) {
        h->flags &= ~cptr_holder::weak;
        *pending_releases().add() = static_cast<coid::ref_intrusive_base*>(h->ptr);
    }
}

///__tostring of pointer holders, doesn't reveal the address
inline int lua_cptr_holder_tostring(lua_State* L) {
    lua_pushliteral(L, "cptr_holder");
    return 1;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

class lua_event_exception : public ::coid::exception
{
public:
    explicit lua_event_exception(const char* stext)
        :coid::exception(stext)
    {}
};

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

inline void insert_indentation(int count, coid::charstr& result)
{
    for (int i = 0; i < count; i++)
    {
        result << "\t";
    }
};

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

inline void debug_stack_value_to_str(lua_State* L, int idx, bool recursive, coid::charstr& result, int level = 0)
{
    if (lua_isboolean(L, idx)) {
        result << (lua_toboolean(L, idx) ? "true" : "false");
    }
    else if (lua_isnumber(L, idx)) {
        result << lua_tonumber(L, idx);
    }
    else if (lua_isstring(L, idx)) {
        result << lua_tostring(L, idx);
    }
    else if (lua_isnil(L, idx)) {
        result << "nil";
    }
    else if (lua_iscfunction(L, idx)) {
        result << "C function";
    }
    else if (lua_isfunction(L, idx)) {
        result << "lua function";
    }
    else if (lua_islightuserdata(L, idx))
    {
        void* ptr = lua_touserdata(L, idx);
        result << "0x";
        result.append_num_uint(16, &ptr, sizeof(&ptr), 0);
    }
    else if (lua_isuserdata(L, idx))
    {
        result << "{\n";
        insert_indentation(level + 1, result);
        void* ptr = lua_touserdata(L, idx);
        result << " memory_address: 0x";
        result.append_num_uint(16, &ptr, sizeof(&ptr));

        if (lua_getmetatable(L, idx) != 0)
        {
            debug_stack_value_to_str(L, lua_gettop(L), recursive, result, level + 2);
            lua_pop(L, 1);
        }

        result << "\n";

        insert_indentation(level, result);
        result << "}";
    }
    else if (lua_istable(L, idx))
    {
        result << "{\n";
        lua_pushvalue(L, LUA_GLOBALSINDEX);
        if (lua_rawequal(L, -1, idx))
        {
            insert_indentation(level, result);
            result << "\t LUA_GLOBAL\n";
            insert_indentation(level, result);
            result << "}";
            lua_pop(L, 1);
            return;
        }

        lua_pop(L, 1);
        lua_pushnil(L);
        while (lua_next(L, idx) != 0)
        {
            insert_indentation(level, result);
            lua_pushvalue(L, -2);
            result << "\t" << lua_tostring(L, -1) << ": ";
            lua_pop(L, 1);

            if (lua_istable(L, -1) && !recursive)
            {
                result << "{...}";
            }
            else
            {
                debug_stack_value_to_str(L, lua_gettop(L), recursive, result, level + 1);
                result << "\n";
            }

            lua_pop(L, 1);
        }

        insert_indentation(level, result);
        result << "}";
    }
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

inline void debug_print_stack(lua_State* L, int from_index = 0)
{
    const int n = lua_gettop(L);
    if (n > 0) {
        int start_index = 1;
        if (from_index > 0 && from_index <= n)
            start_index = from_index;
        if (from_index < 0 && -n <= from_index)
            start_index = n + from_index + 1;

        coid::charstr res = "";
        for (int i = start_index; i <= n; i++)
        {
            res << "\n" << i << ": ";
            debug_stack_value_to_str(L, i, true, res, 0);
        }

        coidlog_debug_src("debug_print_stack", res);
    }
    else
    {
        coidlog_debug_src("debug_print_stack", "The stack is empty!");
    }

    DASSERT(n == lua_gettop(L));
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

inline void process_exception_and_push_error_string_internal(const coid::exception& e, lua_State* L)
{
    coid::charstr message;

    luaL_where_ext(L, 1);

    if (!lua_isnil(L, -1))
    {
        message << "[" << lua_tointeger(L, -1) << "]: "
            << e.c_str() << " (" << lua_tostring(L, -2) << ")";
        lua_pop(L, 2);
    }
    else
    {
        message << "[unknown line]: "
            << e.c_str() << "(unknown script)";

        lua_pop(L, 1);
    }

    lua_pushtoken(L, message.c_str());
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

inline int lua_class_new_index_fn(lua_State* L) {
    // -3 = table
    // -2 = key
    // -1 = value

    lua_pushvalue(L, -2);
    lua_rawget(L, -4);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);

        if (lua_isnil(L, -1)) {
            return 0;
        }

        lua_getmetatable(L, -3);
        lua_pushtoken(L, _lua_member_count_key);
        lua_pushvalue(L, -1);
        lua_rawget(L, -3);
        size_t mcount = lua_tointeger(L, -1);
        lua_pop(L, 1);
        lua_pushinteger(L, int(mcount + 1));
        lua_rawset(L, -3);
        lua_pop(L, 1);

        lua_rawset(L, -3);
    }
    else {
        lua_pop(L, 1);

        if (lua_isnil(L, -1)) {
            lua_getmetatable(L, -3);
            lua_pushtoken(L, _lua_member_count_key);
            lua_pushvalue(L, -1);
            lua_rawget(L, -1);
            size_t mcount = lua_tointeger(L, -1);
            lua_pushinteger(L, int(mcount - 1));
            lua_rawset(L, -3);
            lua_pop(L, 1);
        }

        lua_rawset(L, -3);
    }

    return 0;
}

inline size_t lua_classlen(lua_State* L, int idx) {
    lua_getmetatable(L, idx);
    lua_pushtoken(L, _lua_member_count_key);
    lua_rawget(L, -2);
    size_t res = lua_tointeger(L, -1);
    lua_pop(L, 2);
    return res;
}

inline void lua_create_class_table(lua_State* L, int mcount = 0, int parent_idx = 0) {
    lua_createtable(L, 0, mcount); // create table
    lua_createtable(L, 0, 3); // metatable

    lua_pushtoken(L, _lua_member_count_key);
    lua_pushnumber(L, 0);
    lua_rawset(L, -3);

    lua_pushtoken(L, _lua_new_index_key);
    lua_pushcfunction(L, lua_class_new_index_fn, "class_newindex");
    lua_rawset(L, -3);

    if (parent_idx != 0) {
        lua_pushtoken(L, _lua_parent_index_key);
        lua_pushvalue(L, parent_idx);
        lua_rawset(L, -3);
    }

    lua_setmetatable(L, -2);
}

///////////////////////////////////////////////////////////////////////////////
///pcall error handler, rewrites "path:line: message" to "[line]: message (path)"
inline int catch_lua_error(lua_State* L) {
    coid::charstr msg;

    luaL_where_ext(L, 1);

    if (!lua_isnil(L, -1)) // we have stack info where it happens (usually runtime script error like calling non existent funcion)
    {
        coid::token msg_token = lua_totoken(L, -3);
        coid::token src = lua_totoken(L, -2);
        const int line = lua_tointeger(L, -1);

        //strip "path:line:" prefix added by the VM
        if (src && msg_token.begins_with(src) && msg_token[src.len()] == ':') {
            msg_token.shift_start(src.len() + 1);
            msg_token.cut_left(':');
            msg_token.skip_space();
        }

        msg << "[" << line << "]: " << msg_token << " (" << src << ")";

        lua_pop(L, 3); // pop error message, script path and line number

        lua_pushtoken(L, msg);
    }
    else  // we have no stack info(usually when exception is thrown in C function called from script, in that case we already have stack info in error msg)
    {
        lua_pop(L, 1);
    }

    return 1;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
inline void throw_lua_error(lua_State* L, const coid::token& str = coid::token()) {
    coid::exception ex;
    coid::token message(lua_totoken(L, -1));

    ex << message;

    if (str) {
        ex << " (" << str << ')';
    }

    lua_pop(L, 1);
    throw ex;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
inline int ctx_log(lua_State* L) {
    bool exception_caught = false;

    try
    {
        if (lua_gettop(L) != 1)
        {
            throw coid::exception("Wrong number of arguments!");
        }

        if (!lua_isstring(L, -1))
        {
            throw coid::exception("Bad type of argument(string expected)!");
        }

        lua_pushvalue(L, LUA_ENVIRONINDEX);
        coid::token hash;
        lua_getfield(L, -1, _lua_context_script_path_key);

        if (lua_isnil(L, -1)) {
            hash = "Unknown script";
        }
        else {
            hash = lua_totoken(L, -1);
        }

        lua_pop(L, 2);

        coid::token msg = lua_totoken(L, -1);
        coidlog_none_src(hash, msg);
    }
    catch (const coid::exception& e)
    {
        exception_caught = true;
        process_exception_and_push_error_string_internal(e, L);
    }

    if (exception_caught)
    {
        lua_error(L);
    }

    return 0;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

///Slot allocator of the weak registry table (Luau has no weak luaL_ref)
struct weak_registry_slots
{
    int top = 0;
    coid::dynarray<int> free_ids;

    static weak_registry_slots& get() {
        static weak_registry_slots slots;
        return slots;
    }

    int alloc() {
        int id;
        return free_ids.pop(id) ? id : ++top;
    }

    void release(int id) {
        *free_ids.add() = id;
    }
};

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

class registry_handle :public coid::ref_intrusive_base {
public:

    bool is_empty() const {
        return _lua_handle == 0;
    }

    lua_State* get_state() const { return _L; }

    virtual void release() {
        if (_lua_handle) {
            if (!state_closed())
                lua_unref(_L, _lua_handle);
            _lua_handle = 0;
        }
    }

    // set handle to reference object on the top of the stack and pop the object
    virtual void set_ref() {
        if (!is_empty()) {
            release();
        }

        _lua_handle = registry_ref_pop(_L);
    }

    // push the referenced object onto top of the stack
    virtual void push_ref() const {
        if (!is_empty()) {
            lua_getref(_L, _lua_handle);
        }
    }

    virtual ~registry_handle() {
        release();
    }

    explicit registry_handle(lua_State* L)
        : _L(L)
        , _lua_handle(0)
    {
    };
protected:
    int32 _lua_handle = 0;
    lua_State* _L = nullptr;
};

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

class weak_registry_handle :public registry_handle {
public:

    virtual void release() override {
        if (_lua_handle) {
            if (_lua_handle > 0 && !state_closed()) {
                lua_rawgeti(_L, LUA_REGISTRYINDEX, LUA_WEAK_REGISTRY_INDEX);
                lua_pushnil(_L);
                lua_rawseti(_L, -2, _lua_handle);
                lua_pop(_L, 1);
                weak_registry_slots::get().release(_lua_handle);
            }
            _lua_handle = 0;
        }
    }

    // set handle to reference object on the top of the stack and pop the object
    virtual void set_ref() override {
        if (!is_empty()) {
            release();
        }

        if (lua_isnil(_L, -1)) {
            lua_pop(_L, 1);
            _lua_handle = LUA_REFNIL;
            return;
        }

        _lua_handle = weak_registry_slots::get().alloc();
        lua_rawgeti(_L, LUA_REGISTRYINDEX, LUA_WEAK_REGISTRY_INDEX);
        lua_insert(_L, -2);
        lua_rawseti(_L, -2, _lua_handle);
        lua_pop(_L, 1);
    }

    // push the referenced object onto top of the stack
    virtual void push_ref() const override {
        if (!is_empty()) {
            if (_lua_handle > 0) {
                lua_rawgeti(_L, LUA_REGISTRYINDEX, LUA_WEAK_REGISTRY_INDEX);
                lua_rawgeti(_L, -1, _lua_handle);
                lua_remove(_L, -2);
            }
            else {
                lua_pushnil(_L);
            }
        }
    }

    virtual ~weak_registry_handle() {
        release();
    }

    explicit weak_registry_handle(lua_State* L)
        : registry_handle(L)
    {};
};

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

inline void implement_class_in_context(lua_State* L, const coid::token& interface_class_name, const coid::token& script_class_name) {
    coid::charstr implement_function_registrar_name;
    implement_function_registrar_name << _lua_implement_class_key << "." << interface_class_name;

    class_implement_fn reg_fn = reinterpret_cast<class_implement_fn>(coid::interface_register::get_interface_creator(implement_function_registrar_name));
    if (!reg_fn) {
        coid::exception e;
        e << interface_class_name << " class not found!";
        throw e;
    }

    reg_fn(L, script_class_name);
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

inline int script_implements(lua_State* L) {
    const int n = lua_gettop(L); // number of arguments
    bool exception_caught = false;

    try
    {
        if (n != 1) // it must contain class name argument
        {
            throw coid::exception("Wrong number of arguments!");
        }

        if (lua_isnumber(L, -1) || !lua_isstring(L, -1)) // it must have string with class name on the top of the stack
        {
            throw coid::exception("The argument of string type expected!");
        }

        coid::token class_name = lua_totoken(L, -1);
        implement_class_in_context(L, class_name, "");
    }
    catch (const coid::exception& e)
    {
        exception_caught = true;
        process_exception_and_push_error_string_internal(e, L);
    }

    if (exception_caught)
    {
        lua_error(L);
    }

    return 0;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

inline int script_implements_as(lua_State* L) {
    const int n = lua_gettop(L); // number of arguments
    bool exception_caught = false;

    try {
        if (n != 2) // it must contain interface class name argument and script class name
        {
            throw coid::exception("Wrong number of arguments!");
        }

        if (lua_isnumber(L, -2) || !lua_isstring(L, -2)) // it must have string with interface class name
        {
            throw coid::exception("The first argument of string type expected!");
        }

        if (lua_isnumber(L, -1) || !lua_isstring(L, -1)) // it must have string with script class name
        {
            throw coid::exception("The second argument of string type expected!");
        }

        coid::token script_class_name = lua_totoken(L, -1);
        coid::token interface_class_name = lua_totoken(L, -2);

        implement_class_in_context(L, interface_class_name, script_class_name);
    }
    catch (const coid::exception& e)
    {
        exception_caught = true;
        process_exception_and_push_error_string_internal(e, L);
    }

    if (exception_caught)
    {
        lua_error(L);
    }

    return 0;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

inline bool is_interface_table(lua_State* L, int index)
{
    const int n = lua_gettop(L); // number of arguments

    if (n < index || n < -index)
    {
        throw coid::exception("Wrong number of arguments!");
    }

    return lua_istable(L, index)
        && get_object_cptr_holder(L, index, _lua_dispatcher_cptr_key, 0)
        && get_object_cptr_holder(L, index, _lua_interface_cptr_key, 0)
        && lua_hasfield(L, index, _lua_parent_index_key);
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

inline bool is_context_table(lua_State* L, int index)
{
    const int n = lua_gettop(L); // number of arguments

    if (n < index || n < -index)
    {
        throw coid::exception("Wrong number of arguments!");
    }

    bool result = lua_istable(L, index);
    result &= lua_hasfield(L, index, _lua_context_script_dir_key);
    result &= lua_hasfield(L, index, _lua_context_script_path_key);

    return result;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
// Sandbox
//
// Scripts run with a context table as their environment, unresolved names go
// to the globals. Only libraries without access to the host are opened, the
// environment and gc functions are removed, and luaL_sandbox makes the globals,
// the libraries and the string metatable read-only, so a script can't change
// what another script sees. Shared tables a script can reach (interface method
// tables, context and holder metatables) are read-only as well; Luau also
// refuses rawset on read-only tables. Luau never loads precompiled bytecode
// from scripts here, the source is always compiled by luau_compile.

///Base functions removed from the globals
static const char* const _luau_sandbox_removed_globals[] = {
    "getfenv", "setfenv", "collectgarbage", "gcinfo", "newproxy",
};

///Open the libraries and lock the globals, called once per state
inline void sandbox_init_state(lua_State* L) {
    static const luaL_Reg libs[] = {
        { "", luaopen_base },
        { LUA_COLIBNAME, luaopen_coroutine },
        { LUA_TABLIBNAME, luaopen_table },
        { LUA_OSLIBNAME, luaopen_os },          //clock, date, difftime, time only
        { LUA_STRLIBNAME, luaopen_string },
        { LUA_MATHLIBNAME, luaopen_math },
        { LUA_UTF8LIBNAME, luaopen_utf8 },
        { LUA_BITLIBNAME, luaopen_bit32 },
        { LUA_BUFFERLIBNAME, luaopen_buffer },
        { LUA_VECLIBNAME, luaopen_vector },
    };
    for (const luaL_Reg& lib : libs) {
        lua_pushcfunction(L, lib.func, nullptr);
        lua_pushstring(L, lib.name);
        lua_call(L, 1, 0);
    }

    for (const char* name : _luau_sandbox_removed_globals) {
        lua_pushnil(L);
        lua_setglobal(L, name);
    }

    //LuaJIT scripts use the bit library, bit32 has most of its functions
    lua_getglobal(L, LUA_BITLIBNAME);
    lua_setglobal(L, "bit");

    //each context has its own _G; Luau resolves global imports against the
    // real globals when loading, so a _G here would shadow the context's one
    lua_pushnil(L);
    lua_setglobal(L, "_G");

    //hide the string metatable, luaL_sandbox makes it read-only
    lua_pushliteral(L, "");
    lua_getmetatable(L, -1);
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");
    lua_pop(L, 2);

    luaL_sandbox(L);
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
class lua_state_wrap {
public:
    static lua_state_wrap* get_lua_state() {
        LOCAL_SINGLETON_DEF(lua_state_wrap) _state = new lua_state_wrap();
        return _state.get();
    }

    ~lua_state_wrap() {
        close_lua();
    }

    lua_State* get_raw_state() { return _L; }

    void close_lua() {
        if (_L) {
            lua_close(_L);
            _L = nullptr;
            state_closed() = true;

            //objects queued by the holder destructors during close
            process_pending_releases();
        }
    }

    ///Run a full GC cycle, not recommended for latency sensitive use (use gc_step)
    void collect_garbage()
    {
        lua_gc(_L, LUA_GCCOLLECT, 0);
        process_pending_releases();
    }

    ///Perform an incremental GC step, e.g. once per frame
    /// @param kb amount of work in KB of allocation to collect, 0 for a single basic step
    /// @return true if the step finished a GC cycle
    /// @note explicit steps reduce the work done by GC assists during allocations,
    ///       a step in a paused state starts the next cycle
    bool gc_step(uint kb = 0)
    {
        //the step moves the GC threshold, which would restart a stopped collector
        const bool stopped = !gc_is_running();
        const bool finished = lua_gc(_L, LUA_GCSTEP, int(kb)) != 0;
        if (stopped)
            gc_stop();
        process_pending_releases();
        return finished;
    }

    ///Set GC goal: allowed heap size relative to live data, in percent (default 200 = heap may grow to 2x)
    /// @return previous value
    /// @note LuaJIT: GC pause
    int gc_set_goal(int percent) {
        return lua_gc(_L, LUA_GCSETGOAL, percent);
    }

    ///Set GC step multiplier: pace of collection relative to allocation, in percent (default 200)
    /// @return previous value
    /// @note Luau recommends a value in [100/(G-100), 100 + 100/(G-100)] with a minimum of 150,
    ///       where G is the goal, e.g. 150-200 for G=200, 200-300 for G=150
    int gc_set_stepmul(int percent) {
        return lua_gc(_L, LUA_GCSETSTEPMUL, percent);
    }

    ///Set amount of allocation in KB between GC assists (default 1)
    /// @return previous value
    /// @note no effect with LuaJIT (returns 0)
    int gc_set_stepsize(int kb) {
        return lua_gc(_L, LUA_GCSETSTEPSIZE, kb);
    }

    ///Stop automatic collection (explicit gc_step and collect_garbage still run)
    void gc_stop() {
        lua_gc(_L, LUA_GCSTOP, 0);
    }

    ///Restart automatic collection
    void gc_restart() {
        lua_gc(_L, LUA_GCRESTART, 0);
    }

    ///@return true if automatic collection is running (not stopped by gc_stop)
    bool gc_is_running() {
        return lua_gc(_L, LUA_GCISRUNNING, 0) != 0;
    }

    ///@return heap size in bytes
    size_t gc_heap_bytes() {
        return size_t(lua_gc(_L, LUA_GCCOUNT, 0)) * 1024 + size_t(lua_gc(_L, LUA_GCCOUNTB, 0));
    }

    ///Native code generation of loaded scripts
    static bool codegen_enabled() {
#ifdef INTERGEN_LUAU_NO_CODEGEN
        return false;
#else
        static const bool enabled = luau_codegen_supported() != 0;
        return enabled;
#endif
    }

private:
    lua_state_wrap() {
        _L = luaL_newstate();
        state_closed() = false;

        //weak registry table
        lua_createtable(_L, 0, 0);
        lua_createtable(_L, 0, 1);
        lua_pushliteral(_L, "v");
        lua_setfield(_L, -2, "__mode");
        lua_setmetatable(_L, -2);
        int weak_register_idx = registry_ref_pop(_L);
        DASSERT(weak_register_idx == LUA_WEAK_REGISTRY_INDEX);

        //metatable of pointer holders, hidden from getmetatable()
        lua_createtable(_L, 0, 2);
        lua_pushcfunction(_L, &lua_cptr_holder_tostring, "cptr_holder_tostring");
        lua_setfield(_L, -2, "__tostring");
        lua_pushboolean(_L, 0);
        lua_setfield(_L, -2, "__metatable");
        lua_setreadonly(_L, -1, true);
        int holder_metatable_idx = registry_ref_pop(_L);
        DASSERT(holder_metatable_idx == LUA_CPTR_HOLDER_METATABLE_INDEX);

        lua_setuserdatadtor(_L, LUA_CPTR_HOLDER_TAG, &lua_cptr_holder_dtor);

        //context metatable, unresolved names go to the (read-only) globals
        lua_createtable(_L, 0, 2);
        lua_pushvalue(_L, LUA_GLOBALSINDEX);
        lua_setfield(_L, -2, _lua_parent_index_key);
        lua_pushboolean(_L, 0);
        lua_setfield(_L, -2, "__metatable");
        lua_setreadonly(_L, -1, true);
        int context_metatable_idx = registry_ref_pop(_L);
        DASSERT(context_metatable_idx == LUA_CONTEXT_MATETABLE_INDEX);

        //register of interface method tables
        lua_createtable(_L, 0, 0);
        const int interface_metatable_register_idx = registry_ref_pop(_L);
        DASSERT(interface_metatable_register_idx == LUA_INTERFACE_METATABLE_REGISTER_INDEX);

        sandbox_init_state(_L);

#ifndef INTERGEN_LUAU_NO_CODEGEN
        if (codegen_enabled())
            luau_codegen_create(_L);
#endif
    }
protected:
    lua_State* _L;
};

int ctx_include(lua_State* L); // need forward declaration for context

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
class lua_context : public registry_handle {
public:
    lua_context(lua_State* L)
        :registry_handle(L)
    {
        lua_newtable(_L); // create context table
        lua_rawgeti(_L, LUA_REGISTRYINDEX, LUA_CONTEXT_MATETABLE_INDEX); // get context metatable
        lua_setmetatable(_L, -2);

        //the globals are read-only, so builtins resolved through the context
        // can be treated as unchanged (enables Luau fastcalls and imports)
        lua_setsafeenv(_L, -1, true);

        lua_pushvalue(_L, -1);
        lua_setfield(_L, -2, "_G");

        push_context_fn(&script_implements, _lua_implements_fn_name);
        push_context_fn(&script_implements_as, _lua_implements_as_fn_name);
        push_context_fn(&ctx_log, _lua_log_key);
        push_context_fn(&ctx_query_interface, _lua_query_interface_key);
        push_context_fn(&ctx_include, _lua_include_key);

        set_ref();
    };

    ~lua_context()
    {
    };

    void debug_print()
    {
        push_ref();
        debug_print_stack(_L);
        lua_pop(_L, 1);
    }

private:
    ///Add a C function with the context (on the top of the stack) as its environment
    void push_context_fn(lua_CFunction fn, const coid::token_literal& name) {
        lua_pushcfunction(_L, fn, name.ptr());
        lua_pushvalue(_L, -2);
        lua_setfenv(_L, -2);
        lua_setfield(_L, -2, coid::token(name));
    }
};

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

inline void print_weak_registry(lua_State* L)
{
    lua_rawgeti(L, LUA_REGISTRYINDEX, LUA_WEAK_REGISTRY_INDEX);
    lua_getmetatable(L, -1);
    debug_print_stack(L, -2);
    lua_pop(L, 2);
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

inline void print_registry(lua_State* L)
{
    lua_pushvalue(L, LUA_REGISTRYINDEX);
    coid::charstr result = "\n{\n";
    lua_pushnil(L);
    while (lua_next(L, -2) != 0)
    {
        if (lua_isnumber(L, -2))
        {
            lua_pushvalue(L, -2);
            int index = lua_tointeger(L, -1);
            result << "\t" << index << ": ";
            lua_pop(L, 1);

            if (index == LUA_INTERFACE_METATABLE_REGISTER_INDEX)
                result << "LUA_INTERFACE_METATABLE_REGISTER_INDEX";
            else if (index == LUA_WEAK_REGISTRY_INDEX)
                result << "LUA_WEAK_REGISTRY_INDEX";
            else if (index == LUA_CONTEXT_MATETABLE_INDEX)
                result << "LUA_CONTEXT_MATETABLE_INDEX";
            else if (index == LUA_CPTR_HOLDER_METATABLE_INDEX)
                result << "LUA_CPTR_HOLDER_METATABLE_INDEX";

            debug_stack_value_to_str(L, lua_gettop(L), true, result, 1);
            result << "\n";
        }

        lua_pop(L, 1);
    }

    result << "}";
    lua_pop(L, 1);

    coidlog_debug_src("print_registry", result);
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
///Compile and run script code in given context
inline void load_script(const iref<registry_handle>& context, const coid::token& script_code, const coid::token& script_path) {
    if (context.is_empty() || context->is_empty()) {
        throw coid::exception("Can't load script without context!");
    }

    process_pending_releases();

    lua_State* L = context->get_state();

#ifdef _DEBUG
    const int stack_top = lua_gettop(L);
#endif

    if (script_code.first_char() == 27) {   //ESC, first byte of precompiled chunk signatures
        throw coid::exception() << script_path << ": binary chunks are not allowed";
    }

    size_t bytecode_size = 0;
    char* bytecode = luau_compile(script_code.ptr(), script_code.len(), nullptr, &bytecode_size);

    coid::charstr chunkname;
    chunkname << '@' << script_path;

    context->push_ref();
    const int res = luau_load(L, chunkname.c_str(), bytecode, bytecode_size, -1);
    free(bytecode);

    lua_remove(L, -2); // remove context, function or error message stays on the top

    if (res != 0) {
        throw_lua_error(L, script_path);
    }

#ifndef INTERGEN_LUAU_NO_CODEGEN
    if (lua_state_wrap::codegen_enabled())
        luau_codegen_compile(L, -1);
#endif

    if (lua_pcall(L, 0, 0, 0) != 0) {
        throw_lua_error(L, "");
    }

#ifdef _DEBUG
    const int current_stack_top = lua_gettop(L);
    DASSERT(current_stack_top == stack_top);
#endif
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
inline void load_script(const iref<registry_handle>& context, const coid::token& script_path) {
    coid::token script_tok;
    coid::charstr script_tmp;

    coid::bifstream bif(script_path);
    if (!bif.is_open())
        throw coid::exception() << script_path << " not found";

    coid::binstreambuf buf;
    buf.swap(script_tmp);
    buf.transfer_from(bif);
    buf.swap(script_tmp);

    script_tok = script_tmp;

    load_script(context, script_tok, script_path);
}

///////////////////////////////////////////////////////////////////////////////
inline int ctx_include(lua_State* L) {
    const int n = lua_gettop(L); // number of arguments
    bool exception_caught = false;

    try
    {
        if (n != 1) // it must contain script path
        {
            throw coid::exception("Wrong number of arguments!");
        }

        if (lua_isnumber(L, -1) || !lua_isstring(L, -1)) // it must have string with interface class name
        {
            throw coid::exception("The first argument of string type expected!");
        }

        if (!lua_hasfield(L, LUA_ENVIRONINDEX, ::lua::_lua_context_script_dir_key))
        {
            throw coid::exception("Script context is not valid!");
        }

        coid::charstr script_path;

        coid::token script_path_arg = lua_totoken(L, -1);

        iref<weak_registry_handle> context_weak(new ::lua::weak_registry_handle(L));
        lua_pushvalue(L, LUA_ENVIRONINDEX);
        context_weak->set_ref();

        if (!coid::directory::is_absolute_path(script_path_arg))
        {
            lua_getfield(L, LUA_ENVIRONINDEX, ::lua::_lua_context_script_dir_key);
            script_path = lua_totoken(L, -1);
            lua_pop(L, 1);

            script_path << script_path_arg;
            script_path_arg = script_path;
        }

        load_script(context_weak, script_path_arg);
    }
    catch (const coid::exception& e)
    {
        exception_caught = true;
        process_exception_and_push_error_string_internal(e, L);
    }

    if (exception_caught)
    {
        lua_error(L);
    }

#ifdef _DEBUG
    const int current_stack_top = lua_gettop(L);
    DASSERT(current_stack_top == n);
#endif

    return 0;
};

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
///Helper for script loading
struct script_handle
{
    ///Provide path or direct script
    /// @param path_or_script path or script content
    /// @param is_path true if path_or_script is a path to the script file, false if it's the script itself
    /// @param url string to use when identifying script origin
    /// @param context
    script_handle(
        const coid::token& path_or_script,
        bool is_path,
        const coid::token& url = coid::token(),
        const iref<registry_handle>& ctx = nullptr
    )
        : _path_or_code(path_or_script), _is_path(is_path), _context(ctx), _url(url)
    {}

    script_handle(lua_context* ctx)
        : _is_path(false), _context(ctx)
    {}

    script_handle()
        : _is_path(true)
    {}

    void set(
        const coid::token& path_or_script,
        bool is_path,
        const coid::token& url = coid::token(),
        const iref<registry_handle>& ctx = nullptr
    )
    {
        _path_or_code = path_or_script;
        _is_path = is_path;
        _context = ctx;
        _url = url;
    }

    void set(const iref<registry_handle>& ctx) {
        _context = ctx;
        _is_path = false;
        _path_or_code.set_null();
    }

    ///Set prefix code to be included before the file/script
    void prefix(const coid::token& p) {
        _prefix = p;
    }

    const coid::token& prefix() const { return _prefix; }


    bool is_path() const { return _is_path; }
    bool is_script() const { return !_is_path && !_path_or_code.is_null(); }
    bool is_context() const { return _path_or_code.is_null(); }
    bool has_context() const { return !_context.is_empty(); }


    const coid::token& str() const {
        return _path_or_code;
    }

    const coid::token& url() const { return _url ? _url : (_is_path ? _path_or_code : _url); }
    const iref<registry_handle>& context() const {
        return _context;
    }

    iref<registry_handle> load_script(lua_State* L) const
    {
#ifdef _DEBUG
        const int stack_top = lua_gettop(L);
#endif

        if (is_context())
        {
            return _context;
        }

        iref<lua_context> context(new ::lua::lua_context(L));

        const coid::token url_tok = url();

        coid::token script_dir;
        script_dir = url_tok;
        if (script_dir.contains_back('\\') || script_dir.contains_back('/')) {
            script_dir.cut_right_group_back(coid::DIR_SEPARATORS, coid::token::cut_trait_keep_sep_with_source_default_empty());
        }

        context->push_ref();
        lua_pushtoken(L, script_dir);
        lua_setfield(L, -2, ::lua::_lua_context_script_dir_key);
        lua_pushtoken(L, url_tok);
        lua_setfield(L, -2, ::lua::_lua_context_script_path_key);

        lua_pop(L, 1);

        coid::charstr script_code_buf;
        coid::token script_code;

        if (_is_path)
        {
            coid::bifstream bif(_path_or_code);
            if (!bif.is_open())
                throw coid::exception() << url_tok << " not found";

            script_code_buf = prefix();

            coid::binstreambuf buf;
            buf.swap(script_code_buf);
            buf.transfer_from(bif);
            buf.swap(script_code_buf);

            script_code = script_code_buf;
        }
        else if (!_prefix.is_empty())
        {
            script_code_buf = _prefix;
            script_code_buf.append(_path_or_code);
            script_code = script_code_buf;
        }
        else
        {
            script_code = _path_or_code;
        }

        ::lua::load_script(context, script_code, url_tok);

#ifdef _DEBUG
        const int current_stack_top = lua_gettop(L);
        DASSERT(current_stack_top == stack_top);
#endif

        return context;
    }

private:

    coid::token _path_or_code;
    bool _is_path;

    coid::token _prefix;
    coid::token _url;

    iref<registry_handle> _context;
};

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
struct interface_context
{
    iref<weak_registry_handle> _context = nullptr;
    iref<registry_handle> _object = nullptr;

    interface_context() {
    }

    void set_context(const iref<registry_handle>& context)
    {
        DASSERT(!context.is_empty());

        lua_State* L = context->get_state();

        _context.create(new weak_registry_handle(L));
        context->push_ref();
        DASSERT(is_context_table(L, -1));
        _context->set_ref();
    }
};

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
template<class T>
class interface_wrapper_base
    : public T
    , public interface_context
{
public:
    iref<T> _base;                      //< original c++ interface object

    intergen_interface* intergen_real_interface() override final
    {
        return _base ? _base.get() : this;
    }

    T* _real() { return static_cast<T*>(intergen_real_interface()); }

    ~interface_wrapper_base()
    {
        _base.release();
    }
};

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
///Unwrap interface object from LUA object on the top of the stack
template<class T>
inline T* unwrap_interface(lua_State* L)
{
    cptr_holder* h = get_object_cptr_holder(L, -1, _lua_interface_cptr_key, 0);
    if (!h || !h->ptr) return 0;

    intergen_interface* p = static_cast<intergen_interface*>(h->ptr);

    if (h->hash != p->intergen_hash_id())    //sanity check
        return 0;

    if (!p->iface_is_derived(T::HASHID))
        return 0;

    return static_cast<T*>(p->intergen_real_interface());
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
inline iref<registry_handle> wrap_interface(intergen_interface* orig, const iref<registry_handle>& ctx)
{
    if (!orig) {
        return nullptr;
    }

    typedef iref<registry_handle>(*fn_wrapper)(intergen_interface*, const iref<registry_handle>&);
    fn_wrapper fn = static_cast<fn_wrapper>(orig->intergen_wrapper(intergen_interface::backend::lua));

    if (fn) {
        return fn(orig, ctx);
    }

    return nullptr;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

/// @brief Wrap data host object to a LUA object handle
template <class T>
inline iref<registry_handle> wrap_data_object(T* data, const coid::token& ifcname, const iref<registry_handle>& context)
{
    if (!data) return nullptr;

    typedef iref<registry_handle>(*fn_dcmaker)(void*, const iref<registry_handle>&);
    static fn_dcmaker fn = static_cast<fn_dcmaker>(coid::interface_register::get_script_interface_dcmaker(ifcname, "lua"_T));

    if (fn)
        return fn(data, context);

    return nullptr;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

template <class T>
inline iref<registry_handle> wrap_data_interface(const coref<T>& data, const coid::token& ifcname, const iref<registry_handle>& context)
{
    typedef iref<registry_handle>(*fn_wrapper)(const coref<T>&, const iref<registry_handle>&);
    static fn_wrapper fn = static_cast<fn_wrapper>(coid::interface_register::get_script_interface_dcwrapper(ifcname, "lua"_T));

    if (fn)
        return fn(data, context);

    return nullptr;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

inline __declspec(noinline) int ctx_query_interface_exc(lua_State* L)
{
    bool exception_caught = false;

    try {
        if (lua_gettop(L) < 1) {
            throw coid::exception("Wrong number of arguments!");
        }

        lua_pushbot(L); // move creator key onto top of the stack

        if (lua_isnumber(L, -1) || !lua_isstring(L, -1))
            throw coid::exception("The first argument of string type expected!");

        coid::token tokey = lua_totoken(L, -1);

        typedef int(*fn_get)(lua_State* L, interface_context*);
        fn_get get = reinterpret_cast<fn_get>(
            coid::interface_register::get_interface_creator(tokey));

        if (!get) {
            coid::charstr tmp = "interface creator ";
            tmp << tokey << " not found";
            throw coid::exception(tmp);
        }

        lua_pop(L, 1); // pop redundant data from stack

        get(L, nullptr);
        return 1;
    }
    catch (const coid::exception& e) {
        exception_caught = true;
        process_exception_and_push_error_string_internal(e, L);
    }

    if (exception_caught)
    {
        lua_error(L);
    }

    return -1;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

inline int ctx_query_interface(lua_State* L) {
    int res = ctx_query_interface_exc(L);
    if (res == -1) {
        lua_error(L);
    }

    return res;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

} //namespace lua


#endif //__INTERGEN_IFC_LUAU_H__
