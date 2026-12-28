// MIT License, see LICENSE
// AI-assisted (Claude), human review required. The rules of asm.hpp as a command: krampus [--all] [--prove] [--stack BYTES] [--heap BYTES] [--tsv] [--game] [--art FILE] [--log FILE] FILE.s ..  (c++ -std=c++20 -O2 asm_main.cpp -o krampus)
// --prove: warn where z3 cannot prove that memory is bounded, --stack BYTES and --heap BYTES: the bounds (prove.hpp). --all: also what is usual in C. --tsv: a line for each finding, for programs: rule, function, place, text
// --game: the findings with the train and Krampus. --art FILE: the same into a file, all of them, beside the usual report. --log FILE: what ftlc-plugins printed, its warnings of KRAMPUS join in (for --game and --art)
#include <cstdio>
#include <map>
#include "art.hpp"
#include "asm.hpp"
#include "prove.hpp"

static std::map<std::string, std::string> folder;
static std::string source(const std::string& file, unsigned line, bool cut = true) {      // that line of the source, if it is here
    FILE* f = std::fopen(file.c_str(), "rb");
    if (!f) if (auto it = folder.find(file); it != folder.end()) f = std::fopen((it->second + "/" + file).c_str(), "rb");
    if (!f) return {};
    std::string s;
    for (int c; (c = std::fgetc(f)) != EOF;) {
        if (line == 1 && c != '\n') s += char(c);
        if (c == '\n' && !--line) break;
    }
    std::fclose(f);
    s = std::string(santa::trim(s));
    return cut && s.size() > 100 ? s.substr(0, 97) + "..." : s;
}

static bool printed(const std::string& l) {
    for (const char* w : {"printf", "fputs", "puts"}) if (l.find(w) != std::string::npos) return l.find("fwrite") == std::string::npos;
    return false;
}

// `io.cpp:108:5: warning: text [-Wplugin-safe]`
static void read_log(const std::string& s, std::vector<santa::Elf>& elves) {
    for (size_t a = 0; a < s.size();) {
        const size_t e = std::min(s.find('\n', a), s.size());
        std::string l = s.substr(a, e - a);
        a = e + 1;
        const size_t w = l.find(": warning: "), p = l.rfind(" [-Wplugin-safe");
        if (w == std::string::npos || p == std::string::npos || p < w) continue;
        std::string t = l.substr(w + 11, p - w - 11), fix;
        t.erase(std::remove(t.begin(), t.end(), '`'), t.end());               // as the other findings: without the marks of code
        if (const size_t f = t.find(" Fix: "); f != std::string::npos) fix = t.substr(f + 6), t.resize(f);
        if (!fix.empty() && fix.back() == '.') fix.pop_back();
        if (!t.empty() && t.back() != '.') t += '.';
        std::string at = l.substr(0, w);                                      // the line will do
        if (const size_t c = at.rfind(':'); c != std::string::npos && at.rfind(':', c - 1) != std::string::npos) at.resize(c);
        elves.push_back({1, at + ": warning: " + t, "", fix});
    }
}

int main(int argc, char** argv) {
    bool all = false, tsv = false, prove = false, game = false;
    std::string art;
    std::vector<santa::Elf> elves;
    long long stack = 0, heap = 0;
    int proved = 0, asked = 0;
    int n[3] = {0, 0, 0};
    for (int a = 1; a < argc; ++a) {
        if (std::string_view(argv[a]) == "--all") { all = true; continue; }
        if (std::string_view(argv[a]) == "--tsv") { tsv = true; continue; }
        if (std::string_view(argv[a]) == "--prove") { prove = true; continue; }
        if (std::string_view(argv[a]) == "--game") { game = true; continue; }
        if (std::string_view(argv[a]) == "--art" && a + 1 < argc) { art = argv[++a]; continue; }
        const bool log = std::string_view(argv[a]) == "--log" && a + 1 < argc;
        if (log) ++a;
        if ((std::string_view(argv[a]) == "--stack" || std::string_view(argv[a]) == "--heap") && a + 1 < argc) {
            const long long v = std::strtoll(argv[a + 1], nullptr, 0);
            if (v <= 0) { std::fprintf(stderr, "%s: how many bytes?\n", argv[a]); return 2; }
            (argv[a][2] == 's' ? stack : heap) = v, prove = true, ++a;
            continue;
        }
        FILE* f = log && std::string_view(argv[a]) == "-" ? stdin : std::fopen(argv[a], "rb");
        if (!f) { std::fprintf(stderr, "%s: cannot be read\n", argv[a]); return 2; }
        std::string s;
        char buf[1 << 16];
        for (size_t k; (k = std::fread(buf, 1, sizeof buf, f)) > 0;) s.append(buf, k);
        if (f != stdin) std::fclose(f);
        if (log) { read_log(s, elves); continue; }
        santa::Reader r;
        r.read(s);
        for (auto& p : r.problems) std::fprintf(game ? stderr : stdout, tsv ? "problem\t\t%s\t%s\n" : "%s: note: not followed: %s\n\n", argv[a], p.c_str());
        folder = r.folder;
        santa::Lint l(r);
        l.run();
        if (prove) {
            santa::Prove p(l);
            if (stack) p.stack = stack;
            if (heap) p.heap = heap;
            p.run();
            if (!p.trouble.empty()) { std::fprintf(stderr, "%s: %s\n", argv[a], p.trouble.c_str()); return 2; }
            proved += p.proved, asked += p.asked;
        }
        auto line = [&](unsigned at) { return 1 + int(std::count(s.begin(), s.begin() + at, '\n')); };
        if (tsv) {
            for (auto& x : l.found)
                if (all || x.level != santa::Level::Usual) std::printf("%s\t%s\t%s:%d\t%s%s\n", x.rule.c_str(), x.function.c_str(), argv[a], line(x.at), x.line ? (x.file + ":" + std::to_string(x.line) + ": ").c_str() : "", x.text.c_str()), ++n[x.level == santa::Level::Usual];
            continue;
        }
        for (const char* level : {"error", "warning", "note"}) {
            std::map<std::string, std::vector<const santa::Finding*>> same;       // the same thing in the same function is said once
            std::vector<std::string> order;
            for (auto& x : l.found) {
                if ((x.level == santa::Level::Usual && !all) || std::string_view(santa::rule_of(x.rule).level) != level) continue;
                std::string k = santa::title(x) + (x.rule == "kernel" ? x.text : "");
                if (!same.count(k)) order.push_back(k);
                same[k].push_back(&x);
            }
            for (auto& k : order) {
                auto& all_of = same[k];                                        // the compiler makes fwrite of fprintf(f, "..") and fputs, whose results are not asked for anywhere
                all_of.erase(std::remove_if(all_of.begin(), all_of.end(), [&](const santa::Finding* y) { return y->call == "fwrite" && y->line && !all && printed(source(y->file, y->line, false)); }), all_of.end());
                if (all_of.empty()) continue;
                const santa::Finding& x = *all_of[0];
                std::string here = std::string(argv[a]) + ":" + std::to_string(line(x.at));
                ++n[*level == 'e' ? 0 : *level == 'w' ? 1 : 2];
                const std::string text = santa::plain_text(santa::sentence(x.text)), fix = santa::rule_of(x.rule).fix, why = santa::why(x);
                if (*level != 'n') elves.push_back({*level == 'w', (x.line ? x.file + ":" + std::to_string(x.line) : here) + ": " + level + ": " + santa::title(x), text + (why.empty() ? "" : " " + why), fix});
                if (game) continue;
                std::printf("%s: %s: %s\n", x.line ? (x.file + ":" + std::to_string(x.line)).c_str() : here.c_str(), level, santa::title(x).c_str());
                size_t b = x.at, e = s.find('\n', b);
                std::string code = x.line ? source(x.file, x.line) : std::string();
                if (code.empty()) code = santa::trim(std::string_view(s).substr(b, (e == std::string::npos ? s.size() : e) - b));
                std::printf("    | %s\n    %s", code.c_str(), santa::plain_text(santa::sentence(x.text)).c_str());
                if (std::string w = santa::why(x); !w.empty()) std::printf(" %s", w.c_str());
                std::printf("\n");
                if (*santa::rule_of(x.rule).fix) std::printf("    Fix: %s.\n", santa::rule_of(x.rule).fix);
                std::string more;
                std::vector<std::string> told{x.line ? x.file + ":" + std::to_string(x.line) : here};
                for (auto* y : same[k]) {
                    std::string p = y->line ? y->file + ":" + std::to_string(y->line) : std::string(argv[a]) + ":" + std::to_string(line(y->at));
                    if (std::find(told.begin(), told.end(), p) == told.end()) told.push_back(p), more += (more.empty() ? "" : ", ") + p;
                }
                if (!more.empty()) std::printf("    Also at %s.\n", more.c_str());
                if (x.line) std::printf("    (%s)\n", here.c_str());
                std::printf("\n");
            }
        }
    }
    if (!art.empty()) {
        FILE* f = std::fopen(art.c_str(), "wb");
        if (!f) { std::fprintf(stderr, "%s: cannot be written\n", art.c_str()); return 2; }
        const std::string w = santa::night(elves, proved, asked, ~size_t(0));
        std::fwrite(w.data(), 1, w.size(), f);
        std::fclose(f);
    }
    if (game) std::fputs(santa::night(elves, proved, asked, 20).c_str(), stdout);
    else if (!tsv) {
        if (prove) std::printf("%d of %d uses of memory proved bounded\n", proved, asked);
        if (n[0] + n[1] + n[2] == 0) std::printf("nothing found\n");
        else std::printf("%d error%s, %d warning%s, %d note%s\n", n[0], n[0] == 1 ? "" : "s", n[1], n[1] == 1 ? "" : "s", n[2], n[2] == 1 ? "" : "s");
    }
    return n[0] + n[1] > 0 || (tsv && n[0]);
}
