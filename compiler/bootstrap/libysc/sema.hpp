#pragma once

#include "ast.hpp"
#include "diag.hpp"

namespace ysc {

// Runs name resolution, basic type checks, const checks, and definite-init (S1).
void check_program(const Program& prog, DiagList& diags);

} // namespace ysc
