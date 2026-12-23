#include "generics.hpp"

#include <cctype>

namespace ysc {

static bool g_is_opt(const std::string& type) {
    return !type.empty() && type.back() == '?';
}

static std::string g_opt_inner(const std::string& type) {
    return g_is_opt(type) ? type.substr(0, type.size() - 1) : type;
}

static bool g_is_result(const std::string& type) {
    return type.find('!') != std::string::npos;
}

static std::string g_result_ok(const std::string& type) {
    size_t pos = type.find('!');
    return pos == std::string::npos ? type : type.substr(0, pos);
}

static std::string g_result_err(const std::string& type) {
    size_t pos = type.find('!');
    return pos == std::string::npos ? "" : type.substr(pos + 1);
}

static std::string g_canon(const std::string& t) {
    if (g_is_result(t)) return g_canon(g_result_ok(t)) + "!" + g_canon(g_result_err(t));
    if (g_is_opt(t)) return g_canon(g_opt_inner(t)) + "?";
    std::string base;
    std::vector<std::string> args;
    if (split_generic(t, base, args)) {
        std::string out = base + "<";
        for (size_t i = 0; i < args.size(); ++i) {
            if (i > 0) out += ",";
            out += g_canon(args[i]);
        }
        return out + ">";
    }
    if (t == "int32") return "int";
    if (t == "float32") return "float";
    if (t == "str") return "string";
    return t;
}

bool split_generic(const std::string& t, std::string& base,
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

std::string mangle_type_slug(const std::string& t) {
    std::string out;
    for (char c : t) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '_') out += c;
        else if (c == '?') out += "_opt";
        else if (c == '!') out += "_res_";
        else out += '_';
    }
    return out;
}

std::string mangle_generic(const std::string& base, const std::vector<std::string>& args) {
    std::string out = base + "__";
    for (size_t i = 0; i < args.size(); ++i) {
        if (i > 0) out += "_";
        out += mangle_type_slug(args[i]);
    }
    return out;
}

std::string subst_type(const std::string& t,
                       const std::unordered_map<std::string, std::string>& map) {
    if (g_is_result(t)) return subst_type(g_result_ok(t), map) + "!" + subst_type(g_result_err(t), map);
    if (g_is_opt(t)) return subst_type(g_opt_inner(t), map) + "?";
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

bool unify_type(const std::string& pat, const std::string& actual,
                const std::unordered_set<std::string>& tparams,
                std::unordered_map<std::string, std::string>& inferred) {
    if (actual.empty()) return false;
    if (tparams.count(pat)) {
        auto it = inferred.find(pat);
        if (it != inferred.end()) return g_canon(it->second) == g_canon(actual);
        inferred[pat] = g_canon(actual);
        return true;
    }
    if (g_is_opt(pat) && g_is_opt(actual)) {
        return unify_type(g_opt_inner(pat), g_opt_inner(actual), tparams, inferred);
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
    return g_canon(pat) == g_canon(actual);
}

std::unique_ptr<Expr> clone_expr(const Expr& e,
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

std::unique_ptr<Stmt> clone_stmt(const Stmt& s,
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

} // namespace ysc
