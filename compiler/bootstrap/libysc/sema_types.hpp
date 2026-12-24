#pragma once

#include "ast.hpp"

#include <string>

namespace ysc::sema_detail {

inline bool is_opt(const std::string& type) {
    return !type.empty() && type.back() == '?';
}

inline std::string opt_inner(const std::string& type) {
    return is_opt(type) ? type.substr(0, type.size() - 1) : type;
}

inline bool is_result(const std::string& type) {
    return type.find('!') != std::string::npos;
}

inline std::string result_ok(const std::string& type) {
    size_t pos = type.find('!');
    return pos == std::string::npos ? type : type.substr(0, pos);
}

inline std::string result_err(const std::string& type) {
    size_t pos = type.find('!');
    return pos == std::string::npos ? "" : type.substr(pos + 1);
}

inline bool is_ptr_type(const std::string& type) {
    return type.size() > 5 && type.compare(0, 4, "ptr<") == 0 && type.back() == '>';
}

inline std::string ptr_inner(const std::string& type) {
    return is_ptr_type(type) ? type.substr(4, type.size() - 5) : type;
}

inline bool is_list_type(const std::string& type) {
    return type.size() > 6 && type.compare(0, 5, "List<") == 0 && type.back() == '>';
}

inline std::string list_elem(const std::string& type) {
    return is_list_type(type) ? type.substr(5, type.size() - 6) : type;
}

inline bool is_task_type(const std::string& type) {
    return type.size() > 6 && type.compare(0, 5, "Task<") == 0 && type.back() == '>';
}

inline std::string task_inner(const std::string& type) {
    return is_task_type(type) ? type.substr(5, type.size() - 6) : type;
}

inline bool is_channel_type(const std::string& type) {
    return type.size() > 9 && type.compare(0, 8, "Channel<") == 0 && type.back() == '>';
}

inline std::string channel_inner(const std::string& type) {
    return is_channel_type(type) ? type.substr(8, type.size() - 9) : type;
}

inline bool is_handle_type(const std::string& type) {
    return type.size() > 8 && type.compare(0, 7, "Handle<") == 0 && type.back() == '>';
}

inline std::string handle_inner(const std::string& type) {
    return is_handle_type(type) ? type.substr(7, type.size() - 8) : type;
}

inline bool is_pool_type(const std::string& type) {
    return type.size() > 6 && type.compare(0, 5, "Pool<") == 0 && type.back() == '>';
}

inline std::string pool_inner(const std::string& type) {
    return is_pool_type(type) ? type.substr(5, type.size() - 6) : type;
}

inline bool is_map_type(const std::string& type) {
    return type.size() > 6 && type.compare(0, 4, "Map<") == 0 && type.back() == '>';
}

inline bool map_kv(const std::string& type, std::string& k, std::string& v) {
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

inline bool is_signed_int(const std::string& t) {
    return t == "int" || t == "int8" || t == "int16" || t == "int32" || t == "int64";
}

inline bool is_unsigned_int(const std::string& t) {
    return t == "uint8" || t == "uint16" || t == "uint32" || t == "uint64" || t == "usize";
}

inline bool is_int_type(const std::string& t) {
    return is_signed_int(t) || is_unsigned_int(t);
}

inline bool is_float_type(const std::string& t) {
    return t == "float" || t == "float32" || t == "float64";
}

inline bool is_numeric_type(const std::string& t) {
    return is_int_type(t) || is_float_type(t);
}

inline std::string canon_type(const std::string& t) {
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

inline bool same_type(const std::string& a, const std::string& b) {
    return canon_type(a) == canon_type(b);
}

// Root variable name of a place expression (e.g. `p.x` -> `p`).
inline std::string root_place(const Expr& e) {
    if (e.kind == Expr::Kind::Var) return e.name;
    if (e.kind == Expr::Kind::FieldAccess && e.lhs) return root_place(*e.lhs);
    return "";
}

inline const char* mode_name(PassMode m) {
    switch (m) {
        case PassMode::Borrow: return "borrow";
        case PassMode::Mut:    return "mut";
        case PassMode::Take:   return "take";
    }
    return "borrow";
}

}  // namespace ysc::sema_detail
