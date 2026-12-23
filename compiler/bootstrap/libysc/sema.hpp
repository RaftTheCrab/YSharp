#pragma once

#include "ast.hpp"
#include "diag.hpp"

namespace ysc {

// Runs name resolution, type checks, struct literal typing, const checks, and S1.
void check_program(Program& prog, DiagList& diags);

} // namespace ysc
