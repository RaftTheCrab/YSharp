#include "diag.hpp"

#include <iostream>

namespace ysc {

static std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:   out += c; break;
        }
    }
    return out;
}

void DiagList::error(const std::string& code, const SourceSpan& span, const std::string& message) {
    items_.push_back({code, message, span});
}

void DiagList::print_text() const {
    for (const auto& d : items_) {
        std::cerr << d.span.file << ":" << d.span.line << ":" << d.span.col
                  << ": error " << d.code << ": " << d.message << "\n";
    }
}

void DiagList::print_json() const {
    std::cout << "{\"schema_version\":1,\"status\":\""
              << (items_.empty() ? "ok" : "error")
              << "\",\"diagnostics\":[";
    for (size_t i = 0; i < items_.size(); ++i) {
        const auto& d = items_[i];
        if (i > 0) std::cout << ",";
        std::cout << "{\"code\":\"" << json_escape(d.code)
                  << "\",\"severity\":\"error\""
                  << ",\"file\":\"" << json_escape(d.span.file)
                  << "\",\"line\":" << d.span.line
                  << ",\"column\":" << d.span.col
                  << ",\"message\":\"" << json_escape(d.message) << "\"}";
    }
    std::cout << "]}\n";
}

} // namespace ysc
