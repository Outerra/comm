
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

#include <string>
#include <string_view>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <optional>
#include <filesystem>
#include <memory>
#include <cstdio>
#include <cctype>

namespace fs = std::filesystem;

namespace {

using sv = std::string_view;

static token to_token(sv s) { return token(s.data(), s.size()); }
static std::string to_std_name(const charstr& s) { return std::string(s.ptr(), s.len()); }

static bool is_ident_char(char c) {
    return std::isalnum((unsigned char)c) || c == '_' || (unsigned char)c >= 0x80;
}

static bool ends_with(sv s, sv e) {
    return s.size() >= e.size() && s.substr(s.size() - e.size()) == e;
}

static std::string join(const std::vector<std::string>& parts, size_t n, sv sep = "::") {
    std::string r;
    for (size_t i = 0; i < n && i < parts.size(); ++i) {
        if (parts[i].empty())
            continue;
        if (!r.empty())
            r += sep;
        r += parts[i];
    }
    return r;
}

static void split_qualified(sv s, std::vector<std::string>& out) {
    while (!s.empty()) {
        size_t p = s.find("::");
        sv part = s.substr(0, p);
        if (!part.empty())
            out.emplace_back(part);
        if (p == sv::npos)
            break;
        s.remove_prefix(p + 2);
    }
}

static sv trim(sv s) {
    while (!s.empty() && std::isspace((unsigned char)s.front())) s.remove_prefix(1);
    while (!s.empty() && std::isspace((unsigned char)s.back())) s.remove_suffix(1);
    return s;
}

////////////////////////////////////////////////////////////////////////////////
struct tok_t
{
    enum kind_t : uint8 { END, IDENT, NUM, STR, CHR, PUNCT };

    kind_t kind = END;
    sv text;
    int line = 0;

    bool is(char c) const { return kind == PUNCT && text.size() == 1 && text[0] == c; }
    bool is(sv s) const { return kind == PUNCT && text == s; }
    bool ident(sv s) const { return kind == IDENT && text == s; }
    bool end() const { return kind == END; }
};

struct include_ref
{
    std::string name;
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
    std::string take_doc() { std::string d; d.swap(_doc); return d; }
    void drop_doc() { _doc.clear(); }

    ///Take a trailing comment (//< or any comment on the same line) following a token on given line
    std::string take_trailing(int line) {
        std::string r;
        if (_trail_line == line)
            r.swap(_trail);
        _trail.clear();
        _trail_line = -1;
        return r;
    }

    std::vector<include_ref> includes;
    int ppcond = 0;                     //< number of preprocessor conditionals seen

private:
    void skip_space();
    void comment(const char* b, const char* e, bool block, int line);
    void directive();
    void quoted(char q);
    void raw_string();

    bool starts_with(sv s) const { return sv(_p, _e - _p).substr(0, s.size()) == s; }

    ///At /*ifc{ or /*ifc-dispatch{, skip the opening line (with an optional interface name)
    bool ifc_block_open() {
        if (!starts_with("/*ifc{") && !starts_with("/*ifc-dispatch{"))
            return false;
        while (_p < _e && *_p != '\n') ++_p;
        return true;
    }

    ///At }ifc*/ or }ifc-dispatch*/, skip it
    bool ifc_block_close() {
        static const char* const ends[] = {"}ifc*/", "}ifc-dispatch*/"};
        for (const char* end : ends) {
            sv s(end);
            if (starts_with(s)) {
                _p += s.size();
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
    std::string _doc;
    std::string _trail;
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
    sv t(b, e - b);
    bool doc = false, trail = false;

    if (!block) {
        //text after //
        if (!t.empty() && t[0] == '!')
            doc = true, t.remove_prefix(1);
        else if (t.size() >= 1 && t[0] == '/' && !(t.size() >= 2 && t[1] == '/'))
            doc = true, t.remove_prefix(1);
    }
    else {
        //text after /*
        if (!t.empty() && (t[0] == '*' || t[0] == '!'))
            doc = true, t.remove_prefix(1);
    }

    if (!t.empty() && t[0] == '<') {
        trail = true;
        t.remove_prefix(1);
    }

    //clean up: strip leading * on block comment lines, trailing *
    std::string txt;
    if (block) {
        while (!t.empty()) {
            size_t nl = t.find('\n');
            sv l = trim(t.substr(0, nl));
            while (!l.empty() && l.front() == '*') l.remove_prefix(1);
            while (!l.empty() && l.back() == '*') l.remove_suffix(1);
            l = trim(l);
            if (!l.empty()) {
                if (!txt.empty()) txt += '\n';
                txt += l;
            }
            if (nl == sv::npos) break;
            t.remove_prefix(nl + 1);
        }
    }
    else
        txt = trim(t);

    if (trail || (line == _last_line && !_bol)) {
        //comment following a token
        _trail = std::move(txt);
        _trail_line = _last_line;
    }
    else if (doc && !txt.empty()) {
        if (!_doc.empty())
            _doc += '\n';
        _doc += txt;
    }
}

////////////////////////////////////////////////////////////////////////////////
void scanner::directive()
{
    ++_p;   //#
    while (_p < _e && (*_p == ' ' || *_p == '\t')) ++_p;

    const char* b = _p;
    while (_p < _e && is_ident_char(*_p)) ++_p;
    sv word(b, _p - b);

    if (word == "include" || word == "include_next" || word == "import") {
        while (_p < _e && (*_p == ' ' || *_p == '\t')) ++_p;
        if (_p < _e && (*_p == '"' || *_p == '<')) {
            char close = *_p == '"' ? '"' : '>';
            bool angle = *_p == '<';
            const char* nb = ++_p;
            while (_p < _e && *_p != close && *_p != '\n') ++_p;
            if (_p < _e && *_p == close)
                includes.push_back(include_ref{std::string(nb, _p - nb), angle});
        }
    }
    else if (word == "if" || word == "ifdef" || word == "ifndef" || word == "elif" || word == "else"
        || word == "endif" || word == "elifdef" || word == "elifndef") {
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
    std::string term = ")";
    term.append(d, _p - d);
    term += '"';
    ++_p;

    sv rest(_p, _e - _p);
    size_t f = rest.find(term);
    const char* end = f == sv::npos ? _e : _p + f + term.size();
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

    if (std::isalpha((unsigned char)c) || c == '_' || (unsigned char)c >= 0x80) {
        while (_p < _e && is_ident_char(*_p)) ++_p;
        sv id(b, _p - b);
        t.kind = tok_t::IDENT;

        if (_p < _e && (*_p == '"' || *_p == '\'')) {
            bool raw = id == "R" || id == "LR" || id == "uR" || id == "UR" || id == "u8R";
            if (raw && *_p == '"') {
                raw_string();
                t.kind = tok_t::STR;
            }
            else if (id == "L" || id == "u" || id == "U" || id == "u8") {
                t.kind = *_p == '"' ? tok_t::STR : tok_t::CHR;
                quoted(*_p);
            }
        }
    }
    else if (std::isdigit((unsigned char)c) || (c == '.' && _p + 1 < _e && std::isdigit((unsigned char)_p[1]))) {
        bool hex = c == '0' && _p + 1 < _e && (_p[1] == 'x' || _p[1] == 'X');
        ++_p;
        while (_p < _e) {
            char d = *_p;
            if (is_ident_char(d) || d == '.')
                ++_p;
            else if (d == '\'' && _p + 1 < _e && std::isalnum((unsigned char)_p[1]))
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
        static const char* const multi[] = {"...", "::", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "->", "##"};
        sv rest(_p, _e - _p);
        size_t len = 1;
        for (const char* m : multi) {
            sv ms = m;
            if (rest.substr(0, ms.size()) == ms) {
                len = ms.size();
                break;
            }
        }
        _p += len;
        t.kind = tok_t::PUNCT;
    }

    t.text = sv(b, _p - b);
    _last_line = t.line;
    return t;
}

////////////////////////////////////////////////////////////////////////////////
struct alias_rec
{
    std::string qname;
    std::vector<std::string> scope;
    std::string target;
};

///metastream operator|| for an enum type that streams it as a string (enum_class_type)
struct stream_op_rec
{
    std::vector<std::string> scope;
    std::string type;
};

} //namespace


////////////////////////////////////////////////////////////////////////////////
struct enum_index::impl
{
    std::vector<std::string> incdirs;
    std::vector<std::string> roots;
    bool scanned = false;

    std::unordered_set<std::string> visited;
    std::unordered_map<std::string, std::string> include_cache;

    std::vector<std::unique_ptr<EnumDesc>> enums;
    std::unordered_map<std::string, size_t> by_qname;
    std::vector<alias_rec> aliases;
    std::unordered_map<std::string, size_t> alias_by_qname;
    std::vector<stream_op_rec> stream_ops;

    uint nfiles = 0;

    void scan_all();
    void scan_file(const std::string& path, int depth);
    std::string find_include(const include_ref& inc, const fs::path& from_dir);

    void add_enum(std::unique_ptr<EnumDesc>&& e) {
        std::string q(e->nsname.ptr(), e->nsname.len());
        by_qname.emplace(q, enums.size());     //first one wins
        enums.push_back(std::move(e));
    }

    void add_alias(alias_rec&& a) {
        alias_by_qname.emplace(a.qname, aliases.size());
        aliases.push_back(std::move(a));
    }

    const EnumDesc* find_qualified(const std::string& q, int depth);
    const EnumDesc* resolve(sv type, const std::vector<std::string>& scope, bool* ambiguous, int depth);

    std::optional<int64> lookup_constant(sv name, const EnumDesc* cur) const;
};


namespace {

////////////////////////////////////////////////////////////////////////////////
///Constant expression evaluator for enum values
class evaluator
{
public:
    using lookup_fn = std::optional<int64> (*)(void* ctx, sv name);

    evaluator(const std::vector<tok_t>& toks, lookup_fn fn, void* ctx)
        : _t(toks), _lookup(fn), _ctx(ctx)
    {}

    std::optional<int64> eval() {
        if (_t.empty())
            return std::nullopt;
        int64 v = ternary();
        if (!_ok || _i != _t.size())
            return std::nullopt;
        return v;
    }

    bool uses_or = false;
    bool uses_shift = false;

private:
    const tok_t* peek(size_t o = 0) const { return _i + o < _t.size() ? &_t[_i + o] : nullptr; }

    bool accept(sv s) {
        const tok_t* p = peek();
        if (p && p->kind == tok_t::PUNCT && p->text == s) {
            ++_i;
            return true;
        }
        return false;
    }

    int64 fail() { _ok = false; _i = _t.size(); return 0; }

    static int prec(sv op) {
        if (op == "||") return 1;
        if (op == "&&") return 2;
        if (op == "|") return 3;
        if (op == "^") return 4;
        if (op == "&") return 5;
        if (op == "==" || op == "!=") return 6;
        if (op == "<" || op == ">" || op == "<=" || op == ">=") return 7;
        if (op == "<<" || op == ">>") return 8;
        if (op == "+" || op == "-") return 9;
        if (op == "*" || op == "/" || op == "%") return 10;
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
            sv op = p->text;
            ++_i;
            int64 r = binary(pr + 1);
            if (!_ok)
                break;

            if (op == "|") { l |= r; uses_or = true; }
            else if (op == "||") l = l || r;
            else if (op == "&&") l = l && r;
            else if (op == "^") l ^= r;
            else if (op == "&") l &= r;
            else if (op == "==") l = l == r;
            else if (op == "!=") l = l != r;
            else if (op == "<") l = l < r;
            else if (op == ">") l = l > r;
            else if (op == "<=") l = l <= r;
            else if (op == ">=") l = l >= r;
            else if (op == "<<" || op == ">>") {
                if (r < 0 || r >= 64)
                    return fail();
                uses_shift = true;
                l = op == "<<" ? int64(uint64(l) << r) : (l >> r);
            }
            else if (op == "+") l += r;
            else if (op == "-") l -= r;
            else if (op == "*") l *= r;
            else if (op == "/" || op == "%") {
                if (r == 0)
                    return fail();
                l = op == "/" ? l / r : l % r;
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
    bool qualified_name(std::string& name) {
        name.clear();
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
            size_t save = _i;
            ++_i;
            std::string name;
            if (qualified_name(name)) {
                while (accept("*") || accept("&")) {}
                if (peek() && peek()->is(')') && starts_operand(peek(1))
                    && !_lookup(_ctx, name))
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
            if (p->text == "true") { ++_i; return 1; }
            if (p->text == "false") { ++_i; return 0; }

            if (p->text == "static_cast" || p->text == "reinterpret_cast" || p->text == "const_cast") {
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

            if (p->text == "sizeof" || p->text == "alignof" || p->text == "offsetof" || p->text == "decltype")
                return fail();

            std::string name;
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

            std::optional<int64> v = _lookup(_ctx, name);
            if (!v)
                return fail();
            return *v;
        }

        return fail();
    }

    int64 number(sv s) {
        std::string digits;
        for (char c : s)
            if (c != '\'')
                digits += c;

        int base = 10;
        size_t i = 0;
        if (digits.size() > 1 && digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X'))
            base = 16, i = 2;
        else if (digits.size() > 1 && digits[0] == '0' && (digits[1] == 'b' || digits[1] == 'B'))
            base = 2, i = 2;
        else if (digits.size() > 1 && digits[0] == '0')
            base = 8, i = 1;

        uint64 v = 0;
        bool any = false;
        for (; i < digits.size(); ++i) {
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
        for (; i < digits.size(); ++i) {
            char c = (char)std::tolower((unsigned char)digits[i]);
            if (c != 'u' && c != 'l' && c != 'z')
                return fail();
        }

        if (!any)
            return fail();
        return int64(v);
    }

    int64 character(sv s) {
        size_t q = s.find('\'');
        if (q == sv::npos || s.size() < q + 3)
            return fail();
        sv body = s.substr(q + 1, s.size() - q - 2);
        if (body.size() == 1)
            return (unsigned char)body[0];
        if (body.size() >= 2 && body[0] == '\\') {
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
                for (size_t i = 2; i < body.size(); ++i) {
                    char c = body[i];
                    int d = std::isdigit((unsigned char)c) ? c - '0'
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

    const std::vector<tok_t>& _t;
    size_t _i = 0;
    bool _ok = true;
    lookup_fn _lookup;
    void* _ctx;
};


////////////////////////////////////////////////////////////////////////////////
///Declaration scanner, tracks scopes and extracts enums and type aliases
class parser
{
public:
    parser(scanner& sc, enum_index::impl& idx, const std::string& file)
        : _sc(sc), _idx(idx), _file(file)
    {}

    void run();

private:
    struct scope_t {
        enum kind_t { NS, CLASS, BLOCK, LOCAL } kind;
        std::string name;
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

    std::vector<std::string> scope_names() const {
        std::vector<std::string> r;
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

    static std::optional<int64> lookup(void* ctx, sv name);

    scanner& _sc;
    enum_index::impl& _idx;
    const std::string& _file;

    std::vector<scope_t> _scopes;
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
            if (t.text == "namespace") parse_namespace();
            else if (t.text == "enum") parse_enum(false);
            else if (t.text == "typedef") parse_typedef();
            else if (t.text == "using") parse_using();
            else if (t.text == "template") {
                if (next().is('<'))
                    skip_angle();
                else
                    push_back();
            }
            else if (t.text == "class" || t.text == "struct" || t.text == "union")
                parse_class_head();
            else if (t.text == "operator")
                parse_operator();
        }
        else if (t.is('{')) {
            open_block();
        }
        else if (t.is('}')) {
            if (!_scopes.empty())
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

    _scopes.push_back(scope_t{local ? scope_t::LOCAL : scope_t::BLOCK, std::string()});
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
    std::string name;

    for (;;) {
        const tok_t& t = next();
        if (t.kind == tok_t::IDENT) {
            if (t.text != "inline")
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

    std::string name(t.text);
    if (!next().is('=')) {
        push_back();
        skip_to_semicolon();
        return;
    }

    //using name = target;
    std::string target;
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
        if (!target.empty() && x.kind == tok_t::IDENT && std::isalnum((unsigned char)target.back()))
            target += ' ';
        target += x.text;
    }

    if (!fn && !in_local() && !target.empty()) {
        std::vector<std::string> sc = scope_names();
        std::string q = join(sc, sc.size());
        q = q.empty() ? name : q + "::" + name;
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
    std::vector<sv> toks;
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

    std::string target;
    for (size_t i = 0; i + 1 < toks.size(); ++i) {
        if (!target.empty() && is_ident_char(toks[i][0]) && is_ident_char(target.back()))
            target += ' ';
        target += toks[i];
    }

    std::vector<std::string> sc = scope_names();
    std::string q = join(sc, sc.size());
    q = q.empty() ? std::string(toks.back()) : q + "::" + std::string(toks.back());
    _idx.add_alias(alias_rec{q, std::move(sc), std::move(target)});
}

////////////////////////////////////////////////////////////////////////////////
void parser::parse_class_head()
{
    std::string name;

    for (;;) {
        const tok_t& t = next();

        if (t.kind == tok_t::IDENT) {
            if (t.text == "alignas" || t.text == "__declspec" || t.text == "__attribute__") {
                if (next().is('('))
                    skip_balanced('(', ')');
                else
                    push_back();
                continue;
            }
            if (t.text == "final")
                continue;
            if (!ends_with(name, "::"))
                name.clear();       //macros preceding the name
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

    std::vector<std::vector<sv>> params(1);
    int depth = 1;
    for (;;) {
        const tok_t& t = next();
        if (t.end()) return;
        if (t.is('(') || t.is('<')) ++depth;
        else if (t.is(')') || t.is('>')) {
            if (--depth == 0) break;
        }
        else if (t.is(',') && depth == 1) {
            params.emplace_back();
            continue;
        }
        params.back().push_back(t.text);
    }

    if (params.size() != 2)
        return;

    //type of the second parameter: strip const, &, and the parameter name
    std::vector<sv>& p = params[1];
    if (!p.empty() && p.back() != "&" && p.back() != "&&")
        p.pop_back();
    std::string type;
    for (sv s : p) {
        if (s == "const" || s == "&" || s == "&&" || s == "volatile")
            continue;
        type += s;
    }
    if (type.empty())
        return;

    //look for enum_class_type in the body
    const tok_t* t = &next();
    while (t->kind == tok_t::IDENT && (t->text == "const" || t->text == "noexcept"))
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
std::optional<int64> parser::lookup(void* ctx, sv name)
{
    parser* p = static_cast<parser*>(ctx);
    return p->_idx.lookup_constant(name, p->_cur_enum);
}

////////////////////////////////////////////////////////////////////////////////
void parser::parse_enum(bool is_typedef)
{
    std::string doc = _sc.take_doc();
    int line = _cur.line;

    bool scoped = false;
    const tok_t* t = &next();
    if (t->ident("class") || t->ident("struct")) {
        scoped = true;
        t = &next();
    }

    std::string name;
    for (;; t = &next()) {
        if (t->is('['))
            skip_balanced('[', ']');
        else if (t->kind == tok_t::IDENT) {
            if (!ends_with(name, "::"))
                name.clear();       //macros preceding the name
            name += t->text;
        }
        else if (t->is("::"))
            name += "::";
        else
            break;
    }

    std::string underlying;
    if (t->is(':')) {
        for (t = &next(); !t->end() && !t->is('{') && !t->is(';'); t = &next()) {
            if (!underlying.empty() && t->kind == tok_t::IDENT && is_ident_char(underlying.back()))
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
    auto e = std::make_unique<EnumDesc>();
    _cur_enum = e.get();
    int ppc0 = _sc.ppcond;

    int64 cur = -1;
    bool curvalid = true;
    bool neg = false, combos_ok = true, used_shift = false;
    int nsingle = 0;
    int prev_line = -1;
    EnumValue* prev = 0;

    auto attach_trailing = [&](int l) {
        std::string tr = _sc.take_trailing(l);
        if (prev && !tr.empty() && prev->doc.is_empty())
            prev->doc = to_token(tr);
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
        v->name = to_token(t->text);
        std::string vdoc = _sc.take_doc();
        if (!vdoc.empty())
            v->doc = to_token(vdoc);
        prev = v;
        prev_line = t->line;

        t = &next();
        while (t->is('[')) {
            skip_balanced('[', ']');
            t = &next();
        }

        bool has_or = false;
        if (t->is('=')) {
            std::vector<tok_t> expr;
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
            std::optional<int64> r = ev.eval();
            curvalid = r.has_value();
            if (curvalid)
                cur = *r;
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
            if (name.empty())
                name = a.text;
            else {
                std::vector<std::string> sc = scope_names();
                std::string q = join(sc, sc.size());
                q = q.empty() ? std::string(a.text) : q + "::" + std::string(a.text);
                _idx.add_alias(alias_rec{q, std::move(sc), name});
            }
        }
        else
            push_back();
    }

    if (name.empty() || in_local())
        return;

    std::vector<std::string> nss = scope_names();
    split_qualified(name, nss);

    e->name = to_token(nss.back());
    nss.pop_back();
    for (const std::string& s : nss)
        *e->nss.add() = to_token(s);

    std::string q = join(nss, nss.size());
    if (!q.empty())
        q += "::";
    q += to_std_name(e->name);
    e->nsname = to_token(q);

    e->underlying = to_token(underlying);
    e->bscoped = scoped;
    e->file = to_token(_file);
    e->line = line;

    if (doc.size() > 7 && sv(doc).substr(0, 7) == "@brief ")
        doc.erase(0, 7);
    e->doc = to_token(doc);

    std::string lname = q;
    for (char& c : lname) c = (char)std::tolower((unsigned char)c);
    bool flagname = lname.find("flag") != std::string::npos;

    e->bflags = !neg && combos_ok
        && (nsingle >= 3 || (nsingle >= 2 && (used_shift || flagname)));

    _idx.add_enum(std::move(e));
}

} //namespace


////////////////////////////////////////////////////////////////////////////////
std::optional<int64> enum_index::impl::lookup_constant(sv name, const EnumDesc* cur) const
{
    std::vector<std::string> parts;
    split_qualified(name, parts);
    if (parts.empty())
        return std::nullopt;

    const std::string& vname = parts.back();

    auto find_value = [&](const EnumDesc& e) -> std::optional<int64> {
        for (const EnumValue& v : e.values)
            if (v.bvalid && token(v.name) == to_token(vname))
                return v.value;
        return std::nullopt;
    };

    if (parts.size() == 1) {
        //current enum first
        if (cur)
            if (auto v = find_value(*cur))
                return v;

        //unscoped enumerators of other enums
        for (auto it = enums.rbegin(); it != enums.rend(); ++it)
            if (!(*it)->bscoped)
                if (auto v = find_value(**it))
                    return v;
        return std::nullopt;
    }

    //qualified: Enum::value or ns::value (unscoped)
    std::string prefix = join(parts, parts.size() - 1);
    auto matches = [&](const charstr& qn) {
        sv q(qn.ptr(), qn.len());
        return q == prefix || ends_with(q, "::" + prefix);
    };

    if (cur && (matches(cur->nsname) || token(cur->name) == to_token(prefix)))
        if (auto v = find_value(*cur))
            return v;

    for (auto it = enums.rbegin(); it != enums.rend(); ++it) {
        const EnumDesc& e = **it;
        if (matches(e.nsname))
            if (auto v = find_value(e))
                return v;

        //unscoped enumerator qualified by the enclosing scope
        if (!e.bscoped) {
            std::vector<std::string> nss;
            for (const charstr& s : e.nss)
                nss.emplace_back(s.ptr(), s.len());
            std::string sc = join(nss, nss.size());
            if (sc == prefix || ends_with(sc, "::" + prefix))
                if (auto v = find_value(e))
                    return v;
        }
    }

    return std::nullopt;
}

////////////////////////////////////////////////////////////////////////////////
static std::string path_key(const fs::path& p)
{
    std::string s = p.string();
    for (char& c : s) {
        if (c == '/') c = '\\';
        else c = (char)std::tolower((unsigned char)c);
    }
    return s;
}

static bool file_exists(const fs::path& p)
{
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}

////////////////////////////////////////////////////////////////////////////////
std::string enum_index::impl::find_include(const include_ref& inc, const fs::path& from_dir)
{
    fs::path ip(inc.name);
    if (ip.is_absolute())
        return file_exists(ip) ? ip.lexically_normal().string() : std::string();

    if (!inc.angle) {
        fs::path c = from_dir / ip;
        if (file_exists(c))
            return c.lexically_normal().string();
    }

    auto it = include_cache.find(inc.name);
    if (it != include_cache.end())
        return it->second;

    std::string found;

    for (const std::string& d : incdirs) {
        fs::path c = fs::path(d) / ip;
        if (file_exists(c)) {
            found = c.lexically_normal().string();
            break;
        }
    }

    if (found.empty()) {
        //quoted includes relative to the root files, then ancestor directories of root files
        for (const std::string& r : roots) {
            fs::path dir = fs::path(r).parent_path();
            while (!dir.empty()) {
                fs::path c = dir / ip;
                if (file_exists(c)) {
                    found = c.lexically_normal().string();
                    break;
                }
                fs::path up = dir.parent_path();
                if (up == dir)
                    break;
                dir = up;
            }
            if (!found.empty())
                break;
        }
    }

    include_cache.emplace(inc.name, found);
    return found;
}

////////////////////////////////////////////////////////////////////////////////
void enum_index::impl::scan_file(const std::string& path, int depth)
{
    if (depth > 64)
        return;

    fs::path fp = fs::absolute(fs::path(path)).lexically_normal();
    if (!visited.insert(path_key(fp)).second)
        return;

    FILE* f = 0;
    if (_wfopen_s(&f, fp.wstring().c_str(), L"rb") != 0 || !f)
        return;

    std::string text;
    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size > 0) {
        text.resize(size);
        text.resize(std::fread(text.data(), 1, size, f));
    }
    std::fclose(f);

    ++nfiles;

    std::string file = fp.string();
    scanner sc(text.data(), text.data() + text.size());
    parser ps(sc, *this, file);
    ps.run();

    fs::path dir = fp.parent_path();
    for (const include_ref& inc : sc.includes) {
        std::string ipath = find_include(inc, dir);
        if (!ipath.empty())
            scan_file(ipath, depth + 1);
    }
}

////////////////////////////////////////////////////////////////////////////////
void enum_index::impl::scan_all()
{
    scanned = true;
    for (size_t i = 0; i < roots.size(); ++i)
        scan_file(roots[i], 0);

    //enums streamed as strings by their metastream operators
    for (const stream_op_rec& so : stream_ops)
        if (const EnumDesc* e = resolve(so.type, so.scope, 0, 0))
            const_cast<EnumDesc*>(e)->bstring = true;
}

////////////////////////////////////////////////////////////////////////////////
const EnumDesc* enum_index::impl::find_qualified(const std::string& q, int depth)
{
    auto it = by_qname.find(q);
    if (it != by_qname.end())
        return enums[it->second].get();

    auto ia = alias_by_qname.find(q);
    if (ia != alias_by_qname.end() && depth < 8) {
        const alias_rec& a = aliases[ia->second];
        return resolve(a.target, a.scope, 0, depth + 1);
    }

    return 0;
}

////////////////////////////////////////////////////////////////////////////////
const EnumDesc* enum_index::impl::resolve(sv type, const std::vector<std::string>& scope, bool* ambiguous, int depth)
{
    std::string t;
    for (char c : type)
        if (!std::isspace((unsigned char)c))
            t += c;
    if (t.empty())
        return 0;

    if (t.size() > 2 && t[0] == ':' && t[1] == ':')
        return find_qualified(t.substr(2), depth);

    //from the innermost scope outwards
    for (size_t n = scope.size() + 1; n-- > 0;) {
        std::string p = join(scope, n);
        std::string q = p.empty() ? t : p + "::" + t;
        if (const EnumDesc* e = find_qualified(q, depth))
            return e;
    }

    //unique suffix match (covers using-directives and types from unrelated scopes)
    const EnumDesc* found = 0;
    std::string suffix = "::" + t;
    for (const auto& e : enums) {
        sv q(e->nsname.ptr(), e->nsname.len());
        if (q == t || ends_with(q, suffix)) {
            if (found && !(found->nsname == e->nsname)) {
                if (ambiguous)
                    *ambiguous = true;
                return 0;
            }
            if (!found)
                found = e.get();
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

        std::string s(d.ptr(), d.len());
        bool dup = false;
        for (const std::string& x : _p->incdirs)
            if (path_key(fs::path(x)) == path_key(fs::path(s)))
                dup = true;
        if (!dup)
            _p->incdirs.push_back(std::move(s));
    }
}

void enum_index::add_root(token path)
{
    _p->roots.emplace_back(path.ptr(), path.len());
}

const EnumDesc* enum_index::resolve(token type, const dynarray<charstr>& scope, bool* ambiguous)
{
    if (!_p->scanned)
        _p->scan_all();

    std::vector<std::string> sc;
    for (const charstr& s : scope)
        split_qualified(sv(s.ptr(), s.len()), sc);

    return _p->resolve(sv(type.ptr(), type.len()), sc, ambiguous, 0);
}

uint enum_index::files_scanned() const { return _p->nfiles; }

uint enum_index::enums_found() const { return uint(_p->enums.size()); }
