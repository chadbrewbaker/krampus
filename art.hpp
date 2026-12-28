// MIT License, see LICENSE
// AI-assisted (Claude), human review required.

// The findings with Santa's train and Krampus: krampus --game, or --art FILE. Each dark elf is one finding, above its place and what to do. No line is wider than the train, unless a name is.
#pragma once
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace santa {

struct Elf { int order; std::string head, text, fix; };       // order: errors first

inline void wrap(std::string& out, const std::string& t, size_t wide = 64) {
    std::string l;
    for (size_t a = 0; a < t.size();) {
        while (a < t.size() && t[a] == ' ') ++a;
        size_t b = std::min(t.find(' ', a), t.size());
        if (b == a) break;
        if (!l.empty() && l.size() + 1 + b - a > wide) out += l + "\n", l.clear();
        l += (l.empty() ? "" : " ") + t.substr(a, b - a), a = b;
    }
    if (!l.empty()) out += l + "\n";
}

inline std::string night(std::vector<Elf> elves, int proved, int asked, size_t most) {
    std::set<std::string> got;                                 // the same place from several files is one elf
    std::vector<Elf> e;
    for (auto& x : elves) if (got.insert(x.head).second) e.push_back(x);
    std::stable_sort(e.begin(), e.end(), [](const Elf& a, const Elf& b) { return a.order < b.order; });
    std::vector<std::string> says;
    says.push_back(e.empty() ? "\"Not one of my elves aboard. Bah.\"" : "\"I snuck " + std::to_string(e.size()) + (e.size() == 1 ? " dark elf aboard.\"" : " dark elves aboard.\""));
    if (asked) says.push_back("\"z3 proved " + std::to_string(proved) + " of " + std::to_string(asked) + " bounded.\"");
    std::string w = R"(
      ( )  o
   (   )
    o ||     ____   _______  _______  _______  _______  _______
    __||____| [] | |       ||       ||       ||       ||       |
   |  SANTA  2026| |       ||       ||       ||       ||       |
   |_____________|=|_______||_______||_______||_______||_______|
   <(o)-(o)-(o)-(o)-(o)-(o)--(o)-(o)--(o)-(o)--(o)-(o)--(o)-(o)-

)";
    w.erase(0, 1);
    size_t n = 0;
    for (std::string l : {R"(     (\         /))", R"(      \\_ ,,, _//)", R"(      (  \ | /  ))", R"(      <  (@ @)  >)", R"(       \  \_/  /)", R"(      __)  U  (__)", R"(     /  |#####|  \__,-~~-.)", R"(    /_/ |#####| \_\ ( SACK ))", R"(        d     b     `-..-')", R"(         KRAMPUS)"}) {
        if (n >= 3 && n - 3 < says.size()) l.resize(26, ' '), l += says[n - 3];
        w += l + "\n", ++n;
    }
    for (size_t k = 0; k < e.size() && k < most; ++k) {
        w += "\n                              /#\\\n                             <@.@>\n                              ]#[\n";
        wrap(w, e[k].head), wrap(w, e[k].text);
        if (!e[k].fix.empty()) wrap(w, "Fix: " + e[k].fix + ".");
    }
    if (e.size() > most) w += "\n  " + std::to_string(e.size() - most) + " more hide behind the coal: --art FILE shows them all.\n";
    return w;
}

}
