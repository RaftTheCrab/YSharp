#pragma once

#include "ast.hpp"

#include <string>
#include <unordered_map>
#include <vector>

namespace ysc {

struct FnSig {
    std::string return_type;
    std::vector<PassMode> param_modes;
    std::vector<std::string> param_types;
    bool is_instance = false;
};

void parse_c_defines(const std::string& src, const std::string& alias,
                     std::unordered_map<std::string, std::string>& c_consts);

bool needs_c_preprocess(const std::string& src);

std::string preprocess_c_header(const std::string& path);

void parse_c_header_protos(const std::string& src, const std::string& alias,
                           std::unordered_map<std::string, FnSig>& out,
                           std::unordered_map<std::string, std::string>& c_consts);

} // namespace ysc
