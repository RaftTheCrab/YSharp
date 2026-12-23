#pragma once

#include "ast.hpp"

#include <string>

namespace ysc {

std::string emit_c17(const Program& prog);

} // namespace ysc
