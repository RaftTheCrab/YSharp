#include "c_interop.hpp"

#include <cctype>
#include <cstdio>

namespace ysc {

static std::string map_c_type(const std::string& raw) {
    std::string s;
    for (size_t i = 0; i < raw.size(); ++i) {
        if (std::isspace(static_cast<unsigned char>(raw[i]))) {
            if (!s.empty() && s.back() != ' ') s += ' ';
        } else {
            s += raw[i];
        }
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    if (s.compare(0, 6, "const ") == 0) s = s.substr(6);
    if (s.compare(0, 7, "static ") == 0) s = s.substr(7);
    if (s.compare(0, 7, "inline ") == 0) s = s.substr(7);
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    if (!s.empty() && s.back() == '*') {
        std::string inner = s.substr(0, s.size() - 1);
        while (!inner.empty() && inner.back() == ' ') inner.pop_back();
        if (inner == "char") return "ptr<int8>";
        return "ptr<" + map_c_type(inner) + ">";
    }
    if (s == "int" || s == "int32_t" || s == "signed int" || s == "signed") return "int";
    if (s == "int8_t" || s == "signed char" || s == "char") return "int8";
    if (s == "int16_t" || s == "short") return "int16";
    if (s == "int64_t" || s == "long long" || s == "long long int") return "int64";
    if (s == "uint8_t" || s == "unsigned char") return "uint8";
    if (s == "uint16_t" || s == "unsigned short") return "uint16";
    if (s == "uint32_t" || s == "unsigned int" || s == "unsigned") return "uint32";
    if (s == "uint64_t" || s == "unsigned long long") return "uint64";
    if (s == "size_t") return "usize";
    if (s == "float") return "float";
    if (s == "double") return "float64";
    if (s == "bool" || s == "_Bool") return "bool";
    if (s == "void") return "void";
    return s;
}

static std::string strip_c_comments_and_pp(const std::string& src) {
    std::string out;
    out.reserve(src.size());
    size_t i = 0;
    bool at_line_start = true;
    while (i < src.size()) {
        if (at_line_start && (src[i] == ' ' || src[i] == '\t')) { ++i; continue; }
        if (at_line_start && src[i] == '#') {
            while (i < src.size() && src[i] != '\n') ++i;
            continue;
        }
        if (src[i] == '/' && i + 1 < src.size() && src[i + 1] == '/') {
            while (i < src.size() && src[i] != '\n') ++i;
            continue;
        }
        if (src[i] == '/' && i + 1 < src.size() && src[i + 1] == '*') {
            i += 2;
            while (i + 1 < src.size() && !(src[i] == '*' && src[i + 1] == '/')) ++i;
            i = (i + 1 < src.size()) ? i + 2 : src.size();
            continue;
        }
        out += src[i];
        at_line_start = (src[i] == '\n');
        ++i;
    }
    return out;
}

void parse_c_defines(const std::string& src, const std::string& alias,
                     std::unordered_map<std::string, std::string>& c_consts) {
    size_t pos = 0;
    while (pos < src.size()) {
        size_t nl = src.find('\n', pos);
        std::string line = (nl == std::string::npos) ? src.substr(pos) : src.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? src.size() : nl + 1;
        size_t i = 0;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        if (i >= line.size() || line[i] != '#') continue;
        ++i;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        if (line.compare(i, 6, "define") != 0) continue;
        i += 6;
        if (i >= line.size() || !(line[i] == ' ' || line[i] == '\t')) continue;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        size_t ns = i;
        while (i < line.size() && (std::isalnum(static_cast<unsigned char>(line[i])) || line[i] == '_')) ++i;
        if (i == ns) continue;
        if (i < line.size() && line[i] == '(') continue;
        std::string name = line.substr(ns, i - ns);
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        size_t vs = i;
        while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i])) &&
               !(line[i] == '/' && i + 1 < line.size() && (line[i + 1] == '/' || line[i + 1] == '*'))) {
            ++i;
        }
        std::string val = line.substr(vs, i - vs);
        if (val.empty()) continue;
        bool is_num = true;
        bool is_float = false;
        size_t j = (val[0] == '-' || val[0] == '+') ? 1 : 0;
        if (j >= val.size()) continue;
        for (; j < val.size(); ++j) {
            if (val[j] == '.' && !is_float) is_float = true;
            else if (!std::isdigit(static_cast<unsigned char>(val[j]))) { is_num = false; break; }
        }
        if (is_num) {
            c_consts[alias + "::" + name] = is_float ? "float" : "int";
        }
    }
}

bool needs_c_preprocess(const std::string& src) {
    return src.find("#include") != std::string::npos ||
           src.find("#if") != std::string::npos;
}

std::string preprocess_c_header(const std::string& path) {
#ifdef _WIN32
    std::string cmd = "cmd /c \"(if exist C:\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat call C:\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat >nul) && cl /nologo /EP \"" + path + "\" 2>nul\"";
    FILE* pipe = _popen(cmd.c_str(), "r");
#else
    std::string cmd = "clang -E -P \"" + path + "\" 2>/dev/null";
    FILE* pipe = popen(cmd.c_str(), "r");
#endif
    if (!pipe) return "";
    std::string out;
    char buf[4096];
    while (size_t n = std::fread(buf, 1, sizeof(buf), pipe)) {
        out.append(buf, n);
    }
#ifdef _WIN32
    int rc = _pclose(pipe);
#else
    int rc = pclose(pipe);
#endif
    return rc == 0 ? out : "";
}

void parse_c_header_protos(const std::string& src, const std::string& alias,
                           std::unordered_map<std::string, FnSig>& out,
                           std::unordered_map<std::string, std::string>& c_consts) {
    parse_c_defines(src, alias, c_consts);
    std::string cleaned = strip_c_comments_and_pp(src);
    std::unordered_map<std::string, std::string> typedefs;
    auto resolve_c_ty = [&](const std::string& raw) -> std::string {
        std::string m = map_c_type(raw);
        auto it = typedefs.find(m);
        return it != typedefs.end() ? it->second : m;
    };

    size_t i = 0;
    while (i < cleaned.size()) {
        while (i < cleaned.size() && std::isspace(static_cast<unsigned char>(cleaned[i]))) ++i;
        if (i >= cleaned.size()) break;
        size_t stmt_start = i;
        while (i < cleaned.size() && cleaned[i] != ';' && cleaned[i] != '{') ++i;
        if (i >= cleaned.size()) break;
        char delim = cleaned[i];
        std::string header = cleaned.substr(stmt_start, i - stmt_start);
        ++i;
        if (delim == '{') {
            int depth = 1;
            while (i < cleaned.size() && depth > 0) {
                if (cleaned[i] == '{') ++depth;
                else if (cleaned[i] == '}') --depth;
                ++i;
            }
        }
        if (delim == ';' && header.compare(0, 8, "typedef ") == 0) {
            std::string rest = header.substr(8);
            while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.back()))) rest.pop_back();
            size_t ne = rest.size();
            size_t ns = ne;
            while (ns > 0 && (std::isalnum(static_cast<unsigned char>(rest[ns - 1])) || rest[ns - 1] == '_')) {
                --ns;
            }
            if (ns > 0 && ns < ne) {
                std::string new_name = rest.substr(ns, ne - ns);
                std::string old_raw = rest.substr(0, ns);
                typedefs[new_name] = resolve_c_ty(old_raw);
            }
            continue;
        }
        if (header.find('}') != std::string::npos) continue;
        size_t lp = header.find('(');
        size_t rp = header.rfind(')');
        if (lp == std::string::npos || rp == std::string::npos || rp < lp) continue;
        std::string prefix = header.substr(0, lp);
        while (!prefix.empty() && std::isspace(static_cast<unsigned char>(prefix.back()))) {
            prefix.pop_back();
        }
        size_t name_end = prefix.size();
        size_t name_start = name_end;
        while (name_start > 0 && (std::isalnum(static_cast<unsigned char>(prefix[name_start - 1])) ||
                                  prefix[name_start - 1] == '_')) {
            --name_start;
        }
        if (name_start == name_end || name_start == 0) continue;
        std::string fname = prefix.substr(name_start, name_end - name_start);
        std::string ret_raw = prefix.substr(0, name_start);
        if (ret_raw.find("typedef") != std::string::npos) continue;
        FnSig sig;
        sig.return_type = resolve_c_ty(ret_raw);
        if (sig.return_type.empty()) continue;

        std::string params = header.substr(lp + 1, rp - lp - 1);
        size_t ps = 0;
        while (ps < params.size()) {
            size_t comma = params.find(',', ps);
            std::string p = (comma == std::string::npos) ? params.substr(ps)
                                                         : params.substr(ps, comma - ps);
            ps = (comma == std::string::npos) ? params.size() : comma + 1;
            while (!p.empty() && std::isspace(static_cast<unsigned char>(p.front()))) p.erase(p.begin());
            while (!p.empty() && std::isspace(static_cast<unsigned char>(p.back()))) p.pop_back();
            if (p.empty() || p == "void") continue;
            size_t pe = p.size();
            size_t pn = pe;
            while (pn > 0 && (std::isalnum(static_cast<unsigned char>(p[pn - 1])) || p[pn - 1] == '_')) {
                --pn;
            }
            if (pn > 0 && (std::isspace(static_cast<unsigned char>(p[pn - 1])) || p[pn - 1] == '*')) {
                p = p.substr(0, pn);
            }
            sig.param_modes.push_back(PassMode::Borrow);
            sig.param_types.push_back(resolve_c_ty(p));
        }
        out[alias + "::" + fname] = std::move(sig);
    }
}

} // namespace ysc
