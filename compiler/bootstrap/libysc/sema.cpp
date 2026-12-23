#include "sema.hpp"

#include <cctype>
#include <cstdio>
#include <deque>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ysc {

namespace {

enum class InitState { Uninit, Init, Moved };

struct VarInfo {
    std::string type;
    bool is_const = false;
    InitState state = InitState::Uninit;
    int64_t array_len = -1;
    int arena_gen = 0;
    std::string backing_arena;
    int backing_arena_gen = -1;
};

struct FnSig {
    std::string return_type;
    std::vector<PassMode> param_modes;
    std::vector<std::string> param_types;
    bool is_instance = false;
};

using Scope = std::unordered_map<std::string, VarInfo>;

static bool is_opt(const std::string& type) {
    return !type.empty() && type.back() == '?';
}

static std::string opt_inner(const std::string& type) {
    return is_opt(type) ? type.substr(0, type.size() - 1) : type;
}

static bool is_result(const std::string& type) {
    return type.find('!') != std::string::npos;
}

static std::string result_ok(const std::string& type) {
    size_t pos = type.find('!');
    return pos == std::string::npos ? type : type.substr(0, pos);
}

static std::string result_err(const std::string& type) {
    size_t pos = type.find('!');
    return pos == std::string::npos ? "" : type.substr(pos + 1);
}

static bool is_ptr_type(const std::string& type) {
    return type.size() > 5 && type.compare(0, 4, "ptr<") == 0 && type.back() == '>';
}

static std::string ptr_inner(const std::string& type) {
    return is_ptr_type(type) ? type.substr(4, type.size() - 5) : type;
}

static bool is_list_type(const std::string& type) {
    return type.size() > 6 && type.compare(0, 5, "List<") == 0 && type.back() == '>';
}

static std::string list_elem(const std::string& type) {
    return is_list_type(type) ? type.substr(5, type.size() - 6) : type;
}

static bool is_task_type(const std::string& type) {
    return type.size() > 6 && type.compare(0, 5, "Task<") == 0 && type.back() == '>';
}

static std::string task_inner(const std::string& type) {
    return is_task_type(type) ? type.substr(5, type.size() - 6) : type;
}

static bool is_channel_type(const std::string& type) {
    return type.size() > 9 && type.compare(0, 8, "Channel<") == 0 && type.back() == '>';
}

static std::string channel_inner(const std::string& type) {
    return is_channel_type(type) ? type.substr(8, type.size() - 9) : type;
}

static bool is_handle_type(const std::string& type) {
    return type.size() > 8 && type.compare(0, 7, "Handle<") == 0 && type.back() == '>';
}

static std::string handle_inner(const std::string& type) {
    return is_handle_type(type) ? type.substr(7, type.size() - 8) : type;
}

static bool is_pool_type(const std::string& type) {
    return type.size() > 6 && type.compare(0, 5, "Pool<") == 0 && type.back() == '>';
}

static std::string pool_inner(const std::string& type) {
    return is_pool_type(type) ? type.substr(5, type.size() - 6) : type;
}

static bool is_map_type(const std::string& type) {
    return type.size() > 6 && type.compare(0, 4, "Map<") == 0 && type.back() == '>';
}

static bool map_kv(const std::string& type, std::string& k, std::string& v) {
    if (!is_map_type(type)) return false;
    std::string inner = type.substr(4, type.size() - 5);
    int depth = 0;
    for (size_t i = 0; i < inner.size(); ++i) {
        if (inner[i] == '<') ++depth;
        else if (inner[i] == '>') --depth;
        else if (inner[i] == ',' && depth == 0) {
            k = inner.substr(0, i);
            v = inner.substr(i + 1);
            return true;
        }
    }
    return false;
}

static bool is_signed_int(const std::string& t) {
    return t == "int" || t == "int8" || t == "int16" || t == "int32" || t == "int64";
}

static bool is_unsigned_int(const std::string& t) {
    return t == "uint8" || t == "uint16" || t == "uint32" || t == "uint64" || t == "usize";
}

static bool is_int_type(const std::string& t) {
    return is_signed_int(t) || is_unsigned_int(t);
}

static bool is_float_type(const std::string& t) {
    return t == "float" || t == "float32" || t == "float64";
}

static bool is_numeric_type(const std::string& t) {
    return is_int_type(t) || is_float_type(t);
}

static std::string canon_type(const std::string& t) {
    if (is_result(t)) return canon_type(result_ok(t)) + "!" + canon_type(result_err(t));
    if (is_opt(t)) return canon_type(opt_inner(t)) + "?";
    if (is_ptr_type(t)) return "ptr<" + canon_type(ptr_inner(t)) + ">";
    if (is_list_type(t)) return "List<" + canon_type(list_elem(t)) + ">";
    if (is_task_type(t)) return "Task<" + canon_type(task_inner(t)) + ">";
    if (is_channel_type(t)) return "Channel<" + canon_type(channel_inner(t)) + ">";
    if (is_pool_type(t)) return "Pool<" + canon_type(pool_inner(t)) + ">";
    if (is_handle_type(t)) return "Handle<" + canon_type(handle_inner(t)) + ">";
    if (is_map_type(t)) {
        std::string k, v;
        if (map_kv(t, k, v)) return "Map<" + canon_type(k) + "," + canon_type(v) + ">";
    }
    if (t == "int32") return "int";
    if (t == "float32") return "float";
    if (t == "str") return "string";
    return t;
}

static bool same_type(const std::string& a, const std::string& b) {
    return canon_type(a) == canon_type(b);
}

// Root variable name of a place expression (e.g. `p.x` -> `p`).
static std::string root_place(const Expr& e) {
    if (e.kind == Expr::Kind::Var) return e.name;
    if (e.kind == Expr::Kind::FieldAccess && e.lhs) return root_place(*e.lhs);
    return "";
}

static const char* mode_name(PassMode m) {
    switch (m) {
        case PassMode::Borrow: return "borrow";
        case PassMode::Mut:    return "mut";
        case PassMode::Take:   return "take";
    }
    return "borrow";
}

static std::string map_c_type(const std::string& raw) {
    std::string s;
    for (size_t i = 0; i < raw.size(); ++i) {
        if (std::isspace(static_cast<unsigned char>(raw[i]))) {
            if (!s.empty() && s.back() != ' ') s += ' ';
        } else {
            s += raw[i];
        }
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    if (s.compare(0, 6, "const ") == 0) s = s.substr(6);
    if (s.compare(0, 7, "static ") == 0) s = s.substr(7);
    if (s.compare(0, 7, "inline ") == 0) s = s.substr(7);
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    if (!s.empty() && s.back() == '*') {
        std::string inner = s.substr(0, s.size() - 1);
        while (!inner.empty() && inner.back() == ' ') inner.pop_back();
        if (inner == "char") return "ptr<int8>";
        return "ptr<" + map_c_type(inner) + ">";
    }
    if (s == "int" || s == "int32_t" || s == "signed int" || s == "signed") return "int";
    if (s == "int8_t" || s == "signed char" || s == "char") return "int8";
    if (s == "int16_t" || s == "short") return "int16";
    if (s == "int64_t" || s == "long long" || s == "long long int") return "int64";
    if (s == "uint8_t" || s == "unsigned char") return "uint8";
    if (s == "uint16_t" || s == "unsigned short") return "uint16";
    if (s == "uint32_t" || s == "unsigned int" || s == "unsigned") return "uint32";
    if (s == "uint64_t" || s == "unsigned long long") return "uint64";
    if (s == "size_t") return "usize";
    if (s == "float") return "float";
    if (s == "double") return "float64";
    if (s == "bool" || s == "_Bool") return "bool";
    if (s == "void") return "void";
    return s;
}

static std::string strip_c_comments_and_pp(const std::string& src) {
    std::string out;
    out.reserve(src.size());
    size_t i = 0;
    bool at_line_start = true;
    while (i < src.size()) {
        if (at_line_start && (src[i] == ' ' || src[i] == '\t')) { ++i; continue; }
        if (at_line_start && src[i] == '#') {
            while (i < src.size() && src[i] != '\n') ++i;
            continue;
        }
        if (src[i] == '/' && i + 1 < src.size() && src[i + 1] == '/') {
            while (i < src.size() && src[i] != '\n') ++i;
            continue;
        }
        if (src[i] == '/' && i + 1 < src.size() && src[i + 1] == '*') {
            i += 2;
            while (i + 1 < src.size() && !(src[i] == '*' && src[i + 1] == '/')) ++i;
            i = (i + 1 < src.size()) ? i + 2 : src.size();
            continue;
        }
        out += src[i];
        at_line_start = (src[i] == '\n');
        ++i;
    }
    return out;
}

static void parse_c_defines(const std::string& src, const std::string& alias,
                            std::unordered_map<std::string, std::string>& c_consts) {
    size_t pos = 0;
    while (pos < src.size()) {
        size_t nl = src.find('\n', pos);
        std::string line = (nl == std::string::npos) ? src.substr(pos) : src.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? src.size() : nl + 1;
        size_t i = 0;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        if (i >= line.size() || line[i] != '#') continue;
        ++i;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        if (line.compare(i, 6, "define") != 0) continue;
        i += 6;
        if (i >= line.size() || !(line[i] == ' ' || line[i] == '\t')) continue;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        size_t ns = i;
        while (i < line.size() && (std::isalnum(static_cast<unsigned char>(line[i])) || line[i] == '_')) ++i;
        if (i == ns) continue;
        // Skip function-like macros `#define FOO(x) ...`.
        if (i < line.size() && line[i] == '(') continue;
        std::string name = line.substr(ns, i - ns);
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        size_t vs = i;
        while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i])) &&
               !(line[i] == '/' && i + 1 < line.size() && (line[i + 1] == '/' || line[i + 1] == '*'))) {
            ++i;
        }
        std::string val = line.substr(vs, i - vs);
        if (val.empty()) continue;
        bool is_num = true;
        bool is_float = false;
        size_t j = (val[0] == '-' || val[0] == '+') ? 1 : 0;
        if (j >= val.size()) continue;
        for (; j < val.size(); ++j) {
            if (val[j] == '.' && !is_float) is_float = true;
            else if (!std::isdigit(static_cast<unsigned char>(val[j]))) { is_num = false; break; }
        }
        if (is_num) {
            c_consts[alias + "::" + name] = is_float ? "float" : "int";
        }
    }
}

static bool needs_c_preprocess(const std::string& src) {
    return src.find("#include") != std::string::npos ||
           src.find("#if") != std::string::npos;
}

static std::string preprocess_c_header(const std::string& path) {
#ifdef _WIN32
    std::string cmd = "cmd /c \"(if exist C:\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat call C:\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat >nul) && cl /nologo /EP \"" + path + "\" 2>nul\"";
    FILE* pipe = _popen(cmd.c_str(), "r");
#else
    std::string cmd = "clang -E -P \"" + path + "\" 2>/dev/null";
    FILE* pipe = popen(cmd.c_str(), "r");
#endif
    if (!pipe) return "";
    std::string out;
    char buf[4096];
    while (size_t n = std::fread(buf, 1, sizeof(buf), pipe)) {
        out.append(buf, n);
    }
#ifdef _WIN32
    int rc = _pclose(pipe);
#else
    int rc = pclose(pipe);
#endif
    return rc == 0 ? out : "";
}

static void parse_c_header_protos(const std::string& src, const std::string& alias,
                                  std::unordered_map<std::string, FnSig>& out,
                                  std::unordered_map<std::string, std::string>& c_consts) {
    parse_c_defines(src, alias, c_consts);
    std::string cleaned = strip_c_comments_and_pp(src);
    std::unordered_map<std::string, std::string> typedefs;
    auto resolve_c_ty = [&](const std::string& raw) -> std::string {
        std::string m = map_c_type(raw);
        auto it = typedefs.find(m);
        return it != typedefs.end() ? it->second : m;
    };

    size_t i = 0;
    while (i < cleaned.size()) {
        while (i < cleaned.size() && std::isspace(static_cast<unsigned char>(cleaned[i]))) ++i;
        if (i >= cleaned.size()) break;
        size_t stmt_start = i;
        while (i < cleaned.size() && cleaned[i] != ';' && cleaned[i] != '{') ++i;
        if (i >= cleaned.size()) break;
        char delim = cleaned[i];
        std::string header = cleaned.substr(stmt_start, i - stmt_start);
        ++i;
        if (delim == '{') {
            // Skip balanced body `{ ... }`.
            int depth = 1;
            while (i < cleaned.size() && depth > 0) {
                if (cleaned[i] == '{') ++depth;
                else if (cleaned[i] == '}') --depth;
                ++i;
            }
        }
        // Handle simple `typedef old_type new_name;`.
        if (delim == ';' && header.compare(0, 8, "typedef ") == 0) {
            std::string rest = header.substr(8);
            while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.back()))) rest.pop_back();
            size_t ne = rest.size();
            size_t ns = ne;
            while (ns > 0 && (std::isalnum(static_cast<unsigned char>(rest[ns - 1])) || rest[ns - 1] == '_')) {
                --ns;
            }
            if (ns > 0 && ns < ne) {
                std::string new_name = rest.substr(ns, ne - ns);
                std::string old_raw = rest.substr(0, ns);
                typedefs[new_name] = resolve_c_ty(old_raw);
            }
            continue;
        }
        if (header.find('}') != std::string::npos) continue;
        size_t lp = header.find('(');
        size_t rp = header.rfind(')');
        if (lp == std::string::npos || rp == std::string::npos || rp < lp) continue;
        std::string prefix = header.substr(0, lp);
        while (!prefix.empty() && std::isspace(static_cast<unsigned char>(prefix.back()))) {
            prefix.pop_back();
        }
        size_t name_end = prefix.size();
        size_t name_start = name_end;
        while (name_start > 0 && (std::isalnum(static_cast<unsigned char>(prefix[name_start - 1])) ||
                                  prefix[name_start - 1] == '_')) {
            --name_start;
        }
        if (name_start == name_end || name_start == 0) continue;
        std::string fname = prefix.substr(name_start, name_end - name_start);
        std::string ret_raw = prefix.substr(0, name_start);
        if (ret_raw.find("typedef") != std::string::npos) continue;
        FnSig sig;
        sig.return_type = resolve_c_ty(ret_raw);
        if (sig.return_type.empty()) continue;

        std::string params = header.substr(lp + 1, rp - lp - 1);
        size_t ps = 0;
        while (ps < params.size()) {
            size_t comma = params.find(',', ps);
            std::string p = (comma == std::string::npos) ? params.substr(ps)
                                                         : params.substr(ps, comma - ps);
            ps = (comma == std::string::npos) ? params.size() : comma + 1;
            while (!p.empty() && std::isspace(static_cast<unsigned char>(p.front()))) p.erase(p.begin());
            while (!p.empty() && std::isspace(static_cast<unsigned char>(p.back()))) p.pop_back();
            if (p.empty() || p == "void") continue;
            size_t pe = p.size();
            size_t pn = pe;
            while (pn > 0 && (std::isalnum(static_cast<unsigned char>(p[pn - 1])) || p[pn - 1] == '_')) {
                --pn;
            }
            if (pn > 0 && (std::isspace(static_cast<unsigned char>(p[pn - 1])) || p[pn - 1] == '*')) {
                p = p.substr(0, pn);
            }
            sig.param_modes.push_back(PassMode::Borrow);
            sig.param_types.push_back(resolve_c_ty(p));
        }
        out[alias + "::" + fname] = std::move(sig);
    }
}

static bool split_generic(const std::string& t, std::string& base,
                          std::vector<std::string>& args) {
    size_t lt = t.find('<');
    if (lt == std::string::npos || t.back() != '>') return false;
    base = t.substr(0, lt);
    args.clear();
    int depth = 0;
    size_t start = lt + 1;
    for (size_t i = lt + 1; i < t.size() - 1; ++i) {
        if (t[i] == '<') ++depth;
        else if (t[i] == '>') --depth;
        else if (t[i] == ',' && depth == 0) {
            args.push_back(t.substr(start, i - start));
            start = i + 1;
        }
    }
    args.push_back(t.substr(start, t.size() - 1 - start));
    return true;
}

static std::string mangle_type_slug(const std::string& t) {
    std::string out;
    for (char c : t) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '_') out += c;
        else if (c == '?') out += "_opt";
        else if (c == '!') out += "_res_";
        else out += '_';
    }
    return out;
}

static std::string mangle_generic(const std::string& base, const std::vector<std::string>& args) {
    std::string out = base + "__";
    for (size_t i = 0; i < args.size(); ++i) {
        if (i > 0) out += "_";
        out += mangle_type_slug(args[i]);
    }
    return out;
}

static std::string subst_type(const std::string& t,
                              const std::unordered_map<std::string, std::string>& map) {
    if (is_result(t)) return subst_type(result_ok(t), map) + "!" + subst_type(result_err(t), map);
    if (is_opt(t)) return subst_type(opt_inner(t), map) + "?";
    std::string base;
    std::vector<std::string> args;
    if (split_generic(t, base, args)) {
        std::string out = base + "<";
        for (size_t i = 0; i < args.size(); ++i) {
            if (i > 0) out += ",";
            out += subst_type(args[i], map);
        }
        return out + ">";
    }
    auto it = map.find(t);
    return it != map.end() ? it->second : t;
}

static bool unify_type(const std::string& pat, const std::string& actual,
                       const std::unordered_set<std::string>& tparams,
                       std::unordered_map<std::string, std::string>& inferred) {
    if (actual.empty()) return false;
    if (tparams.count(pat)) {
        auto it = inferred.find(pat);
        if (it != inferred.end()) return same_type(it->second, actual);
        inferred[pat] = canon_type(actual);
        return true;
    }
    if (is_opt(pat) && is_opt(actual)) {
        return unify_type(opt_inner(pat), opt_inner(actual), tparams, inferred);
    }
    std::string pb, ab;
    std::vector<std::string> pa, aa;
    if (split_generic(pat, pb, pa) && split_generic(actual, ab, aa) &&
        pb == ab && pa.size() == aa.size()) {
        for (size_t i = 0; i < pa.size(); ++i) {
            if (!unify_type(pa[i], aa[i], tparams, inferred)) return false;
        }
        return true;
    }
    return same_type(pat, actual);
}

static std::unique_ptr<Expr> clone_expr(const Expr& e,
                                        const std::unordered_map<std::string, std::string>& map) {
    auto out = std::make_unique<Expr>();
    out->kind = e.kind;
    out->span = e.span;
    out->int_val = e.int_val;
    out->raw_lit = e.raw_lit;
    out->op = e.op;
    out->name = e.name;
    out->variant = e.variant;
    out->err_binding = e.err_binding;
    out->resolved_type = e.resolved_type.empty() ? "" : subst_type(e.resolved_type, map);
    out->wrap_opt_type = e.wrap_opt_type.empty() ? "" : subst_type(e.wrap_opt_type, map);
    out->wrap_res_type = e.wrap_res_type.empty() ? "" : subst_type(e.wrap_res_type, map);
    if (e.kind == Expr::Kind::EnumInit && (e.name == "List" || e.name.find('<') != std::string::npos)) {
        out->name = subst_type(e.name, map);
    }
    if (e.lhs) out->lhs = clone_expr(*e.lhs, map);
    if (e.rhs) out->rhs = clone_expr(*e.rhs, map);
    for (const auto& a : e.args) {
        out->args.push_back({a.mode, a.span, clone_expr(*a.value, map)});
    }
    for (const auto& f : e.fields) {
        out->fields.push_back({f.name, f.span, clone_expr(*f.value, map)});
    }
    for (const auto& el : e.elems) {
        out->elems.push_back(clone_expr(*el, map));
    }
    return out;
}

static std::unique_ptr<Stmt> clone_stmt(const Stmt& s,
                                        const std::unordered_map<std::string, std::string>& map) {
    auto out = std::make_unique<Stmt>();
    out->kind = s.kind;
    out->span = s.span;
    out->is_const = s.is_const;
    out->is_mut = s.is_mut;
    out->type = s.type.empty() ? "" : subst_type(s.type, map);
    out->name = s.name;
    out->field = s.field;
    out->op = s.op;
    out->array_len = s.array_len;
    out->list_type = s.list_type.empty() ? "" : subst_type(s.list_type, map);
    out->unwrap_binding = s.unwrap_binding;
    out->unwrap_type = s.unwrap_type.empty() ? "" : subst_type(s.unwrap_type, map);
    if (s.expr) out->expr = clone_expr(*s.expr, map);
    if (s.end_expr) out->end_expr = clone_expr(*s.end_expr, map);
    if (s.index_expr) out->index_expr = clone_expr(*s.index_expr, map);
    if (s.value) out->value = clone_expr(*s.value, map);
    for (const auto& b : s.body) out->body.push_back(clone_stmt(*b, map));
    for (const auto& b : s.else_body) out->else_body.push_back(clone_stmt(*b, map));
    for (const auto& arm : s.arms) {
        MatchArm na;
        na.is_wildcard = arm.is_wildcard;
        na.variant = arm.variant;
        na.bindings = arm.bindings;
        na.span = arm.span;
        for (const auto& b : arm.body) na.body.push_back(clone_stmt(*b, map));
        out->arms.push_back(std::move(na));
    }
    return out;
}

class Checker {
public:
    Checker(const Program& prog, DiagList& diags) : diags_(diags) {
        for (const auto& ex : prog.mod_exports) {
            mod_aliases_.insert(ex.alias);
            mod_exports_[ex.alias + "::" + ex.name] = ex;
        }
        for (const auto& imp : prog.c_imports) {
            c_aliases_.insert(imp.alias);
            if (!imp.is_system) {
                std::string path = imp.header;
                std::ifstream in(path, std::ios::binary);
                if (!in) {
                    size_t slash = imp.span.file.find_last_of("/\\");
                    if (slash != std::string::npos) {
                        path = imp.span.file.substr(0, slash + 1) + imp.header;
                        in.open(path, std::ios::binary);
                    }
                }
                if (in) {
                    std::ostringstream ss;
                    ss << in.rdbuf();
                    std::string raw = ss.str();
                    parse_c_defines(raw, imp.alias, c_consts_);
                    std::string proto_src = raw;
                    if (needs_c_preprocess(raw)) {
                        std::string pp = preprocess_c_header(path);
                        if (!pp.empty()) proto_src = std::move(pp);
                    }
                    parse_c_header_protos(proto_src, imp.alias, c_fns_, c_consts_);
                }
            }
        }
        for (const auto& sd : prog.structs) {
            if (!sd.type_params.empty()) generic_structs_[sd.name] = &sd;
            else structs_[sd.name] = &sd;
        }
        for (const auto& ed : prog.enums) {
            enums_[ed.name] = &ed;
        }
        for (const auto& fn : prog.functions) {
            if (!fn.type_params.empty()) {
                generic_fns_[fn.name] = &fn;
                continue;
            }
            std::vector<PassMode> pmodes;
            std::vector<std::string> ptypes;
            pmodes.reserve(fn.params.size());
            ptypes.reserve(fn.params.size());
            for (const auto& p : fn.params) {
                pmodes.push_back(p.mode);
                ptypes.push_back(p.type);
            }
            fns_[fn.name] = {fn.return_type, std::move(pmodes), std::move(ptypes)};
        }
        for (const auto& id : prog.interfaces) {
            interfaces_[id.name] = &id;
        }
        for (const auto& imp : prog.impls) {
            if (!imp.interface_name.empty()) {
                impl_ifaces_[canon_type(imp.target_type)].insert(imp.interface_name);
            }
            for (const auto& m : imp.methods) {
                std::vector<PassMode> pmodes;
                std::vector<std::string> ptypes;
                bool has_self = !m.params.empty() && m.params[0].name == "self";
                if (!imp.interface_name.empty() && !has_self) {
                    pmodes.push_back(PassMode::Borrow);
                    ptypes.push_back(canon_type(imp.target_type));
                    has_self = true;
                }
                pmodes.reserve(pmodes.size() + m.params.size());
                ptypes.reserve(ptypes.size() + m.params.size());
                for (const auto& p : m.params) {
                    pmodes.push_back(p.mode);
                    ptypes.push_back(p.type);
                }
                FnSig sig;
                sig.return_type = m.return_type;
                sig.param_modes = std::move(pmodes);
                sig.param_types = std::move(ptypes);
                sig.is_instance = has_self;
                methods_[canon_type(imp.target_type) + "::" + m.name] = std::move(sig);
            }
        }
    }

    void check(Program& prog) {
        for (const auto& sd : prog.structs) {
            if (!sd.type_params.empty()) continue;
            check_struct(sd);
        }
        for (const auto& ed : prog.enums) {
            check_enum(ed);
        }
        push_scope();
        for (auto& g : prog.globals) {
            check_global(g);
        }
        for (auto& imp : prog.impls) {
            if (!is_known_type(imp.target_type)) {
                diags_.error("E0203", imp.span, "unknown impl target type '" + imp.target_type + "'");
            }
            if (!imp.interface_name.empty()) {
                auto iit = interfaces_.find(imp.interface_name);
                if (iit == interfaces_.end()) {
                    diags_.error("E0203", imp.span,
                                 "unknown interface '" + imp.interface_name + "'");
                } else {
                    for (const auto& req : iit->second->methods) {
                        std::string key = canon_type(imp.target_type) + "::" + req.name;
                        if (!methods_.count(key)) {
                            diags_.error("E0203", imp.span,
                                         "type '" + imp.target_type + "' is missing method '" +
                                         req.name + "' required by interface '" +
                                         imp.interface_name + "'");
                        }
                    }
                }
            }
            for (auto& m : imp.methods) {
                if (!imp.interface_name.empty() && (m.params.empty() || m.params[0].name != "self")) {
                    m.params.insert(m.params.begin(),
                                    {PassMode::Borrow, imp.target_type, "self", m.span});
                }
                check_fn(m);
            }
        }
        for (auto& fn : prog.functions) {
            if (!fn.type_params.empty()) continue;
            check_fn(fn);
        }
        pop_scope();
        for (auto& sd : mono_structs_) prog.structs.push_back(std::move(sd));
        for (auto& fn : mono_fns_) prog.functions.push_back(std::move(fn));
    }

private:
    void check_global(GlobalDecl& g) {
        if (!g.is_const) {
            diags_.error("E0307", g.span,
                         "top-level variable '" + g.name + "' must be 'const' (rule S7)");
        }
        if (!is_known_type(g.type)) {
            diags_.error("E0203", g.span, "unknown type '" + g.type + "'");
        }
        if (g.init) {
            std::string et = check_expr(*g.init, g.type);
            check_assignable(*g.init, et, g.type, g.span, "type mismatch");
        } else {
            diags_.error("E0304", g.span, "const global '" + g.name + "' must have an initializer");
        }
        declare(g.name, {g.type, true, InitState::Init, -1});
    }
    bool is_copy_type(const std::string& type) const {
        if (is_result(type)) return is_copy_type(result_ok(type)) && is_copy_type(result_err(type));
        if (is_opt(type)) return is_copy_type(opt_inner(type));
        if (is_ptr_type(type) || is_handle_type(type)) return true;
        if (is_numeric_type(type) || type == "bool") return true;
        auto it = structs_.find(type);
        if (it != structs_.end()) return it->second->is_copy;
        auto eit = enums_.find(type);
        return eit != enums_.end() && eit->second->is_copy;
    }

    bool is_send_type(const std::string& type) const {
        if (is_ptr_type(type) || is_handle_type(type) || type == "Arena") return false;
        if (is_task_type(type)) return is_send_type(task_inner(type));
        if (is_channel_type(type)) return is_send_type(channel_inner(type));
        if (is_result(type)) return is_send_type(result_ok(type)) && is_send_type(result_err(type));
        if (is_opt(type)) return is_send_type(opt_inner(type));
        if (is_list_type(type)) return is_send_type(list_elem(type));
        if (is_numeric_type(type) || type == "bool" || type == "void" ||
            type == "string" || type == "str") return true;
        auto sit = structs_.find(type);
        if (sit != structs_.end()) {
            for (const auto& f : sit->second->fields) {
                if (!is_send_type(f.type)) return false;
            }
            return true;
        }
        auto eit = enums_.find(type);
        if (eit != enums_.end()) {
            for (const auto& v : eit->second->variants) {
                for (const auto& pt : v.payload_types) {
                    if (!is_send_type(pt)) return false;
                }
            }
            return true;
        }
        return true;
    }

    bool is_known_type(const std::string& type) const {
        if (is_result(type)) return is_known_type(result_ok(type)) && is_known_type(result_err(type));
        if (is_opt(type)) return is_known_type(opt_inner(type));
        if (is_ptr_type(type)) return is_known_type(ptr_inner(type));
        if (is_task_type(type)) return is_known_type(task_inner(type));
        if (is_channel_type(type)) {
            std::string elem = channel_inner(type);
            return elem != "void" && is_known_type(elem);
        }
        if (is_pool_type(type)) {
            std::string elem = pool_inner(type);
            return elem != "void" && is_known_type(elem);
        }
        if (is_handle_type(type)) {
            std::string elem = handle_inner(type);
            return elem != "void" && is_known_type(elem);
        }
        if (is_map_type(type)) {
            std::string k, v;
            if (!map_kv(type, k, v)) return false;
            std::string ck = canon_type(k);
            return (ck == "int" || ck == "int64" || ck == "string") &&
                   v != "void" && is_known_type(v);
        }
        if (is_list_type(type)) {
            std::string elem = list_elem(type);
            return elem != "void" && is_known_type(elem);
        }
        std::string base;
        std::vector<std::string> args;
        if (split_generic(type, base, args) && generic_structs_.count(base)) {
            for (const auto& a : args) {
                if (!is_known_type(a)) return false;
            }
            return true;
        }
        if (size_t dot = type.find('.'); dot != std::string::npos) {
            std::string key = type.substr(0, dot) + "::" + type.substr(dot + 1);
            auto mit = mod_exports_.find(key);
            return mit != mod_exports_.end() &&
                   (structs_.count(mit->second.prefixed_name) > 0 ||
                    enums_.count(mit->second.prefixed_name) > 0);
        }
        return is_numeric_type(type) || type == "bool" || type == "void" ||
               type == "string" || type == "str" || type == "Arena" ||
               structs_.count(type) > 0 || enums_.count(type) > 0;
    }

    std::string resolve_type(const std::string& type, const SourceSpan& span) {
        if (is_result(type)) {
            return resolve_type(result_ok(type), span) + "!" + resolve_type(result_err(type), span);
        }
        if (is_opt(type)) return resolve_type(opt_inner(type), span) + "?";
        if (is_ptr_type(type)) return "ptr<" + resolve_type(ptr_inner(type), span) + ">";
        if (is_list_type(type)) return "List<" + resolve_type(list_elem(type), span) + ">";
        if (is_task_type(type)) return "Task<" + resolve_type(task_inner(type), span) + ">";
        if (is_channel_type(type)) return "Channel<" + resolve_type(channel_inner(type), span) + ">";
        if (is_pool_type(type)) return "Pool<" + resolve_type(pool_inner(type), span) + ">";
        if (is_handle_type(type)) return "Handle<" + resolve_type(handle_inner(type), span) + ">";
        if (is_map_type(type)) {
            std::string k, v;
            if (map_kv(type, k, v)) {
                return "Map<" + resolve_type(k, span) + "," + resolve_type(v, span) + ">";
            }
        }
        if (size_t dot = type.find('.'); dot != std::string::npos) {
            std::string alias = type.substr(0, dot);
            std::string tname = type.substr(dot + 1);
            if (mod_aliases_.count(alias)) {
                auto mit = mod_exports_.find(alias + "::" + tname);
                if (mit == mod_exports_.end()) {
                    diags_.error("E0203", span,
                                 "module '" + alias + "' has no type '" + tname + "'");
                    return type;
                }
                if (!mit->second.is_pub) {
                    diags_.error("E0602", span,
                                 "'" + tname + "' is private in module '" +
                                 mit->second.module_path + "' (add 'pub' to export)");
                }
                return mit->second.prefixed_name;
            }
        }
        std::string base;
        std::vector<std::string> args;
        if (split_generic(type, base, args) && generic_structs_.count(base)) {
            for (auto& a : args) a = resolve_type(a, span);
            return instantiate_struct(base, args, span);
        }
        return type;
    }

    std::string instantiate_struct(const std::string& base,
                                   const std::vector<std::string>& args,
                                   const SourceSpan& span) {
        auto git = generic_structs_.find(base);
        if (git == generic_structs_.end()) return base;
        const StructDecl& tmpl = *git->second;
        if (args.size() != tmpl.type_params.size()) {
            diags_.error("E0203", span,
                         "wrong type argument count for generic struct '" + base + "'");
            return "";
        }
        std::string mangled = mangle_generic(base, args);
        if (structs_.count(mangled)) return mangled;

        std::unordered_map<std::string, std::string> tmap;
        for (size_t i = 0; i < tmpl.type_params.size(); ++i) {
            tmap[tmpl.type_params[i]] = args[i];
        }
        StructDecl inst;
        inst.is_copy = tmpl.is_copy;
        inst.name = mangled;
        inst.span = tmpl.span;
        for (const auto& f : tmpl.fields) {
            std::string ft = resolve_type(subst_type(f.type, tmap), span);
            inst.fields.push_back({ft, f.name, f.span});
        }
        mono_structs_.push_back(std::move(inst));
        const StructDecl& stored = mono_structs_.back();
        structs_[mangled] = &stored;
        if (stored.is_copy) {
            for (const auto& f : stored.fields) {
                if (!is_copy_type(f.type)) {
                    diags_.error("E0204", span,
                                 "copy struct '" + base + "' instantiated with non-copy field '" +
                                 f.name + "' of type '" + f.type + "'");
                }
            }
        }
        return mangled;
    }

    std::string instantiate_fn(const std::string& base,
                               const std::vector<std::string>& args,
                               const SourceSpan& span) {
        auto git = generic_fns_.find(base);
        if (git == generic_fns_.end()) return base;
        const FnDecl& tmpl = *git->second;
        if (args.size() != tmpl.type_params.size()) {
            diags_.error("E0203", span,
                         "wrong type argument count for generic function '" + base + "'");
            return "";
        }
        std::string mangled = mangle_generic(base, args);
        if (fns_.count(mangled)) return mangled;

        for (size_t i = 0; i < tmpl.type_params.size(); ++i) {
            if (i < tmpl.type_param_bounds.size() && !tmpl.type_param_bounds[i].empty()) {
                const std::string& bound = tmpl.type_param_bounds[i];
                std::string ct = canon_type(args[i]);
                auto sit = impl_ifaces_.find(ct);
                if (sit == impl_ifaces_.end() || !sit->second.count(bound)) {
                    diags_.error("E0203", span,
                                 "type '" + args[i] + "' does not implement interface '" +
                                 bound + "' required by '" + base + "'");
                    return "";
                }
            }
        }

        std::unordered_map<std::string, std::string> tmap;
        for (size_t i = 0; i < tmpl.type_params.size(); ++i) {
            tmap[tmpl.type_params[i]] = args[i];
        }
        FnDecl inst;
        inst.name = mangled;
        inst.span = tmpl.span;
        inst.return_type = resolve_type(subst_type(tmpl.return_type, tmap), span);
        std::vector<PassMode> pmodes;
        std::vector<std::string> ptypes;
        for (const auto& p : tmpl.params) {
            Param np = p;
            np.type = resolve_type(subst_type(p.type, tmap), span);
            pmodes.push_back(np.mode);
            ptypes.push_back(np.type);
            inst.params.push_back(std::move(np));
        }
        for (const auto& st : tmpl.body) {
            inst.body.push_back(clone_stmt(*st, tmap));
        }
        fns_[mangled] = {inst.return_type, std::move(pmodes), std::move(ptypes)};
        mono_fns_.push_back(std::move(inst));
        FnDecl& stored = mono_fns_.back();

        // Check the instantiated function body in an isolated scope state.
        auto saved_scopes = std::move(scopes_);
        auto saved_ret = std::move(current_ret_);
        auto saved_borrows = std::move(active_for_borrows_);
        int saved_unsafe = unsafe_depth_;
        scopes_.clear();
        active_for_borrows_.clear();
        check_fn(stored);
        scopes_ = std::move(saved_scopes);
        current_ret_ = std::move(saved_ret);
        active_for_borrows_ = std::move(saved_borrows);
        unsafe_depth_ = saved_unsafe;
        return mangled;
    }

    // Checks compatibility against expected type, tagging implicit T -> T? wrapping
    // and rejecting unwrapped T? / T!E where T is expected (rule S9, E0202).
    bool check_assignable(Expr& e, const std::string& actual, const std::string& expected,
                          const SourceSpan& span, const char* context) {
        if (actual.empty() || expected.empty() || same_type(actual, expected)) return true;
        if (is_opt(expected) && same_type(actual, opt_inner(expected))) {
            e.wrap_opt_type = opt_inner(expected);
            return true;
        }
        if (is_result(actual) && !is_result(expected)) {
            diags_.error("E0202", span,
                         std::string("fallible type '") + actual +
                         "' must be handled with 'try' or 'else' before use");
            return false;
        }
        if (is_opt(actual) && !is_opt(expected)) {
            diags_.error("E0202", span,
                         std::string("optional type '") + actual +
                         "' must be unwrapped before use");
            return false;
        }
        diags_.error("E0201", span,
                     std::string(context) + ": expected '" + expected + "', got '" + actual + "'");
        return false;
    }

    const EnumVariant* find_variant(const std::string& enum_name, const std::string& variant) const {
        auto it = enums_.find(enum_name);
        if (it == enums_.end()) return nullptr;
        for (const auto& v : it->second->variants) {
            if (v.name == variant) return &v;
        }
        return nullptr;
    }

    void check_enum(const EnumDecl& ed) {
        for (const auto& v : ed.variants) {
            for (const auto& pt : v.payload_types) {
                if (!is_known_type(pt)) {
                    diags_.error("E0203", v.span, "unknown payload type '" + pt + "'");
                } else if (ed.is_copy && !is_copy_type(pt)) {
                    diags_.error("E0204", v.span,
                                 "copy enum '" + ed.name + "' cannot contain non-copy payload '" + pt + "'");
                }
            }
        }
    }

    const FieldDecl* find_field(const std::string& struct_name, const std::string& field) const {
        auto it = structs_.find(struct_name);
        if (it == structs_.end()) return nullptr;
        for (const auto& f : it->second->fields) {
            if (f.name == field) return &f;
        }
        return nullptr;
    }

    void check_struct(const StructDecl& sd) {
        for (const auto& f : sd.fields) {
            if (!is_known_type(f.type)) {
                diags_.error("E0203", f.span, "unknown field type '" + f.type + "'");
                continue;
            }
            if (sd.is_copy && !is_copy_type(f.type)) {
                diags_.error("E0204", f.span,
                             "copy struct '" + sd.name + "' cannot contain non-copy field '" + f.name + "'");
            }
        }
    }

    void push_scope() { scopes_.emplace_back(); }
    void pop_scope() { scopes_.pop_back(); }

    VarInfo* lookup(const std::string& name) {
        for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
            auto found = it->find(name);
            if (found != it->end()) return &found->second;
        }
        return nullptr;
    }

    void declare(const std::string& name, VarInfo info) {
        scopes_.back()[name] = std::move(info);
    }

    // Conservative join: if a variable is Moved or Uninit on either branch, keep the worse state.
    static InitState merge_state(InitState a, InitState b) {
        if (a == InitState::Moved || b == InitState::Moved) return InitState::Moved;
        if (a == InitState::Uninit || b == InitState::Uninit) return InitState::Uninit;
        return InitState::Init;
    }

    void merge_scopes(const std::vector<Scope>& a, const std::vector<Scope>& b) {
        for (size_t i = 0; i < scopes_.size() && i < a.size() && i < b.size(); ++i) {
            for (auto& [name, info] : scopes_[i]) {
                auto ia = a[i].find(name);
                auto ib = b[i].find(name);
                if (ia != a[i].end() && ib != b[i].end()) {
                    info.state = merge_state(ia->second.state, ib->second.state);
                }
            }
        }
    }

    void check_static_bounds(const Expr& idx, int64_t len) {
        if (idx.kind == Expr::Kind::IntLit) {
            if (idx.int_val < 0 || idx.int_val >= len) {
                diags_.error("E0402", idx.span,
                             "array index " + std::to_string(idx.int_val) +
                             " out of bounds for length " + std::to_string(len));
            }
        } else if (idx.kind == Expr::Kind::Unary && idx.op == "-" &&
                   idx.rhs && idx.rhs->kind == Expr::Kind::IntLit) {
            diags_.error("E0402", idx.span,
                         "negative array index out of bounds for length " + std::to_string(len));
        }
    }

    void check_readable(const VarInfo& v, const std::string& name, const SourceSpan& span) {
        if (v.state == InitState::Moved) {
            diags_.error("E0301", span, "use of moved value '" + name + "'");
        } else if (v.state == InitState::Uninit) {
            diags_.error("E0304", span, "use of uninitialized variable '" + name + "'");
        } else if (!v.backing_arena.empty()) {
            VarInfo* av = lookup(v.backing_arena);
            if (!av || av->arena_gen != v.backing_arena_gen) {
                diags_.error("E0303", span,
                             "cannot use arena-backed list '" + name + "' after arena '" +
                             v.backing_arena + "' was reset or freed");
            }
        }
    }

    void bind_list_arena(VarInfo& info, const Expr* init_expr) {
        info.backing_arena.clear();
        info.backing_arena_gen = -1;
        if (!init_expr) return;
        if (init_expr->kind == Expr::Kind::AssocCall && is_list_type(init_expr->name) &&
            init_expr->variant == "in" && init_expr->args.size() == 1 &&
            init_expr->args[0].value && init_expr->args[0].value->kind == Expr::Kind::Var) {
            std::string aname = init_expr->args[0].value->name;
            if (VarInfo* av = lookup(aname)) {
                info.backing_arena = aname;
                info.backing_arena_gen = av->arena_gen;
            }
        } else if (init_expr->kind == Expr::Kind::Var) {
            if (VarInfo* src = lookup(init_expr->name); src && !src->backing_arena.empty()) {
                info.backing_arena = src->backing_arena;
                info.backing_arena_gen = src->backing_arena_gen;
            }
        }
    }

    void maybe_move_from_expr(const Expr& e, const std::string& type) {
        if (type.empty() || is_copy_type(type)) return;
        if (e.kind == Expr::Kind::Var) {
            if (VarInfo* v = lookup(e.name)) {
                v->state = InitState::Moved;
            }
        }
    }

    void check_fn(FnDecl& fn) {
        fn.return_type = resolve_type(fn.return_type, fn.span);
        if (!is_known_type(fn.return_type)) {
            diags_.error("E0203", fn.span, "unknown return type '" + fn.return_type + "'");
        }
        current_ret_ = fn.return_type;
        unsafe_depth_ = 0;
        push_scope();
        for (auto& p : fn.params) {
            p.type = resolve_type(p.type, p.span);
            declare(p.name, {p.type, false, InitState::Init});
        }
        if (fn.owner_type.empty()) {
            auto fit = fns_.find(fn.name);
            if (fit != fns_.end()) {
                fit->second.return_type = fn.return_type;
                for (size_t i = 0; i < fn.params.size() && i < fit->second.param_types.size(); ++i) {
                    fit->second.param_types[i] = fn.params[i].type;
                }
            }
        }
        for (auto& s : fn.body) {
            check_stmt(*s);
        }
        pop_scope();
    }

    void check_block(std::vector<std::unique_ptr<Stmt>>& body) {
        push_scope();
        for (auto& s : body) {
            check_stmt(*s);
        }
        pop_scope();
    }

    void check_stmt(Stmt& s) {
        switch (s.kind) {
            case Stmt::Kind::VarDecl: {
                s.type = resolve_type(s.type, s.span);
                // Rule S1 exception: `T?` without initializer starts as `none`.
                InitState init = (s.expr || is_opt(s.type)) ? InitState::Init : InitState::Uninit;
                if (!is_known_type(s.type)) {
                    diags_.error("E0203", s.span, "unknown type '" + s.type + "'");
                }
                if (s.array_len >= 0) {
                    if (s.expr) {
                        if (s.expr->kind != Expr::Kind::ArrayLit) {
                            diags_.error("E0201", s.span, "fixed array initializer must be an array literal");
                        } else {
                            if (static_cast<int64_t>(s.expr->elems.size()) != s.array_len) {
                                diags_.error("E0201", s.span,
                                             "expected " + std::to_string(s.array_len) +
                                             " array elements, got " +
                                             std::to_string(s.expr->elems.size()));
                            }
                            for (auto& el : s.expr->elems) {
                                std::string et = check_expr(*el, s.type);
                                check_assignable(*el, et, s.type, el->span, "array element mismatch");
                            }
                        }
                    }
                    declare(s.name, {s.type, s.is_const, init, s.array_len});
                    break;
                }
                VarInfo vi{s.type, s.is_const, init, -1};
                if (s.expr) {
                    std::string et = check_expr(*s.expr, s.type);
                    check_assignable(*s.expr, et, s.type, s.span, "type mismatch");
                    if (is_list_type(s.type)) bind_list_arena(vi, s.expr.get());
                    maybe_move_from_expr(*s.expr, s.type);
                }
                declare(s.name, vi);
                break;
            }
            case Stmt::Kind::Assign: {
                VarInfo* v = lookup(s.name);
                if (!v) {
                    diags_.error("E0203", s.span, "undefined variable '" + s.name + "'");
                    return;
                }
                if (v->is_const) {
                    diags_.error("E0308", s.span, "cannot assign to const variable '" + s.name + "'");
                }
                if (is_for_borrowed(s.name)) {
                    diags_.error("E0303", s.span,
                                 "cannot mutate '" + s.name +
                                 "' while it is borrowed by an active 'for' loop");
                }
                if (s.index_expr) {
                    check_readable(*v, s.name, s.span);
                    if (is_list_type(v->type)) {
                        std::string elem = list_elem(v->type);
                        s.list_type = v->type;
                        s.type = elem;
                        s.array_len = -2;
                        std::string it = check_expr(*s.index_expr, "usize");
                        check_assignable(*s.index_expr, it, "usize", s.index_expr->span, "list index");
                        std::string et = check_expr(*s.expr, elem);
                        check_assignable(*s.expr, et, elem, s.span, "type mismatch");
                        maybe_move_from_expr(*s.expr, elem);
                        return;
                    }
                    if (v->array_len < 0) {
                        diags_.error("E0201", s.span, "cannot index non-array variable '" + s.name + "'");
                        return;
                    }
                    s.array_len = v->array_len;
                    std::string it = check_expr(*s.index_expr, "int");
                    if (!it.empty() && !is_int_type(it)) {
                        diags_.error("E0201", s.index_expr->span, "array index must be an integer");
                    }
                    check_static_bounds(*s.index_expr, v->array_len);
                    std::string et = check_expr(*s.expr, v->type);
                    check_assignable(*s.expr, et, v->type, s.span, "type mismatch");
                    return;
                }
                if (!s.field.empty()) {
                    check_readable(*v, s.name, s.span);
                    const FieldDecl* f = find_field(v->type, s.field);
                    if (!f) {
                        diags_.error("E0203", s.span,
                                     "struct '" + v->type + "' has no field '" + s.field + "'");
                        return;
                    }
                    std::string et = check_expr(*s.expr, f->type);
                    check_assignable(*s.expr, et, f->type, s.span, "type mismatch");
                    maybe_move_from_expr(*s.expr, f->type);
                    return;
                }
                if (s.op != "=") {
                    check_readable(*v, s.name, s.span);
                }
                s.type = v->type;
                std::string et = check_expr(*s.expr, v->type);
                check_assignable(*s.expr, et, v->type, s.span, "type mismatch");
                if (is_list_type(v->type)) bind_list_arena(*v, s.expr.get());
                maybe_move_from_expr(*s.expr, v->type);
                v->state = InitState::Init;
                break;
            }
            case Stmt::Kind::If: {
                if (!s.unwrap_binding.empty()) {
                    std::string ot = check_expr(*s.expr, "");
                    if (!ot.empty() && !is_opt(ot)) {
                        diags_.error("E0201", s.expr->span,
                                     "if-unwrap requires an optional type, got '" + ot + "'");
                    }
                    s.unwrap_type = is_opt(ot) ? opt_inner(ot) : "";
                    std::vector<Scope> before = scopes_;
                    push_scope();
                    if (!s.unwrap_type.empty()) {
                        declare(s.unwrap_binding, {s.unwrap_type, true, InitState::Init});
                    }
                    for (auto& child : s.body) check_stmt(*child);
                    pop_scope();
                    std::vector<Scope> after_then = scopes_;

                    scopes_ = before;
                    if (!s.else_body.empty()) check_block(s.else_body);
                    std::vector<Scope> after_else = scopes_;

                    scopes_ = before;
                    merge_scopes(after_then, after_else);
                    break;
                }
                std::string ct = check_expr(*s.expr, "bool");
                if (!ct.empty() && ct != "bool") {
                    diags_.error("E0201", s.expr->span, "if condition must be 'bool'");
                }
                std::vector<Scope> before = scopes_;
                check_block(s.body);
                std::vector<Scope> after_then = scopes_;

                scopes_ = before;
                if (!s.else_body.empty()) check_block(s.else_body);
                std::vector<Scope> after_else = scopes_;

                scopes_ = before;
                merge_scopes(after_then, after_else);
                break;
            }
            case Stmt::Kind::Match: {
                std::string et = check_expr(*s.expr, "");
                auto it = enums_.find(et);
                if (it == enums_.end()) {
                    if (!et.empty()) {
                        diags_.error("E0201", s.expr->span,
                                     "match scrutinee must be an enum, got '" + et + "'");
                    }
                    return;
                }
                s.name = et;
                const EnumDecl* ed = it->second;
                std::unordered_set<std::string> covered;
                bool has_wildcard = false;

                std::vector<Scope> before = scopes_;
                std::vector<Scope> merged;
                bool first = true;

                for (auto& arm : s.arms) {
                    scopes_ = before;
                    push_scope();
                    if (arm.is_wildcard) {
                        has_wildcard = true;
                    } else {
                        const EnumVariant* v = find_variant(ed->name, arm.variant);
                        if (!v) {
                            diags_.error("E0203", arm.span,
                                         "enum '" + ed->name + "' has no variant '" + arm.variant + "'");
                        } else {
                            covered.insert(v->name);
                            if (arm.bindings.size() != v->payload_types.size()) {
                                diags_.error("E0201", arm.span,
                                             "variant '" + v->name + "' expects " +
                                             std::to_string(v->payload_types.size()) + " binding(s)");
                            } else {
                                for (size_t i = 0; i < arm.bindings.size(); ++i) {
                                    declare(arm.bindings[i], {v->payload_types[i], true, InitState::Init});
                                }
                            }
                        }
                    }
                    for (auto& child : arm.body) check_stmt(*child);
                    pop_scope();
                    if (first) {
                        merged = scopes_;
                        first = false;
                    } else {
                        std::vector<Scope> cur = scopes_;
                        scopes_ = merged;
                        merge_scopes(merged, cur);
                        merged = scopes_;
                    }
                }
                scopes_ = first ? before : merged;

                if (!has_wildcard) {
                    for (const auto& v : ed->variants) {
                        if (!covered.count(v.name)) {
                            diags_.error("E0401", s.span,
                                         "non-exhaustive match on '" + ed->name +
                                         "': missing variant '" + v.name + "'");
                        }
                    }
                }
                break;
            }
            case Stmt::Kind::While: {
                std::string ct = check_expr(*s.expr, "bool");
                if (!ct.empty() && ct != "bool") {
                    diags_.error("E0201", s.expr->span, "while condition must be 'bool'");
                }
                std::vector<Scope> before = scopes_;
                check_block(s.body);
                merge_scopes(before, scopes_);
                break;
            }
            case Stmt::Kind::ForRange: {
                if (s.is_mut) {
                    diags_.error("E0201", s.span, "'mut' is not allowed in a range loop");
                }
                std::string st = check_expr(*s.expr, "int");
                std::string et = check_expr(*s.end_expr, "int");
                if (!st.empty() && st != "int") {
                    diags_.error("E0201", s.expr->span, "range start must be 'int'");
                }
                if (!et.empty() && et != "int") {
                    diags_.error("E0201", s.end_expr->span, "range end must be 'int'");
                }
                std::vector<Scope> before = scopes_;
                push_scope();
                declare(s.name, {"int", true, InitState::Init});
                for (auto& child : s.body) check_stmt(*child);
                pop_scope();
                merge_scopes(before, scopes_);
                break;
            }
            case Stmt::Kind::ForIn: {
                std::string lt = check_expr(*s.expr, "");
                if (!lt.empty() && !is_list_type(lt)) {
                    diags_.error("E0201", s.expr->span,
                                 "'for ... in' expects a List<T>, got '" + lt + "'");
                    lt.clear();
                }
                if (s.is_mut) {
                    if (s.expr->kind != Expr::Kind::Var) {
                        diags_.error("E0302", s.expr->span,
                                     "'for mut' expects a mutable variable to iterate over");
                    } else if (VarInfo* v = lookup(s.expr->name); v && v->is_const) {
                        diags_.error("E0308", s.expr->span,
                                     "cannot iterate mutably over const variable '" + s.expr->name + "'");
                    }
                }
                s.list_type = lt;
                std::string elem = lt.empty() ? "" : list_elem(lt);
                std::string iter_var;
                if (!lt.empty() && s.expr->kind == Expr::Kind::Var) {
                    iter_var = s.expr->name;
                    if (s.is_mut && is_for_borrowed(iter_var)) {
                        diags_.error("E0303", s.expr->span,
                                     "cannot mutably iterate over '" + iter_var +
                                     "' while it is borrowed by an active 'for' loop");
                        iter_var.clear();
                    } else if (!s.is_mut && is_for_mut_borrowed(iter_var)) {
                        diags_.error("E0303", s.expr->span,
                                     "cannot iterate over '" + iter_var +
                                     "' while it is mutably borrowed by an active 'for' loop");
                        iter_var.clear();
                    } else if (s.is_mut) {
                        active_for_borrows_[iter_var].mut_count++;
                    } else {
                        active_for_borrows_[iter_var].read_count++;
                    }
                }
                std::vector<Scope> before = scopes_;
                push_scope();
                if (!elem.empty()) {
                    declare(s.name, {elem, !s.is_mut, InitState::Init});
                }
                for (auto& child : s.body) check_stmt(*child);
                pop_scope();
                merge_scopes(before, scopes_);
                if (!iter_var.empty()) {
                    auto it = active_for_borrows_.find(iter_var);
                    if (it != active_for_borrows_.end()) {
                        if (s.is_mut) it->second.mut_count--;
                        else it->second.read_count--;
                        if (it->second.read_count <= 0 && it->second.mut_count <= 0) {
                            active_for_borrows_.erase(it);
                        }
                    }
                }
                break;
            }
            case Stmt::Kind::Return: {
                if (is_result(current_ret_)) {
                    std::string ok_t = result_ok(current_ret_);
                    if (!s.expr) {
                        if (ok_t != "void") {
                            diags_.error("E0201", s.span, "missing return value for '" + current_ret_ + "'");
                        }
                        return;
                    }
                    std::string et = check_expr(*s.expr, ok_t);
                    if (check_assignable(*s.expr, et, ok_t, s.span, "return type mismatch")) {
                        s.expr->wrap_res_type = current_ret_;
                        maybe_move_from_expr(*s.expr, ok_t);
                    }
                    return;
                }
                if (!s.expr) {
                    if (current_ret_ != "void") {
                        diags_.error("E0201", s.span, "missing return value for '" + current_ret_ + "'");
                    }
                    return;
                }
                std::string et = check_expr(*s.expr, current_ret_);
                check_assignable(*s.expr, et, current_ret_, s.span, "return type mismatch");
                if (s.expr->kind == Expr::Kind::AddrOf && s.expr->rhs) {
                    std::string root = root_place(*s.expr->rhs);
                    if (!root.empty() && lookup(root)) {
                        diags_.error("E0306", s.expr->span,
                                     "cannot return address of local variable '" + root +
                                     "' (rule S6)");
                    }
                }
                if (is_list_type(current_ret_) && s.expr->kind == Expr::Kind::Var) {
                    if (VarInfo* rv = lookup(s.expr->name); rv && !rv->backing_arena.empty()) {
                        diags_.error("E0303", s.expr->span,
                                     "cannot return arena-backed list '" + s.expr->name +
                                     "' referencing local arena '" + rv->backing_arena + "'");
                    }
                }
                maybe_move_from_expr(*s.expr, current_ret_);
                break;
            }
            case Stmt::Kind::Fail: {
                if (!is_result(current_ret_)) {
                    diags_.error("E0201", s.span,
                                 "'fail' requires enclosing function to return a fallible type 'T ! E'");
                    if (s.expr) check_expr(*s.expr, "");
                    return;
                }
                std::string err_t = result_err(current_ret_);
                s.type = current_ret_;
                std::string et = check_expr(*s.expr, err_t);
                check_assignable(*s.expr, et, err_t, s.span, "fail error type mismatch");
                maybe_move_from_expr(*s.expr, err_t);
                break;
            }
            case Stmt::Kind::Break:
            case Stmt::Kind::Continue:
                break;
            case Stmt::Kind::Unsafe: {
                ++unsafe_depth_;
                check_block(s.body);
                --unsafe_depth_;
                break;
            }
            case Stmt::Kind::DerefAssign: {
                std::string pt = check_expr(*s.expr, "");
                if (pt.empty() || !s.value) break;
                if (!is_ptr_type(pt)) {
                    diags_.error("E0201", s.expr->span,
                                 "cannot assign through non-pointer type '" + pt + "'");
                    break;
                }
                if (unsafe_depth_ == 0) {
                    diags_.error("E0501", s.span,
                                 "writing through 'ptr<" + ptr_inner(pt) +
                                 ">' requires 'unsafe { ... }' (rule S12)");
                }
                std::string inner = ptr_inner(pt);
                std::string vt = check_expr(*s.value, inner);
                check_assignable(*s.value, vt, inner, s.span, "type mismatch");
                maybe_move_from_expr(*s.value, inner);
                break;
            }
            case Stmt::Kind::ExprStmt:
                check_expr(*s.expr, "");
                break;
        }
    }

    std::string check_expr(Expr& e, const std::string& expected) {
        switch (e.kind) {
            case Expr::Kind::IntLit: {
                std::string t = is_int_type(expected) ? expected : "int";
                e.resolved_type = t;
                return t;
            }
            case Expr::Kind::FloatLit: {
                std::string t = is_float_type(expected) ? expected : "float";
                e.resolved_type = t;
                return t;
            }
            case Expr::Kind::StringLit:
                return "string";
            case Expr::Kind::BoolLit: return "bool";
            case Expr::Kind::NoneLit:
                if (!is_opt(expected)) {
                    diags_.error("E0201", e.span, "'none' requires an optional type");
                    return "";
                }
                e.name = opt_inner(expected);
                return expected;
            case Expr::Kind::OptElse: {
                std::string lt = check_expr(*e.lhs, "");
                if (is_result(lt)) {
                    std::string ok_t = result_ok(lt);
                    std::string err_t = result_err(lt);
                    e.name = lt;
                    if (!e.err_binding.empty()) push_scope();
                    if (!e.err_binding.empty()) {
                        declare(e.err_binding, {err_t, true, InitState::Init});
                    }
                    std::string rt = check_expr(*e.rhs, ok_t);
                    check_assignable(*e.rhs, rt, ok_t, e.rhs->span, "fallback type mismatch");
                    if (!e.err_binding.empty()) pop_scope();
                    return ok_t;
                }
                if (!lt.empty() && !is_opt(lt)) {
                    diags_.error("E0201", e.lhs->span,
                                 "'else' fallback requires an optional or fallible type, got '" + lt + "'");
                    return "";
                }
                if (!e.err_binding.empty()) {
                    diags_.error("E0201", e.span, "optional 'else' does not take an error binding");
                }
                std::string inner = is_opt(lt) ? opt_inner(lt) : expected;
                e.name = inner;
                std::string rt = check_expr(*e.rhs, inner);
                check_assignable(*e.rhs, rt, inner, e.rhs->span, "fallback type mismatch");
                return inner;
            }
            case Expr::Kind::Try: {
                std::string rt = check_expr(*e.rhs, "");
                if (!is_result(rt)) {
                    if (!rt.empty()) {
                        diags_.error("E0201", e.rhs->span,
                                     "'try' requires a fallible type 'T ! E', got '" + rt + "'");
                    }
                    return "";
                }
                if (!is_result(current_ret_)) {
                    diags_.error("E0201", e.span,
                                 "'try' can only be used in a function returning 'T ! E'");
                    return result_ok(rt);
                }
                std::string err_t = result_err(rt);
                std::string cur_err_t = result_err(current_ret_);
                if (err_t != cur_err_t) {
                    diags_.error("E0201", e.span,
                                 "incompatible error type in 'try': expected '" + cur_err_t +
                                 "', got '" + err_t + "'");
                }
                e.name = rt;
                e.wrap_res_type = current_ret_;
                return result_ok(rt);
            }
            case Expr::Kind::Var: {
                VarInfo* v = lookup(e.name);
                if (!v) {
                    diags_.error("E0203", e.span, "undefined variable '" + e.name + "'");
                    return "";
                }
                check_readable(*v, e.name, e.span);
                return v->type;
            }
            case Expr::Kind::ArrayLit:
                diags_.error("E0201", e.span, "cannot infer type for array literal");
                return "";
            case Expr::Kind::Index: {
                if (e.lhs->kind != Expr::Kind::Var) {
                    diags_.error("E0201", e.span, "indexing requires an array variable");
                    return "";
                }
                VarInfo* v = lookup(e.lhs->name);
                if (!v) {
                    diags_.error("E0203", e.lhs->span, "undefined variable '" + e.lhs->name + "'");
                    return "";
                }
                check_readable(*v, e.lhs->name, e.lhs->span);
                if (is_ptr_type(v->type)) {
                    if (unsafe_depth_ == 0) {
                        diags_.error("E0501", e.span,
                                     "indexing 'ptr<" + ptr_inner(v->type) +
                                     ">' requires 'unsafe { ... }' (rule S12)");
                    }
                    std::string it = check_expr(*e.rhs, "int");
                    if (!it.empty() && !is_int_type(it)) {
                        diags_.error("E0201", e.rhs->span, "pointer index must be an integer");
                    }
                    e.int_val = -1;
                    return ptr_inner(v->type);
                }
                if (is_list_type(v->type)) {
                    std::string it = check_expr(*e.rhs, "usize");
                    check_assignable(*e.rhs, it, "usize", e.rhs->span, "list index");
                    e.resolved_type = v->type;
                    e.int_val = -2;
                    return list_elem(v->type);
                }
                if (v->array_len < 0) {
                    diags_.error("E0201", e.span, "cannot index non-array variable '" + e.lhs->name + "'");
                    return "";
                }
                e.int_val = v->array_len;
                std::string it = check_expr(*e.rhs, "int");
                if (!it.empty() && !is_int_type(it)) {
                    diags_.error("E0201", e.rhs->span, "array index must be an integer");
                }
                check_static_bounds(*e.rhs, v->array_len);
                return v->type;
            }
            case Expr::Kind::FieldAccess: {
                // Cross-module unit enum variant: `mod.Enum.Unit`.
                if (e.lhs && e.lhs->kind == Expr::Kind::FieldAccess &&
                    e.lhs->lhs && e.lhs->lhs->kind == Expr::Kind::Var &&
                    !lookup(e.lhs->lhs->name) && mod_aliases_.count(e.lhs->lhs->name)) {
                    std::string alias = e.lhs->lhs->name;
                    std::string ename = e.lhs->name;
                    auto mit = mod_exports_.find(alias + "::" + ename);
                    if (mit != mod_exports_.end() && enums_.count(mit->second.prefixed_name)) {
                        if (!mit->second.is_pub) {
                            diags_.error("E0602", e.span,
                                         "'" + ename + "' is private in module '" +
                                         mit->second.module_path + "' (add 'pub' to export)");
                        }
                        std::string full = mit->second.prefixed_name;
                        const EnumVariant* v = find_variant(full, e.name);
                        if (!v) {
                            diags_.error("E0203", e.span,
                                         "enum '" + ename + "' has no variant '" + e.name + "'");
                            return "";
                        }
                        if (!v->payload_types.empty()) {
                            diags_.error("E0201", e.span,
                                         "variant '" + e.name + "' requires payload arguments");
                        }
                        e.kind = Expr::Kind::EnumInit;
                        e.name = full;
                        e.variant = v->name;
                        e.lhs.reset();
                        return full;
                    }
                }
                // Unit enum variant access (e.g. `Shape.Empty`) arrives as FieldAccess.
                if (e.lhs->kind == Expr::Kind::Var && enums_.count(e.lhs->name)) {
                    const EnumVariant* v = find_variant(e.lhs->name, e.name);
                    if (!v) {
                        diags_.error("E0203", e.span,
                                     "enum '" + e.lhs->name + "' has no variant '" + e.name + "'");
                        return "";
                    }
                    if (!v->payload_types.empty()) {
                        diags_.error("E0201", e.span,
                                     "variant '" + e.name + "' requires payload arguments");
                    }
                    e.kind = Expr::Kind::EnumInit;
                    e.name = e.lhs->name;
                    e.variant = v->name;
                    return e.name;
                }
                if (e.lhs && e.lhs->kind == Expr::Kind::Var && !lookup(e.lhs->name) &&
                    c_aliases_.count(e.lhs->name)) {
                    auto cit = c_consts_.find(e.lhs->name + "::" + e.name);
                    if (cit != c_consts_.end()) {
                        e.kind = Expr::Kind::Var;
                        e.lhs.reset();
                        e.resolved_type = cit->second;
                        return cit->second;
                    }
                }
                std::string obj_type = check_expr(*e.lhs, "");
                if (obj_type.empty()) return "";
                const FieldDecl* f = find_field(obj_type, e.name);
                if (!f) {
                    diags_.error("E0203", e.span,
                                 "type '" + obj_type + "' has no field '" + e.name + "'");
                    return "";
                }
                return f->type;
            }
            case Expr::Kind::EnumInit: {
                if (e.name == "Arena" || is_list_type(e.name) || is_channel_type(e.name) ||
                    is_pool_type(e.name) || is_map_type(e.name)) {
                    return check_builtin_assoc(e);
                }
                auto it = enums_.find(e.name);
                if (it == enums_.end()) {
                    // Rewrite `var.method(args)`, `c_alias.fn(args)`, or `mod_alias.fn(args)`.
                    if (lookup(e.name) || c_aliases_.count(e.name) || mod_aliases_.count(e.name)) {
                        auto recv = std::make_unique<Expr>();
                        recv->kind = Expr::Kind::Var;
                        recv->span = e.span;
                        recv->name = e.name;
                        e.kind = Expr::Kind::MethodCall;
                        e.lhs = std::move(recv);
                        e.name = e.variant;
                        e.variant.clear();
                        return check_method_call(e);
                    }
                    if (structs_.count(e.name) || enums_.count(e.name)) {
                        return check_assoc_call(e);
                    }
                    diags_.error("E0203", e.span, "unknown enum or variable '" + e.name + "'");
                    return "";
                }
                const EnumVariant* v = find_variant(e.name, e.variant);
                if (!v) {
                    if (methods_.count(e.name + "::" + e.variant)) {
                        return check_assoc_call(e);
                    }
                    diags_.error("E0203", e.span,
                                 "enum '" + e.name + "' has no variant '" + e.variant + "'");
                    return e.name;
                }
                if (e.args.size() != v->payload_types.size()) {
                    diags_.error("E0201", e.span,
                                 "wrong payload count for '" + e.name + "." + e.variant + "'");
                    return e.name;
                }
                for (size_t i = 0; i < e.args.size(); ++i) {
                    std::string at = check_expr(*e.args[i].value, v->payload_types[i]);
                    if (!at.empty() && !same_type(at, v->payload_types[i])) {
                        diags_.error("E0201", e.args[i].value->span,
                                     "payload type mismatch: expected '" + v->payload_types[i] +
                                     "', got '" + at + "'");
                    }
                    maybe_move_from_expr(*e.args[i].value, v->payload_types[i]);
                }
                return e.name;
            }
            case Expr::Kind::StructLit: {
                auto it = structs_.find(expected);
                if (it == structs_.end()) {
                    diags_.error("E0201", e.span, "cannot infer struct type for literal");
                    return "";
                }
                e.name = expected;
                const StructDecl* sd = it->second;
                for (auto& fi : e.fields) {
                    const FieldDecl* f = find_field(sd->name, fi.name);
                    if (!f) {
                        diags_.error("E0203", fi.span,
                                     "struct '" + sd->name + "' has no field '" + fi.name + "'");
                        continue;
                    }
                    std::string vt = check_expr(*fi.value, f->type);
                    if (!vt.empty() && !same_type(vt, f->type)) {
                        diags_.error("E0201", fi.span,
                                     "field '" + fi.name + "' expects '" + f->type + "', got '" + vt + "'");
                    }
                    maybe_move_from_expr(*fi.value, f->type);
                }
                if (e.fields.size() != sd->fields.size()) {
                    diags_.error("E0201", e.span,
                                 "struct literal for '" + sd->name + "' has wrong field count");
                }
                return expected;
            }
            case Expr::Kind::Cast: {
                std::string at = check_expr(*e.rhs, "");
                if (!at.empty() && !is_numeric_type(at)) {
                    diags_.error("E0201", e.rhs->span,
                                 "cannot cast non-numeric type '" + at + "' to '" + e.name + "'");
                }
                return e.name;
            }
            case Expr::Kind::Unary: {
                std::string rt = check_expr(*e.rhs, e.op == "!" ? "bool" : expected);
                if (e.op == "!" && !rt.empty() && rt != "bool") {
                    diags_.error("E0201", e.span, "'!' requires 'bool'");
                }
                if (e.op == "-" && !rt.empty() && !is_signed_int(rt) && !is_float_type(rt)) {
                    diags_.error("E0201", e.span,
                                 "unary '-' requires a signed integer or float, got '" + rt + "'");
                }
                e.resolved_type = rt;
                return rt;
            }
            case Expr::Kind::Binary: {
                std::string lt = check_expr(*e.lhs, expected);
                std::string rt = check_expr(*e.rhs, expected);
                if (e.op == "&&" || e.op == "||") {
                    if ((!lt.empty() && lt != "bool") || (!rt.empty() && rt != "bool")) {
                        diags_.error("E0201", e.span, "'" + e.op + "' requires 'bool' operands");
                    }
                    return "bool";
                }
                // Let an untyped literal adopt the other operand's numeric type.
                if (e.lhs->kind == Expr::Kind::IntLit && is_int_type(rt)) {
                    lt = rt;
                    e.lhs->resolved_type = rt;
                } else if (e.rhs->kind == Expr::Kind::IntLit && is_int_type(lt)) {
                    rt = lt;
                    e.rhs->resolved_type = lt;
                } else if (e.lhs->kind == Expr::Kind::FloatLit && is_float_type(rt)) {
                    lt = rt;
                    e.lhs->resolved_type = rt;
                } else if (e.rhs->kind == Expr::Kind::FloatLit && is_float_type(lt)) {
                    rt = lt;
                    e.rhs->resolved_type = lt;
                }
                if (e.op == "==" || e.op == "!=") {
                    if (!lt.empty() && !rt.empty() && !same_type(lt, rt)) {
                        diags_.error("E0201", e.span, "cannot compare '" + lt + "' with '" + rt + "'");
                    }
                    e.resolved_type = canon_type(lt);
                    return "bool";
                }
                if (e.op == "<" || e.op == "<=" || e.op == ">" || e.op == ">=") {
                    if (!lt.empty() && !is_numeric_type(lt)) {
                        diags_.error("E0201", e.span, "'" + e.op + "' requires numeric operands");
                    } else if (!lt.empty() && !rt.empty() && !same_type(lt, rt)) {
                        diags_.error("E0201", e.span,
                                     "cannot compare '" + lt + "' with '" + rt + "' (cast explicitly)");
                    }
                    return "bool";
                }
                if (!lt.empty() && !is_numeric_type(lt)) {
                    diags_.error("E0201", e.span, "'" + e.op + "' requires numeric operands");
                    return "";
                }
                if (!rt.empty() && !is_numeric_type(rt)) {
                    diags_.error("E0201", e.span, "'" + e.op + "' requires numeric operands");
                    return "";
                }
                if (!lt.empty() && !rt.empty() && !same_type(lt, rt)) {
                    diags_.error("E0201", e.span,
                                 "mismatched operand types for '" + e.op + "': '" + lt + "' and '" + rt +
                                 "' (cast explicitly)");
                    return "";
                }
                e.resolved_type = lt;
                return lt;
            }
            case Expr::Kind::Spawn: {
                if (e.rhs && e.rhs->kind == Expr::Kind::EnumInit &&
                    mod_aliases_.count(e.rhs->name)) {
                    std::string ret = check_expr(*e.rhs, "");
                    if (e.rhs->kind != Expr::Kind::Call) {
                        diags_.error("E0201", e.span, "'spawn' expects a function call");
                        return "";
                    }
                    if (!ret.empty() && !is_send_type(ret)) {
                        diags_.error("E0305", e.span,
                                     "cannot return non-Send type '" + ret +
                                     "' from 'spawn' (rule S11)");
                    }
                    std::string tt = "Task<" + (ret.empty() ? "void" : ret) + ">";
                    e.resolved_type = tt;
                    return tt;
                }
                if (!e.rhs || e.rhs->kind != Expr::Kind::Call) {
                    diags_.error("E0201", e.span, "'spawn' expects a function call");
                    return "";
                }
                std::string ret = check_expr(*e.rhs, "");
                if (!ret.empty() && !is_send_type(ret)) {
                    diags_.error("E0305", e.span,
                                 "cannot return non-Send type '" + ret +
                                 "' from 'spawn' (rule S11)");
                }
                for (const auto& arg : e.rhs->args) {
                    std::string at = arg.value->resolved_type;
                    if (at.empty() && arg.value->kind == Expr::Kind::Var) {
                        if (VarInfo* v = lookup(arg.value->name)) at = v->type;
                    }
                    if (!at.empty() && !is_send_type(at)) {
                        diags_.error("E0305", arg.span,
                                     "cannot pass non-Send type '" + at +
                                     "' to 'spawn' (rule S11)");
                    }
                }
                std::string tt = "Task<" + (ret.empty() ? "void" : ret) + ">";
                e.resolved_type = tt;
                return tt;
            }
            case Expr::Kind::AddrOf: {
                const Expr* place = e.rhs.get();
                if (place->kind == Expr::Kind::Index && place->lhs) place = place->lhs.get();
                std::string root = root_place(*place);
                if (root.empty() && place->kind == Expr::Kind::Var) root = place->name;
                if (root.empty()) {
                    diags_.error("E0201", e.span, "cannot take the address of this expression");
                    return "";
                }
                std::string inner = check_expr(*e.rhs, "");
                if (inner.empty()) return "";
                if (VarInfo* v = lookup(root); v && v->is_const) {
                    diags_.error("E0308", e.span,
                                 "cannot take the address of const variable '" + root + "'");
                    return "";
                }
                std::string t = "ptr<" + inner + ">";
                e.resolved_type = t;
                return t;
            }
            case Expr::Kind::Deref: {
                std::string pt = check_expr(*e.rhs, "");
                if (pt.empty()) return "";
                if (!is_ptr_type(pt)) {
                    diags_.error("E0201", e.rhs->span,
                                 "cannot dereference non-pointer type '" + pt + "'");
                    return "";
                }
                if (unsafe_depth_ == 0) {
                    diags_.error("E0501", e.span,
                                 "dereferencing 'ptr<" + ptr_inner(pt) +
                                 ">' requires 'unsafe { ... }' (rule S12)");
                }
                return ptr_inner(pt);
            }
            case Expr::Kind::MethodCall:
                return check_method_call(e);
            case Expr::Kind::Call: {
                if (e.name == "print" || e.name == "println" || e.name == "eprint") {
                    if (e.args.size() != 1) {
                        diags_.error("E0203", e.span, "'" + e.name + "' expects exactly 1 argument");
                        return "void";
                    }
                    if (e.args[0].mode != PassMode::Borrow) {
                        diags_.error("E0302", e.args[0].span,
                                     "'" + e.name + "' borrows its argument (omit 'mut'/'take')");
                    }
                    std::string at = canon_type(check_expr(*e.args[0].value, ""));
                    if (e.name == "eprint") {
                        if (!at.empty() && at != "string") {
                            diags_.error("E0201", e.args[0].value->span,
                                         "'eprint' expects 'string', got '" + at + "'");
                        }
                    } else if (!at.empty() && at != "string" && at != "bool" && !is_numeric_type(at)) {
                        diags_.error("E0201", e.args[0].value->span,
                                     "'" + e.name + "' does not support type '" + at + "'");
                    }
                    e.resolved_type = at;
                    return "void";
                }
                if (is_numeric_type(e.name) || is_ptr_type(e.name)) {
                    bool to_ptr = is_ptr_type(e.name);
                    if (e.args.size() != 1) {
                        diags_.error("E0201", e.span,
                                     "cast to '" + e.name + "' expects exactly 1 argument");
                        return e.name;
                    }
                    if (e.args[0].mode != PassMode::Borrow) {
                        diags_.error("E0302", e.args[0].span,
                                     "cast argument cannot use 'mut' or 'take'");
                    }
                    std::string at = check_expr(*e.args[0].value, "");
                    if (!at.empty()) {
                        bool ptr_cast = false;
                        if (to_ptr && is_numeric_type(at)) ptr_cast = true;
                        else if (!to_ptr && is_ptr_type(at)) ptr_cast = true;
                        else if (to_ptr && is_ptr_type(at)) ptr_cast = false;
                        else if (!to_ptr && is_numeric_type(at)) ptr_cast = false;
                        else {
                            diags_.error("E0201", e.args[0].value->span,
                                         "cannot cast '" + at + "' to '" + e.name + "'");
                            ptr_cast = false;
                        }
                        if (ptr_cast && unsafe_depth_ == 0) {
                            diags_.error("E0501", e.span,
                                         "casting between integer and pointer requires 'unsafe { ... }' (rule S12)");
                        }
                    }
                    std::string target = e.name;
                    e.kind = Expr::Kind::Cast;
                    e.rhs = std::move(e.args[0].value);
                    e.args.clear();
                    return target;
                }
                if (generic_fns_.count(e.name)) {
                    const FnDecl& tmpl = *generic_fns_[e.name];
                    if (e.args.size() != tmpl.params.size()) {
                        diags_.error("E0203", e.span, "wrong argument count for '" + e.name + "'");
                        return "";
                    }
                    std::unordered_set<std::string> tparams(tmpl.type_params.begin(),
                                                            tmpl.type_params.end());
                    std::unordered_map<std::string, std::string> inferred;
                    for (size_t i = 0; i < e.args.size(); ++i) {
                        std::string at = check_expr(*e.args[i].value, "");
                        if (!at.empty() && !unify_type(tmpl.params[i].type, at, tparams, inferred)) {
                            diags_.error("E0201", e.args[i].value->span,
                                         "cannot infer consistent type arguments for '" + e.name + "'");
                            return "";
                        }
                    }
                    std::vector<std::string> targs;
                    for (const auto& tp : tmpl.type_params) {
                        auto fit = inferred.find(tp);
                        if (fit == inferred.end()) {
                            diags_.error("E0201", e.span,
                                         "could not infer type parameter '" + tp + "' for '" + e.name + "'");
                            return "";
                        }
                        targs.push_back(resolve_type(fit->second, e.span));
                    }
                    std::string mangled = instantiate_fn(e.name, targs, e.span);
                    if (mangled.empty()) return "";
                    e.name = mangled;
                }
                auto it = fns_.find(e.name);
                if (it == fns_.end()) {
                    diags_.error("E0203", e.span, "undefined function '" + e.name + "'");
                    return "";
                }
                const FnSig& sig = it->second;
                if (e.args.size() != sig.param_types.size()) {
                    diags_.error("E0203", e.span, "wrong argument count for '" + e.name + "'");
                    return sig.return_type;
                }

                // S5 exclusivity tracking per root variable within a single call.
                std::unordered_set<std::string> exclusive_roots;
                std::unordered_set<std::string> read_roots;
                std::vector<std::string> to_move;

                for (size_t i = 0; i < e.args.size(); ++i) {
                    const CallArg& arg = e.args[i];
                    PassMode want = sig.param_modes[i];
                    if (arg.mode != want) {
                        diags_.error("E0302", arg.span,
                                     std::string("expected '") + mode_name(want) +
                                     "' at call site, got '" + mode_name(arg.mode) + "'");
                    }

                    std::string at = check_expr(*arg.value, sig.param_types[i]);
                    check_assignable(*arg.value, at, sig.param_types[i], arg.value->span,
                                     "argument type mismatch");

                    std::string root = root_place(*arg.value);
                    if (!root.empty()) {
                        if (arg.mode == PassMode::Mut) {
                            if (VarInfo* v = lookup(root); v && v->is_const) {
                                diags_.error("E0308", arg.span,
                                             "cannot borrow const variable '" + root + "' as mut");
                            }
                        }
                        if (arg.mode == PassMode::Mut || arg.mode == PassMode::Take) {
                            if (exclusive_roots.count(root) || read_roots.count(root) ||
                                is_for_borrowed(root)) {
                                diags_.error("E0303", arg.span,
                                             "overlapping borrow of '" + root + "'");
                            }
                            exclusive_roots.insert(root);
                        } else {
                            if (exclusive_roots.count(root) || is_for_mut_borrowed(root)) {
                                diags_.error("E0303", arg.span,
                                             "overlapping borrow of '" + root + "'");
                            }
                            read_roots.insert(root);
                        }
                        if (want == PassMode::Take && !is_copy_type(sig.param_types[i])) {
                            to_move.push_back(root);
                        }
                    }
                }

                for (const auto& name : to_move) {
                    if (VarInfo* v = lookup(name)) v->state = InitState::Moved;
                }
                return sig.return_type;
            }
        }
        return "";
    }

    void check_mut_receiver(Expr& e, PassMode self_mode) {
        std::string recv_root = root_place(*e.lhs);
        if (self_mode != PassMode::Mut) {
            if (!recv_root.empty() && is_for_mut_borrowed(recv_root)) {
                diags_.error("E0303", e.span,
                             "cannot borrow '" + recv_root +
                             "' while it is mutably borrowed by an active 'for' loop");
            }
            return;
        }
        if (recv_root.empty()) {
            diags_.error("E0302", e.span,
                         "mut method '" + e.name + "' requires a mutable receiver place");
        } else {
            if (VarInfo* v = lookup(recv_root); v && v->is_const) {
                diags_.error("E0308", e.span,
                             "cannot call mut method '" + e.name + "' on const variable '" + recv_root + "'");
            }
            if (is_for_borrowed(recv_root)) {
                diags_.error("E0303", e.span,
                             "cannot call mut method '" + e.name + "' on '" + recv_root +
                             "' while it is borrowed by an active 'for' loop");
            }
        }
    }

    std::string check_builtin_assoc(Expr& e) {
        e.name = resolve_type(e.name, e.span);
        if (is_map_type(e.name)) {
            std::string k, v;
            if (!map_kv(e.name, k, v)) {
                diags_.error("E0201", e.span, "Map requires two type arguments: Map<K, V>");
                return "";
            }
            std::string ck = canon_type(k);
            if (ck != "int" && ck != "int64" && ck != "string") {
                diags_.error("E0201", e.span,
                             "Map key type must be 'int', 'int64', or 'string', got '" + k + "'");
            }
            if (e.variant == "new") {
                if (!e.args.empty()) {
                    diags_.error("E0203", e.span, e.name + ".new() takes no arguments");
                    for (auto& a : e.args) check_expr(*a.value, "");
                }
                e.kind = Expr::Kind::AssocCall;
                e.resolved_type = e.name;
                return e.name;
            }
            diags_.error("E0203", e.span,
                         "type '" + e.name + "' has no associated function '" + e.variant + "'");
            return "";
        }
        if (is_pool_type(e.name)) {
            if (e.variant == "new") {
                if (!e.args.empty()) {
                    diags_.error("E0203", e.span, e.name + ".new() takes no arguments");
                    for (auto& a : e.args) check_expr(*a.value, "");
                }
                e.kind = Expr::Kind::AssocCall;
                e.resolved_type = e.name;
                return e.name;
            }
            diags_.error("E0203", e.span,
                         "type '" + e.name + "' has no associated function '" + e.variant + "'");
            return "";
        }
        if (is_channel_type(e.name)) {
            std::string elem = channel_inner(e.name);
            if (!is_send_type(elem)) {
                diags_.error("E0305", e.span,
                             "Channel element type '" + elem + "' must be Send (rule S11)");
            }
            if (e.variant == "bounded") {
                if (e.args.size() != 1) {
                    diags_.error("E0203", e.span, e.name + ".bounded() takes exactly 1 argument");
                    for (auto& a : e.args) check_expr(*a.value, "");
                } else {
                    const CallArg& arg = e.args[0];
                    if (arg.mode != PassMode::Borrow) {
                        diags_.error("E0302", arg.span,
                                     std::string("expected 'borrow' at call site, got '") +
                                     mode_name(arg.mode) + "'");
                    }
                    std::string at = check_expr(*arg.value, "usize");
                    check_assignable(*arg.value, at, "usize", arg.value->span,
                                     "Channel.bounded() capacity");
                }
                e.kind = Expr::Kind::AssocCall;
                e.resolved_type = e.name;
                return e.name;
            }
            diags_.error("E0203", e.span,
                         "type '" + e.name + "' has no associated function '" + e.variant + "'");
            return "";
        }
        if (e.name == "Arena") {
            if (e.variant == "new") {
                if (e.args.size() != 1) {
                    diags_.error("E0203", e.span, "Arena.new() takes exactly 1 argument");
                    for (auto& a : e.args) check_expr(*a.value, "");
                    return "Arena";
                }
                const CallArg& arg = e.args[0];
                if (arg.mode != PassMode::Borrow) {
                    diags_.error("E0302", arg.span,
                                 std::string("expected 'borrow' at call site, got '") +
                                 mode_name(arg.mode) + "'");
                }
                std::string at = check_expr(*arg.value, "usize");
                check_assignable(*arg.value, at, "usize", arg.value->span,
                                 "Arena.new() capacity");
                e.kind = Expr::Kind::AssocCall;
                e.resolved_type = "Arena";
                return "Arena";
            }
            diags_.error("E0203", e.span,
                         "type 'Arena' has no associated function '" + e.variant + "'");
            for (auto& a : e.args) check_expr(*a.value, "");
            return "";
        }
        if (e.variant == "new") {
            if (!e.args.empty()) {
                diags_.error("E0203", e.span, e.name + ".new() takes no arguments");
                for (auto& a : e.args) check_expr(*a.value, "");
            }
            e.kind = Expr::Kind::AssocCall;
            e.resolved_type = e.name;
            return e.name;
        }
        if (e.variant == "in") {
            if (e.args.size() != 1) {
                diags_.error("E0203", e.span, e.name + ".in() takes exactly 1 argument");
                for (auto& a : e.args) check_expr(*a.value, "");
            } else {
                const CallArg& arg = e.args[0];
                if (arg.mode != PassMode::Mut) {
                    diags_.error("E0302", arg.span,
                                 std::string("expected 'mut' at call site, got '") +
                                 mode_name(arg.mode) + "'");
                }
                std::string at = check_expr(*arg.value, "Arena");
                if (!at.empty() && canon_type(at) != "Arena") {
                    diags_.error("E0201", arg.value->span,
                                 e.name + ".in() expects 'Arena', got '" + at + "'");
                }
                std::string root = root_place(*arg.value);
                if (!root.empty()) {
                    if (VarInfo* v = lookup(root); v && v->is_const) {
                        diags_.error("E0308", arg.span,
                                     "cannot borrow const variable '" + root + "' as mut");
                    }
                }
            }
            e.kind = Expr::Kind::AssocCall;
            e.resolved_type = e.name;
            return e.name;
        }
        diags_.error("E0203", e.span,
                     "type '" + e.name + "' has no associated function '" + e.variant + "'");
        for (auto& a : e.args) check_expr(*a.value, "");
        return "";
    }

    void check_list_item_arg(Expr& e, size_t idx, const std::string& elem) {
        const CallArg& arg = e.args[idx];
        std::string root = root_place(*arg.value);
        if (is_copy_type(elem)) {
            if (arg.mode != PassMode::Borrow) {
                diags_.error("E0302", arg.span,
                             std::string("expected 'borrow' at call site, got '") +
                             mode_name(arg.mode) + "'");
            }
        } else if (!root.empty() && arg.mode != PassMode::Take) {
            diags_.error("E0302", arg.span,
                         std::string("expected 'take' at call site, got '") +
                         mode_name(arg.mode) + "'");
        }
        std::string at = check_expr(*arg.value, elem);
        check_assignable(*arg.value, at, elem, arg.value->span, "argument type mismatch");
        if (!is_copy_type(elem) && !root.empty() && arg.mode == PassMode::Take) {
            if (VarInfo* v = lookup(root)) v->state = InitState::Moved;
        }
    }

    std::string check_list_method(Expr& e, const std::string& recv_type) {
        std::string elem = list_elem(recv_type);
        PassMode self_mode;
        std::string ret;
        if (e.name == "push" || e.name == "pop" || e.name == "set" ||
            e.name == "clear" || e.name == "free") {
            self_mode = PassMode::Mut;
        } else if (e.name == "get" || e.name == "len" || e.name == "is_empty") {
            self_mode = PassMode::Borrow;
        } else {
            diags_.error("E0203", e.span, "type '" + recv_type + "' has no method '" + e.name + "'");
            return "";
        }
        check_mut_receiver(e, self_mode);
        if (e.name == "push") {
            if (e.args.size() != 1) {
                diags_.error("E0203", e.span, recv_type + ".push() takes exactly 1 argument");
                for (auto& a : e.args) check_expr(*a.value, "");
            } else {
                check_list_item_arg(e, 0, elem);
            }
            ret = "void";
        } else if (e.name == "pop") {
            if (!e.args.empty()) {
                diags_.error("E0203", e.span, recv_type + ".pop() takes no arguments");
                for (auto& a : e.args) check_expr(*a.value, "");
            }
            ret = elem + "?";
        } else if (e.name == "get") {
            if (e.args.size() != 1) {
                diags_.error("E0203", e.span, recv_type + ".get() takes exactly 1 argument");
                for (auto& a : e.args) check_expr(*a.value, "");
            } else {
                const CallArg& arg = e.args[0];
                if (arg.mode != PassMode::Borrow) {
                    diags_.error("E0302", arg.span,
                                 std::string("expected 'borrow' at call site, got '") +
                                 mode_name(arg.mode) + "'");
                }
                std::string at = check_expr(*arg.value, "usize");
                check_assignable(*arg.value, at, "usize", arg.value->span, "argument type mismatch");
            }
            ret = elem + "?";
        } else if (e.name == "set") {
            if (e.args.size() != 2) {
                diags_.error("E0203", e.span, recv_type + ".set() takes exactly 2 arguments");
                for (auto& a : e.args) check_expr(*a.value, "");
            } else {
                const CallArg& idx = e.args[0];
                if (idx.mode != PassMode::Borrow) {
                    diags_.error("E0302", idx.span,
                                 std::string("expected 'borrow' at call site, got '") +
                                 mode_name(idx.mode) + "'");
                }
                std::string at = check_expr(*idx.value, "usize");
                check_assignable(*idx.value, at, "usize", idx.value->span, "argument type mismatch");
                check_list_item_arg(e, 1, elem);
            }
            ret = "void";
        } else if (e.name == "len") {
            if (!e.args.empty()) {
                diags_.error("E0203", e.span, recv_type + ".len() takes no arguments");
                for (auto& a : e.args) check_expr(*a.value, "");
            }
            ret = "usize";
        } else if (e.name == "is_empty") {
            if (!e.args.empty()) {
                diags_.error("E0203", e.span, recv_type + ".is_empty() takes no arguments");
                for (auto& a : e.args) check_expr(*a.value, "");
            }
            ret = "bool";
        } else {
            if (!e.args.empty()) {
                diags_.error("E0203", e.span, recv_type + "." + e.name + "() takes no arguments");
                for (auto& a : e.args) check_expr(*a.value, "");
            }
            if (e.name == "free" && e.lhs && e.lhs->kind == Expr::Kind::Var) {
                if (VarInfo* lv = lookup(e.lhs->name)) {
                    lv->backing_arena.clear();
                    lv->backing_arena_gen = -1;
                }
            }
            ret = "void";
        }
        e.resolved_type = recv_type;
        e.int_val = static_cast<int64_t>(self_mode);
        return ret;
    }

    std::string check_assoc_call(Expr& e) {
        auto it = methods_.find(e.name + "::" + e.variant);
        if (it == methods_.end()) {
            diags_.error("E0203", e.span,
                         "type '" + e.name + "' has no associated function '" + e.variant + "'");
            return "";
        }
        const FnSig& sig = it->second;
        if (sig.is_instance) {
            diags_.error("E0203", e.span,
                         "'" + e.name + "." + e.variant + "' is an instance method and needs a receiver");
            return sig.return_type;
        }
        if (e.args.size() != sig.param_types.size()) {
            diags_.error("E0203", e.span,
                         "wrong argument count for '" + e.name + "." + e.variant + "'");
            return sig.return_type;
        }
        std::unordered_set<std::string> exclusive_roots;
        std::unordered_set<std::string> read_roots;
        std::vector<std::string> to_move;
        for (size_t i = 0; i < e.args.size(); ++i) {
            const CallArg& arg = e.args[i];
            PassMode want = sig.param_modes[i];
            if (arg.mode != want) {
                diags_.error("E0302", arg.span,
                             std::string("expected '") + mode_name(want) +
                             "' at call site, got '" + mode_name(arg.mode) + "'");
            }
            std::string at = check_expr(*arg.value, sig.param_types[i]);
            check_assignable(*arg.value, at, sig.param_types[i], arg.value->span,
                             "argument type mismatch");
            std::string root = root_place(*arg.value);
            if (!root.empty()) {
                if (arg.mode == PassMode::Mut) {
                    if (VarInfo* v = lookup(root); v && v->is_const) {
                        diags_.error("E0308", arg.span,
                                     "cannot borrow const variable '" + root + "' as mut");
                    }
                }
                if (arg.mode == PassMode::Mut || arg.mode == PassMode::Take) {
                    if (exclusive_roots.count(root) || read_roots.count(root)) {
                        diags_.error("E0303", arg.span, "overlapping borrow of '" + root + "'");
                    }
                    exclusive_roots.insert(root);
                } else {
                    if (exclusive_roots.count(root)) {
                        diags_.error("E0303", arg.span, "overlapping borrow of '" + root + "'");
                    }
                    read_roots.insert(root);
                }
                if (want == PassMode::Take && !is_copy_type(sig.param_types[i])) {
                    to_move.push_back(root);
                }
            }
        }
        for (const auto& name : to_move) {
            if (VarInfo* v = lookup(name)) v->state = InitState::Moved;
        }
        e.kind = Expr::Kind::AssocCall;
        e.resolved_type = sig.return_type;
        return sig.return_type;
    }

    std::string check_method_call(Expr& e) {
        // Cross-module payload enum variant: `mod.Enum.Variant(args...)`.
        if (e.lhs && e.lhs->kind == Expr::Kind::FieldAccess &&
            e.lhs->lhs && e.lhs->lhs->kind == Expr::Kind::Var &&
            !lookup(e.lhs->lhs->name) && mod_aliases_.count(e.lhs->lhs->name)) {
            std::string alias = e.lhs->lhs->name;
            std::string ename = e.lhs->name;
            auto mit = mod_exports_.find(alias + "::" + ename);
            if (mit != mod_exports_.end() && enums_.count(mit->second.prefixed_name)) {
                if (!mit->second.is_pub) {
                    diags_.error("E0602", e.span,
                                 "'" + ename + "' is private in module '" +
                                 mit->second.module_path + "' (add 'pub' to export)");
                }
                e.kind = Expr::Kind::EnumInit;
                e.variant = e.name;
                e.name = mit->second.prefixed_name;
                e.lhs.reset();
                return check_expr(e, "");
            }
        }
        if (e.lhs && e.lhs->kind == Expr::Kind::Var && !lookup(e.lhs->name) &&
            mod_aliases_.count(e.lhs->name)) {
            std::string alias = e.lhs->name;
            std::string sym = e.name;
            auto mit = mod_exports_.find(alias + "::" + sym);
            if (mit == mod_exports_.end()) {
                diags_.error("E0203", e.span,
                             "module '" + alias + "' has no member '" + sym + "'");
                for (auto& a : e.args) check_expr(*a.value, "");
                return "";
            }
            if (!mit->second.is_pub) {
                diags_.error("E0602", e.span,
                             "'" + sym + "' is private in module '" +
                             mit->second.module_path + "' (add 'pub' to export)");
            }
            e.kind = Expr::Kind::Call;
            e.name = mit->second.prefixed_name;
            e.lhs.reset();
            return check_expr(e, "");
        }
        if (e.lhs && e.lhs->kind == Expr::Kind::Var && !lookup(e.lhs->name) &&
            c_aliases_.count(e.lhs->name)) {
            std::string alias = e.lhs->name;
            std::string fname = e.name;
            if (unsafe_depth_ == 0) {
                diags_.error("E0502", e.span,
                             "calling imported C function '" + alias + "." + fname +
                             "' requires 'unsafe { ... }' (rule S12)");
            }
            e.kind = Expr::Kind::CCall;
            e.variant = fname;
            e.name = alias;
            auto cit = c_fns_.find(alias + "::" + fname);
            if (cit == c_fns_.end()) {
                for (auto& a : e.args) check_expr(*a.value, "");
                return "";
            }
            const FnSig& sig = cit->second;
            if (e.args.size() != sig.param_types.size()) {
                diags_.error("E0203", e.span,
                             "wrong argument count for C function '" + alias + "." + fname + "'");
                for (auto& a : e.args) check_expr(*a.value, "");
                return sig.return_type;
            }
            for (size_t i = 0; i < e.args.size(); ++i) {
                const CallArg& arg = e.args[i];
                if (arg.mode != PassMode::Borrow) {
                    diags_.error("E0302", arg.span,
                                 std::string("C function argument expects 'borrow', got '") +
                                 mode_name(arg.mode) + "'");
                }
                std::string at = check_expr(*arg.value, sig.param_types[i]);
                check_assignable(*arg.value, at, sig.param_types[i], arg.value->span,
                                 "C argument type mismatch");
            }
            e.resolved_type = sig.return_type;
            return sig.return_type;
        }
        std::string recv_type = check_expr(*e.lhs, "");
        if (recv_type.empty()) return "";
        if (recv_type == "string" || recv_type == "str") {
            e.resolved_type = "string";
            e.int_val = static_cast<int64_t>(PassMode::Borrow);
            if (e.name == "len" || e.name == "is_empty" || e.name == "clone") {
                if (!e.args.empty()) {
                    diags_.error("E0203", e.span, "string." + e.name + "() takes no arguments");
                    for (auto& a : e.args) check_expr(*a.value, "");
                }
                if (e.name == "len") return "usize";
                return e.name == "is_empty" ? "bool" : "string";
            }
            if (e.name == "equals" || e.name == "starts_with" || e.name == "contains" ||
                e.name == "concat") {
                std::string ret = (e.name == "concat") ? "string" : "bool";
                if (e.args.size() != 1) {
                    diags_.error("E0203", e.span, "string." + e.name + "() takes exactly 1 argument");
                    for (auto& a : e.args) check_expr(*a.value, "");
                    return ret;
                }
                if (e.args[0].mode != PassMode::Borrow) {
                    diags_.error("E0302", e.args[0].span,
                                 "expected 'borrow' at call site, got '" +
                                 std::string(mode_name(e.args[0].mode)) + "'");
                }
                std::string at = check_expr(*e.args[0].value, "string");
                if (!at.empty() && canon_type(at) != "string") {
                    diags_.error("E0201", e.args[0].value->span,
                                 "string." + e.name + "() expects 'string', got '" + at + "'");
                }
                return ret;
            }
            diags_.error("E0203", e.span, "type 'string' has no method '" + e.name + "'");
            return "";
        }
        if (recv_type == "Arena") {
            if (e.name == "reset" || e.name == "free") {
                check_mut_receiver(e, PassMode::Mut);
                if (!e.args.empty()) {
                    diags_.error("E0203", e.span, "Arena." + e.name + "() takes no arguments");
                    for (auto& a : e.args) check_expr(*a.value, "");
                }
                if (e.lhs && e.lhs->kind == Expr::Kind::Var) {
                    if (VarInfo* av = lookup(e.lhs->name)) {
                        av->arena_gen++;
                    }
                }
                e.resolved_type = "Arena";
                e.int_val = static_cast<int64_t>(PassMode::Mut);
                return "void";
            }
            diags_.error("E0203", e.span, "type 'Arena' has no method '" + e.name + "'");
            return "";
        }
        if (is_task_type(recv_type)) {
            if (e.name == "wait") {
                if (!e.args.empty()) {
                    diags_.error("E0203", e.span, recv_type + ".wait() takes no arguments");
                    for (auto& a : e.args) check_expr(*a.value, "");
                }
                if (e.lhs && e.lhs->kind == Expr::Kind::Var) {
                    if (VarInfo* v = lookup(e.lhs->name)) v->state = InitState::Moved;
                }
                e.resolved_type = recv_type;
                e.int_val = static_cast<int64_t>(PassMode::Take);
                return task_inner(recv_type);
            }
            diags_.error("E0203", e.span, "type '" + recv_type + "' has no method '" + e.name + "'");
            return "";
        }
        if (is_map_type(recv_type)) {
            std::string k, v;
            map_kv(recv_type, k, v);
            PassMode self_mode = (e.name == "get" || e.name == "contains" || e.name == "len")
                                     ? PassMode::Borrow
                                     : PassMode::Mut;
            if (e.name != "insert" && e.name != "get" && e.name != "contains" &&
                e.name != "remove" && e.name != "len" && e.name != "clear" && e.name != "free") {
                diags_.error("E0203", e.span,
                             "type '" + recv_type + "' has no method '" + e.name + "'");
                return "";
            }
            check_mut_receiver(e, self_mode);
            e.resolved_type = recv_type;
            e.int_val = static_cast<int64_t>(self_mode);
            if (e.name == "insert") {
                if (e.args.size() != 2) {
                    diags_.error("E0203", e.span, recv_type + ".insert() takes exactly 2 arguments");
                    for (auto& a : e.args) check_expr(*a.value, "");
                } else {
                    const CallArg& ka = e.args[0];
                    if (ka.mode != PassMode::Borrow) {
                        diags_.error("E0302", ka.span,
                                     std::string("expected 'borrow' at call site, got '") +
                                     mode_name(ka.mode) + "'");
                    }
                    std::string kt = check_expr(*ka.value, k);
                    check_assignable(*ka.value, kt, k, ka.value->span, "map key type mismatch");
                    check_list_item_arg(e, 1, v);
                }
                return "void";
            }
            if (e.name == "get" || e.name == "contains" || e.name == "remove") {
                if (e.args.size() != 1) {
                    diags_.error("E0203", e.span, recv_type + "." + e.name + "() takes exactly 1 argument");
                    for (auto& a : e.args) check_expr(*a.value, "");
                } else {
                    const CallArg& ka = e.args[0];
                    if (ka.mode != PassMode::Borrow) {
                        diags_.error("E0302", ka.span,
                                     std::string("expected 'borrow' at call site, got '") +
                                     mode_name(ka.mode) + "'");
                    }
                    std::string kt = check_expr(*ka.value, k);
                    check_assignable(*ka.value, kt, k, ka.value->span, "map key type mismatch");
                }
                return e.name == "get" ? (v + "?") : "bool";
            }
            if (!e.args.empty()) {
                diags_.error("E0203", e.span, recv_type + "." + e.name + "() takes no arguments");
                for (auto& a : e.args) check_expr(*a.value, "");
            }
            return e.name == "len" ? "usize" : "void";
        }
        if (is_pool_type(recv_type)) {
            std::string elem = pool_inner(recv_type);
            std::string htype = "Handle<" + elem + ">";
            PassMode self_mode = (e.name == "get" || e.name == "len") ? PassMode::Borrow : PassMode::Mut;
            if (e.name != "insert" && e.name != "get" && e.name != "remove" &&
                e.name != "len" && e.name != "free") {
                diags_.error("E0203", e.span,
                             "type '" + recv_type + "' has no method '" + e.name + "'");
                return "";
            }
            check_mut_receiver(e, self_mode);
            e.resolved_type = recv_type;
            e.int_val = static_cast<int64_t>(self_mode);
            if (e.name == "insert") {
                if (e.args.size() != 1) {
                    diags_.error("E0203", e.span, recv_type + ".insert() takes exactly 1 argument");
                    for (auto& a : e.args) check_expr(*a.value, "");
                } else {
                    check_list_item_arg(e, 0, elem);
                }
                return htype;
            }
            if (e.name == "get" || e.name == "remove") {
                if (e.args.size() != 1) {
                    diags_.error("E0203", e.span, recv_type + "." + e.name + "() takes exactly 1 argument");
                    for (auto& a : e.args) check_expr(*a.value, "");
                } else {
                    const CallArg& arg = e.args[0];
                    if (arg.mode != PassMode::Borrow) {
                        diags_.error("E0302", arg.span,
                                     std::string("expected 'borrow' at call site, got '") +
                                     mode_name(arg.mode) + "'");
                    }
                    std::string at = check_expr(*arg.value, htype);
                    check_assignable(*arg.value, at, htype, arg.value->span, "argument type mismatch");
                }
                return e.name == "get" ? (elem + "?") : "bool";
            }
            if (!e.args.empty()) {
                diags_.error("E0203", e.span, recv_type + "." + e.name + "() takes no arguments");
                for (auto& a : e.args) check_expr(*a.value, "");
            }
            return e.name == "len" ? "usize" : "void";
        }
        if (is_channel_type(recv_type)) {
            std::string elem = channel_inner(recv_type);
            check_mut_receiver(e, PassMode::Mut);
            e.resolved_type = recv_type;
            e.int_val = static_cast<int64_t>(PassMode::Mut);
            if (e.name == "send") {
                if (e.args.size() != 1) {
                    diags_.error("E0203", e.span, recv_type + ".send() takes exactly 1 argument");
                    for (auto& a : e.args) check_expr(*a.value, "");
                } else {
                    check_list_item_arg(e, 0, elem);
                }
                return "bool";
            }
            if (e.name == "recv" || e.name == "try_recv") {
                if (!e.args.empty()) {
                    diags_.error("E0203", e.span, recv_type + "." + e.name + "() takes no arguments");
                    for (auto& a : e.args) check_expr(*a.value, "");
                }
                return elem + "?";
            }
            if (e.name == "close" || e.name == "free") {
                if (!e.args.empty()) {
                    diags_.error("E0203", e.span, recv_type + "." + e.name + "() takes no arguments");
                    for (auto& a : e.args) check_expr(*a.value, "");
                }
                return "void";
            }
            diags_.error("E0203", e.span,
                         "type '" + recv_type + "' has no method '" + e.name + "'");
            return "";
        }
        if (is_list_type(recv_type)) return check_list_method(e, recv_type);
        std::string key = recv_type + "::" + e.name;
        auto it = methods_.find(key);
        if (it == methods_.end()) {
            diags_.error("E0203", e.span,
                         "type '" + recv_type + "' has no method '" + e.name + "'");
            return "";
        }
        const FnSig& sig = it->second;
        if (!sig.is_instance) {
            diags_.error("E0203", e.span,
                         "'" + e.name + "' is an associated function; call it as '" +
                         recv_type + "." + e.name + "(...)'");
            return sig.return_type;
        }
        PassMode self_mode = sig.param_modes[0];
        if (e.args.size() + 1 != sig.param_types.size()) {
            diags_.error("E0203", e.span, "wrong argument count for method '" + e.name + "'");
            return sig.return_type;
        }

        std::unordered_set<std::string> exclusive_roots;
        std::unordered_set<std::string> read_roots;
        std::vector<std::string> to_move;

        std::string recv_root = root_place(*e.lhs);
        if (!recv_root.empty()) {
            if (self_mode == PassMode::Mut) {
                if (VarInfo* v = lookup(recv_root); v && v->is_const) {
                    diags_.error("E0308", e.span,
                                 "cannot call mut method '" + e.name + "' on const variable '" + recv_root + "'");
                }
                if (is_for_borrowed(recv_root)) {
                    diags_.error("E0303", e.span, "overlapping borrow of '" + recv_root + "'");
                }
                exclusive_roots.insert(recv_root);
            } else if (self_mode == PassMode::Take) {
                if (is_for_borrowed(recv_root)) {
                    diags_.error("E0303", e.span, "overlapping borrow of '" + recv_root + "'");
                }
                exclusive_roots.insert(recv_root);
                if (!is_copy_type(recv_type)) to_move.push_back(recv_root);
            } else {
                if (is_for_mut_borrowed(recv_root)) {
                    diags_.error("E0303", e.span, "overlapping borrow of '" + recv_root + "'");
                }
                read_roots.insert(recv_root);
            }
        } else if (self_mode == PassMode::Mut) {
            diags_.error("E0302", e.span,
                         "mut method '" + e.name + "' requires a mutable receiver place");
        }

        for (size_t i = 0; i < e.args.size(); ++i) {
            const CallArg& arg = e.args[i];
            PassMode want = sig.param_modes[i + 1];
            if (arg.mode != want) {
                diags_.error("E0302", arg.span,
                             std::string("expected '") + mode_name(want) +
                             "' at call site, got '" + mode_name(arg.mode) + "'");
            }
            std::string at = check_expr(*arg.value, sig.param_types[i + 1]);
            check_assignable(*arg.value, at, sig.param_types[i + 1], arg.value->span,
                             "argument type mismatch");

            std::string root = root_place(*arg.value);
            if (!root.empty()) {
                if (arg.mode == PassMode::Mut) {
                    if (VarInfo* v = lookup(root); v && v->is_const) {
                        diags_.error("E0308", arg.span,
                                     "cannot borrow const variable '" + root + "' as mut");
                    }
                }
                if (arg.mode == PassMode::Mut || arg.mode == PassMode::Take) {
                    if (exclusive_roots.count(root) || read_roots.count(root) ||
                        is_for_borrowed(root)) {
                        diags_.error("E0303", arg.span, "overlapping borrow of '" + root + "'");
                    }
                    exclusive_roots.insert(root);
                } else {
                    if (exclusive_roots.count(root) || is_for_mut_borrowed(root)) {
                        diags_.error("E0303", arg.span, "overlapping borrow of '" + root + "'");
                    }
                    read_roots.insert(root);
                }
                if (want == PassMode::Take && !is_copy_type(sig.param_types[i + 1])) {
                    to_move.push_back(root);
                }
            }
        }

        for (const auto& name : to_move) {
            if (VarInfo* v = lookup(name)) v->state = InitState::Moved;
        }
        e.resolved_type = recv_type;
        e.int_val = static_cast<int64_t>(self_mode);
        return sig.return_type;
    }

    struct ActiveForBorrow {
        int read_count = 0;
        int mut_count = 0;
    };

    bool is_for_borrowed(const std::string& name) const {
        auto it = active_for_borrows_.find(name);
        return it != active_for_borrows_.end() && (it->second.read_count > 0 || it->second.mut_count > 0);
    }

    bool is_for_mut_borrowed(const std::string& name) const {
        auto it = active_for_borrows_.find(name);
        return it != active_for_borrows_.end() && it->second.mut_count > 0;
    }

    DiagList& diags_;
    std::unordered_map<std::string, const InterfaceDecl*> interfaces_;
    std::unordered_map<std::string, std::unordered_set<std::string>> impl_ifaces_;
    std::unordered_map<std::string, const StructDecl*> structs_;
    std::unordered_map<std::string, const StructDecl*> generic_structs_;
    std::unordered_map<std::string, const EnumDecl*> enums_;
    std::unordered_map<std::string, FnSig> fns_;
    std::unordered_map<std::string, const FnDecl*> generic_fns_;
    std::unordered_map<std::string, FnSig> methods_;
    std::deque<StructDecl> mono_structs_;
    std::deque<FnDecl> mono_fns_;
    std::unordered_set<std::string> c_aliases_;
    std::unordered_map<std::string, FnSig> c_fns_;
    std::unordered_map<std::string, std::string> c_consts_;
    std::unordered_set<std::string> mod_aliases_;
    std::unordered_map<std::string, ModuleExport> mod_exports_;
    std::vector<Scope> scopes_;
    std::unordered_map<std::string, ActiveForBorrow> active_for_borrows_;
    std::string current_ret_;
    int unsafe_depth_ = 0;
};

} // namespace

void check_program(Program& prog, DiagList& diags) {
    Checker checker(prog, diags);
    checker.check(prog);
}

} // namespace ysc
