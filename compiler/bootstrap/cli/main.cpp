#include "codegen_c.hpp"
#include "diag.hpp"
#include "lexer.hpp"
#include "parser.hpp"
#include "sema.hpp"

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

static bool read_file(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

static bool write_file(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out << content;
    return true;
}

int main(int argc, char** argv) {
    std::string input;
    std::string output = "out.c";
    bool json = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            std::cout << "usage: ysc <input.ys> [-o <out.c>] [--json]\n"
                      << "options:\n"
                      << "  -o <out.c>   Write generated C17 output to <out.c> (default: out.c)\n"
                      << "  --json       Emit diagnostics as JSON\n"
                      << "  -h, --help   Show this help message\n";
            return 0;
        } else if (arg == "--json") {
            json = true;
        } else if (arg == "-o" && i + 1 < argc) {
            output = argv[++i];
        } else if (input.empty()) {
            input = arg;
        } else {
            std::cerr << "ysc: unexpected argument '" << arg << "'\n";
            return 1;
        }
    }

    if (input.empty()) {
        std::cerr << "usage: ysc <input.ys> [-o <out.c>] [--json]\n";
        return 1;
    }

    std::string src;
    if (!read_file(input, src)) {
        std::cerr << "ysc: cannot open '" << input << "'\n";
        return 1;
    }

    ysc::DiagList diags;
    ysc::Lexer lexer(input, src, diags);
    auto tokens = lexer.tokenize();

    ysc::Parser parser(tokens, diags);
    auto prog = parser.parse_program();

    if (diags.empty()) {
        ysc::check_program(prog, diags);
    }

    if (!diags.empty()) {
        if (json) diags.print_json();
        else diags.print_text();
        return 1;
    }

    std::string c_code = ysc::emit_c17(prog);
    if (!write_file(output, c_code)) {
        std::cerr << "ysc: cannot write '" << output << "'\n";
        return 1;
    }

    if (json) diags.print_json();
    return 0;
}
