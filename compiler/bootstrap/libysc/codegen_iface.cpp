#include "codegen_internal.hpp"

namespace ysc {

static std::string resolve_iface_name(const Program& prog, const std::string& name) {
    size_t dot = name.find('.');
    if (dot == std::string::npos) return name;
    for (const auto& ex : prog.mod_exports) {
        if (ex.alias == name.substr(0, dot) && ex.name == name.substr(dot + 1)) {
            return ex.prefixed_name;
        }
    }
    return name;
}

static std::vector<std::string> iface_impl_types(const Program& prog, const std::string& iface_name) {
    std::vector<std::string> result;
    std::unordered_set<std::string> seen;
    for (const auto& imp : prog.impls) {
        if (imp.interface_name.empty()) continue;
        if (resolve_iface_name(prog, imp.interface_name) != iface_name) continue;
        std::string ct = map_type(imp.target_type);
        if (!seen.insert(ct).second) continue;
        result.push_back(imp.target_type);
    }
    return result;
}

const std::vector<std::string>& iface_impls_of(EmitCtx& ctx, const std::string& iface) {
    auto it = ctx.iface_impls.find(iface);
    if (it != ctx.iface_impls.end()) return it->second;
    std::vector<std::string> impls;
    if (ctx.prog) impls = iface_impl_types(*ctx.prog, iface);
    return ctx.iface_impls.emplace(iface, std::move(impls)).first->second;
}

void emit_iface_typedefs(std::ostringstream& out, const Program& prog) {
    for (const auto& id : prog.interfaces) {
        std::vector<std::string> impls = iface_impl_types(prog, id.name);
        out << "typedef struct ys_" << id.name << " {\n";
        out << "    int32_t _tag;\n";
        if (!impls.empty()) {
            out << "    union {\n";
            for (size_t i = 0; i < impls.size(); ++i) {
                out << "        " << map_type(impls[i]) << " _" << i << ";\n";
            }
            out << "    } _data;\n";
        }
        out << "} ys_" << id.name << ";\n\n";
    }
}

static const FnDecl* find_impl_method(const Program& prog, const std::string& iface_name,
                                      const std::string& target, const std::string& method) {
    std::string target_c = map_type(target);
    for (const auto& imp : prog.impls) {
        if (imp.interface_name.empty()) continue;
        if (resolve_iface_name(prog, imp.interface_name) != iface_name) continue;
        if (map_type(imp.target_type) != target_c) continue;
        for (const auto& m : imp.methods) {
            if (m.name == method) return &m;
        }
    }
    return nullptr;
}

void emit_iface_dispatch(std::ostringstream& out, const Program& prog) {
    for (const auto& id : prog.interfaces) {
        std::vector<std::string> impls = iface_impl_types(prog, id.name);
        std::string ic = map_type(id.name);
        for (const auto& m : id.methods) {
            bool mut_self = m.self_mode == PassMode::Mut;
            std::string ret_t = m.return_type == "Self" ? ic : map_type(m.return_type);
            out << "static inline " << ret_t << " ys_" << id.name << "_" << m.name << "(" << ic
                << (mut_self ? "*" : "") << " self";
            for (const auto& p : m.params) {
                std::string pt = p.type == "Self" ? ic : map_type(p.type);
                out << ", " << pt;
                if (p.mode == PassMode::Mut) out << "*";
                out << " " << p.name;
            }
            out << ") {\n";
            out << "    switch (self" << (mut_self ? "->" : ".") << "_tag) {\n";
            for (size_t k = 0; k < impls.size(); ++k) {
                out << "        case " << k << ": {\n";
                for (const auto& p : m.params) {
                    if (p.type != "Self") continue;
                    if (p.mode == PassMode::Mut) {
                        out << "            if (" << p.name << "->_tag != " << k
                            << ") ys_panic(\"interface type mismatch\", __FILE__, __LINE__);\n";
                    } else {
                        out << "            if (" << p.name << "._tag != " << k
                            << ") ys_panic(\"interface type mismatch\", __FILE__, __LINE__);\n";
                    }
                }
                std::ostringstream cs;
                cs << "ys_" << impls[k] << "_" << m.name << "(";
                if (mut_self) cs << "&(self->_data._" << k << ")";
                else cs << "self._data._" << k;
                for (const auto& p : m.params) {
                    cs << ", ";
                    if (p.type == "Self") {
                        if (p.mode == PassMode::Mut) cs << "&(" << p.name << "->_data._" << k << ")";
                        else cs << p.name << "._data._" << k;
                    } else {
                        cs << p.name;
                    }
                }
                cs << ")";
                std::string call = cs.str();
                if (!find_impl_method(prog, id.name, impls[k], m.name)) {
                    out << "            ys_panic(\"missing interface method implementation\", __FILE__, __LINE__);\n";
                } else if (ret_t == "void") {
                    out << "            " << call << ";\n";
                    out << "            return;\n";
                } else if (m.return_type == "Self") {
                    out << "            return (" << ic << "){ ._tag = " << k << ", ._data._" << k
                        << " = " << call << " };\n";
                } else {
                    out << "            return " << call << ";\n";
                }
                out << "        }\n";
            }
            out << "        default: break;\n";
            out << "    }\n";
            out << "    ys_panic(\"invalid interface tag\", __FILE__, __LINE__);\n";
            out << "}\n\n";
        }
    }
}

} // namespace ysc
