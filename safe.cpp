// MIT License, see LICENSE
// AI-assisted (Claude), human review required.

// santa safe, the part that a compiler sees best: calls without a limit, stack of a computed size, recursion, large
// arguments by value, and results of the C library, POSIX and libuv that nobody looks at. It adds warnings (-Wplugin-safe) at the line of the source, for C and C++, when the program is
// linked. One C++ file that says `[[safe::check]]` turns it on for the whole program: on.cpp here does nothing else.
//
//     ftlc-plugins main.c util.c plugins/krampus/on.cpp -o main
//
// Not seen here, as the compiler shows a plugin no statements: loops, `T a[n]`, how large a frame is (ftlc
// --facts=FILE says it for each function), and anything inside assembly:
// asm.cpp reads that, as text, and `santa safe` reads it all in the machine code.
#include <cstdio>
#include "asm.hpp"
#include "plugin/plugin.h"

namespace Ftl::Plugins::Safe {

using namespace Ftl::Plugin;
using PType = Ftl::Plugin::Type;
constexpr u64 large = 16384;   // bytes by value

struct Rule {
    StringView name;
    i32 target;                // the argument that is written, or -1
    StringView text;
};
constexpr Rule rules[] = {
    {"gets", 0, "has no limit: use fgets"},
    {"strcpy", 0, "does not know how large the target is: use snprintf or memcpy with a length"},
    {"stpcpy", 0, "does not know how large the target is: use memcpy with a length"},
    {"strcat", 0, "does not know how large the target is: use snprintf"},
    {"sprintf", 0, "does not know how large the target is: use snprintf"},
    {"vsprintf", 0, "does not know how large the target is: use vsnprintf"},
    {"wcscpy", 0, "does not know how large the target is: use wmemcpy with a length"},
    {"alloca", -1, "takes stack of a size that is computed while it runs"},
    {"__builtin_alloca", -1, "takes stack of a size that is computed while it runs"},
};

StringView plain(StringView n) {
    if (n.starts_with("std::")) n = n.substr(5);
    if (n.starts_with("__builtin_") && n != "__builtin_alloca") n = n.substr(10);
    return n;
}

// The compiler shows a plugin where a call is, not what becomes of its result. The source does: `fclose(f);` is a statement of its own.
struct Sources {
    std::map<std::string, std::string> files;                  // without comments, strings and lines of the preprocessor
    const std::string& read(StringView name) {
        const std::string n(name.data(), name.size());
        auto [it, first] = files.try_emplace(n);
        std::string& s = it->second;
        if (!first) return s;
        if (FILE* f = std::fopen(n.c_str(), "rb")) {
            char b[1 << 14];
            for (size_t k; (k = std::fread(b, 1, sizeof b, f)) > 0;) s.append(b, k);
            std::fclose(f);
        }
        bool line = true;                                      // only blanks since it began
        for (size_t a = 0; a < s.size(); ++a) {
            size_t e = a;
            const char c = s[a];
            if (c == '\n') { line = true; continue; }
            if (c == '/' && a + 1 < s.size() && s[a + 1] == '/') e = std::min(s.find('\n', a), s.size());
            else if (c == '/' && a + 1 < s.size() && s[a + 1] == '*') { e = s.find("*/", a + 2); e = e == std::string::npos ? s.size() : e + 2; }
            else if (c == '#' && line) { for (e = a; e < s.size() && (s[e] != '\n' || s[e - 1] == '\\'); ) ++e; }
            else if (c == '"' && a && s[a - 1] == 'R') {
                const size_t p = s.find('(', a);
                const std::string end = p == std::string::npos ? "" : ")" + s.substr(a + 1, p - a - 1) + "\"";
                e = end.empty() ? s.size() : s.find(end, p);
                e = e == std::string::npos ? s.size() : e + end.size();
            } else if (c == '"' || (c == '\'' && !(a && std::isalnum((unsigned char)s[a - 1])))) {
                for (e = a + 1; e < s.size() && s[e] != c && s[e] != '\n'; ++e) if (s[e] == '\\') ++e;
                e = std::min(e + 1, s.size());
            }
            if (e == a) { line = line && (c == ' ' || c == '\t'); continue; }
            const bool text = c == '"' || c == '\'';
            for (size_t k = a; k < e; ++k) if (s[k] != '\n') s[k] = text ? '0' : ' ';
            a = e - 1;
        }
        return s;
    }
    static bool letter(char c) { return std::isalnum((unsigned char)c) || c == '_'; }
    bool thrown_away(const Pos& at, StringView name) {
        const std::string& s = read(at.file);
        size_t o = 0;
        for (u32 l = 1; l < at.line; ++l) { o = s.find('\n', o); if (o == std::string::npos) return false; ++o; }
        o += at.col ? at.col - 1 : 0;
        while (o < s.size() && (s.compare(o, 5, "std::") == 0 || s.compare(o, 2, "::") == 0)) o += s[o] == 's' ? 5 : 2;
        if (o >= s.size() || s.compare(o, name.size(), name.data(), name.size()) != 0) return false;      // in a macro
        size_t e = o + name.size();
        auto blank = [&](size_t k) { return s[k] == ' ' || s[k] == '\t' || s[k] == '\n' || s[k] == '\r'; };
        while (e < s.size() && blank(e)) ++e;
        if (e >= s.size() || s[e] != '(') return false;
        for (int d = 0; e < s.size(); ++e) { d += (s[e] == '(') - (s[e] == ')'); if (!d) break; }
        for (++e; e < s.size() && blank(e);) ++e;
        if (e >= s.size() || s[e] != ';') return false;
        auto back = [&] { while (o && blank(o - 1)) --o; };
        back();
        if (o >= 2 && s.compare(o - 2, 2, "::") == 0) { o -= 2; if (o >= 3 && s.compare(o - 3, 3, "std") == 0) o -= 3; }
        back();
        if (!o || s[o - 1] == ';' || s[o - 1] == '{' || s[o - 1] == '}') return true;
        auto word = [&](size_t end) { size_t b = end; while (b && letter(s[b - 1])) --b; return s.substr(b, end - b); };
        if (s[o - 1] == ')') {                                 // if (x) fclose(f);  but (void)fclose(f) says that it is on purpose
            int d = 0;
            for (; o; --o) { d += (s[o - 1] == ')') - (s[o - 1] == '('); if (!d) break; }
            if (o) --o;
            back();
            const std::string w = word(o);
            return w == "if" || w == "while" || w == "for" || w == "switch" || w == "constexpr";
        }
        if (s[o - 1] == ':') {                                 // case 3: fclose(f);
            size_t b = s.find_last_of(";{}", o - 1);
            for (b = b == std::string::npos ? 0 : b + 1; b < o && blank(b);) ++b;
            return s.compare(b, 5, "case ") == 0 || s.compare(b, 7, "default") == 0;
        }
        const std::string w = word(o);
        return w == "else" || w == "do";
    }
};

struct Cycles {                // Tarjan: the functions that can reach themselves
    UnorderedMap<const Decl*, i32> num, low;
    Vec<const Decl*> stack;
    Vec<Vec<const Decl*>> found;
    void visit(const Decl* d) {
        i32 k = i32(num.size()) + 1;
        num[d] = low[d] = k;
        stack.push_back(d);
        bool self = false;
        for (const CallSite& c : d->calls) {
            const Decl* t = c.callee;
            if (!t || !t->has_body) continue;
            self |= t == d;
            if (!num.contains(t)) visit(t), low[d] = min(low[d], low[t]);
            else if (contains(stack, t)) low[d] = min(low[d], num[t]);
        }
        if (low[d] != k) return;
        Vec<const Decl*> g;
        while (true) {
            const Decl* t = stack.back();
            stack.pop_back();
            g.push_back(t);
            if (t == d) break;
        }
        if (g.size() > 1 || self) found.push_back(std::move(g));
    }
};

void check(const Ftl::Plugin::Program& p, Diags& out) {
    Cycles c;
    Sources sources;
    for (const Decl* d : p.decls) {
        if (!d->is(Decl::Kind::Function) || !d->has_body || !d->pos) continue;
        for (const CallSite& s : d->calls) {
            StringView n = plain(s.name);
            for (const Rule& r : rules)
                if (n == r.name) {
                    String t = "`" + String(n) + "` " + String(r.text);
                    if (r.target >= 0 && usize(r.target) < s.args.size() && s.args[usize(r.target)]->is(PType::Kind::Array))
                        t += " (here " + std::to_string(s.args[usize(r.target)]->size) + " bytes)";
                    out.warning(s.pos, t);
                }
        }
        for (const CallSite& s : d->calls) {
            const StringView n = plain(s.name);
            const std::string name(n.data(), n.size());
            if (!santa::Lint::fails(name) || (s.callee && s.callee->has_body) || !s.pos || !sources.thrown_away(s.pos, n)) continue;
            String t = "nobody looks at the result of `" + String(n) + "`";
            for (const santa::Why* w = santa::why_table; w->call; ++w)
                if (name == w->call) t += ". " + String(w->text);
            if (!t.ends_with(".")) t += ".";
            out.warning(s.pos, t + " Fix: check it, or write (void) before it if that is on purpose.");
        }
        for (const Param& a : d->params)
            if (a.type && !a.type->is(PType::Kind::Reference) && !a.type->is(PType::Kind::Array) && a.type->size > large)
                out.warning(d->pos, "`" + String(a.name) + "` puts " + std::to_string(a.type->size) + " bytes on the stack at each call: pass a pointer");
        if (!c.num.contains(d)) c.visit(d);
    }
    for (const Vec<const Decl*>& g : c.found) {
        const Decl* d = g.back();
        String t = "`" + d->qualified + "` can reach itself";
        if (g.size() > 1) {
            t += " by ";
            usize shown = min(g.size() - 1, usize(4));
            for (usize k = 0; k < shown; ++k) t += (k ? ", `" : "`") + g[g.size() - 2 - k]->qualified + "`";
            if (g.size() - 1 > shown) t += " and " + std::to_string(g.size() - 1 - shown) + " more";
        }
        out.warning(d->pos, t + ": how deep it goes depends on the data");
    }
}

}

FTLC_PLUGIN({.name = "safe", .check = Ftl::Plugins::Safe::check, .attributes = {"check"}});
