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
 * Portions created by the Initial Developer are Copyright (C) 2013-2024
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

#ifndef __INTERGEN_IFC_LUA_H__
#define __INTERGEN_IFC_LUA_H__

#include "../token.h"
#include "../dir.h"
#include "../log.h"
#include "../ref_i.h"
#include "../metastream/metastream.h"
#include "../binstream/filestream.h"
#include "../binstream/binstreambuf.h"

#include "../singleton.h"

#include <luaJIT/lua.hpp>
#include <luaJIT/luaext.h>

 //#include "lua_utils.h"

 // rebind v interface objectoch treba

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
static constexpr coid::token_literal _lua_gc_key = "__gc";
static constexpr coid::token_literal _lua_weak_meta_key = "__weak_object_meta";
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
const uint32 LUA_SANDBOX_BASE_INDEX = 5;                //< shared read-only base functions, __index of contexts
const uint32 LUA_SANDBOX_LIBS_INDEX = 6;                //< library templates copied into each context

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

///Payload of the userdata that script objects use to hold C++ pointers.
///Scripts can move these userdata between tables, but they can neither create
/// one nor change its contents, so once a userdata is verified to carry the
/// private holder metatable, the pointer and the interface hash stored next to
/// it can be trusted. Dispatchers check the hash before casting the pointer,
/// so a holder copied from an object of another interface is rejected.
struct cptr_holder
{
    enum : uint32 {
        weak = 1,                       //< holder owns a strong ref of a weak object, released on gc
    };

    void* ptr;                          //< dispatcher or interface pointer
    int32 hash;                         //< hash id of the interface the pointer belongs to
    uint32 flags;
};

///Push a new pointer holder userdata on the stack
inline cptr_holder* push_cptr_holder(lua_State* L, void* ptr, int32 hash)
{
    cptr_holder* h = static_cast<cptr_holder*>(lua_newuserdata(L, sizeof(cptr_holder)));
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
    if (lua_type(L, idx) != LUA_TUSERDATA || lua_objlen(L, idx) != sizeof(cptr_holder))
        return nullptr;

    if (!lua_getmetatable(L, idx))
        return nullptr;

    lua_rawgeti(L, LUA_REGISTRYINDEX, LUA_CPTR_HOLDER_METATABLE_INDEX);
    const bool ours = lua_rawequal(L, -1, -2) != 0;
    lua_pop(L, 2);

    return ours ? static_cast<cptr_holder*>(lua_touserdata(L, idx)) : nullptr;
}

///Get the pointer holder stored in field key of the object table at given stack index
///@param hash interface hash the holder must belong to, 0 to accept any interface
///@return holder, or nullptr if the value is not an object table with a valid holder
inline cptr_holder* get_object_cptr_holder(lua_State* L, int idx, const coid::token& key, int32 hash)
{
    if (!lua_istable(L, idx))
        return nullptr;

    if (idx < 0 && idx > LUA_REGISTRYINDEX)
        idx = lua_gettop(L) + idx + 1;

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

inline void debug_stack_value_to_str(lua_State* L, int idx, bool recursive, coid::charstr& result, int level)
{

    DASSERT(idx <= lua_gettop(L));

    if (lua_isboolean(L, idx)) {

        result << lua_toboolean(L, idx);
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
        if (from_index > 0)
        {
            if (from_index <= n)
            {
                start_index = from_index;
            }
        }
        if (from_index < 0)
        {
            if (-n <= from_index)
            {
                start_index = n + from_index + 1;
            }
        }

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
        lua_pushinteger(L, mcount + 1);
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
            lua_pushinteger(L, mcount - 1);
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
    lua_pushcfunction(L, lua_class_new_index_fn);
    lua_rawset(L, -3);


    if (parent_idx != 0) {
        lua_pushtoken(L, _lua_parent_index_key);
        lua_pushvalue(L, parent_idx);
        lua_rawset(L, -3);
    }

    lua_setmetatable(L, -2);
}

///////////////////////////////////////////////////////////////////////////////
inline int catch_lua_error(lua_State* L) {
    coid::charstr msg;

    luaL_where_ext(L, 1);

    if (0)
    {
        debug_print_stack(L);
    }

    if (!lua_isnil(L, -1)) // we have stack info where it happens (usually runtime script error like calling non existent funcion)
    {

        DASSERT(lua_isstring(L, -3)); // original error message
        DASSERT(lua_isstring(L, -2)); // script path from luaL_where_ext
        DASSERT(lua_isstring(L, -1)); // line number from luaL_where_ext

        coid::token msg_token = lua_totoken(L, -3);
        msg_token.cut_left("]:"_T);
        coid::token line_num = msg_token.cut_left(':');

        msg << "[" << line_num << "]: " << msg_token << " (" << lua_totoken(L, -2) << ")";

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

///__tostring of pointer holders, doesn't reveal the address
inline int lua_cptr_holder_tostring(lua_State* L) {
    lua_pushliteral(L, "cptr_holder");
    return 1;
}

///__gc of pointer holders, releases the strong ref held by weak script objects
inline int lua_iref_release_callback(lua_State* L) {
    //only called for userdata with the private holder metatable
    cptr_holder* h = static_cast<cptr_holder*>(lua_touserdata(L, 1));
    if (h && (h->flags & cptr_holder::weak) && h->ptr) {
        h->flags &= ~cptr_holder::weak;
        static_cast<coid::ref_intrusive_base*>(h->ptr)->decrease_strong_counter();
    }

    return 0;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

class registry_handle :public coid::ref_intrusive_base {
public:
    //static const iref<registry_handle>& get_empty() {
    //    static iref<registry_handle> empty = new registry_handle();
    //    return empty;
    //}

    bool is_empty() const{
        return _lua_handle == 0;
    }

    lua_State* get_state() const { return _L; }

    virtual void release() {
        if (_lua_handle) {
            luaL_unref(_L, LUA_REGISTRYINDEX, _lua_handle);
            _lua_handle = 0;
        }
    }

    // set handle to reference object on the top of the stack and pop the object
    virtual void set_ref() {
        if (!is_empty()) {
            release();
        }

        _lua_handle = luaL_ref(_L, LUA_REGISTRYINDEX);
    }

    // push the referenced object onto top of the stack
    virtual void push_ref() const{
        if (!is_empty()) {
            lua_rawgeti(_L, LUA_REGISTRYINDEX, _lua_handle);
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
//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

class weak_registry_handle :public registry_handle {
public:

    virtual void release() override {
        if (_lua_handle) {
            lua_rawgeti(_L, LUA_REGISTRYINDEX, LUA_WEAK_REGISTRY_INDEX);
            luaL_unref(_L, -1, _lua_handle);
            _lua_handle = 0;
            lua_pop(_L, 1);
        }
    }

    // set handle to reference object on the top of the stack and pop the object
    virtual void set_ref() override {
        if (!is_empty()) {
            release();
        }

        lua_rawgeti(_L, LUA_REGISTRYINDEX, LUA_WEAK_REGISTRY_INDEX);
        lua_insert(_L, -2);
        _lua_handle = luaL_ref(_L, -2);
        lua_pop(_L, 1);
    }

    // push the referenced object onto top of the stack
    virtual void push_ref() const override {
        if (!is_empty()) {
            lua_rawgeti(_L, LUA_REGISTRYINDEX, LUA_WEAK_REGISTRY_INDEX);
            lua_rawgeti(_L, -1, _lua_handle);
            lua_insert(_L, -2);
            lua_pop(_L, 1);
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

        if (lua_isnumber(L, -1) || !lua_isstring(L, -1)) // it must have string with interface class name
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

    //inline int rebind_interface(lua_State* L) {
    //    const int n = lua_gettop(L); // number of arguments
    //    bool exception_caught = false;

    //    try {

    //        if (n != 2) // it must contain interface source interface table and destination
    //        {
    //            throw coid::exception("Wrong number of arguments!");
    //        }

    //        if (is_interface_table(L, -1)) // must be valid interface table
    //        {
    //            throw coid::exception("The first argument is not interface table!");
    //            return 0;
    //        }

    //        if (!lua_istable(L, -2)) // it must have string with script class name
    //        {
    //            throw coid::exception("The second argument is not the string!");
    //        }

    //        coid::token script_class_name = lua_totoken(L, -1);
    //        coid::token interface_class_name = lua_totoken(L, -2);
    //
    //        implement_class_in_context(L, interface_class_name, script_class_name);
    //    }
    //    catch (const coid::exception& e)
    //    {
    //        exception_caught = true;
    //        process_exception_and_push_error_string_internal(e, L);
    //    }

    //    if (exception_caught)
    //    {
    //        lua_error(L);
    //    }

    //    return 0;
    //}


//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
// Sandbox
//
// Scripts run with a context table as their environment. Contexts don't see the
// real globals: unresolved names go to a shared base table holding only safe
// functions, and each context gets its own copies of the library tables, so a
// script can't change what another script sees. Libraries giving access to the
// host (io, os, package, debug, ffi, jit) and code loading functions aren't
// reachable from scripts, and only source code is accepted when loading.
//
// Shared tables a script can reach (interface method tables, metatables of
// contexts and strings) are hidden behind __metatable and read-only proxies,
// and rawset refuses tables with a protected metatable.

///Base functions visible to scripts
static const char* const _lua_sandbox_base_functions[] = {
    "assert", "error", "ipairs", "next", "pairs", "pcall", "xpcall", "print",
    "select", "tonumber", "tostring", "type", "unpack", "rawequal", "rawget",
    "getmetatable", "setmetatable", "_VERSION",
};

///Libraries copied into each context, with the functions removed from them
static const char* const _lua_sandbox_libs[] = {
    LUA_STRLIBNAME, LUA_TABLIBNAME, LUA_MATHLIBNAME, LUA_BITLIBNAME, LUA_COLIBNAME,
};
static const char* const _lua_sandbox_removed_lib_functions[] = {
    LUA_STRLIBNAME ".dump",
};

inline int sandbox_readonly_newindex(lua_State* L) {
    return luaL_error(L, "attempt to modify a read-only table");
}

///rawset that refuses tables with a protected metatable (shared tables)
inline int sandbox_rawset(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    luaL_checkany(L, 2);
    luaL_checkany(L, 3);

    if (lua_getmetatable(L, 1)) {
        lua_pushliteral(L, "__metatable");
        lua_rawget(L, -2);
        const bool locked = !lua_isnil(L, -1);
        lua_pop(L, 2);
        if (locked)
            return luaL_error(L, "rawset: table is protected");
    }

    lua_settop(L, 3);
    lua_rawset(L, 1);
    return 1;
}

///Replace the table on top of the stack with a read-only proxy of it
inline void push_readonly_proxy(lua_State* L) {
    lua_createtable(L, 0, 0);               // T, P
    lua_createtable(L, 0, 3);               // T, P, mt
    lua_pushvalue(L, -3);
    lua_setfield(L, -2, _lua_parent_index_key);
    lua_pushcfunction(L, &sandbox_readonly_newindex);
    lua_setfield(L, -2, _lua_new_index_key);
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");
    lua_setmetatable(L, -2);                // T, P
    lua_remove(L, -2);                      // P
}

///Open the libraries and build the sandbox tables, called once per state
inline void sandbox_init_state(lua_State* L) {
    static const luaL_Reg libs[] = {
        { "", luaopen_base },               //also opens coroutine
        { LUA_TABLIBNAME, luaopen_table },
        { LUA_STRLIBNAME, luaopen_string },
        { LUA_MATHLIBNAME, luaopen_math },
        { LUA_BITLIBNAME, luaopen_bit },
        { LUA_JITLIBNAME, luaopen_jit },    //enables the JIT compiler, not exposed to scripts
    };
    for (const luaL_Reg& lib : libs) {
        lua_pushcfunction(L, lib.func);
        lua_pushstring(L, lib.name);
        lua_call(L, 1, 0);
    }

    //scripts can't reach the string metatable, its __index is the real string table
    lua_pushliteral(L, "");
    lua_getmetatable(L, -1);
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");
    lua_pop(L, 2);

    //shared base
    lua_createtable(L, 0, int(sizeof(_lua_sandbox_base_functions) / sizeof(*_lua_sandbox_base_functions)) + 1);
    for (const char* name : _lua_sandbox_base_functions) {
        lua_getfield(L, LUA_GLOBALSINDEX, name);
        lua_setfield(L, -2, name);
    }
    lua_pushcfunction(L, &sandbox_rawset);
    lua_setfield(L, -2, "rawset");
    int base_idx = luaL_ref(L, LUA_REGISTRYINDEX);
    DASSERT(base_idx == LUA_SANDBOX_BASE_INDEX);

    //library templates
    lua_createtable(L, 0, int(sizeof(_lua_sandbox_libs) / sizeof(*_lua_sandbox_libs)));
    for (const char* name : _lua_sandbox_libs) {
        lua_getfield(L, LUA_GLOBALSINDEX, name);
        DASSERT(lua_istable(L, -1));
        lua_createtable(L, 0, 0);
        lua_pushnil(L);
        while (lua_next(L, -3)) {
            lua_pushvalue(L, -2);
            lua_insert(L, -2);
            lua_rawset(L, -4);
        }
        lua_remove(L, -2);
        lua_setfield(L, -2, name);
    }
    for (coid::token path : _lua_sandbox_removed_lib_functions) {
        coid::token lib = path.cut_left('.');
        lua_getfield(L, -1, lib);
        lua_pushnil(L);
        lua_setfield(L, -2, path);
        lua_pop(L, 1);
    }
    int libs_idx = luaL_ref(L, LUA_REGISTRYINDEX);
    DASSERT(libs_idx == LUA_SANDBOX_LIBS_INDEX);
}

///Fill a new context table (at absolute index ctx) with its own library copies
inline void sandbox_init_context(lua_State* L, int ctx) {
    lua_rawgeti(L, LUA_REGISTRYINDEX, LUA_SANDBOX_LIBS_INDEX);
    lua_pushnil(L);
    while (lua_next(L, -2)) {               // libs, name, tmpl
        lua_createtable(L, 0, 0);           // libs, name, tmpl, copy
        lua_pushnil(L);
        while (lua_next(L, -3)) {
            lua_pushvalue(L, -2);
            lua_insert(L, -2);
            lua_rawset(L, -4);
        }
        lua_pushvalue(L, -3);
        lua_insert(L, -2);
        lua_rawset(L, ctx);                 // libs, name, tmpl
        lua_pop(L, 1);
    }
    lua_pop(L, 1);

    lua_pushvalue(L, ctx);
    lua_setfield(L, ctx, "_G");
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
class lua_state_wrap {
public:
    static lua_state_wrap* get_lua_state() {
        LOCAL_SINGLETON_DEF(lua_state_wrap) _state = new lua_state_wrap();
        return _state.get();
    }

    ~lua_state_wrap() {
        //_throw_fnc_handle.release();
        close_lua();
    }

    lua_State* get_raw_state() { return _L; }

    void close_lua() {
        if (_L) {
            lua_close(_L);
            _L = nullptr;
        }
    }

    ///Run a full GC cycle, not recommended for latency sensitive use (use gc_step)
    void collect_garbage()
    {
        lua_gc(_L, LUA_GCCOLLECT, 0);
    }

    ///Perform an incremental GC step, e.g. once per frame
    /// @param kb amount of work in KB of allocation to collect, 0 for a single basic step
    /// @return true if the step finished a GC cycle
    bool gc_step(uint kb = 0)
    {
        //the step moves the GC threshold, which would restart a stopped collector
        const bool stopped = !gc_is_running();
        const bool finished = lua_gc(_L, LUA_GCSTEP, int(kb)) != 0;
        if (stopped)
            gc_stop();
        return finished;
    }

    ///Set GC goal: allowed heap size relative to live data, in percent (default 200 = heap may grow to 2x)
    /// @return previous value
    /// @note LuaJIT GC pause
    int gc_set_goal(int percent) {
        return lua_gc(_L, LUA_GCSETPAUSE, percent);
    }

    ///Set GC step multiplier: pace of collection relative to allocation, in percent (default 200)
    /// @return previous value
    int gc_set_stepmul(int percent) {
        return lua_gc(_L, LUA_GCSETSTEPMUL, percent);
    }

    ///Set amount of allocation in KB between GC assists
    /// @return previous value
    /// @note Luau only, no effect with LuaJIT (returns 0)
    int gc_set_stepsize(int kb) {
        return 0;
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

private:
    lua_state_wrap() {
        _L = lua_open();

        lua_createtable(_L, 0, 0);
        lua_createtable(_L, 0, 1);
        lua_pushtoken(_L, "v");
        lua_setfield(_L, -2, "__mode");
        lua_setmetatable(_L, -2);
        int weak_register_idx = luaL_ref(_L, LUA_REGISTRYINDEX); // ensure the table for storing weak
        DASSERT(weak_register_idx == LUA_WEAK_REGISTRY_INDEX);   //references to be at index 1 in LUA_REGISTRYINDEX table

        //private metatable identifying pointer holders, hidden from getmetatable()
        lua_createtable(_L, 0, 3);
        lua_pushcfunction(_L, &lua_iref_release_callback);
        lua_setfield(_L, -2, _lua_gc_key);
        lua_pushcfunction(_L, &lua_cptr_holder_tostring);
        lua_setfield(_L, -2, "__tostring");
        lua_pushboolean(_L, 0);
        lua_setfield(_L, -2, "__metatable");
        int holder_metatable_idx = luaL_ref(_L, LUA_REGISTRYINDEX);
        DASSERT(holder_metatable_idx == LUA_CPTR_HOLDER_METATABLE_INDEX);


        //context metatable, __index set to the sandbox base below
        lua_createtable(_L, 0, 2);
        lua_pushboolean(_L, 0);
        lua_setfield(_L, -2, "__metatable");
        int context_metatable_idx = luaL_ref(_L, LUA_REGISTRYINDEX);
        DASSERT(context_metatable_idx == LUA_CONTEXT_MATETABLE_INDEX);

        lua_createtable(_L, 0, 1);
        lua_pushvalue(_L, LUA_GLOBALSINDEX);
        lua_setfield(_L, -2, _lua_parent_index_key);
        const int interface_metatable_register_idx = luaL_ref(_L, LUA_REGISTRYINDEX);
        DASSERT(interface_metatable_register_idx == LUA_INTERFACE_METATABLE_REGISTER_INDEX);

        sandbox_init_state(_L);

        lua_rawgeti(_L, LUA_REGISTRYINDEX, LUA_CONTEXT_MATETABLE_INDEX);
        lua_rawgeti(_L, LUA_REGISTRYINDEX, LUA_SANDBOX_BASE_INDEX);
        lua_setfield(_L, -2, _lua_parent_index_key);
        lua_pop(_L, 1);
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
        sandbox_init_context(_L, lua_gettop(_L));

        lua_pushcfunction(_L, &script_implements);
        lua_pushvalue(_L, -2);
        lua_setfenv(_L, -2);
        lua_setfield(_L, -2, _lua_implements_fn_name);

        lua_pushcfunction(_L, &script_implements_as);
        lua_pushvalue(_L, -2);
        lua_setfenv(_L, -2);
        lua_setfield(_L, -2, _lua_implements_as_fn_name);

        lua_pushcfunction(_L, &ctx_log);
        lua_pushvalue(_L, -2);
        lua_setfenv(_L, -2);
        lua_setfield(_L, -2, _lua_log_key);

        lua_pushcfunction(_L, &ctx_query_interface);
        lua_pushvalue(_L, -2);
        lua_setfenv(_L, -2);
        lua_setfield(_L, -2, _lua_query_interface_key);

        lua_pushcfunction(_L, &ctx_include);
        lua_pushvalue(_L, -2);
        lua_setfenv(_L, -2);
        lua_setfield(_L, -2, _lua_include_key);

        set_ref();
    };

    /*lua_context(const lua_context& ctx)
    {
        _L = ctx._L;
        _lua_handle = ctx._lua_handle;
    }*/

    ~lua_context()
    {
        //lua_gc(_L, LUA_GCCOLLECT, 0);
    };

    void debug_print()
    {
        push_ref();
        debug_print_stack(_L);
        lua_pop(_L, 1);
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
            lua_Integer index = lua_tointeger(L, -1);
            result << "\t" << index << ": ";
            lua_pop(L, 1);

            if (index == LUA_INTERFACE_METATABLE_REGISTER_INDEX)
            {
                result << "LUA_INTERFACE_METATABLE_REGISTER_INDEX";
            }
            else if (index == LUA_WEAK_REGISTRY_INDEX)
            {
                result << "LUA_WEAK_REGISTRY_INDEX";
            }
            else if (index == LUA_CONTEXT_MATETABLE_INDEX)
            {
                result << "LUA_CONTEXT_MATETABLE_INDEX";
            }
            else if (index == LUA_CPTR_HOLDER_METATABLE_INDEX)
            {
                result << "LUA_CPTR_HOLDER_METATABLE_INDEX";
            }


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
inline void load_script(const iref<registry_handle>& context, const coid::token& script_code, const coid::token& script_path) {
    if (context.is_empty() || context->is_empty()) {
        throw coid::exception("Can't load script without context!");
    }

    lua_State* L = context->get_state();

#ifdef _DEBUG
    const int stack_top = lua_gettop(L);
#endif

    //only source code, precompiled bytecode isn't verified by the loader
    if (script_code.first_char() == 27) {   //ESC, first byte of bytecode signatures
        throw coid::exception() << script_path << ": binary chunks are not allowed";
    }

    int res = luaL_loadbuffer(L, script_code._ptr, script_code.len(), script_path);
    if (res != 0) {
        throw_lua_error(L, script_path);
    }

    context->push_ref();

    lua_setfenv(L, -2);

    res = lua_pcall(L, 0, 0, 0);
    if (res != 0) {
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
        if (0)
        {
            debug_print_stack(L);
        }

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

        load_script(context_weak, script_path);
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

// /// @brief Wrap data host object to a LUA object handle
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

/*
//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

inline bool push_interface(lua_State* L, const iref<registry_handle>& ref)
{
    iref<registry_handle> handle = wrap_interface(ref.get(), ifc->_context);
    if (handle.is_empty()) {
        lua_pushnil(L);
    }
    else {
        handle->push_ref();
    }
}*/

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


#endif //__INTERGEN_IFC_LUA_H__
