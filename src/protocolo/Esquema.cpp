#include "protocolo/Esquema.h"

#include <cmath>

#include "util/Texto.h"

namespace funshi::mcp::esquema {

namespace {

std::string rutaLegible(const std::string& ruta) { return ruta.empty() ? "(argumentos)" : ruta; }

std::string tipoDe(const json& v) {
    switch (v.type()) {
        case json::value_t::null: return "null";
        case json::value_t::boolean: return "boolean";
        case json::value_t::number_integer:
        case json::value_t::number_unsigned: return "integer";
        case json::value_t::number_float: return "number";
        case json::value_t::string: return "string";
        case json::value_t::array: return "array";
        case json::value_t::object: return "object";
        default: return "desconocido";
    }
}

bool cumpleTipo(const std::string& tipo, const json& v) {
    if (tipo == "null") return v.is_null();
    if (tipo == "boolean") return v.is_boolean();
    if (tipo == "string") return v.is_string();
    if (tipo == "array") return v.is_array();
    if (tipo == "object") return v.is_object();
    if (tipo == "number") return v.is_number();
    if (tipo == "integer") {
        if (v.is_number_integer() || v.is_number_unsigned()) return true;
        if (v.is_number_float()) {
            const double d = v.get<double>();
            return std::isfinite(d) && std::floor(d) == d;
        }
        return false;
    }
    return false;
}

// Largo en puntos de codigo (JSON Schema cuenta caracteres, no bytes).
std::size_t largoUtf8(const std::string& s) {
    std::size_t n = 0;
    for (const char c : s) {
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) ++n;
    }
    return n;
}

void validarEn(const json& esq, const json& v, const std::string& ruta,
               std::vector<std::string>& errores) {
    if (esq.is_boolean()) {
        if (!esq.get<bool>()) errores.push_back(rutaLegible(ruta) + ": no se permite ningun valor");
        return;
    }
    if (!esq.is_object()) return;

    if (esq.contains("type")) {
        const json& t = esq["type"];
        bool ok = false;
        std::string esperados;
        if (t.is_string()) {
            ok = cumpleTipo(t.get<std::string>(), v);
            esperados = t.get<std::string>();
        } else if (t.is_array()) {
            for (const auto& x : t) {
                if (!x.is_string()) continue;
                if (!esperados.empty()) esperados += " o ";
                esperados += x.get<std::string>();
                ok = ok || cumpleTipo(x.get<std::string>(), v);
            }
        } else {
            ok = true;
        }
        if (!ok) {
            errores.push_back(rutaLegible(ruta) + ": se esperaba " + esperados + " y llego " +
                              tipoDe(v));
            return;  // el resto de las reglas no tienen sentido con otro tipo
        }
    }

    if (esq.contains("const") && v != esq["const"]) {
        errores.push_back(rutaLegible(ruta) + ": debe valer " + esq["const"].dump());
    }
    if (esq.contains("enum") && esq["enum"].is_array()) {
        bool encontrado = false;
        for (const auto& opcion : esq["enum"]) encontrado = encontrado || opcion == v;
        if (!encontrado) {
            std::string opciones;
            for (const auto& opcion : esq["enum"]) {
                if (!opciones.empty()) opciones += ", ";
                opciones += opcion.dump();
            }
            errores.push_back(rutaLegible(ruta) + ": " + v.dump() + " no es una opcion valida (" +
                              opciones + ")");
        }
    }

    if (v.is_number()) {
        const double d = v.get<double>();
        if (esq.contains("minimum") && esq["minimum"].is_number() && d < esq["minimum"].get<double>()) {
            errores.push_back(rutaLegible(ruta) + ": " + v.dump() + " es menor que el minimo " +
                              esq["minimum"].dump());
        }
        if (esq.contains("maximum") && esq["maximum"].is_number() && d > esq["maximum"].get<double>()) {
            errores.push_back(rutaLegible(ruta) + ": " + v.dump() + " es mayor que el maximo " +
                              esq["maximum"].dump());
        }
    }

    if (v.is_string()) {
        const std::size_t largo = largoUtf8(v.get<std::string>());
        if (esq.contains("minLength") && esq["minLength"].is_number_integer() &&
            largo < static_cast<std::size_t>(esq["minLength"].get<long long>())) {
            errores.push_back(rutaLegible(ruta) + ": debe tener al menos " +
                              esq["minLength"].dump() + " caracteres");
        }
        if (esq.contains("maxLength") && esq["maxLength"].is_number_integer() &&
            largo > static_cast<std::size_t>(esq["maxLength"].get<long long>())) {
            errores.push_back(rutaLegible(ruta) + ": no puede tener mas de " +
                              esq["maxLength"].dump() + " caracteres");
        }
    }

    if (v.is_array()) {
        if (esq.contains("minItems") && esq["minItems"].is_number_integer() &&
            v.size() < static_cast<std::size_t>(esq["minItems"].get<long long>())) {
            errores.push_back(rutaLegible(ruta) + ": necesita al menos " + esq["minItems"].dump() +
                              " elementos");
        }
        if (esq.contains("maxItems") && esq["maxItems"].is_number_integer() &&
            v.size() > static_cast<std::size_t>(esq["maxItems"].get<long long>())) {
            errores.push_back(rutaLegible(ruta) + ": admite como mucho " + esq["maxItems"].dump() +
                              " elementos");
        }
        if (esq.contains("items")) {
            for (std::size_t i = 0; i < v.size(); ++i) {
                validarEn(esq["items"], v[i], ruta + "/" + std::to_string(i), errores);
            }
        }
    }

    if (v.is_object()) {
        const json propiedades =
            esq.contains("properties") && esq["properties"].is_object() ? esq["properties"] : json::object();
        if (esq.contains("required") && esq["required"].is_array()) {
            for (const auto& r : esq["required"]) {
                if (r.is_string() && !v.contains(r.get<std::string>())) {
                    errores.push_back(rutaLegible(ruta) + ": falta el campo requerido '" +
                                      r.get<std::string>() + "'");
                }
            }
        }
        for (auto it = v.begin(); it != v.end(); ++it) {
            const std::string sub = ruta + "/" + it.key();
            if (propiedades.contains(it.key())) {
                validarEn(propiedades[it.key()], it.value(), sub, errores);
            } else if (esq.contains("additionalProperties")) {
                const json& extra = esq["additionalProperties"];
                if (extra.is_boolean() && !extra.get<bool>()) {
                    std::string conocidos;
                    for (auto p = propiedades.begin(); p != propiedades.end(); ++p) {
                        if (!conocidos.empty()) conocidos += ", ";
                        conocidos += p.key();
                    }
                    errores.push_back(rutaLegible(ruta) + ": el campo '" + it.key() +
                                      "' no existe" +
                                      (conocidos.empty() ? std::string(" (no lleva argumentos)")
                                                         : " (campos validos: " + conocidos + ")"));
                } else if (extra.is_object()) {
                    validarEn(extra, it.value(), sub, errores);
                }
            }
        }
    }
}

}  // namespace

std::vector<std::string> validar(const json& esquema, const json& valor) {
    std::vector<std::string> errores;
    validarEn(esquema, valor, "", errores);
    return errores;
}

}  // namespace funshi::mcp::esquema
