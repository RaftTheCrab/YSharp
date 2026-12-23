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

static std::string rewrite_type_name(const std::string& t,
                                     const std::unordered_map<std::string, std::string>& type_map) {
    auto it = type_map.find(t);
    if (it != type_map.end()) return it->second;

    if (!t.empty() && t.back() == '?') {
        return rewrite_type_name(t.substr(0, t.size() - 1), type_map) + "?";
    }
    if (size_t bang = t.find('!'); bang != std::string::npos) {
        std::string ok = rewrite_type_name(t.substr(0, bang), type_map);
        std::string err = rewrite_type_name(t.substr(bang + 1), type_map);
        return ok + "!" + err;
    }
    if (size_t lt = t.find('<'); lt != std::string::npos && t.back() == '>') {
        std::string head = t.substr(0, lt);
        std::string inner = t.substr(lt + 1, t.size() - lt - 2);
        // Split top-level commas inside <...>
        std::string out = rewrite_type_name(head, type_map) + "<";
        int depth = 0;
        size_t start = 0;
        for (size_t i = 0; i <= inner.size(); ++i) {
            if (i < inner.size()) {
                if (inner[i] == '<') ++depth;
                else if (inner[i] == '>') --depth;
            }
            if ((i == inner.size() || (inner[i] == ',' && depth == 0))) {
                std::string part = inner.substr(start, i - start);
                size_t a = part.find_first_not_of(" \t");
                size_t b = part.find_last_not_of(" \t");
                if (a != std::string::npos) part = part.substr(a, b - a + 1);
                if (start > 0) out += ", ";
                out += rewrite_type_name(part, type_map);
                start = i + 1;
            }
        }
        out += ">";
        return out;
    }
    return t;
}

static void rewrite_mod_expr(ysc::Expr& e,
                             const std::unordered_map<std::string, std::string>& fn_map,
                             const std::unordered_map<std::string, std::string>& type_map,
                             const std::unordered_map<std::string, ysc::ModuleExport>& child_map) {
    if (e.kind == ysc::Expr::Kind::Call) {
        auto it = fn_map.find(e.name);
        if (it != fn_map.end()) e.name = it->second;
    } else if (e.kind == ysc::Expr::Kind::MethodCall && e.lhs &&
               e.lhs->kind == ysc::Expr::Kind::Var) {
        std::string key = e.lhs->name + "::" + e.name;
        auto cit = child_map.find(key);
        if (cit != child_map.end() && cit->second.is_pub) {
            e.kind = ysc::Expr::Kind::Call;
            e.name = cit->second.prefixed_name;
            e.lhs.reset();
        }
    } else if (e.kind == ysc::Expr::Kind::EnumInit) {
        std::string key = e.name + "::" + e.variant;
        auto cit = child_map.find(key);
        if (cit != child_map.end() && cit->second.is_pub) {
            e.kind = ysc::Expr::Kind::Call;
            e.name = cit->second.prefixed_name;
            e.variant.clear();
        } else {
            e.name = rewrite_type_name(e.name, type_map);
        }
    } else if (e.kind == ysc::Expr::Kind::StructLit ||
               e.kind == ysc::Expr::Kind::Cast || e.kind == ysc::Expr::Kind::AssocCall) {
        e.name = rewrite_type_name(e.name, type_map);
    } else if (e.kind == ysc::Expr::Kind::NoneLit) {
        if (!e.name.empty()) e.name = rewrite_type_name(e.name, type_map);
    }
    if (e.lhs) rewrite_mod_expr(*e.lhs, fn_map, type_map, child_map);
    if (e.rhs) rewrite_mod_expr(*e.rhs, fn_map, type_map, child_map);
    for (auto& a : e.args) rewrite_mod_expr(*a.value, fn_map, type_map, child_map);
    for (auto& f : e.fields) rewrite_mod_expr(*f.value, fn_map, type_map, child_map);
    for (auto& el : e.elems) rewrite_mod_expr(*el, fn_map, type_map, child_map);
}

static void rewrite_mod_stmt(ysc::Stmt& s,
                             const std::unordered_map<std::string, std::string>& fn_map,
                             const std::unordered_map<std::string, std::string>& type_map,
                             const std::unordered_map<std::string, ysc::ModuleExport>& child_map) {
    if (!s.type.empty()) s.type = rewrite_type_name(s.type, type_map);
    if (s.expr) rewrite_mod_expr(*s.expr, fn_map, type_map, child_map);
    if (s.end_expr) rewrite_mod_expr(*s.end_expr, fn_map, type_map, child_map);
    if (s.index_expr) rewrite_mod_expr(*s.index_expr, fn_map, type_map, child_map);
    if (s.value) rewrite_mod_expr(*s.value, fn_map, type_map, child_map);
    for (auto& b : s.body) rewrite_mod_stmt(*b, fn_map, type_map, child_map);
    for (auto& b : s.else_body) rewrite_mod_stmt(*b, fn_map, type_map, child_map);
    for (auto& arm : s.arms) {
        for (auto& b : arm.body) rewrite_mod_stmt(*b, fn_map, type_map, child_map);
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

                size_t orig_globals = mprog.globals.size();
                size_t orig_structs = mprog.structs.size();
                size_t orig_enums = mprog.enums.size();
                size_t orig_fns = mprog.functions.size();
                size_t orig_interfaces = mprog.interfaces.size();
                size_t orig_impls = mprog.impls.size();

                std::vector<ysc::ModuleExport> child_exports;
                if (!load_imports(target.string(), mprog, child_exports)) {
                    loading.erase(canon);
                    return false;
                }
                loading.erase(canon);

                std::string prefix = mod_slug(imp.module_path) + "__";
                std::vector<ysc::ModuleExport> exports;

                std::unordered_map<std::string, std::string> type_map;
                std::unordered_map<std::string, ysc::ModuleExport> child_map;
                for (const auto& cex : child_exports) {
                    child_map[cex.alias + "::" + cex.name] = cex;
                    if (cex.is_pub) {
                        type_map[cex.alias + "." + cex.name] = cex.prefixed_name;
                    }
                }
                for (size_t i = 0; i < orig_structs; ++i) {
                    type_map[mprog.structs[i].name] = prefix + mprog.structs[i].name;
                }
                for (size_t i = 0; i < orig_enums; ++i) {
                    type_map[mprog.enums[i].name] = prefix + mprog.enums[i].name;
                }
                for (size_t i = 0; i < orig_interfaces; ++i) {
                    type_map[mprog.interfaces[i].name] = prefix + mprog.interfaces[i].name;
                }

                for (size_t i = 0; i < mprog.globals.size(); ++i) {
                    auto& g = mprog.globals[i];
                    if (i < orig_globals) {
                        std::string orig = g.name;
                        g.name = prefix + orig;
                        g.type = rewrite_type_name(g.type, type_map);
                        exports.push_back({"", imp.module_path, orig, g.name, g.is_pub});
                    }
                    root.globals.push_back(std::move(g));
                }
                for (size_t i = 0; i < mprog.structs.size(); ++i) {
                    auto& sd = mprog.structs[i];
                    if (i < orig_structs) {
                        std::string orig = sd.name;
                        sd.name = prefix + orig;
                        for (auto& f : sd.fields) f.type = rewrite_type_name(f.type, type_map);
                        exports.push_back({"", imp.module_path, orig, sd.name, sd.is_pub});
                    }
                    root.structs.push_back(std::move(sd));
                }
                for (size_t i = 0; i < mprog.enums.size(); ++i) {
                    auto& ed = mprog.enums[i];
                    if (i < orig_enums) {
                        std::string orig = ed.name;
                        ed.name = prefix + orig;
                        for (auto& v : ed.variants) {
                            for (auto& pt : v.payload_types) pt = rewrite_type_name(pt, type_map);
                        }
                        exports.push_back({"", imp.module_path, orig, ed.name, ed.is_pub});
                    }
                    root.enums.push_back(std::move(ed));
                }
                for (size_t i = 0; i < orig_interfaces; ++i) {
                    auto& id = mprog.interfaces[i];
                    std::string orig = id.name;
                    id.name = prefix + orig;
                    for (auto& m : id.methods) {
                        m.return_type = rewrite_type_name(m.return_type, type_map);
                        for (auto& p : m.params) p.type = rewrite_type_name(p.type, type_map);
                    }
                    exports.push_back({"", imp.module_path, orig, id.name, id.is_pub});
                    root.interfaces.push_back(std::move(id));
                }
                std::unordered_map<std::string, std::string> fn_map;
                for (size_t i = 0; i < orig_fns; ++i) {
                    auto& fn = mprog.functions[i];
                    std::string orig = fn.name;
                    fn.name = prefix + orig;
                    fn.return_type = rewrite_type_name(fn.return_type, type_map);
                    for (auto& p : fn.params) p.type = rewrite_type_name(p.type, type_map);
                    for (auto& b : fn.type_param_bounds) b = rewrite_type_name(b, type_map);
                    fn_map[orig] = fn.name;
                    exports.push_back({"", imp.module_path, orig, fn.name, fn.is_pub});
                }
                for (size_t i = 0; i < mprog.functions.size(); ++i) {
                    auto& fn = mprog.functions[i];
                    if (i < orig_fns) {
                        for (auto& st : fn.body) rewrite_mod_stmt(*st, fn_map, type_map, child_map);
                    }
                    root.functions.push_back(std::move(fn));
                }
                for (size_t i = 0; i < orig_impls; ++i) {
                    auto& impl = mprog.impls[i];
                    impl.target_type = rewrite_type_name(impl.target_type, type_map);
                    if (!impl.interface_name.empty()) {
                        impl.interface_name = rewrite_type_name(impl.interface_name, type_map);
                    }
                    for (auto& m : impl.methods) {
                        m.owner_type = impl.target_type;
                        m.return_type = rewrite_type_name(m.return_type, type_map);
                        for (auto& p : m.params) p.type = rewrite_type_name(p.type, type_map);
                        for (auto& b : m.type_param_bounds) b = rewrite_type_name(b, type_map);
                        for (auto& st : m.body) rewrite_mod_stmt(*st, fn_map, type_map, child_map);
                    }
                    root.impls.push_back(std::move(impl));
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
