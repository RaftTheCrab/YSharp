#include "codegen_c.hpp"
#include "diag.hpp"
#include "lexer.hpp"
#include "parser.hpp"
#include "sema.hpp"

#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace fs = std::filesystem;

static bool read_file(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

static bool write_file(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out << content;
    return true;
}

static std::string mod_slug(const std::string& mpath) {
    std::string out;
    for (char c : mpath) out += (c == '.' ? '_' : c);
    return out;
}

static std::string mod_rel_path(const std::string& mpath) {
    std::string out;
    for (char c : mpath) out += (c == '.' ? '/' : c);
    return out + ".ys";
}

static void rewrite_mod_expr(ysc::Expr& e,
                             const std::unordered_map<std::string, std::string>& fn_map) {
    if (e.kind == ysc::Expr::Kind::Call) {
        auto it = fn_map.find(e.name);
        if (it != fn_map.end()) e.name = it->second;
    }
    if (e.lhs) rewrite_mod_expr(*e.lhs, fn_map);
    if (e.rhs) rewrite_mod_expr(*e.rhs, fn_map);
    for (auto& a : e.args) rewrite_mod_expr(*a.value, fn_map);
    for (auto& f : e.fields) rewrite_mod_expr(*f.value, fn_map);
    for (auto& el : e.elems) rewrite_mod_expr(*el, fn_map);
}

static void rewrite_mod_stmt(ysc::Stmt& s,
                             const std::unordered_map<std::string, std::string>& fn_map) {
    if (s.expr) rewrite_mod_expr(*s.expr, fn_map);
    if (s.end_expr) rewrite_mod_expr(*s.end_expr, fn_map);
    if (s.index_expr) rewrite_mod_expr(*s.index_expr, fn_map);
    if (s.value) rewrite_mod_expr(*s.value, fn_map);
    for (auto& b : s.body) rewrite_mod_stmt(*b, fn_map);
    for (auto& b : s.else_body) rewrite_mod_stmt(*b, fn_map);
    for (auto& arm : s.arms) {
        for (auto& b : arm.body) rewrite_mod_stmt(*b, fn_map);
    }
}

struct ModuleLoader {
    ysc::DiagList& diags;
    std::deque<std::string> sources;
    std::unordered_set<std::string> loading;
    std::unordered_map<std::string, std::vector<ysc::ModuleExport>> loaded;

    bool load_imports(const std::string& cur_file, ysc::Program& root,
                      std::vector<ysc::ModuleExport>& out_exports) {
        fs::path base_dir = fs::path(cur_file).parent_path();
        for (const auto& imp : root.imports) {
            std::string rel = mod_rel_path(imp.module_path);
            fs::path target = base_dir / rel;
            if (!fs::exists(target)) {
                fs::path stdlib_target = fs::path("stdlib") / rel;
                if (fs::exists(stdlib_target)) target = stdlib_target;
            }
            std::error_code ec;
            std::string canon = fs::weakly_canonical(target, ec).string();
            if (ec || canon.empty()) canon = target.string();

            if (loading.count(canon)) {
                diags.error("E0601", imp.span,
                            "circular module import detected: '" + imp.module_path + "'");
                return false;
            }

            if (!loaded.count(canon)) {
                std::string msrc;
                if (!read_file(target.string(), msrc)) {
                    diags.error("E0603", imp.span,
                                "cannot find module '" + imp.module_path + "' (" +
                                target.string() + ")");
                    return false;
                }
                sources.push_back(std::move(msrc));
                loading.insert(canon);

                ysc::Lexer lexer(target.string(), sources.back(), diags);
                auto tokens = lexer.tokenize();
                ysc::Parser parser(tokens, diags);
                ysc::Program mprog = parser.parse_program();
                if (!diags.empty()) {
                    loading.erase(canon);
                    return false;
                }

                std::vector<ysc::ModuleExport> child_exports;
                if (!load_imports(target.string(), mprog, child_exports)) {
                    loading.erase(canon);
                    return false;
                }
                loading.erase(canon);

                std::string prefix = mod_slug(imp.module_path) + "__";
                std::vector<ysc::ModuleExport> exports;

                for (auto& g : mprog.globals) {
                    std::string orig = g.name;
                    g.name = prefix + orig;
                    exports.push_back({"", imp.module_path, orig, g.name, g.is_pub});
                    root.globals.push_back(std::move(g));
                }
                for (auto& sd : mprog.structs) {
                    std::string orig = sd.name;
                    sd.name = prefix + orig;
                    exports.push_back({"", imp.module_path, orig, sd.name, sd.is_pub});
                    root.structs.push_back(std::move(sd));
                }
                for (auto& ed : mprog.enums) {
                    std::string orig = ed.name;
                    ed.name = prefix + orig;
                    exports.push_back({"", imp.module_path, orig, ed.name, ed.is_pub});
                    root.enums.push_back(std::move(ed));
                }
                std::unordered_map<std::string, std::string> fn_map;
                for (auto& fn : mprog.functions) {
                    std::string orig = fn.name;
                    fn.name = prefix + orig;
                    fn_map[orig] = fn.name;
                    exports.push_back({"", imp.module_path, orig, fn.name, fn.is_pub});
                }
                for (auto& fn : mprog.functions) {
                    for (auto& st : fn.body) rewrite_mod_stmt(*st, fn_map);
                    root.functions.push_back(std::move(fn));
                }
                for (auto& ci : mprog.c_imports) {
                    root.c_imports.push_back(std::move(ci));
                }
                loaded[canon] = std::move(exports);
            }

            for (auto ex : loaded[canon]) {
                ex.alias = imp.alias;
                out_exports.push_back(std::move(ex));
            }
        }
        return true;
    }
};

int main(int argc, char** argv) {
    std::string input;
    std::string output = "out.c";
    bool json = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            std::cout << "usage: ysc <input.ys> [-o <out.c>] [--json]\n"
                      << "options:\n"
                      << "  -o <out.c>   Write generated C17 output to <out.c> (default: out.c)\n"
                      << "  --json       Emit diagnostics as JSON\n"
                      << "  -h, --help   Show this help message\n";
            return 0;
        } else if (arg == "--json") {
            json = true;
        } else if (arg == "-o" && i + 1 < argc) {
            output = argv[++i];
        } else if (input.empty()) {
            input = arg;
        } else {
            std::cerr << "ysc: unexpected argument '" << arg << "'\n";
            return 1;
        }
    }

    if (input.empty()) {
        std::cerr << "usage: ysc <input.ys> [-o <out.c>] [--json]\n";
        return 1;
    }

    std::string src;
    if (!read_file(input, src)) {
        std::cerr << "ysc: cannot open '" << input << "'\n";
        return 1;
    }

    ysc::DiagList diags;
    ysc::Lexer lexer(input, src, diags);
    auto tokens = lexer.tokenize();

    ysc::Parser parser(tokens, diags);
    auto prog = parser.parse_program();

    if (diags.empty() && !prog.imports.empty()) {
        ModuleLoader loader{diags, {}, {}, {}};
        std::error_code ec;
        std::string root_canon = fs::weakly_canonical(fs::path(input), ec).string();
        if (ec || root_canon.empty()) root_canon = input;
        loader.loading.insert(root_canon);
        loader.load_imports(input, prog, prog.mod_exports);
        loader.loading.erase(root_canon);
    }

    if (diags.empty()) {
        ysc::check_program(prog, diags);
    }

    if (!diags.empty()) {
        if (json) diags.print_json();
        else diags.print_text();
        return 1;
    }

    std::string c_code = ysc::emit_c17(prog);
    if (!write_file(output, c_code)) {
        std::cerr << "ysc: cannot write '" << output << "'\n";
        return 1;
    }

    if (json) diags.print_json();
    return 0;
}
