#pragma once

#include "ast.hpp"

#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ysc {

bool split_generic(const std::string& t, std::string& base,
                   std::vector<std::string>& args);

std::string mangle_type_slug(const std::string& t);

std::string mangle_generic(const std::string& base, const std::vector<std::string>& args);

std::string subst_type(const std::string& t,
                       const std::unordered_map<std::string, std::string>& map);

bool unify_type(const std::string& pat, const std::string& actual,
                const std::unordered_set<std::string>& tparams,
                std::unordered_map<std::string, std::string>& inferred);

std::unique_ptr<Expr> clone_expr(const Expr& e,
                                 const std::unordered_map<std::string, std::string>& map);

std::unique_ptr<Stmt> clone_stmt(const Stmt& s,
                                 const std::unordered_map<std::string, std::string>& map);

} // namespace ysc
