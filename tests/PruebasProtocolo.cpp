// Protocolo (las dos eras), validacion de esquemas y utilidades.
#include "Pruebas.h"

#include "protocolo/Esquema.h"
#include "util/Rutas.h"
#include "util/Texto.h"

using namespace funshi::mcp;
using pruebas::json;

PRUEBA(texto_base64_ida_y_vuelta) {
    VERIFICAR_IGUAL(texto::base64Codificar("Hola"), std::string("SG9sYQ=="));
    const std::string binario("\x00\xff\x10 abc", 7);
    VERIFICAR(texto::base64Decodificar(texto::base64Codificar(binario)).value() == binario);
    VERIFICAR(!texto::base64Decodificar("no es base64!").has_value());
}

PRUEBA(texto_uri_y_utf8) {
    VERIFICAR_IGUAL(texto::uriCodificar("Mi Juego"), std::string("Mi%20Juego"));
    VERIFICAR_IGUAL(texto::uriCodificar("a/b c.lua", true), std::string("a/b%20c.lua"));
    VERIFICAR_IGUAL(texto::uriDecodificar("Ni%C3%B1o").value(), std::string("Ni\xC3\xB1o"));
    VERIFICAR(!texto::uriDecodificar("%G1").has_value());
    VERIFICAR(texto::esUtf8Valido("ma\xC3\xB1" "ana"));
    VERIFICAR(!texto::esUtf8Valido("\xC3"));
    VERIFICAR(!texto::esUtf8Valido("\xED\xA0\x80"));  // sustituto UTF-16
}

PRUEBA(rutas_no_salen_de_la_raiz) {
    namespace fs = std::filesystem;
    const fs::path raiz = pruebas::carpetaTemporal() / "raiz-rutas";
    fs::create_directories(raiz / "sub");
    fs::path salida;
    std::string error;
    VERIFICAR(rutas::resolverDentro(raiz, "sub/a.lua", salida, error));
    VERIFICAR_IGUAL(rutas::relativa(raiz, salida), std::string("sub/a.lua"));
    for (const char* mala : {"../fuera.txt", "sub/../../fuera", "/etc/passwd", "C:/Windows", "a:b", ""}) {
        VERIFICAR(!rutas::resolverDentro(raiz, mala, salida, error));
    }
    VERIFICAR(!rutas::resolverDentro(raiz, std::string("a\0b", 3), salida, error));
}

PRUEBA(esquema_valida_tipos_y_campos) {
    const json e = {{"type", "object"},
                    {"properties",
                     {{"n", {{"type", "integer"}, {"minimum", 1}, {"maximum", 10}}},
                      {"s", {{"type", "string"}, {"minLength", 2}}},
                      {"e", {{"type", "string"}, {"enum", {"a", "b"}}}},
                      {"l", {{"type", "array"}, {"maxItems", 2}, {"items", {{"type", "number"}}}}}}},
                    {"required", {"n"}},
                    {"additionalProperties", false}};
    VERIFICAR(esquema::validar(e, {{"n", 3}}).empty());
    VERIFICAR(esquema::validar(e, {{"n", 3.0}}).empty());  // entero escrito como 3.0
    VERIFICAR(!esquema::validar(e, json::object()).empty());
    VERIFICAR(!esquema::validar(e, {{"n", 0}}).empty());
    VERIFICAR(!esquema::validar(e, {{"n", 2.5}}).empty());
    VERIFICAR(!esquema::validar(e, {{"n", 1}, {"s", "x"}}).empty());
    VERIFICAR(esquema::validar(e, {{"n", 1}, {"s", "\xC3\xB1\xC3\xB1"}}).empty());  // 2 caracteres
    VERIFICAR(!esquema::validar(e, {{"n", 1}, {"e", "c"}}).empty());
    VERIFICAR(!esquema::validar(e, {{"n", 1}, {"l", {1, 2, 3}}}).empty());
    VERIFICAR(!esquema::validar(e, {{"n", 1}, {"l", {"x"}}}).empty());
    VERIFICAR(!esquema::validar(e, {{"n", 1}, {"otro", true}}).empty());
}

PRUEBA(initialize_negocia_version) {
    Servidor s;
    EstadoConexion e;
    json r = pruebas::solicitud(s, e, "initialize",
                                {{"protocolVersion", "2025-06-18"}, {"capabilities", json::object()},
                                 {"clientInfo", {{"name", "x"}, {"version", "1"}}}});
    VERIFICAR_IGUAL(r["result"]["protocolVersion"].get<std::string>(), std::string("2025-06-18"));
    VERIFICAR_IGUAL(r["result"]["serverInfo"]["name"].get<std::string>(), std::string("funshi-engine-mcp"));
    VERIFICAR(r["result"]["capabilities"].contains("tools"));
    VERIFICAR(!r["result"].contains("resultType"));
    VERIFICAR_IGUAL(e.versionLegacy, std::string("2025-06-18"));

    EstadoConexion e2;
    r = pruebas::solicitud(s, e2, "initialize", {{"protocolVersion", "1999-01-01"}});
    VERIFICAR_IGUAL(r["result"]["protocolVersion"].get<std::string>(), std::string("2025-11-25"));
}

PRUEBA(era_moderna_discover_y_metadatos) {
    Servidor s;
    json r = pruebas::moderna(s, "server/discover");
    const json& res = r["result"];
    VERIFICAR_IGUAL(res["resultType"].get<std::string>(), std::string("complete"));
    VERIFICAR(res["supportedVersions"] == json({"2026-07-28"}));
    VERIFICAR(res["ttlMs"].is_number_integer());
    VERIFICAR_IGUAL(res["cacheScope"].get<std::string>(), std::string("public"));
    VERIFICAR_IGUAL(res["_meta"][kMetaServidor]["name"].get<std::string>(), std::string("funshi-engine-mcp"));

    r = pruebas::moderna(s, "tools/list");
    VERIFICAR(r["result"]["tools"].size() >= 18);
    VERIFICAR(r["result"].contains("ttlMs") && r["result"].contains("cacheScope"));
    // initialize no existe en la era moderna, ping tampoco.
    VERIFICAR_IGUAL(pruebas::moderna(s, "initialize")["error"]["code"].get<int>(), codigos::kMetodoNoEncontrado);
    VERIFICAR_IGUAL(pruebas::moderna(s, "ping")["error"]["code"].get<int>(), codigos::kMetodoNoEncontrado);
}

PRUEBA(version_moderna_no_soportada) {
    Servidor s;
    json r = pruebas::moderna(s, "tools/list", json::object(), "2099-01-01");
    VERIFICAR_IGUAL(r["error"]["code"].get<int>(), codigos::kVersionNoSoportada);
    VERIFICAR(r["error"]["data"]["supported"] == json({"2026-07-28"}));
    VERIFICAR_IGUAL(r["error"]["data"]["requested"].get<std::string>(), std::string("2099-01-01"));
}

PRUEBA(errores_jsonrpc) {
    Servidor s;
    EstadoConexion e;
    VERIFICAR_IGUAL(json::parse(s.procesarTexto("{roto", e).value())["error"]["code"].get<int>(), codigos::kErrorDeParseo);
    VERIFICAR_IGUAL(s.procesar(json::array({1, 2}), e).value()["error"]["code"].get<int>(), codigos::kSolicitudInvalida);
    VERIFICAR_IGUAL(s.procesar({{"jsonrpc", "1.0"}, {"id", 1}, {"method", "x"}}, e).value()["error"]["code"].get<int>(),
                    codigos::kSolicitudInvalida);
    VERIFICAR_IGUAL(pruebas::solicitud(s, e, "no/existe")["error"]["code"].get<int>(), codigos::kMetodoNoEncontrado);
    // Notificaciones y respuestas del cliente no se contestan.
    VERIFICAR(!s.procesar({{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}}, e).has_value());
    VERIFICAR(!s.procesar({{"jsonrpc", "2.0"}, {"id", 9}, {"result", json::object()}}, e).has_value());
    // El id vuelve tal cual, sea texto o numero.
    VERIFICAR(s.procesar({{"jsonrpc", "2.0"}, {"id", "abc"}, {"method", "ping"}}, e).value()["id"] == "abc");
}

PRUEBA(herramienta_desconocida_y_argumentos_invalidos) {
    Servidor s;
    json r = pruebas::moderna(s, "tools/call", {{"name", "no_existe"}});
    VERIFICAR_IGUAL(r["error"]["code"].get<int>(), codigos::kParametrosInvalidos);
    // Validacion de argumentos: resultado con isError, no error de protocolo.
    r = pruebas::moderna(s, "tools/call", {{"name", "project_info"}, {"arguments", {{"otro", 1}}}});
    VERIFICAR(r["result"]["isError"].get<bool>());
    const std::string texto = r["result"]["content"][0]["text"];
    VERIFICAR(texto.find("proyecto") != std::string::npos);
}

PRUEBA(version_2025_03_26_sin_salida_estructurada) {
    Servidor s;
    EstadoConexion e;
    pruebas::solicitud(s, e, "initialize", {{"protocolVersion", "2025-03-26"}});
    json r = pruebas::solicitud(s, e, "tools/list");
    for (const auto& t : r["result"]["tools"]) {
        VERIFICAR(!t.contains("outputSchema"));
        VERIFICAR(!t.contains("title"));
        VERIFICAR(t.contains("annotations"));
    }
    r = pruebas::solicitud(s, e, "tools/call", {{"name", "project_list"}});
    VERIFICAR(!r["result"].contains("structuredContent"));
    VERIFICAR(r["result"]["content"][0]["type"] == "text");

    EstadoConexion e2;
    pruebas::solicitud(s, e2, "initialize", {{"protocolVersion", "2025-06-18"}});
    r = pruebas::solicitud(s, e2, "tools/call", {{"name", "project_list"}});
    VERIFICAR(r["result"].contains("structuredContent"));
}

PRUEBA(herramientas_ordenadas_y_nombres_validos) {
    Servidor s;
    const json tools = pruebas::moderna(s, "tools/list")["result"]["tools"];
    std::vector<std::string> nombres;
    for (const auto& t : tools) {
        const std::string n = t["name"];
        VERIFICAR(!n.empty() && n.size() <= 128);
        VERIFICAR(n.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.") ==
                  std::string::npos);
        VERIFICAR(t["inputSchema"]["type"] == "object");
        // La descripcion no repite el nombre de la herramienta (ver README, fuentes).
        VERIFICAR(t["description"].get<std::string>().find(n) == std::string::npos);
        nombres.push_back(n);
    }
    // Dos listados seguidos dan el mismo orden.
    const json otra = pruebas::moderna(s, "tools/list")["result"]["tools"];
    VERIFICAR(otra == tools);
}

PRUEBA(modo_solo_lectura) {
    Servidor s(OpcionesServidor{true});
    const json tools = pruebas::moderna(s, "tools/list")["result"]["tools"];
    VERIFICAR(!tools.empty());
    for (const auto& t : tools) VERIFICAR(t["annotations"]["readOnlyHint"].get<bool>());
    json r = pruebas::moderna(s, "tools/call", {{"name", "project_create"}, {"arguments", {{"nombre", "X"}}}});
    VERIFICAR_IGUAL(r["error"]["code"].get<int>(), codigos::kParametrosInvalidos);
}
