#include "protocolo/Protocolo.h"

#include <algorithm>

namespace funshi::mcp {

const std::vector<std::string>& versionesModernas() {
    static const std::vector<std::string> v = {"2026-07-28"};
    return v;
}

const std::vector<std::string>& versionesLegacy() {
    static const std::vector<std::string> v = {"2025-11-25", "2025-06-18", "2025-03-26"};
    return v;
}

bool esVersionModerna(const std::string& version) {
    const auto& v = versionesModernas();
    return std::find(v.begin(), v.end(), version) != v.end();
}

bool esVersionLegacy(const std::string& version) {
    const auto& v = versionesLegacy();
    return std::find(v.begin(), v.end(), version) != v.end();
}

json respuestaExito(const json& id, json resultado) {
    return {{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(resultado)}};
}

json respuestaError(const json& id, int codigo, const std::string& mensaje, const json& datos) {
    json error = {{"code", codigo}, {"message", mensaje}};
    if (!datos.is_null()) error["data"] = datos;
    json r = {{"jsonrpc", "2.0"}, {"error", std::move(error)}};
    // Un error sin id valido (por ejemplo JSON roto) lleva id null.
    r["id"] = id;
    return r;
}

json infoServidor() {
    return {{"name", kNombreServidor}, {"title", kTituloServidor}, {"version", kVersionServidor}};
}

}  // namespace funshi::mcp
