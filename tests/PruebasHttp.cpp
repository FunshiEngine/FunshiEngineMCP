// Transporte Streamable HTTP: reglas del endpoint y una vuelta real por socket.
#include "Pruebas.h"

#include <thread>

#include "auth/Cuentas.h"
#include "transporte/Http.h"
#include "transporte/OAuth.h"
#include "util/Sockets.h"
#include "util/Texto.h"

using namespace funshi::mcp;
using namespace funshi::mcp::transporte;
using pruebas::json;

namespace {

SolicitudHttp post(const json& cuerpo, std::map<std::string, std::string> encabezados = {}) {
    SolicitudHttp s;
    s.metodo = "POST";
    s.ruta = "/mcp";
    s.encabezados = std::move(encabezados);
    s.encabezados["content-type"] = "application/json";
    s.cuerpo = cuerpo.dump();
    return s;
}

json pedidoModerno(const std::string& metodo, json params = json::object()) {
    params["_meta"] = pruebas::metaModerna();
    return {{"jsonrpc", "2.0"}, {"id", 1}, {"method", metodo}, {"params", params}};
}

std::map<std::string, std::string> encabezadosModernos(const std::string& metodo, const std::string& nombre = "") {
    std::map<std::string, std::string> h = {{"mcp-protocol-version", "2026-07-28"}, {"mcp-method", metodo}};
    if (!nombre.empty()) h["mcp-name"] = nombre;
    return h;
}

}  // namespace

PRUEBA(http_ruta_metodo_y_tipo) {
    Servidor s;
    OpcionesHttp o;
    SolicitudHttp g;
    g.metodo = "GET";
    g.ruta = "/mcp";
    RespuestaHttp r = procesarHttp(s, o, g);
    VERIFICAR_IGUAL(r.estado, 405);
    VERIFICAR_IGUAL(r.encabezados["Allow"], std::string("POST"));
    g.ruta = "/otra";
    VERIFICAR_IGUAL(procesarHttp(s, o, g).estado, 404);
    SolicitudHttp p = post(json::object());
    p.encabezados["content-type"] = "text/plain";
    VERIFICAR_IGUAL(procesarHttp(s, o, p).estado, 415);
    p = post(json::object());
    p.cuerpo = "{roto";
    r = procesarHttp(s, o, p);
    VERIFICAR_IGUAL(r.estado, 400);
    VERIFICAR_IGUAL(json::parse(r.cuerpo)["error"]["code"].get<int>(), codigos::kErrorDeParseo);
}

PRUEBA(http_origin_y_token) {
    Servidor s;
    OpcionesHttp o;
    const json pedido = pedidoModerno("server/discover");
    auto h = encabezadosModernos("server/discover");
    h["origin"] = "https://atacante.example";
    VERIFICAR_IGUAL(procesarHttp(s, o, post(pedido, h)).estado, 403);
    h["origin"] = "http://localhost:6274";
    VERIFICAR_IGUAL(procesarHttp(s, o, post(pedido, h)).estado, 200);
    h["origin"] = "http://127.0.0.1";
    VERIFICAR_IGUAL(procesarHttp(s, o, post(pedido, h)).estado, 200);
    h["origin"] = "http://localhost.atacante.example";
    VERIFICAR_IGUAL(procesarHttp(s, o, post(pedido, h)).estado, 403);
    o.origenesPermitidos.push_back("https://atacante.example");
    h["origin"] = "https://atacante.example";
    VERIFICAR_IGUAL(procesarHttp(s, o, post(pedido, h)).estado, 200);

    // Con cuentas: hace falta un token de una cuenta (aca, uno personal).
    auto cuentas = auth::Cuentas::enMemoria();
    std::string codigo, error, token;
    VERIFICAR(cuentas->invitar("ana@ejemplo.com", false, 1000, codigo, error));
    auth::Identidad id;
    VERIFICAR(cuentas->completarInvitacion("ana@ejemplo.com", codigo, "una clave de prueba larga", 1000, id, error));
    VERIFICAR(cuentas->crearTokenPersonal("ana@ejemplo.com", "prueba", 1000, token, error));
    Autorizacion oauth(*cuentas, nullptr);
    OpcionesHttp conToken;
    conToken.oauth = true;
    auto h2 = encabezadosModernos("server/discover");
    RespuestaHttp r = procesarHttp(s, conToken, post(pedido, h2), &oauth);
    VERIFICAR_IGUAL(r.estado, 401);
    VERIFICAR(r.encabezados.count("WWW-Authenticate") == 1);
    h2["authorization"] = "Bearer otro";
    VERIFICAR_IGUAL(procesarHttp(s, conToken, post(pedido, h2), &oauth).estado, 401);
    h2["authorization"] = "Bearer " + token;
    VERIFICAR_IGUAL(procesarHttp(s, conToken, post(pedido, h2), &oauth).estado, 200);
}

PRUEBA(http_notificacion_202) {
    Servidor s;
    OpcionesHttp o;
    RespuestaHttp r = procesarHttp(s, o, post({{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}}));
    VERIFICAR_IGUAL(r.estado, 202);
    VERIFICAR(r.cuerpo.empty());
}

PRUEBA(http_encabezados_modernos) {
    Servidor s;
    OpcionesHttp o;
    // Todo en orden.
    RespuestaHttp r = procesarHttp(s, o, post(pedidoModerno("tools/list"), encabezadosModernos("tools/list")));
    VERIFICAR_IGUAL(r.estado, 200);
    VERIFICAR_IGUAL(r.encabezados["Content-Type"], std::string("application/json"));
    // Version del encabezado distinta de la del cuerpo.
    auto h = encabezadosModernos("tools/list");
    h["mcp-protocol-version"] = "2025-06-18";
    r = procesarHttp(s, o, post(pedidoModerno("tools/list"), h));
    VERIFICAR_IGUAL(r.estado, 400);
    VERIFICAR_IGUAL(json::parse(r.cuerpo)["error"]["code"].get<int>(), codigos::kEncabezadosNoCoinciden);
    // Mcp-Method que no coincide.
    r = procesarHttp(s, o, post(pedidoModerno("tools/list"), encabezadosModernos("prompts/list")));
    VERIFICAR_IGUAL(r.estado, 400);
    // Mcp-Name obligatorio en tools/call; tambien en base64.
    const json llamada = pedidoModerno("tools/call", {{"name", "project_list"}});
    r = procesarHttp(s, o, post(llamada, encabezadosModernos("tools/call")));
    VERIFICAR_IGUAL(r.estado, 400);
    r = procesarHttp(s, o, post(llamada, encabezadosModernos("tools/call", "project_list")));
    VERIFICAR_IGUAL(r.estado, 200);
    r = procesarHttp(s, o, post(llamada, encabezadosModernos("tools/call", "=?base64?" + texto::base64Codificar("project_list") + "?=")));
    VERIFICAR_IGUAL(r.estado, 200);
    // Metodo desconocido en la era moderna: 404.
    r = procesarHttp(s, o, post(pedidoModerno("no/existe"), encabezadosModernos("no/existe")));
    VERIFICAR_IGUAL(r.estado, 404);
    VERIFICAR_IGUAL(json::parse(r.cuerpo)["error"]["code"].get<int>(), codigos::kMetodoNoEncontrado);
}

PRUEBA(http_era_con_initialize_sin_sesion) {
    Servidor s;
    OpcionesHttp o;
    const json init = {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}, {"params", {{"protocolVersion", "2025-06-18"}}}};
    RespuestaHttp r = procesarHttp(s, o, post(init));
    VERIFICAR_IGUAL(r.estado, 200);
    VERIFICAR(r.encabezados.count("Mcp-Session-Id") == 0);
    const json lista = {{"jsonrpc", "2.0"}, {"id", 2}, {"method", "tools/list"}};
    r = procesarHttp(s, o, post(lista, {{"mcp-protocol-version", "2025-06-18"}}));
    VERIFICAR_IGUAL(r.estado, 200);
    VERIFICAR(json::parse(r.cuerpo)["result"]["tools"][0].contains("outputSchema"));
    r = procesarHttp(s, o, post(lista, {{"mcp-protocol-version", "1999-01-01"}}));
    VERIFICAR_IGUAL(r.estado, 400);
    VERIFICAR_IGUAL(json::parse(r.cuerpo)["error"]["code"].get<int>(), codigos::kVersionNoSoportada);
}

PRUEBA(http_vuelta_real_por_socket) {
    Servidor s;
    OpcionesHttp o;
    o.puerto = 0;
    ServidorHttp http(s, o);
    std::string error;
    VERIFICAR(http.iniciar(error));
    VERIFICAR(http.puerto() > 0);
    std::thread hilo([&] { http.atender(); });

    auto pedir = [&](const std::string& cuerpo, const std::string& extra) {
        const sockets::Socket c = sockets::conectar("127.0.0.1", http.puerto());
        if (c == sockets::kInvalido) return std::string();
        sockets::fijarTimeout(c, 5000);
        sockets::enviarTodo(c, "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n"
                               "Accept: application/json, text/event-stream\r\n" + extra +
                               "Content-Length: " + std::to_string(cuerpo.size()) + "\r\n\r\n" + cuerpo);
        std::string respuesta;
        char b[4096];
        int n;
        while ((n = sockets::recibir(c, b, sizeof(b))) > 0) respuesta.append(b, static_cast<std::size_t>(n));
        sockets::cerrar(c);
        return respuesta;
    };
    const std::string r1 = pedir(pedidoModerno("server/discover").dump(),
                                 "MCP-Protocol-Version: 2026-07-28\r\nMcp-Method: server/discover\r\n");
    const std::string r2 = pedir("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}", "");
    http.detener();
    hilo.join();

    VERIFICAR(texto::empiezaCon(r1, "HTTP/1.1 200 OK\r\n"));
    const auto cuerpo = r1.find("\r\n\r\n");
    VERIFICAR(cuerpo != std::string::npos);
    VERIFICAR(json::parse(r1.substr(cuerpo + 4))["result"]["supportedVersions"][0] == "2026-07-28");
    VERIFICAR(texto::empiezaCon(r2, "HTTP/1.1 202 Accepted\r\n"));
}
