#pragma once

//the Lua runtime: ifc.luau.h when included before (Luau bindings), ifc.lua.h (LuaJIT) otherwise
#ifndef COMM_INTERGEN_LUAU
#include "../intergen/ifc.lua.h"
#endif
#include "fmtstream.h"
#include "metastream.h"
#include "../str.h"
#include "../retcodes.h"
#include "luau_vector_registry.h"

COID_NAMESPACE_BEGIN

#define LUASTREAMER_STRINGIFY_DEFINE_ARG(arg) #arg

#ifdef COMM_INTERGEN_LUAU
static_assert(sizeof(LUA_VECTOR_TYPE) == sizeof(float), "luau_vector_registry types expect float vector components");

///@return Luau vector component index for a struct member name, -1 if not a component
inline int luau_vector_component(const token& name) {
    if (name.len() != 1)
        return -1;
    const char c = name[0];
    const int i = c == 'w' ? 3 : c - 'x';
    return i >= 0 && i < LUA_VECTOR_SIZE ? i : -1;
}
#endif

class fmtstream_lua_capi : public fmtstream
{
protected:
    struct stack_entry {
        enum class operation_enum : uint8
        {
            read_array_bit =    1 << 0,
            write_array_bit =   1 << 1,
            read_struct_bit =   1 << 2,
            write_struct_bit =  1 << 3,
            read_key_val_bit =  1 << 4,
            write_key_val_bit = 1 << 5,
            read_vector_bit =   1 << 6,         //< registered struct read from a Luau vector
            write_vector_bit =  1 << 7          //< registered struct written as a Luau vector
        };

        int _array_index;

        union
        {
            struct {
                bool _read_array : 1;
                bool _write_array : 1;
                bool _read_struct : 1;
                bool _write_struct : 1;
                bool _read_key_val : 1;
                bool _write_key_val : 1;
                bool _read_vector : 1;
                bool _write_vector : 1;
            };

            uint8 _bits;
        };

        explicit stack_entry(int idx, operation_enum operation)
            : _array_index(idx)
            , _bits(static_cast<uint8>(operation))
        {
            DASSERT(coid::population_count(static_cast<uint32>(_bits)) == 1);
        };
        stack_entry(const stack_entry&) = delete;
        stack_entry& operator=(const stack_entry&) = delete;
    };

    lua_State * _state;
    int _init_stack_size;
    bool _read_as_queue;

    dynarray32<stack_entry> _stack;

#ifdef COMM_INTERGEN_LUAU
    //components of the vector being written (vectors don't nest)
    float _vec[4] = {};
    int _vec_component = -1;
#endif
public:
    fmtstream_lua_capi()
        : _state(0)
        , _stack(32)
        , _read_as_queue(false)
    {
    };

    fmtstream_lua_capi(lua_State * L, bool read_as_queue = false)
        : _stack(32)
        , _read_as_queue(read_as_queue)
    {
        reset(L);
    };

    ~fmtstream_lua_capi() {
    };

    void reset(lua_State * L) {
        DASSERT(L);
        _state = L;
        _init_stack_size = lua_gettop(_state);
        _stack.reset();
    }

    lua_State * get_cur_state() { return _state; }

    virtual token fmtstream_name() override { return "fmtstream_lua_capi"; }

    ///Called to provide prefix for error reporting
    virtual void fmtstream_file_name(const token& file_name) override {};

    virtual void on_exception_throw() override
    {
        if (0)
        {
            ::lua::debug_print_stack(_state);
        }

        int key_val_count = 0;
        int current_lua_stack_size = lua_gettop(_state);
        for (stack_entry& e : _stack)
        {
            if (e._read_key_val)
            {
                key_val_count++;
            }
        }

        lua_pop(_state, key_val_count);

        DASSERT(_init_stack_size == (current_lua_stack_size - key_val_count));

        _stack.reset();
    }

    void acknowledge(bool eat = false) override
    {
         DASSERT(_stack.size() == 0);
        _stack.reset();
    }

    void flush() override
    {
        DASSERT(_stack.size()==0);
        _stack.reset();
    }


    ////////////////////////////////////////////////////////////////////////////////
    opcd write_key(const token& key, int kmember) override
    {
#ifdef COMM_INTERGEN_LUAU
        if (_stack.last() && _stack.last()->_write_vector) {
            _vec_component = luau_vector_component(key);
            return _vec_component < 0
                ? ersSYNTAX_ERROR "vector struct member is not a vector component"
                : ersNOERR;
        }
#endif
        lua_pushtoken(_state,key);
        return 0;
    }

    opcd read_key(charstr& key, int kmember, const token& expected_key) override
    {
#ifdef COMM_INTERGEN_LUAU
        if (_stack.last() && _stack.last()->_read_vector) {
            const int c = luau_vector_component(expected_key);
            if (c < 0)
                return ersNO_MORE;  //not a component, member gets its default

            lua_pushnumber(_state, lua_tovector(_state, -1)[c]);
            new(_stack.add_uninit()) stack_entry(-1, stack_entry::operation_enum::read_key_val_bit);
            key = expected_key;
            return ersNOERR;
        }
#endif
        lua_pushtoken(_state, expected_key);
        lua_gettable(_state, -2);

        if(0)
        {
            ::lua::debug_print_stack(_state);
        }

        if (lua_isnil(_state, -1)) {
            lua_pop(_state, 1); // pop nil
            return ersNO_MORE;
        }
        else
        {
            new(_stack.add_uninit()) stack_entry(-1, stack_entry::operation_enum::read_key_val_bit);
        }

        key = expected_key;
        return ersNOERR;
    }

    ////////////////////////////////////////////////////////////////////////////////
    opcd write(const void* p, type t) override
    {
        if (t.is_array_start())
        {
            if (t.type != type::T_KEY && t.type != type::T_CHAR && t.type != type::T_BINARY) {
                int array_len = (int)t.get_count(p);
                array_len = (array_len == -1) ? 0 : array_len;
                DASSERT(array_len >= 0);
                lua_createtable(_state, array_len, 0);
                new (_stack.add_uninit())stack_entry(0, stack_entry::operation_enum::read_array_bit);
            }

            return 0;
        }
        else if (t.is_array_end())
        {
            if (t.type != type::T_KEY && t.type != type::T_CHAR && t.type != type::T_BINARY) {
                DASSERT(_stack.last() && _stack.last()->_read_array);
                _stack.pop();
            }
            else {
                return 0;
            }
        }
        else if (t.type == type::T_STRUCTEND)
        {
#ifdef COMM_INTERGEN_LUAU
            if (_stack.last() && _stack.last()->_write_vector) {
                _stack.pop();
#if LUA_VECTOR_SIZE == 4
                lua_pushvector(_state, _vec[0], _vec[1], _vec[2], _vec[3]);
#else
                lua_pushvector(_state, _vec[0], _vec[1], _vec[2]);
#endif
            }
            else
#endif
            {
                DASSERT(_stack.last() && _stack.last()->_write_struct);
                _stack.pop();
            }
        }
#ifdef COMM_INTERGEN_LUAU
        else if (t.type == type::T_STRUCTBGN && p
            && luau_vector_registry::get().is_vector(*static_cast<const token*>(p)))
        {
            //members are collected and the vector pushed at the struct end
            DASSERT(!(_stack.last() && _stack.last()->_write_vector));
            _vec[0] = _vec[1] = _vec[2] = _vec[3] = 0;
            _vec_component = -1;
            new (_stack.add_uninit())stack_entry(0, stack_entry::operation_enum::write_vector_bit);
            return 0;
        }
        else if (_stack.last() && _stack.last()->_write_vector)
        {
            //vector component
            float v;
            if (t.type == type::T_FLOAT)
                v = t.get_size() == 4 ? *(const float*)p : float(*(const double*)p);
            else if (t.type == type::T_INT && t.get_size() == 4)
                v = float(*(const int32*)p);
            else if (t.type == type::T_UINT && t.get_size() == 4)
                v = float(*(const uint32*)p);
            else
                return ersSYNTAX_ERROR "unsupported vector component type";

            DASSERT(_vec_component >= 0);
            _vec[_vec_component] = v;
            return 0;
        }
#endif
        else if (t.type == type::T_STRUCTBGN)
        {
            lua_newtable(_state);
            new (_stack.add_uninit())stack_entry(0, stack_entry::operation_enum::write_struct_bit);

            return 0;
        }
        else
        {
            switch (t.type)
            {
            case type::T_INT:
                switch (t.get_size())
                {
                case 1: lua_pushnumber(_state, lua_Number(*(int8*)p)); break;
                case 2: lua_pushnumber(_state, lua_Number(*(int16*)p)); break;
                case 4: lua_pushnumber(_state, lua_Number(*(int32*)p)); break;
                case 8: lua_pushnumber(_state, lua_Number(*(int64*)p)); break;
                }
                break;

            case type::T_UINT:
                switch (t.get_size())
                {
                case 1: lua_pushnumber(_state, lua_Number(*(uint8*)p)); break;
                case 2: lua_pushnumber(_state, lua_Number(*(uint16*)p)); break;
                case 4: lua_pushnumber(_state, lua_Number(*(uint32*)p)); break;
                case 8: lua_pushnumber(_state, lua_Number(*(uint64*)p)); break;
                }
                break;

            case type::T_VERSIONID:
                lua_pushnumber(_state, lua_Number(*reinterpret_cast<const double*>(p)));
                break;

            case type::T_CHAR: {

                if (!t.is_array_element()) {
                    lua_pushlstring(_state, (char*)p,1);
                }
                else {
                    DASSERT(0); //should not get here - optimized in write_array
                }

            } break;

                /////////////////////////////////////////////////////////////////////////////////////
            case type::T_FLOAT:
                switch (t.get_size()) {
                case 4: lua_pushnumber(_state, *(float*)p); break;
                case 8: lua_pushnumber(_state, *(double*)p); break;
                }
                break;

                /////////////////////////////////////////////////////////////////////////////////////
            case type::T_BOOL:
                lua_pushboolean(_state, *(bool*)p);
                break;
                /////////////////////////////////////////////////////////////////////////////////////
            case type::T_TIME: {
            } break;

                /////////////////////////////////////////////////////////////////////////////////////
            case type::T_ANGLE: {
            } break;

                /////////////////////////////////////////////////////////////////////////////////////
            case type::T_ERRCODE:
            {
            }
            break;

            /////////////////////////////////////////////////////////////////////////////////////
            case type::T_BINARY: {
            } break;

            case type::T_COMPOUND:
                break;

            default: return ersSYNTAX_ERROR "unknown type"; break;
            }
        }

        if (_stack.last() && _stack.last()->_write_struct) {
            lua_settable(_state, -3);
        }

        return 0;
    }


    /////////////////////////////////////////////////////////////////////////////////////////////////////
    opcd read(void* p, type t) override
    {
        opcd e = 0;
        if (t.is_array_start())
        {
            if (t.type == type::T_BINARY) {
                DASSERT(0);
            }
            else if (t.type == type::T_CHAR) {
                token tok = lua_totoken(_state, -1);

                if (tok.ptr() == nullptr)
                {
                    e = ersSYNTAX_ERROR "expected string";
                }
                else
                {
                    t.set_count(tok.len(), p);
                }
            }
            else if (t.type == type::T_KEY) {
                DASSERT(0);
            }
            else
            {
                if (lua_istable(_state, -1))
                {
                    new (_stack.add_uninit()) stack_entry(0, stack_entry::operation_enum::read_array_bit);
                    size_t len = lua_objlen(_state, -1);
                    t.set_count(len, p);
                }
                else
                {
                    e = ersSYNTAX_ERROR "expected array";
                }
            }
        }
        else if (t.is_array_end())
        {
            if (t.type != type::T_CHAR)
            {
                DASSERT(_stack.last() && _stack.last()->_read_array);
                _stack.pop();
            }

            if (_stack.last() && _stack.last()->_read_key_val) // this is only needed when reading string or array member of compound
            {
                lua_pop(_state, 1);
                _stack.pop();
            }
        }
        else if (t.type == type::T_STRUCTEND)
        {
            DASSERT(_stack.last()->_read_struct || _stack.last()->_read_vector);
            _stack.pop();

            if (_stack.last() && _stack.last()->_read_key_val) // this is only needed when reading string compound member of other compound
            {
                lua_pop(_state, 1);
                _stack.pop();
            }
        }
        else if (t.type == type::T_STRUCTBGN)
        {
            if (lua_istable(_state, -1))
            {
                new (_stack.add_uninit()) stack_entry(-1, stack_entry::operation_enum::read_struct_bit);
            }
#ifdef COMM_INTERGEN_LUAU
            else if (lua_isvector(_state, -1) && p
                && luau_vector_registry::get().is_vector(*static_cast<const token*>(p)))
            {
                new (_stack.add_uninit()) stack_entry(-1, stack_entry::operation_enum::read_vector_bit);
            }
#endif
            else
            {
                e = ersSYNTAX_ERROR "expected object";
            }
        }
        else
        {
            switch (t.type)
            {
            case type::T_INT:
            {
                if (lua_isnumber(_state, -1)) {
                    switch (t.get_size())
                    {
                    case 1: (*(int8*)p) = static_cast<int8>(lua_tonumber(_state, -1)); break;
                    case 2: (*(int16*)p) = static_cast<int16>(lua_tonumber(_state, -1)); break;
                    case 4: (*(int32*)p) = static_cast<int32>(lua_tonumber(_state, -1)); break;
                    case 8: (*(int64*)p) = static_cast<int64>(lua_tonumber(_state, -1)); break;
                    }
                }
                else {
                    e = ersSYNTAX_ERROR "expected number";
                }
            }
            break;

            case type::T_VERSIONID:
            case type::T_UINT:
            {
                if (lua_isnumber(_state, -1)) {
                    switch (t.get_size())
                    {
                    case 1: (*(uint8*)p) = static_cast<uint8>(lua_tonumber(_state, -1)); break;
                    case 2: (*(uint16*)p) = static_cast<uint16>(lua_tonumber(_state, -1)); break;
                    case 4: (*(uint32*)p) = static_cast<uint32>(lua_tonumber(_state, -1)); break;
                    case 8: (*(uint64*)p) = static_cast<uint64>(lua_tonumber(_state, -1)); break;
                    }
                }
                else {
                    e = ersSYNTAX_ERROR "expected number";
                }
            }
            break;

            case type::T_KEY:
                return ersUNAVAILABLE;// "should be read as array";
                break;

            case type::T_CHAR:
            {
                if (!t.is_array_element())
                {
                    if (!lua_isnumber(_state, -1) && lua_isstring(_state, -1)) {
                        size_t str_len = 0;
                        const char* str = lua_tolstring(_state, -1, &str_len);
                        *(char*)p = str_len ? *str : 0;
                    }
                    else {
                        e = ersSYNTAX_ERROR "expected string";
                    }
                }
                else
                    //this is optimized in read_array(), non-continuous containers not supported
                    e = ersNOT_IMPLEMENTED;
            }
            break;

            case type::T_FLOAT:
            {
                if (lua_isnumber(_state, -1)) {
                    switch (t.get_size())
                    {
                    case 4: (*(float*)p) = static_cast<float>(lua_tonumber(_state, -1)); break;
                    case 8: (*(double*)p) = static_cast<double>(lua_tonumber(_state, -1)); break;
                    }
                }
                else {
                    e = ersSYNTAX_ERROR "expected number";
                }
            }
            break;

            /////////////////////////////////////////////////////////////////////////////////////
            case type::T_BOOL: {
                if (lua_isboolean(_state, -1)) {
                    *(bool*)p = lua_toboolean(_state, -1) != 0;
                }
                else {
                    e = ersSYNTAX_ERROR "expected boolean";
                }
            } break;

                /////////////////////////////////////////////////////////////////////////////////////
            case type::T_TIME: {
                if (lua_isnumber(_state, -1)) {
                    *(timet*)p = timet(static_cast<int64>(lua_tonumber(_state, -1)));
                }
                else {
                    e = ersSYNTAX_ERROR "expected time";
                }
            } break;

                /////////////////////////////////////////////////////////////////////////////////////
            case type::T_ANGLE: {
                if (lua_isnumber(_state, -1)) {
                    *(double*)p = static_cast<double>(lua_tonumber(_state, -1));
                }
                else {
                    e = ersSYNTAX_ERROR "expected angle";
                }
            } break;

                /////////////////////////////////////////////////////////////////////////////////////
            case type::T_ERRCODE: {
                int64 v;

                if (lua_isnumber(_state, -1)) {
                    v = static_cast<int64>(lua_tonumber(_state, -1));
                    opcd ec;
                    ec.set(uint(v));
                    *(opcd*)p = ec;
                }
                else {
                    e = ersSYNTAX_ERROR "expected number";
                }
            } break;

                /////////////////////////////////////////////////////////////////////////////////////
            case type::T_BINARY: {
                /*try {
                v8::String::Utf8Value str(_top->value);
                token tok(*str, str.length());

                uints i = charstrconv::hex2bin(tok, p, t.get_size(), ' ');
                if (i>0)
                return ersMISMATCHED "not enough array elements";
                tok.skip_char(' ');
                if (!tok.is_empty())
                return ersMISMATCHED "more characters after array elements read";
                }
                catch (v8::Exception) {
                return ersSYNTAX_ERROR "expected hex string";
                }*/
            } break;


                /////////////////////////////////////////////////////////////////////////////////////
            case type::T_COMPOUND:
                break;


            default:
                e = ersSYNTAX_ERROR "unknown type";
                break;
            }

            if (_stack.last() && _stack.last()->_read_key_val)
            {
                _stack.pop();
                lua_pop(_state, 1);
            }
        }

        return e;
    }

    virtual opcd write_array_separator(type t, uchar end) override
    {
        if (t.is_next_array_element()) {
            DASSERT(_stack.last());
            stack_entry * cur = _stack.last();
            cur->_array_index++;
            lua_rawseti(_state, -2, cur->_array_index);
        }

        return 0;
    }

    virtual opcd read_array_separator(type t) override
    {
        stack_entry* cur = _stack.last();
        DASSERT(cur->_read_array);
        cur->_array_index++;
        lua_rawgeti(_state, -1, cur->_array_index);
        if (lua_isnil(_state, -1)) {
            lua_pop(_state, 1);
            return ersNO_MORE;
        }
        else
        {
            new (_stack.add_uninit())stack_entry(-1, stack_entry::operation_enum::read_key_val_bit);
        }

        return 0;
    }

    virtual opcd write_array_content(binstream_container_base& c, uints* count, metastream* m) override
    {

        if (0)
        {
            ::lua::debug_print_stack(_state);
        }

        opcd e;
        type t = c._type;
        uints n = c.count();

        if (t.type != type::T_CHAR  && t.type != type::T_BINARY)
            return write_compound_array_content(c, count, m);

        if (c.is_continuous() && n != UMAXS)
        {
            token tok;

            if (t.type == type::T_BINARY) {
                _bufw.reset();
                e = write_binary(c.extract(n), n);
                tok = _bufw;
            }
            else {
                tok.set((const char*)c.extract(n), n);
            }

            if (e == ersNOERR)
            {
                lua_pushtoken(_state, tok);

                if (_stack.last() && _stack.last()->_write_struct)
                {
                    lua_settable(_state, -3);
                }
            }
        }
        else {
            RASSERT(0); //non-continuous string containers not supported here
            e = ersNOT_IMPLEMENTED;
        }


        return e;
    }

    virtual opcd read_array_content(binstream_container_base& c, uints n, uints* count, metastream* m) override
    {
        opcd e = 0;

        type t = c._type;

        if (t.type != type::T_CHAR  &&  t.type != type::T_BINARY) {
            size_t na = lua_objlen(_state,-1);

            if (n == UMAXS)
                n = na;
            else if (n != na)
                return ersMISMATCHED "array size";

            return read_compound_array_content(c, n, count, m);
        }

        if (0)
        {
            ::lua::debug_print_stack(_state);
        }

        token tok = lua_totoken(_state, -1);

        if (t.type == type::T_BINARY)
            e = read_binary(tok, c, n, count, nullptr);
        else
        {
            if (n != UMAXS  &&  n != tok.len())
                e = ersMISMATCHED "array size";
            else if (c.is_continuous())
            {
                xmemcpy(c.insert(n, nullptr), tok.ptr(), tok.len());

                *count = tok.len();
            }
            else
            {
                const char* p = tok.ptr();
                uints nc = tok.len();
                for (; nc>0; --nc, ++p)
                    *(char*)c.insert(1, nullptr) = *p;

                *count = nc;
            }
        }

        return e;
    }
};

struct lua_streamer_context {
    metastream meta;
    fmtstream_lua_capi fmt_lua;
    ::lua::registry_handle* _context = nullptr;

    lua_streamer_context() {
        meta.bind_formatting_stream(fmt_lua);
    }

    ~lua_streamer_context() {
        meta.stream_reset(true,false);
    }

    void set_context(::lua::registry_handle* context) {
        meta.stream_reset(true, false);
        _context = context;
        fmt_lua.reset(_context->get_state());
    }

    void reset()
    {
        meta.stream_reset(true, false);
        fmt_lua.reset(_context->get_state());
    }

    lua_State * get_cur_state() { return fmt_lua.get_cur_state(); }
};

template<class T>
void check_type_and_throw(lua_State* L)
{
    bool result = 0;

    if constexpr (
        std::is_same<T, int8>::value ||
        std::is_same<T, int16>::value ||
        std::is_same<T, int32>::value ||
        std::is_same<T, int64>::value ||
        std::is_same<T, uint8>::value ||
        std::is_same<T, uint16>::value ||
        std::is_same<T, uint32>::value ||
        std::is_same<T, uint64>::value ||
        std::is_same<T, long>::value ||
        std::is_same<T, ulong>::value
        )
    {
        result = lua_isinteger(L, -1) != 0;
    }
    else if constexpr (
        std::is_same<T, float>::value ||
        std::is_same<T, double>::value
    )
    {
        result = lua_isnumber(L, -1) != 0;
    }
    else if constexpr (std::is_same<T, bool>::value)
    {
        result = lua_isboolean(L, -1);
    }
    else
    {
        DASSERT(0 && "not primitive type souldn't get here!!");
    }

    if (result == 0)
    {
        if (lua_isnoneornil(L, -1))
        {
            throw coid::exception("Nil on the top of the stack!(Undefined variable as argument used?)");
        }
        else
        {
            throw coid::exception("Value of wrong type on the top of the lua stack!");
        }
    }
}

template<class T>
class lua_streamer {
public:
    static void to_lua(const T* val)
    {
        to_lua(*val);
    }
    static void to_lua(const T& val) {
        auto& streamer = THREAD_SINGLETON(lua_streamer_context);
        lua_State* L = streamer.get_cur_state();

        if constexpr (
            std::is_same<T, int8>::value ||
            std::is_same<T, int16>::value ||
            std::is_same<T, int32>::value ||
            std::is_same<T, int64>::value ||
            std::is_same<T, uint8>::value ||
            std::is_same<T, uint16>::value ||
            std::is_same<T, uint32>::value ||
            std::is_same<T, uint64>::value ||
            std::is_same<T, long>::value ||
            std::is_same<T, ulong>::value
            )
        {
            lua_pushnumber(L, static_cast<lua_Number>(val));     //lua_Integer is 32-bit in Luau
        }
        else if constexpr (
            std::is_same<T, float>::value ||
            std::is_same<T, double>::value
            )
        {
            lua_pushnumber(L, static_cast<lua_Number>(val));
        }
        else if constexpr (std::is_same<T, bool>::value)
        {
            lua_pushboolean(L, val);
        }
        else if constexpr (std::is_base_of_v<coid::versionid, T>)
        {
            lua_pushnumber(L, static_cast<lua_Number>(*reinterpret_cast<const double*>(&val)));
        }
        else
        {
            streamer.meta.xstream_out(val);
        }
    };
    static void from_lua(T& val) {
        auto& streamer = THREAD_SINGLETON(lua_streamer_context);

        lua_State* L = streamer.get_cur_state();

        if constexpr (
            std::is_same<T, int8>::value ||
            std::is_same<T, int16>::value ||
            std::is_same<T, int32>::value ||
            std::is_same<T, int64>::value ||
            std::is_same<T, uint8>::value ||
            std::is_same<T, uint16>::value ||
            std::is_same<T, uint32>::value ||
            std::is_same<T, uint64>::value ||
            std::is_same<T, long>::value ||
            std::is_same<T, ulong>::value
            )
        {
            check_type_and_throw<T>(L);
            val = static_cast<T>(static_cast<int64>(lua_tonumber(L, -1)));
        }
        else if constexpr (
            std::is_same<T, float>::value ||
            std::is_same<T, double>::value
        )
        {
            check_type_and_throw<T>(L);
            val = static_cast<T>(lua_tonumber(L, -1));
        }
        else if constexpr (std::is_same<T, bool>::value)
        {
            check_type_and_throw<T>(L);
            val = lua_toboolean(L, -1) != 0;
        }
        else if constexpr (std::is_base_of_v<coid::versionid, T>)
        {
            check_type_and_throw<double>(L);
            const lua_Number lval = static_cast<double>(lua_tonumber(L, -1));
            val =  *reinterpret_cast<const T*>(&lval);
        }
        else
        {
            streamer.reset();
            streamer.meta.xstream_in(val);
        }
    };
};

template<class T>
class lua_streamer<iref<T>> {
public:
    static void to_lua(const iref<T>& val)
    {
        typedef iref<::lua::registry_handle>(*ifc_create_wrapper_fn)(T*, iref<lua::registry_handle>);
        auto& streamer = THREAD_SINGLETON(lua_streamer_context);

        if (val.is_set())
        {
            ::lua::wrap_interface(val.get(), iref<::lua::registry_handle>(streamer._context))->push_ref();
        }
        else
        {
            lua_pushnil(streamer.get_cur_state());
        }
        //reinterpret_cast<ifc_create_wrapper_fn>(val->intergen_wrapper(T::IFC_BACKEND_LUA))(val.get(), context)->get_ref();
    };

    static void from_lua(iref<T>& val)
    {
        auto& streamer = THREAD_SINGLETON(lua_streamer_context);
        lua_State * L = streamer.get_cur_state();
        val = ::lua::unwrap_interface<T>(L);
        lua_pop(L, 1);
    };
};

template<class T>
class lua_streamer<coref<T>> {
public:

    static void to_lua(const coref<T>& val)
    {
        auto& streamer = THREAD_SINGLETON(lua_streamer_context);

        ::lua::wrap_data_interface(val, token::clean_type_name<T>(), iref<::lua::registry_handle>(streamer._context))->push_ref();
        //TODO
    };

    static void from_lua(coref<T>& val)
    {
        //TODO
    };
};


//#define LUA_FAST_STREAMER(CTYPE,LTOPREFIX,LTYPE)                                                            \
//template<>                                                                                                  \
//class lua_streamer<CTYPE>{                                                                                  \
//public:                                                                                                     \
//    static void to_lua(const CTYPE& val) {                                                                  \
//        auto& streamer = THREAD_SINGLETON(lua_streamer_context);                                            \
//        lua_State * L = streamer.get_cur_state();                                                           \
//        lua_push##LTOPREFIX(L,static_cast<lua_##LTYPE>(val));                                               \
//    }                                                                                                       \
//    static void to_lua(const CTYPE* val) {                                                                  \
//        auto& streamer = THREAD_SINGLETON(lua_streamer_context);                                            \
//        lua_State * L = streamer.get_cur_state();                                                           \
//        if (val) lua_push##LTOPREFIX(L,static_cast<lua_##LTYPE>(*val));                                     \
//        else lua_pushnil(L);                                                                                \
//    }                                                                                                       \
//                                                                                                            \
//    static void from_lua(CTYPE& val){                                                                       \
//        auto& streamer = THREAD_SINGLETON(lua_streamer_context);                                            \
//        lua_State * L = streamer.get_cur_state();                                                           \
//        if(!lua_is##LTOPREFIX(L,-1))                                                                        \
//        {                                                                                                   \
//            if (lua_isnoneornil(L, -1))                                                                     \
//            {                                                                                               \
//                throw coid::exception("Nil on the top of the stack!(Undefined variable as argument used?)");\
//            }                                                                                               \
//            else                                                                                            \
//            {                                                                                               \
//                throw coid::exception("Value of wrong type on the top of the lua stack!"                    \
//                    " Can't convert to "LUASTREAMER_STRINGIFY_DEFINE_ARG(CTYPE)"!");                        \
//            }                                                                                               \
//        }                                                                                                   \
//        val = static_cast<CTYPE>(lua_to##LTOPREFIX(L,-1));                                                  \
//    }                                                                                                       \
//}
//
//LUA_FAST_STREAMER(int8, integer, Integer);
//LUA_FAST_STREAMER(int16, integer, Integer);
//LUA_FAST_STREAMER(int32, integer, Integer);
//LUA_FAST_STREAMER(int64, integer, Integer);     //can lose data in conversion
//
//LUA_FAST_STREAMER(uint8, integer, Integer);
//LUA_FAST_STREAMER(uint16, integer, Integer);
//LUA_FAST_STREAMER(uint32, integer, Integer);
//LUA_FAST_STREAMER(uint64, integer, Integer);    //can lose data in conversion
//
//LUA_FAST_STREAMER(long, integer, Integer);
//LUA_FAST_STREAMER(ulong, integer, Integer);
//
//LUA_FAST_STREAMER(float, number, Number);
//LUA_FAST_STREAMER(double, number, Number);
//
//template<>
//class lua_streamer<bool> {
//public:
//    static void to_lua(const bool val) {
//        auto& streamer = THREAD_SINGLETON(lua_streamer_context);
//            lua_State * L = streamer.get_cur_state();
//            lua_pushboolean(L, static_cast<lua_Integer>(val));
//    }
//    static void to_lua(const bool* val) {
//        auto& streamer = THREAD_SINGLETON(lua_streamer_context);
//        lua_State * L = streamer.get_cur_state();
//        if (val) lua_pushboolean(L, static_cast<lua_Integer>(*val));
//        else lua_pushnil(L);
//    }
//    static void from_lua(bool& val) {
//        auto& streamer = THREAD_SINGLETON(lua_streamer_context);
//        lua_State* L = streamer.get_cur_state();
//        if (!lua_isboolean(L, -1))
//        {
//            if (lua_isnoneornil(L, -1))
//            {
//                throw coid::exception("Nil on the top of the stack!(Undefined variable as argument used?)");
//            }
//            else
//            {
//                throw coid::exception("Value of wrong type on the top of the lua stack! Can't convert to boolean!");
//            }
//        }
//        val = lua_toboolean(L, -1) != 0;
//    }
//};

template<class T>
inline void from_lua(T& v) {
    lua_streamer<T>::from_lua(v);
}


template<class T>
inline void from_lua (threadcached<T>& tc) {
    lua_streamer<typename threadcached<T>::storage_type>::from_lua(*tc);
}

template<class T>
inline void to_lua(const T& v) {
    lua_streamer<T>::to_lua(v);
}

/*
template<class T>
inline void from_lua<iref<T>>(iref<T>& ref) {
    lua_State * L = context->get_state();
    if (lua_isnil(L, -1)) {
        ref = nullptr;
        return;
    }

    if (lua_istable(L, -1) || !lua_hasfield(L, -1, ::lua::_lua_cthis_key)) {
        throw coid::exception("Object on the top of the stack is not LUA class instance!");
    }

    ref = reinterpret_cast<T*>(*static_cast<size_t*>(lua_touserdata(L, -1)));
}

template<class T>
inline void to_lua<iref<T>>(const iref<T>& ref) {
    typedef ifc_create_wrapper_fn(const iref<T>& ref, iref<lua::registry_handle> context);
    reinterpret_cast<ifc_create_wrapper_fn>(ref->itergern_wrapper(IFC_BACKEND_LUA))(ref, context)->get_ref();
}*/



COID_NAMESPACE_END