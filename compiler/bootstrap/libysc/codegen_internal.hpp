#pragma once

#include "ast.hpp"

#include <cstdint>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ysc {

// Type-name string helpers shared by the codegen translation units.
bool is_res(const std::string& t);
std::string res_ok(const std::string& t);
std::string res_err(const std::string& t);
bool is_ptr_type(const std::string& t);
std::string ptr_inner(const std::string& t);
bool is_list_type(const std::string& t);
std::string list_elem(const std::string& t);
bool is_task_type(const std::string& t);
std::string task_inner(const std::string& t);
bool is_channel_type(const std::string& t);
std::string channel_inner(const std::string& t);
bool is_pool_type(const std::string& t);
std::string pool_inner(const std::string& t);
bool is_handle_type(const std::string& t);
std::string handle_inner(const std::string& t);
bool is_map_type(const std::string& t);
bool map_kv(const std::string& t, std::string& k, std::string& v);
std::string type_slug(const std::string& t);
std::string map_type(const std::string& t);

struct DropVar {
    std::string name;
    std::string type;
};

// Tracks `mut` parameters, droppable locals for scope-exit cleanup,
// and hoisted pre-statements (for `try`, `else |e|`, and `take` moves).
struct EmitCtx {
    const Program* prog = nullptr;
    std::unordered_map<std::string, std::vector<std::string>> iface_impls;
    std::unordered_set<std::string> mut_params;
    const std::unordered_map<std::string, const EnumDecl*>* enums = nullptr;
    int tmp_counter = 0;
    std::string current_ret;
    std::ostringstream* pre = nullptr;
    int depth = 1;
    std::vector<std::vector<DropVar>> drop_scopes;
    std::vector<size_t> loop_scope_depths;
    std::ostringstream* task_defs = nullptr;
    const std::unordered_map<std::string, const FnDecl*>* fn_decls = nullptr;

    bool has_drop_vars() const {
        for (const auto& sc : drop_scopes) {
            if (!sc.empty()) return true;
        }
        return false;
    }

    std::string find_drop_type(const std::string& name) const {
        for (size_t i = drop_scopes.size(); i-- > 0;) {
            const auto& sc = drop_scopes[i];
            for (size_t j = sc.size(); j-- > 0;) {
                if (sc[j].name == name) return sc[j].type;
            }
        }
        return "";
    }
};

// Interface codegen (codegen_iface.cpp).
const std::vector<std::string>& iface_impls_of(EmitCtx& ctx, const std::string& iface);
void emit_iface_typedefs(std::ostringstream& out, const Program& prog);
void emit_iface_dispatch(std::ostringstream& out, const Program& prog);

} // namespace ysc
