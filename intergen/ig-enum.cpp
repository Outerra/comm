
//Enum extraction from the interface header and the headers it includes
//
//Headers are tokenized without preprocessing: all #include directives are followed
// (including those in inactive #if branches), quoted ones relative to the including file,
// then via the include directories passed with -I, then via the ancestor directories
// of the root files. Includes that can't be found (system headers) are silently skipped.
//
//The scanner tracks namespaces and class scopes to build fully qualified enum names,
// collects enumerators with their doc comments and evaluates the value expressions.

#include "ig.h"

#include "../dir.h"
#include "../local.h"
#include "../hash/hashmap.h"
#include "../hash/hashset.h"

#include <cctype>

namespace {

static bool is_ident_char(char c) {
    return ::isalnum((unsigned char)c) || c == '_' || (unsigned char)c >= 0x80;
}

///Append name to a qualified name
static charstr& append_qualified(charstr& q, const token& name) {
    if (q)
        q << "::"_T;
    return q << name;
}

///Join the first n scope names
static charstr join(const dynarray<charstr>& parts, uints n) {
    charstr r;
    for (uints i = 0; i < n && i < parts.size(); ++i)
        if (parts[i])
            append_qualified(r, parts[i]);
    return r;
}

static void split_qualified(token s, dynarray<charstr>& out) {
    while (s) {
        token part = s.cut_left("::"_T, false);
        if (part)
            *out.add() = part;
    }
}

static token trim(token s) {
    static constexpr token spaces = " \t\r\n\f\v"_T;
    return s.skip_ingroup(spaces).trim_ingroup(spaces);
}

////////////////////////////////////////////////////////////////////////////////
struct tok_t
{
    enum kind_t : uint8 { END, IDENT, NUM, STR, CHR, PUNCT };

    kind_t kind = END;
    token text;
    int line = 0;

    bool is(char c) const { return kind == PUNCT && text == c; }
    bool is(const token& s) const { return kind == PUNCT && text == s; }
    bool ident(const token& s) const { return kind == IDENT && text == s; }
    bool end() const { return kind == END; }
};

struct include_ref
{
    charstr name;
    bool angle = false;
};

////////////////////////////////////////////////////////////////////////////////
///Tokenizer for scanning headers without preprocessing
class scanner
{
public:
    scanner(const char* p, const char* e) : _p(p), _e(e) {}

    tok_t next();

    ///Take doc comments (///, //!, /** */, /*! */) collected before the last token
    charstr take_doc() { charstr d; d.swap(_doc); return d; }
    void drop_doc() { _doc.reset(); }

    ///Take a trailing comment (//< or any comment on the same line) following a token on given line
    charstr take_trailing(int line) {
        charstr r;
        if (_trail_line == line)
            r.swap(_trail);
        _trail.reset();
        _trail_line = -1;
        return r;
    }

    dynarray<include_ref> includes;
    int ppcond = 0;                     //< number of preprocessor conditionals seen

private:
    void skip_space();
    void comment(const char* b, const char* e, bool block, int line);
    void directive();
    void quoted(char q);
    void raw_string();

    bool starts_with(const token& s) const { return token(_p, _e).begins_with(s); }

    ///At /*ifc{ or /*ifc-dispatch{, skip the opening line (with an optional interface name)
    bool ifc_block_open() {
        if (!starts_with("/*ifc{") && !starts_with("/*ifc-dispatch{"))
            return false;
        while (_p < _e && *_p != '\n') ++_p;
        return true;
    }

    ///At }ifc*/ or }ifc-dispatch*/, skip it
    bool ifc_block_close() {
        static const token ends[] = {"}ifc*/"_T, "}ifc-dispatch*/"_T};
        for (const token& end : ends) {
            if (starts_with(end)) {
                _p += end.len();
                return true;
            }
        }
        return false;
    }

    const char* _p;
    const char* _e;
    int _line = 1;
    int _last_line = 0;                 //< line of the last returned token
    bool _bol = true;                   //< only whitespace since the beginning of line
    charstr _doc;
    charstr _trail;
    int _trail_line = -1;
    int _ifc_open = 0;                  //< inside /*ifc{ block
};

////////////////////////////////////////////////////////////////////////////////
void scanner::skip_space()
{
    while (_p < _e)
    {
        char c = *_p;
        if (c == '\n') {
            ++_line;
            _bol = true;
            ++_p;
        }
        else if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v' || c == '\\') {
            ++_p;
        }
        else if (c == '/' && _p + 1 < _e && _p[1] == '/') {
            const char* b = _p + 2;
            const char* q = b;
            while (q < _e && *q != '\n') ++q;
            comment(b, q, false, _line);
            _p = q;
        }
        else if (c == '/' && _p + 1 < _e && _p[1] == '*' && ifc_block_open()) {
            //contents of /*ifc{ }ifc*/ blocks are pasted into generated headers, scan them as code
            ++_ifc_open;
        }
        else if (c == '}' && _ifc_open > 0 && ifc_block_close()) {
            --_ifc_open;
        }
        else if (c == '/' && _p + 1 < _e && _p[1] == '*') {
            const char* b = _p + 2;
            const char* q = b;
            int line = _line;
            while (q + 1 < _e && !(q[0] == '*' && q[1] == '/')) {
                if (*q == '\n') ++_line;
                ++q;
            }
            if (q + 1 >= _e) {
                comment(b, _e, true, line);
                _p = _e;
            }
            else {
                comment(b, q, true, line);
                _p = q + 2;
            }
        }
        else if (c == '#' && _bol) {
            directive();
        }
        else
            break;
    }
}

////////////////////////////////////////////////////////////////////////////////
void scanner::comment(const char* b, const char* e, bool block, int line)
{
    token t(b, e);
    bool doc = false, trail = false;

    if (!block) {
        //text after //
        if (t.first_char() == '!')
            doc = true, t.shift_start(1);
        else if (t.first_char() == '/' && t.nth_char(1) != '/')
            doc = true, t.shift_start(1);
    }
    else {
        //text after /*
        if (t.first_char() == '*' || t.first_char() == '!')
            doc = true, t.shift_start(1);
    }

    if (t.first_char() == '<') {
        trail = true;
        t.shift_start(1);
    }

    //clean up: strip leading * on block comment lines, trailing *
    charstr txt;
    if (block) {
        while (t) {
            token l = trim(t.cut_left('\n'));
            l = trim(l.skip_char('*').trim_char('*'));
            if (l)
                txt.sepline() << l;
        }
    }
    else
        txt = trim(t);

    if (trail || (line == _last_line && !_bol)) {
        //comment following a token
        _trail = std::move(txt);
        _trail_line = _last_line;
    }
    else if (doc && txt) {
        _doc.sepline() << txt;
    }
}

////////////////////////////////////////////////////////////////////////////////
void scanner::directive()
{
    ++_p;   //#
    while (_p < _e && (*_p == ' ' || *_p == '\t')) ++_p;

    const char* b = _p;
    while (_p < _e && is_ident_char(*_p)) ++_p;
    token word(b, _p);

    if (word == "include"_T || word == "include_next"_T || word == "import"_T) {
        while (_p < _e && (*_p == ' ' || *_p == '\t')) ++_p;
        if (_p < _e && (*_p == '"' || *_p == '<')) {
            char close = *_p == '"' ? '"' : '>';
            bool angle = *_p == '<';
            const char* nb = ++_p;
            while (_p < _e && *_p != close && *_p != '\n') ++_p;
            if (_p < _e && *_p == close)
                includes.push_back(include_ref{token(nb, _p), angle});
        }
    }
    else if (word == "if"_T || word == "ifdef"_T || word == "ifndef"_T || word == "elif"_T || word == "else"_T
        || word == "endif"_T || word == "elifdef"_T || word == "elifndef"_T) {
        ++ppcond;
    }

    //skip the rest of the line, with continuations
    while (_p < _e && *_p != '\n') {
        if (*_p == '\\' && _p + 1 < _e && (_p[1] == '\n' || (_p[1] == '\r' && _p + 2 < _e && _p[2] == '\n'))) {
            _p += _p[1] == '\n' ? 2 : 3;
            ++_line;
        }
        else if (*_p == '/' && _p + 1 < _e && _p[1] == '*') {
            _p += 2;
            while (_p + 1 < _e && !(_p[0] == '*' && _p[1] == '/')) {
                if (*_p == '\n') ++_line;
                ++_p;
            }
            _p = _p + 2 <= _e ? _p + 2 : _e;
        }
        else if (*_p == '/' && _p + 1 < _e && _p[1] == '/') {
            while (_p < _e && *_p != '\n') ++_p;
        }
        else
            ++_p;
    }
}

////////////////////////////////////////////////////////////////////////////////
void scanner::quoted(char q)
{
    ++_p;
    while (_p < _e && *_p != q) {
        if (*_p == '\\' && _p + 1 < _e) {
            if (_p[1] == '\n') ++_line;
            _p += 2;
            continue;
        }
        if (*_p == '\n')
            return;     //unterminated
        ++_p;
    }
    if (_p < _e)
        ++_p;
}

////////////////////////////////////////////////////////////////////////////////
void scanner::raw_string()
{
    //at "
    ++_p;
    const char* d = _p;
    while (_p < _e && *_p != '(' && *_p != '\n' && _p - d < 16) ++_p;
    if (_p >= _e || *_p != '(')
        return;
    charstr term = ")";
    term << token(d, _p) << '"';
    ++_p;

    const char* f = token(_p, _e).contains(token(term));
    const char* end = f ? f + term.len() : _e;
    for (const char* x = _p; x < end; ++x)
        if (*x == '\n') ++_line;
    _p = end;
}

////////////////////////////////////////////////////////////////////////////////
tok_t scanner::next()
{
    skip_space();

    tok_t t;
    t.line = _line;

    if (_p >= _e) {
        t.kind = tok_t::END;
        return t;
    }

    _bol = false;
    const char* b = _p;
    char c = *_p;

    if (::isalpha((unsigned char)c) || c == '_' || (unsigned char)c >= 0x80) {
        while (_p < _e && is_ident_char(*_p)) ++_p;
        token id(b, _p);
        t.kind = tok_t::IDENT;

        if (_p < _e && (*_p == '"' || *_p == '\'')) {
            bool raw = id == "R"_T || id == "LR"_T || id == "uR"_T || id == "UR"_T || id == "u8R"_T;
            if (raw && *_p == '"') {
                raw_string();
                t.kind = tok_t::STR;
            }
            else if (id == "L"_T || id == "u"_T || id == "U"_T || id == "u8"_T) {
                t.kind = *_p == '"' ? tok_t::STR : tok_t::CHR;
                quoted(*_p);
            }
        }
    }
    else if (::isdigit((unsigned char)c) || (c == '.' && _p + 1 < _e && ::isdigit((unsigned char)_p[1]))) {
        bool hex = c == '0' && _p + 1 < _e && (_p[1] == 'x' || _p[1] == 'X');
        ++_p;
        while (_p < _e) {
            char d = *_p;
            if (is_ident_char(d) || d == '.')
                ++_p;
            else if (d == '\'' && _p + 1 < _e && ::isalnum((unsigned char)_p[1]))
                ++_p;   //digit separator
            else if ((d == '+' || d == '-') && (hex
                ? (_p[-1] == 'p' || _p[-1] == 'P')
                : (_p[-1] == 'e' || _p[-1] == 'E')))
                ++_p;
            else
                break;
        }
        t.kind = tok_t::NUM;
    }
    else if (c == '"') {
        quoted('"');
        t.kind = tok_t::STR;
    }
    else if (c == '\'') {
        quoted('\'');
        t.kind = tok_t::CHR;
    }
    else {
        static const token multi[] = {
            "..."_T, "::"_T, "<<"_T, ">>"_T, "<="_T, ">="_T, "=="_T, "!="_T, "&&"_T, "||"_T, "->"_T, "##"_T
        };
        uint len = 1;
        for (const token& m : multi) {
            if (starts_with(m)) {
                len = m.len();
                break;
            }
        }
        _p += len;
        t.kind = tok_t::PUNCT;
    }

    t.text = token(b, _p);
    _last_line = t.line;
    return t;
}

////////////////////////////////////////////////////////////////////////////////
struct alias_rec
{
    charstr qname;
    dynarray<charstr> scope;
    charstr target;
};

///metastream operator|| for an enum type that streams it as a string (enum_class_type)
struct stream_op_rec
{
    dynarray<charstr> scope;
    charstr type;
};

} //namespace


////////////////////////////////////////////////////////////////////////////////
struct enum_index::impl
{
    dynarray<charstr> incdirs;
    dynarray<charstr> roots;
    bool scanned = false;

    hash_set<charstr> visited;
    hash_map<charstr, charstr> include_cache;

    dynarray<local<EnumDesc>> enums;
    hash_map<charstr, uints> by_qname;
    dynarray<alias_rec> aliases;
    hash_map<charstr, uints> alias_by_qname;
    dynarray<stream_op_rec> stream_ops;

    uint nfiles = 0;

    void scan_all();
    void scan_file(const token& path, int depth);
    charstr find_include(const include_ref& inc, const token& from_dir);

    void add_enum(local<EnumDesc>&& e) {
        by_qname.insert_key_value(e->nsname, enums.size());     //first one wins
        enums.push_back(std::move(e));
    }

    void add_alias(alias_rec&& a) {
        alias_by_qname.insert_key_value(a.qname, aliases.size());
        aliases.push_back(std::move(a));
    }

    const EnumDesc* find_qualified(const charstr& q, int depth);
    const EnumDesc* resolve(const token& type, const dynarray<charstr>& scope, bool* ambiguous, int depth);

    ///Find value of an enumerator
    /// @return false if not found
    bool lookup_constant(const token& name, const EnumDesc* cur, int64& value) const;
};


namespace {

////////////////////////////////////////////////////////////////////////////////
///Constant expression evaluator for enum values
class evaluator
{
public:
    using lookup_fn = bool (*)(void* ctx, const token& name, int64& value);

    evaluator(const dynarray<tok_t>& toks, lookup_fn fn, void* ctx)
        : _t(toks), _lookup(fn), _ctx(ctx)
    {}

    /// @return false if the expression couldn't be evaluated
    bool eval(int64& value) {
        if (_t.size() == 0)
            return false;
        int64 v = ternary();
        if (!_ok || _i != _t.size())
            return false;
        value = v;
        return true;
    }

    bool uses_or = false;
    bool uses_shift = false;

private:
    const tok_t* peek(uints o = 0) const { return _i + o < _t.size() ? &_t[_i + o] : nullptr; }

    bool accept(const token& s) {
        const tok_t* p = peek();
        if (p && p->kind == tok_t::PUNCT && p->text == s) {
            ++_i;
            return true;
        }
        return false;
    }

    int64 fail() { _ok = false; _i = _t.size(); return 0; }

    static int prec(const token& op) {
        if (op == "||"_T) return 1;
        if (op == "&&"_T) return 2;
        if (op == "|"_T) return 3;
        if (op == "^"_T) return 4;
        if (op == "&"_T) return 5;
        if (op == "=="_T || op == "!="_T) return 6;
        if (op == "<"_T || op == ">"_T || op == "<="_T || op == ">="_T) return 7;
        if (op == "<<"_T || op == ">>"_T) return 8;
        if (op == "+"_T || op == "-"_T) return 9;
        if (op == "*"_T || op == "/"_T || op == "%"_T) return 10;
        return -1;
    }

    int64 ternary() {
        int64 c = binary(1);
        if (accept("?")) {
            int64 a = ternary();
            if (!accept(":"))
                return fail();
            int64 b = ternary();
            return c ? a : b;
        }
        return c;
    }

    int64 binary(int minp) {
        int64 l = unary();
        while (_ok) {
            const tok_t* p = peek();
            if (!p || p->kind != tok_t::PUNCT)
                break;
            int pr = prec(p->text);
            if (pr < 0 || pr < minp)
                break;
            token op = p->text;
            ++_i;
            int64 r = binary(pr + 1);
            if (!_ok)
                break;

            if (op == "|"_T) { l |= r; uses_or = true; }
            else if (op == "||"_T) l = l || r;
            else if (op == "&&"_T) l = l && r;
            else if (op == "^"_T) l ^= r;
            else if (op == "&"_T) l &= r;
            else if (op == "=="_T) l = l == r;
            else if (op == "!="_T) l = l != r;
            else if (op == "<"_T) l = l < r;
            else if (op == ">"_T) l = l > r;
            else if (op == "<="_T) l = l <= r;
            else if (op == ">="_T) l = l >= r;
            else if (op == "<<"_T || op == ">>"_T) {
                if (r < 0 || r >= 64)
                    return fail();
                uses_shift = true;
                l = op == "<<"_T ? int64(uint64(l) << r) : (l >> r);
            }
            else if (op == "+"_T) l += r;
            else if (op == "-"_T) l -= r;
            else if (op == "*"_T) l *= r;
            else if (op == "/"_T || op == "%"_T) {
                if (r == 0)
                    return fail();
                l = op == "/"_T ? l / r : l % r;
            }
        }
        return l;
    }

    int64 unary() {
        if (accept("-")) return -unary();
        if (accept("+")) return unary();
        if (accept("~")) return ~unary();
        if (accept("!")) return !unary();
        return primary();
    }

    //qualified name at current position: [::] ident (:: ident)*
    bool qualified_name(charstr& name) {
        name.reset();
        accept("::");
        const tok_t* p = peek();
        if (!p || p->kind != tok_t::IDENT)
            return false;
        name = p->text;
        ++_i;
        while (peek() && peek()->is("::") && peek(1) && peek(1)->kind == tok_t::IDENT) {
            name += "::";
            name += peek(1)->text;
            _i += 2;
        }
        return true;
    }

    void skip_angle() {
        int depth = 1;
        while (_i < _t.size() && depth > 0) {
            const tok_t& t = _t[_i++];
            if (t.is('<')) ++depth;
            else if (t.is('>')) --depth;
            else if (t.is(">>")) depth -= 2;
        }
        if (depth > 0)
            fail();
    }

    static bool starts_operand(const tok_t* p) {
        if (!p) return false;
        return p->kind == tok_t::NUM || p->kind == tok_t::IDENT || p->kind == tok_t::CHR
            || p->is('(') || p->is('~') || p->is('!') || p->is("::");
    }

    int64 primary() {
        const tok_t* p = peek();
        if (!p)
            return fail();

        if (p->kind == tok_t::NUM) {
            ++_i;
            return number(p->text);
        }

        if (p->kind == tok_t::CHR) {
            ++_i;
            return character(p->text);
        }

        if (p->is('(')) {
            //possible C-style cast (type)expr
            uints save = _i;
            ++_i;
            charstr name;
            int64 value;
            if (qualified_name(name)) {
                while (accept("*") || accept("&")) {}
                if (peek() && peek()->is(')') && starts_operand(peek(1))
                    && !_lookup(_ctx, name, value))
                {
                    ++_i;
                    return unary();
                }
            }
            _i = save + 1;
            int64 v = ternary();
            if (!accept(")"))
                return fail();
            return v;
        }

        if (p->kind == tok_t::IDENT || p->is("::")) {
            if (p->text == "true"_T) { ++_i; return 1; }
            if (p->text == "false"_T) { ++_i; return 0; }

            if (p->text == "static_cast"_T || p->text == "reinterpret_cast"_T || p->text == "const_cast"_T) {
                ++_i;
                if (!accept("<"))
                    return fail();
                skip_angle();
                if (!_ok || !accept("("))
                    return fail();
                int64 v = ternary();
                if (!accept(")"))
                    return fail();
                return v;
            }

            if (p->text == "sizeof"_T || p->text == "alignof"_T || p->text == "offsetof"_T || p->text == "decltype"_T)
                return fail();

            charstr name;
            if (!qualified_name(name))
                return fail();

            //functional cast type(expr) or type{expr}
            if (peek() && (peek()->is('(') || peek()->is('{'))) {
                char close = peek()->is('(') ? ')' : '}';
                ++_i;
                int64 v = ternary();
                if (!peek() || !peek()->is(close))
                    return fail();
                ++_i;
                return v;
            }

            int64 v;
            if (!_lookup(_ctx, name, v))
                return fail();
            return v;
        }

        return fail();
    }

    int64 number(const token& s) {
        charstr digits;
        for (char c : s)
            if (c != '\'')
                digits += c;

        int base = 10;
        uints i = 0;
        if (digits.len() > 1 && digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X'))
            base = 16, i = 2;
        else if (digits.len() > 1 && digits[0] == '0' && (digits[1] == 'b' || digits[1] == 'B'))
            base = 2, i = 2;
        else if (digits.len() > 1 && digits[0] == '0')
            base = 8, i = 1;

        uint64 v = 0;
        bool any = false;
        for (; i < digits.len(); ++i) {
            char c = digits[i];
            int d;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (base == 16 && c >= 'a' && c <= 'f') d = c - 'a' + 10;
            else if (base == 16 && c >= 'A' && c <= 'F') d = c - 'A' + 10;
            else break;
            if (d >= base)
                return fail();
            v = v * base + d;
            any = true;
        }
        if (base == 8 && !any)
            any = true;     //0

        //only integer suffixes allowed
        for (; i < digits.len(); ++i) {
            char c = (char)::tolower((unsigned char)digits[i]);
            if (c != 'u' && c != 'l' && c != 'z')
                return fail();
        }

        if (!any)
            return fail();
        return int64(v);
    }

    int64 character(const token& s) {
        const char* q = s.contains('\'');
        if (!q || s.ptre() - q < 3)
            return fail();
        token body(q + 1, s.ptre() - 1);
        if (body.len() == 1)
            return (unsigned char)body[0];
        if (body.len() >= 2 && body[0] == '\\') {
            switch (body[1]) {
            case 'n': return '\n';
            case 'r': return '\r';
            case 't': return '\t';
            case '0': return 0;
            case '\\': return '\\';
            case '\'': return '\'';
            case '"': return '"';
            case 'x': {
                int64 v = 0;
                for (uints i = 2; i < body.len(); ++i) {
                    char c = body[i];
                    int d = ::isdigit((unsigned char)c) ? c - '0'
                        : (c >= 'a' && c <= 'f') ? c - 'a' + 10
                        : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
                    if (d < 0) return fail();
                    v = v * 16 + d;
                }
                return v;
            }
            }
        }
        return fail();
    }

    const dynarray<tok_t>& _t;
    uints _i = 0;
    bool _ok = true;
    lookup_fn _lookup;
    void* _ctx;
};


////////////////////////////////////////////////////////////////////////////////
///Declaration scanner, tracks scopes and extracts enums and type aliases
class parser
{
public:
    parser(scanner& sc, enum_index::impl& idx, const charstr& file)
        : _sc(sc), _idx(idx), _file(file)
    {}

    void run();

private:
    struct scope_t {
        enum kind_t { NS, CLASS, BLOCK, LOCAL } kind;
        charstr name;
    };

    const tok_t& next() {
        if (_pushed) {
            _pushed = false;
            return _cur;
        }
        _prev = _cur;
        _cur = _sc.next();
        return _cur;
    }

    void push_back() { _pushed = true; }

    bool in_local() const {
        for (const scope_t& s : _scopes)
            if (s.kind == scope_t::LOCAL)
                return true;
        return false;
    }

    dynarray<charstr> scope_names() const {
        dynarray<charstr> r;
        for (const scope_t& s : _scopes)
            if (s.kind == scope_t::NS || s.kind == scope_t::CLASS)
                split_qualified(s.name, r);
        return r;
    }

    void skip_balanced(char open, char close);
    void skip_angle();
    void skip_to_semicolon();

    void open_block();
    void parse_namespace();
    void parse_using();
    void parse_typedef();
    void parse_class_head();
    void parse_enum(bool is_typedef);
    void parse_operator();

    static bool lookup(void* ctx, const token& name, int64& value);

    scanner& _sc;
    enum_index::impl& _idx;
    const charstr& _file;

    dynarray<scope_t> _scopes;
    tok_t _cur, _prev;
    bool _pushed = false;

    EnumDesc* _cur_enum = 0;
};

////////////////////////////////////////////////////////////////////////////////
void parser::run()
{
    for (;;)
    {
        const tok_t& t = next();
        if (t.end())
            break;

        if (t.kind == tok_t::IDENT) {
            if (t.text == "namespace"_T) parse_namespace();
            else if (t.text == "enum"_T) parse_enum(false);
            else if (t.text == "typedef"_T) parse_typedef();
            else if (t.text == "using"_T) parse_using();
            else if (t.text == "template"_T) {
                if (next().is('<'))
                    skip_angle();
                else
                    push_back();
            }
            else if (t.text == "class"_T || t.text == "struct"_T || t.text == "union"_T)
                parse_class_head();
            else if (t.text == "operator"_T)
                parse_operator();
        }
        else if (t.is('{')) {
            open_block();
        }
        else if (t.is('}')) {
            _scopes.pop_back();
        }

        if (_cur.is(';') || _cur.is('{') || _cur.is('}'))
            _sc.drop_doc();
    }
}

////////////////////////////////////////////////////////////////////////////////
void parser::open_block()
{
    //function bodies and blocks within them are local scopes
    const tok_t& p = _prev;
    bool local = in_local()
        || p.is(')') || p.is(']')
        || p.ident("const") || p.ident("noexcept") || p.ident("override") || p.ident("final")
        || p.ident("mutable") || p.ident("try") || p.ident("else") || p.ident("do");

    _scopes.push_back(scope_t{local ? scope_t::LOCAL : scope_t::BLOCK, charstr()});
}

////////////////////////////////////////////////////////////////////////////////
void parser::skip_balanced(char open, char close)
{
    int depth = 1;
    while (depth > 0) {
        const tok_t& t = next();
        if (t.end()) break;
        if (t.is(open)) ++depth;
        else if (t.is(close)) --depth;
    }
}

////////////////////////////////////////////////////////////////////////////////
void parser::skip_angle()
{
    int depth = 1;
    while (depth > 0) {
        const tok_t& t = next();
        if (t.end()) break;
        if (t.is('<')) ++depth;
        else if (t.is('>')) --depth;
        else if (t.is(">>")) depth -= 2;
        else if (t.is('(')) skip_balanced('(', ')');
        else if (t.is(';') || t.is('{') || t.is('}')) {
            //recovery
            push_back();
            break;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
void parser::skip_to_semicolon()
{
    for (;;) {
        const tok_t& t = next();
        if (t.end() || t.is(';')) break;
        if (t.is('{')) skip_balanced('{', '}');
        else if (t.is('}')) {
            push_back();
            break;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
void parser::parse_namespace()
{
    charstr name;

    for (;;) {
        const tok_t& t = next();
        if (t.kind == tok_t::IDENT) {
            if (t.text != "inline"_T)
                name += t.text;
        }
        else if (t.is("::"))
            name += "::";
        else if (t.is('[')) {
            skip_balanced('[', ']');
        }
        else if (t.is('{')) {
            _scopes.push_back(scope_t{scope_t::NS, name});
            return;
        }
        else if (t.is('=')) {
            //namespace alias
            skip_to_semicolon();
            return;
        }
        else {
            push_back();
            return;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
void parser::parse_using()
{
    const tok_t& t = next();
    if (t.ident("namespace") || t.ident("enum") || t.kind != tok_t::IDENT) {
        push_back();
        skip_to_semicolon();
        return;
    }

    charstr name = t.text;
    if (!next().is('=')) {
        push_back();
        skip_to_semicolon();
        return;
    }

    //using name = target;
    charstr target;
    bool fn = false;
    for (;;) {
        const tok_t& x = next();
        if (x.end() || x.is(';')) break;
        if (x.is('{') || x.is('}')) {
            push_back();
            fn = true;
            break;
        }
        if (x.is('(')) fn = true;
        if (target && x.kind == tok_t::IDENT && ::isalnum((unsigned char)target.last_char()))
            target += ' ';
        target += x.text;
    }

    if (!fn && !in_local() && target) {
        dynarray<charstr> sc = scope_names();
        charstr q = join(sc, sc.size());
        append_qualified(q, name);
        _idx.add_alias(alias_rec{q, std::move(sc), std::move(target)});
    }
}

////////////////////////////////////////////////////////////////////////////////
void parser::parse_typedef()
{
    const tok_t& t = next();
    if (t.ident("enum")) {
        parse_enum(true);
        return;
    }
    if (t.ident("struct") || t.ident("class") || t.ident("union")) {
        //typedef struct X {...} Y; is handled as a class definition
        push_back();
        return;
    }
    push_back();

    //typedef target name;
    dynarray<token> toks;
    bool fn = false;
    for (;;) {
        const tok_t& x = next();
        if (x.end() || x.is(';')) break;
        if (x.is('{') || x.is('}')) {
            push_back();
            fn = true;
            break;
        }
        if (x.is('(') || x.is('[')) fn = true;
        toks.push_back(x.text);
    }

    if (fn || in_local() || toks.size() < 2)
        return;

    charstr target;
    for (uints i = 0; i + 1 < toks.size(); ++i) {
        if (target && is_ident_char(toks[i].first_char()) && is_ident_char(target.last_char()))
            target += ' ';
        target += toks[i];
    }

    dynarray<charstr> sc = scope_names();
    charstr q = join(sc, sc.size());
    append_qualified(q, *toks.last());
    _idx.add_alias(alias_rec{q, std::move(sc), std::move(target)});
}

////////////////////////////////////////////////////////////////////////////////
void parser::parse_class_head()
{
    charstr name;

    for (;;) {
        const tok_t& t = next();

        if (t.kind == tok_t::IDENT) {
            if (t.text == "alignas"_T || t.text == "__declspec"_T || t.text == "__attribute__"_T) {
                if (next().is('('))
                    skip_balanced('(', ')');
                else
                    push_back();
                continue;
            }
            if (t.text == "final"_T)
                continue;
            if (!name.ends_with("::"_T))
                name.reset();       //macros preceding the name
            name += t.text;
        }
        else if (t.is("::"))
            name += "::";
        else if (t.is('['))
            skip_balanced('[', ']');
        else if (t.is('<'))
            skip_angle();
        else if (t.is(':')) {
            //base clause
            for (;;) {
                const tok_t& b = next();
                if (b.end() || b.is(';') || b.is('}')) {
                    push_back();
                    return;
                }
                if (b.is('<')) skip_angle();
                else if (b.is('(')) skip_balanced('(', ')');
                else if (b.is('{')) break;
            }
            _scopes.push_back(scope_t{in_local() ? scope_t::LOCAL : scope_t::CLASS, name});
            return;
        }
        else if (t.is('{')) {
            _scopes.push_back(scope_t{in_local() ? scope_t::LOCAL : scope_t::CLASS, name});
            return;
        }
        else {
            //not a definition (forward declaration, elaborated type specifier, template parameter ...)
            push_back();
            return;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
void parser::parse_operator()
{
    //metastream& operator || (metastream& m, T& v) { ... m.enum_class_type(...) }
    if (!next().is("||")) {
        push_back();
        return;
    }
    if (!next().is('(')) {
        push_back();
        return;
    }

    dynarray<dynarray<token>> params;
    params.add();
    int depth = 1;
    for (;;) {
        const tok_t& t = next();
        if (t.end()) return;
        if (t.is('(') || t.is('<')) ++depth;
        else if (t.is(')') || t.is('>')) {
            if (--depth == 0) break;
        }
        else if (t.is(',') && depth == 1) {
            params.add();
            continue;
        }
        params.last()->push_back(t.text);
    }

    if (params.size() != 2)
        return;

    //type of the second parameter: strip const, &, and the parameter name
    dynarray<token>& p = params[1];
    if (p.size() > 0 && *p.last() != "&"_T && *p.last() != "&&"_T)
        p.pop_back();
    charstr type;
    for (const token& s : p) {
        if (s == "const"_T || s == "&"_T || s == "&&"_T || s == "volatile"_T)
            continue;
        type += s;
    }
    if (!type)
        return;

    //look for enum_class_type in the body
    const tok_t* t = &next();
    while (t->kind == tok_t::IDENT && (t->text == "const"_T || t->text == "noexcept"_T))
        t = &next();
    if (!t->is('{')) {
        push_back();
        return;
    }

    bool strtype = false;
    depth = 1;
    while (depth > 0) {
        const tok_t& x = next();
        if (x.end()) break;
        if (x.is('{')) ++depth;
        else if (x.is('}')) --depth;
        else if (x.ident("enum_class_type") || x.ident("enum_class_flags_type"))
            strtype = true;
    }

    if (strtype)
        _idx.stream_ops.push_back(stream_op_rec{scope_names(), std::move(type)});
}

////////////////////////////////////////////////////////////////////////////////
bool parser::lookup(void* ctx, const token& name, int64& value)
{
    parser* p = static_cast<parser*>(ctx);
    return p->_idx.lookup_constant(name, p->_cur_enum, value);
}

////////////////////////////////////////////////////////////////////////////////
void parser::parse_enum(bool is_typedef)
{
    charstr doc = _sc.take_doc();
    int line = _cur.line;

    bool scoped = false;
    const tok_t* t = &next();
    if (t->ident("class") || t->ident("struct")) {
        scoped = true;
        t = &next();
    }

    charstr name;
    for (;; t = &next()) {
        if (t->is('['))
            skip_balanced('[', ']');
        else if (t->kind == tok_t::IDENT) {
            if (!name.ends_with("::"_T))
                name.reset();       //macros preceding the name
            name += t->text;
        }
        else if (t->is("::"))
            name += "::";
        else
            break;
    }

    charstr underlying;
    if (t->is(':')) {
        for (t = &next(); !t->end() && !t->is('{') && !t->is(';'); t = &next()) {
            if (underlying && t->kind == tok_t::IDENT && is_ident_char(underlying.last_char()))
                underlying += ' ';
            underlying += t->text;
        }
    }

    if (!t->is('{')) {
        //opaque declaration or elaborated type specifier
        if (!t->is(';'))
            push_back();
        return;
    }

    //body
    local<EnumDesc> e = new EnumDesc;
    _cur_enum = e.ptr();
    int ppc0 = _sc.ppcond;

    int64 cur = -1;
    bool curvalid = true;
    bool neg = false, combos_ok = true, used_shift = false;
    int nsingle = 0;
    int prev_line = -1;
    EnumValue* prev = 0;

    auto attach_trailing = [&](int l) {
        charstr tr = _sc.take_trailing(l);
        if (prev && tr && !prev->doc)
            prev->doc = std::move(tr);
    };

    for (;;)
    {
        t = &next();
        attach_trailing(prev_line);

        if (t->end() || t->is('}'))
            break;
        if (t->kind != tok_t::IDENT)
            continue;

        EnumValue* v = e->values.add();
        v->name = t->text;
        v->doc = _sc.take_doc();
        prev = v;
        prev_line = t->line;

        t = &next();
        while (t->is('[')) {
            skip_balanced('[', ']');
            t = &next();
        }

        bool has_or = false;
        if (t->is('=')) {
            dynarray<tok_t> expr;
            int depth = 0;
            for (t = &next(); !t->end(); t = &next()) {
                if (depth == 0 && (t->is(',') || t->is('}')))
                    break;
                if (t->is('(') || t->is('[') || t->is('{')) ++depth;
                else if (t->is(')') || t->is(']') || t->is('}')) --depth;
                expr.push_back(*t);
                prev_line = t->line;
            }

            evaluator ev(expr, &parser::lookup, this);
            curvalid = ev.eval(cur);
            has_or = ev.uses_or;
            used_shift |= ev.uses_shift;
        }
        else if (curvalid)
            ++cur;

        v->value = curvalid ? cur : 0;
        v->bvalid = curvalid;
        if (!curvalid)
            e->bvalid = false;

        if (curvalid) {
            if (cur < 0)
                neg = true;
            else if (cur > 0) {
                if ((cur & (cur - 1)) == 0)
                    ++nsingle;
                else if (!has_or)
                    combos_ok = false;
            }
        }

        //comment between the value and the comma
        attach_trailing(prev_line);

        if (t->is(','))
            prev_line = t->line;
        else if (t->is('}')) {
            attach_trailing(prev_line);
            break;
        }
        else
            break;
    }

    _cur_enum = 0;
    e->bcond = _sc.ppcond != ppc0;

    if (is_typedef) {
        const tok_t& a = next();
        if (a.kind == tok_t::IDENT) {
            if (!name)
                name = a.text;
            else {
                dynarray<charstr> sc = scope_names();
                charstr q = join(sc, sc.size());
                append_qualified(q, a.text);
                _idx.add_alias(alias_rec{q, std::move(sc), name});
            }
        }
        else
            push_back();
    }

    if (!name || in_local())
        return;

    dynarray<charstr> nss = scope_names();
    split_qualified(name, nss);

    e->name = *nss.last();
    nss.pop_back();

    e->nsname = join(nss, nss.size());
    append_qualified(e->nsname, e->name);
    e->nss = std::move(nss);

    e->underlying = std::move(underlying);
    e->bscoped = scoped;
    e->file = _file;
    e->line = line;

    if (doc.len() > 7 && doc.begins_with("@brief "_T))
        doc.del(0, 7);
    e->doc = std::move(doc);

    bool flagname = e->nsname.contains_icase("flag"_T) != 0;

    e->bflags = !neg && combos_ok
        && (nsingle >= 3 || (nsingle >= 2 && (used_shift || flagname)));

    _idx.add_enum(std::move(e));
}

} //namespace


////////////////////////////////////////////////////////////////////////////////
bool enum_index::impl::lookup_constant(const token& name, const EnumDesc* cur, int64& value) const
{
    dynarray<charstr> parts;
    split_qualified(name, parts);
    if (parts.size() == 0)
        return false;

    const charstr vname = std::move(*parts.last());
    parts.pop_back();

    auto find_value = [&](const EnumDesc& e) {
        for (const EnumValue& v : e.values)
            if (v.bvalid && v.name == vname) {
                value = v.value;
                return true;
            }
        return false;
    };

    if (parts.size() == 0) {
        //current enum first
        if (cur && find_value(*cur))
            return true;

        //unscoped enumerators of other enums
        for (uints i = enums.size(); i-- > 0;) {
            const EnumDesc& e = *enums[i];
            if (!e.bscoped && find_value(e))
                return true;
        }
        return false;
    }

    //qualified: Enum::value or ns::value (unscoped)
    const charstr prefix = join(parts, parts.size());
    charstr suffix = "::";
    suffix << prefix;

    auto matches = [&](const charstr& q) {
        return q == prefix || q.ends_with(suffix);
    };

    if (cur && (matches(cur->nsname) || cur->name == prefix) && find_value(*cur))
        return true;

    for (uints i = enums.size(); i-- > 0;) {
        const EnumDesc& e = *enums[i];
        if (matches(e.nsname) && find_value(e))
            return true;

        //unscoped enumerator qualified by the enclosing scope
        if (!e.bscoped && matches(join(e.nss, e.nss.size())) && find_value(e))
            return true;
    }

    return false;
}

////////////////////////////////////////////////////////////////////////////////
///Path in the form used for comparing
static charstr path_key(const token& path)
{
    charstr s = path;
    s.replace('/', '\\');
    s.tolower();
    return s;
}

///Resolve . and .. in the path, use backslashes
static charstr normal_path(const token& path)
{
    charstr s = path;
    if (!directory::compact_path(s, '\\'))
        s = path;
    return s;
}

/// @return parent directory without the trailing separator, empty if there's none
static token parent_dir(const token& path)
{
    uint32 root = -1;
    token dir;
    directory::extract_path_component(path, root, directory::path_component_enum::last, &dir);
    return dir;
}

///Find file relative to the directory
/// @return false if it doesn't exist
static bool find_file(const token& dir, const token& name, charstr& found)
{
    charstr path = directory::concatenate_path(dir, name);
    if (!directory::is_valid_file(path))
        return false;

    found = normal_path(path);
    return true;
}

////////////////////////////////////////////////////////////////////////////////
charstr enum_index::impl::find_include(const include_ref& inc, const token& from_dir)
{
    charstr found;

    if (directory::is_absolute_path(inc.name)) {
        if (directory::is_valid_file(inc.name))
            found = normal_path(inc.name);
        return found;
    }

    if (!inc.angle && find_file(from_dir, inc.name, found))
        return found;

    if (const charstr* cached = include_cache.find_value(inc.name))
        return *cached;

    for (const charstr& d : incdirs)
        if (find_file(d, inc.name, found))
            break;

    if (!found) {
        //quoted includes relative to the root files, then ancestor directories of root files
        for (const charstr& r : roots) {
            token dir = parent_dir(r);
            while (dir && !find_file(dir, inc.name, found))
                dir = parent_dir(dir);
            if (found)
                break;
        }
    }

    include_cache.insert_key_value(inc.name, found);
    return found;
}

////////////////////////////////////////////////////////////////////////////////
void enum_index::impl::scan_file(const token& path, int depth)
{
    if (depth > 64)
        return;

    const charstr file = normal_path(directory::concatenate_path(directory::get_cwd(), path));
    if (!visited.insert(path_key(file)).second)
        return;

    charstr text;
    if (!text.append_from_file(file))
        return;

    ++nfiles;

    scanner sc(text.ptr(), text.ptre());
    parser ps(sc, *this, file);
    ps.run();

    const token dir = parent_dir(file);
    for (const include_ref& inc : sc.includes) {
        charstr ipath = find_include(inc, dir);
        if (ipath)
            scan_file(ipath, depth + 1);
    }
}

////////////////////////////////////////////////////////////////////////////////
void enum_index::impl::scan_all()
{
    scanned = true;
    for (uints i = 0; i < roots.size(); ++i)
        scan_file(roots[i], 0);

    //enums streamed as strings by their metastream operators
    for (const stream_op_rec& so : stream_ops)
        if (const EnumDesc* e = resolve(so.type, so.scope, 0, 0))
            const_cast<EnumDesc*>(e)->bstring = true;
}

////////////////////////////////////////////////////////////////////////////////
const EnumDesc* enum_index::impl::find_qualified(const charstr& q, int depth)
{
    if (const uints* ie = by_qname.find_value(q))
        return enums[*ie].ptr();

    const uints* ia = alias_by_qname.find_value(q);
    if (ia && depth < 8) {
        const alias_rec& a = aliases[*ia];
        return resolve(a.target, a.scope, 0, depth + 1);
    }

    return 0;
}

////////////////////////////////////////////////////////////////////////////////
const EnumDesc* enum_index::impl::resolve(const token& type, const dynarray<charstr>& scope, bool* ambiguous, int depth)
{
    charstr t;
    for (char c : type)
        if (!::isspace((unsigned char)c))
            t += c;
    if (!t)
        return 0;

    if (t.len() > 2 && t.begins_with("::"_T))
        return find_qualified(token(t).shifted_start(2), depth);

    //from the innermost scope outwards
    for (uints n = scope.size() + 1; n-- > 0;) {
        charstr q = join(scope, n);
        append_qualified(q, t);
        if (const EnumDesc* e = find_qualified(q, depth))
            return e;
    }

    //unique suffix match (covers using-directives and types from unrelated scopes)
    const EnumDesc* found = 0;
    charstr suffix = "::";
    suffix << t;
    for (const local<EnumDesc>& e : enums) {
        if (e->nsname == t || e->nsname.ends_with(suffix)) {
            if (found && found->nsname != e->nsname) {
                if (ambiguous)
                    *ambiguous = true;
                return 0;
            }
            if (!found)
                found = e.ptr();
        }
    }

    return found;
}


////////////////////////////////////////////////////////////////////////////////
enum_index::enum_index() : _p(new impl) {}

enum_index::~enum_index() { delete _p; }

void enum_index::add_include_dirs(token dirs)
{
    while (dirs) {
        token d = dirs.cut_left(';');
        d.trim_whitespace();
        if (d.first_char() == '"') d.shift_start(1);
        if (d.last_char() == '"') d.shift_end(-1);
        if (!d)
            continue;

        bool dup = false;
        for (const charstr& x : _p->incdirs)
            if (path_key(x) == path_key(d))
                dup = true;
        if (!dup)
            *_p->incdirs.add() = d;
    }
}

void enum_index::add_root(token path)
{
    *_p->roots.add() = path;
}

const EnumDesc* enum_index::resolve(token type, const dynarray<charstr>& scope, bool* ambiguous)
{
    if (!_p->scanned)
        _p->scan_all();

    dynarray<charstr> sc;
    for (const charstr& s : scope)
        split_qualified(s, sc);

    return _p->resolve(type, sc, ambiguous, 0);
}

uint enum_index::files_scanned() const { return _p->nfiles; }

uint enum_index::enums_found() const { return uint(_p->enums.size()); }
