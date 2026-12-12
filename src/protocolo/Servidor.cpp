#include "protocolo/Servidor.h"

#include <exception>
#include <iostream>

#include "recursos/Prompts.h"
#include "recursos/Recursos.h"

namespace funshi::mcp {

namespace {

// Cache sugerida a los clientes (ttlMs, cacheScope). Las herramientas y los
// prompts no cambian mientras el binario corre; proyectos y archivos si.
constexpr long long kTtlCatalogo = 5 * 60 * 1000;
constexpr long long kTtlDinamico = 0;

void agregarCache(json& resultado, long long ttl, const char* alcance) {
    resultado["ttlMs"] = ttl;
    resultado["cacheScope"] = alcance;
}

bool esId(const json& id) { return id.is_string() || id.is_number_integer() || id.is_number_unsigned(); }

json parametrosObjeto(const json& mensaje) {
    if (!mensaje.contains("params")) return json::object();
    const json& p = mensaje["params"];
    if (!p.is_object()) throw ErrorRpc(codigos::kParametrosInvalidos, "params debe ser un objeto");
    return p;
}

std::string textoRequerido(const json& params, const char* clave) {
    if (!params.contains(clave) || !params[clave].is_string()) {
        throw ErrorRpc(codigos::kParametrosInvalidos, std::string("Falta el parametro '") + clave + "' (texto)");
    }
    return params[clave].get<std::string>();
}

}  // namespace

std::string serializar(const json& valor) { return valor.dump(-1, ' ', false, json::error_handler_t::replace); }

Servidor::Servidor(OpcionesServidor opciones)
    : opciones_(opciones), catalogo_(crearCatalogo(opciones.soloLectura)) {}

std::string Servidor::versionModernaDe(const json& mensaje) {
    if (!mensaje.is_object()) return {};
    const auto p = mensaje.find("params");
    if (p == mensaje.end() || !p->is_object()) return {};
    const auto meta = p->find("_meta");
    if (meta == p->end() || !meta->is_object()) return {};
    const auto v = meta->find(kMetaVersion);
    if (v == meta->end() || !v->is_string()) return {};
    return v->get<std::string>();
}

json Servidor::capacidades() const {
    return {{"tools", {{"listChanged", false}}},
            {"resources", {{"subscribe", false}, {"listChanged", false}}},
            {"prompts", {{"listChanged", false}}}};
}

std::string Servidor::instrucciones() const {
    std::string texto =
        "Servidor MCP del ecosistema FunshiEngine. Trabaja sobre los proyectos del motor sin abrir el "
        "editor: listar y crear proyectos, leer y editar los archivos de src<Nombre>, leer los diagnosticos "
        "que deja el motor, generar assets (sprites, texturas, sonidos, musica y modelos .obj) y armar la "
        "escena guardada con las herramientas scene_*. "
        "Empeza por project_list o por el recurso funshi://proyectos. Las rutas de archivo son relativas a "
        "src<Nombre> y nunca salen de esa carpeta. file_delete mueve a la papelera del proyecto (se "
        "restaura con FunshiCLI trash.restore), igual que scene_object_delete. Las herramientas de escena "
        "no escriben si el editor tiene cambios sin guardar. Ejecutar o renderizar el juego necesita el "
        "motor completo: para eso esta FunshiCLI.";
    if (opciones_.soloLectura) texto += " Este servidor corre en modo solo lectura: no ofrece herramientas que escriban.";
    return texto;
}

std::optional<std::string> Servidor::procesarTexto(const std::string& texto, EstadoConexion& estado) {
    json mensaje;
    try {
        mensaje = json::parse(texto);
    } catch (const json::parse_error& e) {
        return serializar(respuestaError(nullptr, codigos::kErrorDeParseo, std::string("JSON invalido: ") + e.what()));
    }
    auto r = procesar(mensaje, estado);
    if (!r) return std::nullopt;
    return serializar(*r);
}

std::optional<json> Servidor::procesar(const json& mensaje, EstadoConexion& estado) {
    if (mensaje.is_array()) {
        return respuestaError(nullptr, codigos::kSolicitudInvalida, "Este servidor no acepta lotes (batch) JSON-RPC");
    }
    if (!mensaje.is_object()) {
        return respuestaError(nullptr, codigos::kSolicitudInvalida, "El mensaje debe ser un objeto JSON-RPC");
    }
    const bool tieneId = mensaje.contains("id");
    const json id = tieneId ? mensaje["id"] : json(nullptr);
    const auto metodoIt = mensaje.find("method");

    // Respuestas del cliente (no le pedimos nada, asi que se ignoran).
    if (metodoIt == mensaje.end() && (mensaje.contains("result") || mensaje.contains("error"))) return std::nullopt;

    if (mensaje.value("jsonrpc", std::string()) != "2.0" || metodoIt == mensaje.end() || !metodoIt->is_string() ||
        (tieneId && !esId(id))) {
        if (!tieneId && metodoIt != mensaje.end()) return std::nullopt;  // notificacion mal formada
        return respuestaError(esId(id) ? id : json(nullptr), codigos::kSolicitudInvalida,
                              "Solicitud JSON-RPC 2.0 invalida");
    }
    const std::string metodo = metodoIt->get<std::string>();

    // Notificaciones: no tienen respuesta.
    if (!tieneId) return std::nullopt;

    const std::string versionModerna = versionModernaDe(mensaje);
    Contexto ctx;
    try {
        const json params = parametrosObjeto(mensaje);
        if (!versionModerna.empty()) {
            if (!esVersionModerna(versionModerna)) {
                throw ErrorRpc(codigos::kVersionNoSoportada, "Version de protocolo no soportada: " + versionModerna,
                               {{"supported", versionesModernas()}, {"requested", versionModerna}});
            }
            ctx.moderno = true;
            ctx.version = versionModerna;
        } else {
            ctx.moderno = false;
            ctx.version = estado.versionLegacy.empty() ? "2025-03-26" : estado.versionLegacy;
        }

        json resultado = despachar(metodo, params, ctx, estado);
        if (ctx.moderno) {
            resultado["resultType"] = "complete";
            json& meta = resultado["_meta"];
            if (!meta.is_object()) meta = json::object();
            meta[kMetaServidor] = infoServidor();
        }
        return respuestaExito(id, std::move(resultado));
    } catch (const ErrorRpc& e) {
        int codigo = e.codigo;
        // En las versiones con initialize, recurso inexistente es -32002.
        if (!ctx.moderno && codigo == codigos::kParametrosInvalidos && metodo == "resources/read" &&
            e.datos.is_object() && e.datos.contains("uri")) {
            codigo = codigos::kRecursoNoEncontradoLegacy;
        }
        return respuestaError(id, codigo, e.what(), e.datos);
    } catch (const std::exception& e) {
        return respuestaError(id, codigos::kErrorInterno, std::string("Error interno: ") + e.what());
    }
}

json Servidor::despachar(const std::string& metodo, const json& params, const Contexto& ctx, EstadoConexion& estado) {
    if (metodo == "initialize") {
        if (ctx.moderno) {
            throw ErrorRpc(codigos::kMetodoNoEncontrado, "initialize no existe en la version " + ctx.version);
        }
        const std::string pedida = params.value("protocolVersion", std::string());
        const std::string elegida = esVersionLegacy(pedida) ? pedida : versionesLegacy().front();
        estado.versionLegacy = elegida;
        return {{"protocolVersion", elegida},
                {"capabilities", capacidades()},
                {"serverInfo", infoServidor()},
                {"instructions", instrucciones()}};
    }
    if (metodo == "server/discover") {
        json r = {{"supportedVersions", versionesModernas()},
                  {"capabilities", capacidades()},
                  {"instructions", instrucciones()}};
        if (!ctx.moderno) r["serverInfo"] = infoServidor();
        agregarCache(r, kTtlCatalogo, "public");
        return r;
    }
    if (metodo == "ping" && !ctx.moderno) return json::object();

    if (metodo == "tools/list") {
        json herramientas = json::array();
        for (const Herramienta* h : catalogo_.visibles()) herramientas.push_back(catalogo_.definicion(*h, ctx));
        json r = {{"tools", std::move(herramientas)}};
        if (ctx.moderno) agregarCache(r, kTtlCatalogo, "public");
        return r;
    }
    if (metodo == "tools/call") {
        const std::string nombre = textoRequerido(params, "name");
        json argumentos = json::object();
        if (params.contains("arguments") && !params["arguments"].is_null()) {
            if (!params["arguments"].is_object()) {
                throw ErrorRpc(codigos::kParametrosInvalidos, "arguments debe ser un objeto");
            }
            argumentos = params["arguments"];
        }
        return catalogo_.llamar(nombre, argumentos, ctx);
    }
    if (metodo == "resources/list") {
        json r = {{"resources", recursos::listar()}};
        if (ctx.moderno) agregarCache(r, kTtlDinamico, "private");
        return r;
    }
    if (metodo == "resources/templates/list") {
        json r = {{"resourceTemplates", recursos::plantillas()}};
        if (ctx.moderno) agregarCache(r, kTtlCatalogo, "public");
        return r;
    }
    if (metodo == "resources/read") {
        json r = {{"contents", recursos::leer(textoRequerido(params, "uri"))}};
        if (ctx.moderno) agregarCache(r, kTtlDinamico, "private");
        return r;
    }
    if (metodo == "prompts/list") {
        json r = {{"prompts", prompts::listar()}};
        if (ctx.moderno) agregarCache(r, kTtlCatalogo, "public");
        return r;
    }
    if (metodo == "prompts/get") {
        json argumentos = params.value("arguments", json::object());
        if (!argumentos.is_object()) throw ErrorRpc(codigos::kParametrosInvalidos, "arguments debe ser un objeto");
        return prompts::obtener(textoRequerido(params, "name"), argumentos);
    }
    throw ErrorRpc(codigos::kMetodoNoEncontrado, "Metodo no encontrado: " + metodo);
}

}  // namespace funshi::mcp
