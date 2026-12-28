// MIT License, see LICENSE
// AI-assisted (Claude), human review required.

// __import("x.s") in a C++ file: the rules of asm.hpp on assembly, as warnings at its lines (-Wplugin-safeasm), and then the assembly goes on into the program as a file-scope asm.
// ftlc assembles only for x86-64: for other targets, or with KRAMPUS=lint in the environment, it is only looked at. KRAMPUS=all shows what is usual in C too, KRAMPUS=prove what z3 cannot prove bounded (prove.hpp).
// (FTLC_NOCACHE=1 with it, or ftlc answers from its cache.) A .S file has to go through `cc -E` first.
#include "asm.hpp"
#include "prove.hpp"
#include "plugin/plugin.h"

namespace Ftl::Plugins::SafeAsm {

void provide(const Ftl::Plugin::FileIn& in, Ftl::Plugin::Out& out) {
    const char* e = std::getenv("KRAMPUS");
    if (!e) e = std::getenv("SANTA_SAFE");
    const StringView mode = e ? e : "";
    santa::Reader r;
    r.read(std::string_view(in.bytes.data(), in.bytes.size()));
    for (const auto& p : r.problems) out.warning(0, "not followed: " + String(p));
    santa::Lint l(r);
    l.run();
    if (mode == "prove") {
        santa::Prove p(l);
        p.run();
        if (!p.trouble.empty()) out.warning(0, String(p.trouble));
    }
    for (const santa::Finding& x : l.found) {
        if (x.level == santa::Level::Usual && mode != "all") continue;
        String t = x.line ? String(x.file) + ":" + std::to_string(x.line) + ": " : String();
        t += String(santa::title(x)) + ". " + String(santa::plain_text(santa::sentence(x.text)));
        if (const std::string w = santa::why(x); !w.empty()) t += " " + String(w);
        if (const char* fix = santa::rule_of(x.rule).fix; *fix) t += " Fix: " + String(fix) + ".";
        out.warning(x.at, t);
    }
    if constexpr (target_is_x64) {
        if (mode == "lint") return;
        String t = "__asm__(";
        usize lines = 0;
        for (usize b = 0; b < in.bytes.size();) {
            usize n = in.bytes.find('\n', b);
            if (n == StringView::npos) n = in.bytes.size();
            StringView s = in.bytes.substr(b, n - b);
            b = n + 1;
            StringView w = s.substr(min(s.find_first_not_of(" \t"), s.size()));
            bool gone = false;                                  // what only debuggers and linkers read, and ftlc does not take
            for (StringView d : {".addrsig", ".ident", ".cfi_", ".loc", ".file", "endbr64"}) gone |= w.starts_with(d);
            t += Ftl::Plugin::cxx_string(gone ? String("\n") : String(s) + "\n") + "\n";
            ++lines;
        }
        if (lines) out.code(t + ");", 0);
    }
}

}

FTLC_PLUGIN({.name = "safeasm", .providers = {".s"}, .provide = Ftl::Plugins::SafeAsm::provide});
