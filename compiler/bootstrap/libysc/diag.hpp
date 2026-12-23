#pragma once

#include <string>
#include <vector>

namespace ysc {

struct SourceSpan {
    std::string file;
    int line = 1;
    int col = 1;
};

struct Diagnostic {
    std::string code;
    std::string message;
    SourceSpan span;
};

class DiagList {
public:
    void error(const std::string& code, const SourceSpan& span, const std::string& message);
    bool empty() const { return items_.empty(); }
    const std::vector<Diagnostic>& items() const { return items_; }
    void print_text() const;
    void print_json() const;

private:
    std::vector<Diagnostic> items_;
};

} // namespace ysc
