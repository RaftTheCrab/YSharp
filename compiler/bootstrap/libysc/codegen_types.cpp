#include "codegen_internal.hpp"

namespace ysc {

bool is_res(const std::string& t) {
    return t.find('!') != std::string::npos;
}

std::string res_ok(const std::string& t) {
    return t.substr(0, t.find('!'));
}

std::string res_err(const std::string& t) {
    return t.substr(t.find('!') + 1);
}

bool is_ptr_type(const std::string& t) {
    return t.size() > 5 && t.compare(0, 4, "ptr<") == 0 && t.back() == '>';
}

std::string ptr_inner(const std::string& t) {
    return t.substr(4, t.size() - 5);
}

bool is_list_type(const std::string& t) {
    return t.size() > 6 && t.compare(0, 5, "List<") == 0 && t.back() == '>';
}

std::string list_elem(const std::string& t) {
    return t.substr(5, t.size() - 6);
}

bool is_task_type(const std::string& t) {
    return t.size() > 6 && t.compare(0, 5, "Task<") == 0 && t.back() == '>';
}

std::string task_inner(const std::string& t) {
    return t.substr(5, t.size() - 6);
}

bool is_channel_type(const std::string& t) {
    return t.size() > 9 && t.compare(0, 8, "Channel<") == 0 && t.back() == '>';
}

std::string channel_inner(const std::string& t) {
    return t.substr(8, t.size() - 9);
}

bool is_pool_type(const std::string& t) {
    return t.size() > 6 && t.compare(0, 5, "Pool<") == 0 && t.back() == '>';
}

std::string pool_inner(const std::string& t) {
    return t.substr(5, t.size() - 6);
}

bool is_handle_type(const std::string& t) {
    return t.size() > 8 && t.compare(0, 7, "Handle<") == 0 && t.back() == '>';
}

std::string handle_inner(const std::string& t) {
    return t.substr(7, t.size() - 8);
}

bool is_map_type(const std::string& t) {
    return t.size() > 6 && t.compare(0, 4, "Map<") == 0 && t.back() == '>';
}

bool map_kv(const std::string& t, std::string& k, std::string& v) {
    if (!is_map_type(t)) return false;
    std::string inner = t.substr(4, t.size() - 5);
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

std::string type_slug(const std::string& t) {
    if (is_res(t)) return "res_" + type_slug(res_ok(t)) + "_" + type_slug(res_err(t));
    if (!t.empty() && t.back() == '?') return "opt_" + type_slug(t.substr(0, t.size() - 1));
    if (is_ptr_type(t)) return "ptr_" + type_slug(ptr_inner(t));
    if (is_list_type(t)) return "List_" + type_slug(list_elem(t));
    if (is_task_type(t)) return "Task_" + type_slug(task_inner(t));
    if (is_channel_type(t)) return "Channel_" + type_slug(channel_inner(t));
    if (is_pool_type(t)) return "Pool_" + type_slug(pool_inner(t));
    if (is_handle_type(t)) return "Handle_" + type_slug(handle_inner(t));
    if (is_map_type(t)) {
        std::string k, v;
        if (map_kv(t, k, v)) return "Map_" + type_slug(k) + "_" + type_slug(v);
    }
    return t;
}

std::string map_type(const std::string& t) {
    if (is_res(t)) return "ys_" + type_slug(t);
    if (!t.empty() && t.back() == '?') return "ys_opt_" + type_slug(t.substr(0, t.size() - 1));
    if (is_ptr_type(t)) return map_type(ptr_inner(t)) + "*";
    if (is_list_type(t)) return "ys_list_t";
    if (is_task_type(t)) return "ys_task_t";
    if (is_channel_type(t)) return "ys_channel_t";
    if (is_pool_type(t)) return "ys_pool_t";
    if (is_handle_type(t)) return "ys_handle_t";
    if (is_map_type(t)) return "ys_map_t";
    if (t == "Arena") return "ys_arena_t";
    if (t == "int" || t == "int32") return "int32_t";
    if (t == "int8") return "int8_t";
    if (t == "int16") return "int16_t";
    if (t == "int64") return "int64_t";
    if (t == "uint8") return "uint8_t";
    if (t == "uint16") return "uint16_t";
    if (t == "uint32") return "uint32_t";
    if (t == "uint64") return "uint64_t";
    if (t == "usize") return "size_t";
    if (t == "float" || t == "float32") return "float";
    if (t == "float64") return "double";
    if (t == "string" || t == "str") return "ys_string";
    if (t == "bool") return "bool";
    if (t == "void") return "void";
    return "ys_" + t;
}

} // namespace ysc
