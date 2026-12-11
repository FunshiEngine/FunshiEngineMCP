// OAuth integrado del modo HTTP: el flujo que hacen claude.ai y ChatGPT
// (descubrimiento, registro dinamico, autorizacion con PKCE, tokens) y el
// rechazo de solicitudes por tunel cuando no hay autenticacion.
#include "Pruebas.h"

#include "transporte/Http.h"
#include "transporte/OAuth.h"
#include "util/Cripto.h"
#include "util/Texto.h"

using namespace funshi::mcp;
using namespace funshi::mcp::transporte;
using pruebas::json;

namespace {

const std::string kBase = "https://ejemplo.trycloudflare.com";
const std::string kClave = "clave-de-prueba-123";
const std::string kRedireccion = "https://claude.ai/api/mcp/auth_callback";
// Verificador y desafio S256 (calculado aparte con hashlib de Python).
const std::string kVerificador = "funshi-verificador-de-prueba-0123456789abcdef";
const std::string kDesafio = "g_6m268B1jtPZ2eUyV7ec69VR6THuaGP_b6BkPKouM0";

struct Entorno {
    Servidor servidor;
    OpcionesHttp opciones;
    Autorizacion oauth{kClave};
    Entorno() {
        opciones.oauth = true;
        opciones.clave = kClave;
        opciones.urlPublica = kBase;
    }
    RespuestaHttp pedir(const std::string& metodo, const std::string& ruta, const std::string& cuerpo = "",
                        std::map<std::string, std::string> encabezados = {}) {
        SolicitudHttp s;
        s.metodo = metodo;
        s.ruta = ruta;
        s.cuerpo = cuerpo;
        s.encabezados = std::move(encabezados);
        return procesarHttp(servidor, opciones, s, &oauth);
    }
    std::string registrar(const json& extra = json::object()) {
        json pedido = {{"client_name", "Claude"}, {"redirect_uris", {kRedireccion}}};
        pedido.update(extra);
        const RespuestaHttp r = pedir("POST", "/register", pedido.dump(), {{"content-type", "application/json"}});
        if (r.estado != 201) pruebas::fallo(__FILE__, __LINE__, "registro: " + r.cuerpo);
        return json::parse(r.cuerpo)["client_id"];
    }
    std::string formularioAutorizar(const std::string& cliente, const std::string& clave, const std::string& redireccion = kRedireccion) {
        return "response_type=code&client_id=" + cliente + "&redirect_uri=" + texto::uriCodificar(redireccion) +
               "&state=xyz&scope=funshi&code_challenge=" + kDesafio + "&code_challenge_method=S256&resource=" +
               texto::uriCodificar(kBase + "/mcp") + "&accion=permitir&clave=" + texto::uriCodificar(clave);
    }
    // Codigo de autorizacion (despues de escribir la clave correcta).
    std::string codigo(const std::string& cliente, const std::string& redireccion = kRedireccion) {
        const RespuestaHttp r = pedir("POST", "/authorize", formularioAutorizar(cliente, kClave, redireccion),
                                      {{"content-type", "application/x-www-form-urlencoded"}});
        if (r.estado != 302) pruebas::fallo(__FILE__, __LINE__, "authorize: " + std::to_string(r.estado) + " " + r.cuerpo);
        const std::string destino = r.encabezados.at("Location");
        const auto q = parsearFormulario(destino.substr(destino.find('?') + 1));
        if (q.at("state") != "xyz") pruebas::fallo(__FILE__, __LINE__, "state no vuelve igual");
        return q.at("code");
    }
    RespuestaHttp token(const std::string& cuerpo) {
        return pedir("POST", "/token", cuerpo, {{"content-type", "application/x-www-form-urlencoded"}});
    }
    RespuestaHttp llamarMcp(const std::string& acceso) {
        const json pedido = {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/list"}};
        std::map<std::string, std::string> h = {{"content-type", "application/json"}, {"mcp-protocol-version", "2025-06-18"}};
        if (!acceso.empty()) h["authorization"] = "Bearer " + acceso;
        return pedir("POST", "/mcp", pedido.dump(), h);
    }
};

}  // namespace

PRUEBA(cripto_sha256_y_base64url) {
    VERIFICAR_IGUAL(cripto::hex(cripto::sha256("")),
                    std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    VERIFICAR_IGUAL(cripto::hex(cripto::sha256("abc")),
                    std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    VERIFICAR_IGUAL(cripto::hex(cripto::sha256(std::string(1000, 'a'))),
                    std::string("41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3"));
    VERIFICAR_IGUAL(cripto::base64Url(cripto::sha256(kVerificador)), kDesafio);
    VERIFICAR(cripto::token() != cripto::token());
    const std::string clave = cripto::claveLegible();
    VERIFICAR_IGUAL(clave.size(), static_cast<std::size_t>(24));
    VERIFICAR(clave[4] == '-' && clave[9] == '-');
}

PRUEBA(oauth_descubrimiento) {
    Entorno e;
    // Sin token: 401 con el puntero a los metadatos (lo que dispara el login).
    RespuestaHttp r = e.llamarMcp("");
    VERIFICAR_IGUAL(r.estado, 401);
    VERIFICAR(r.encabezados["WWW-Authenticate"].find("resource_metadata=\"" + kBase +
                                                     "/.well-known/oauth-protected-resource/mcp\"") != std::string::npos);
    json recurso = json::parse(e.pedir("GET", "/.well-known/oauth-protected-resource/mcp").cuerpo);
    VERIFICAR_IGUAL(recurso["resource"].get<std::string>(), kBase + "/mcp");
    VERIFICAR(recurso["authorization_servers"][0] == kBase);
    VERIFICAR(e.pedir("GET", "/.well-known/oauth-protected-resource").estado == 200);
    json as = json::parse(e.pedir("GET", "/.well-known/oauth-authorization-server").cuerpo);
    VERIFICAR(as["issuer"] == kBase);
    VERIFICAR(as["registration_endpoint"] == kBase + "/register");
    VERIFICAR(as["code_challenge_methods_supported"] == json({"S256"}));
    VERIFICAR(e.pedir("GET", "/.well-known/openid-configuration").estado == 200);
}

PRUEBA(oauth_flujo_completo_y_refresco) {
    Entorno e;
    const std::string cliente = e.registrar();
    // La pagina de autorizacion muestra a donde vuelve y pide la clave.
    RespuestaHttp pagina = e.pedir("GET", "/authorize?response_type=code&client_id=" + cliente + "&redirect_uri=" +
                                              texto::uriCodificar(kRedireccion) + "&state=xyz&code_challenge=" + kDesafio +
                                              "&code_challenge_method=S256");
    VERIFICAR_IGUAL(pagina.estado, 200);
    VERIFICAR(pagina.cuerpo.find("claude.ai") != std::string::npos);
    VERIFICAR(pagina.cuerpo.find("type=\"password\"") != std::string::npos);
    VERIFICAR(pagina.encabezados["X-Frame-Options"] == "DENY");

    const std::string codigo = e.codigo(cliente);
    RespuestaHttp t = e.token("grant_type=authorization_code&code=" + codigo + "&client_id=" + cliente +
                              "&redirect_uri=" + texto::uriCodificar(kRedireccion) + "&code_verifier=" + kVerificador);
    VERIFICAR_IGUAL(t.estado, 200);
    const json tokens = json::parse(t.cuerpo);
    VERIFICAR(tokens["token_type"] == "Bearer");
    VERIFICAR(tokens["expires_in"].get<int>() > 0);

    // Con el token, /mcp responde.
    RespuestaHttp mcp = e.llamarMcp(tokens["access_token"]);
    VERIFICAR_IGUAL(mcp.estado, 200);
    VERIFICAR(json::parse(mcp.cuerpo)["result"]["tools"].size() >= 18);
    // Un token inventado no sirve.
    RespuestaHttp malo = e.llamarMcp("inventado");
    VERIFICAR_IGUAL(malo.estado, 401);
    VERIFICAR(malo.encabezados["WWW-Authenticate"].find("invalid_token") != std::string::npos);

    // El codigo es de un solo uso.
    VERIFICAR_IGUAL(e.token("grant_type=authorization_code&code=" + codigo + "&client_id=" + cliente +
                            "&code_verifier=" + kVerificador).estado, 400);

    // Refresco: entrega tokens nuevos y el refresco viejo deja de servir.
    const std::string refresco = tokens["refresh_token"];
    RespuestaHttp r2 = e.token("grant_type=refresh_token&refresh_token=" + refresco + "&client_id=" + cliente);
    VERIFICAR_IGUAL(r2.estado, 200);
    VERIFICAR(json::parse(r2.cuerpo)["refresh_token"] != refresco);
    RespuestaHttp r3 = e.token("grant_type=refresh_token&refresh_token=" + refresco + "&client_id=" + cliente);
    VERIFICAR_IGUAL(r3.estado, 400);
    VERIFICAR(json::parse(r3.cuerpo)["error"] == "invalid_grant");
}

PRUEBA(oauth_tokens_vencen) {
    Entorno e;
    std::int64_t reloj = 1000000;
    e.oauth.fijarReloj([&] { return reloj; });
    const std::string cliente = e.registrar();
    const json tokens = json::parse(e.token("grant_type=authorization_code&code=" + e.codigo(cliente) + "&client_id=" +
                                            cliente + "&code_verifier=" + kVerificador).cuerpo);
    VERIFICAR_IGUAL(e.llamarMcp(tokens["access_token"]).estado, 200);
    reloj += 3601;
    VERIFICAR_IGUAL(e.llamarMcp(tokens["access_token"]).estado, 401);
    // El refresco sigue sirviendo despues de que vence el acceso.
    VERIFICAR_IGUAL(e.token("grant_type=refresh_token&refresh_token=" + tokens["refresh_token"].get<std::string>() +
                            "&client_id=" + cliente).estado, 200);
}

PRUEBA(oauth_rechaza_lo_que_no_corresponde) {
    Entorno e;
    const std::string cliente = e.registrar();
    // Clave equivocada: no hay codigo.
    RespuestaHttp r = e.pedir("POST", "/authorize", e.formularioAutorizar(cliente, "otra-clave-cualquiera"));
    VERIFICAR_IGUAL(r.estado, 401);
    VERIFICAR(r.cuerpo.find("no es correcta") != std::string::npos);
    // Redireccion no registrada: error sin redirigir.
    r = e.pedir("POST", "/authorize", e.formularioAutorizar(cliente, kClave, "https://atacante.example/cb"));
    VERIFICAR_IGUAL(r.estado, 400);
    VERIFICAR(r.encabezados.count("Location") == 0);
    // Cliente desconocido.
    VERIFICAR_IGUAL(e.pedir("POST", "/authorize", e.formularioAutorizar("nadie", kClave)).estado, 400);
    // Sin PKCE: vuelve al cliente con error.
    r = e.pedir("GET", "/authorize?response_type=code&client_id=" + cliente + "&redirect_uri=" + texto::uriCodificar(kRedireccion));
    VERIFICAR_IGUAL(r.estado, 302);
    VERIFICAR(r.encabezados["Location"].find("error=invalid_request") != std::string::npos);
    // Cancelar.
    std::string cancelar = e.formularioAutorizar(cliente, "");
    cancelar.replace(cancelar.find("accion=permitir"), 15, "accion=cancelar");
    r = e.pedir("POST", "/authorize", cancelar);
    VERIFICAR(r.encabezados["Location"].find("error=access_denied") != std::string::npos);
    // Verificador PKCE equivocado.
    const std::string codigo = e.codigo(cliente);
    r = e.token("grant_type=authorization_code&code=" + codigo + "&client_id=" + cliente +
                "&code_verifier=" + std::string(43, 'a'));
    VERIFICAR_IGUAL(r.estado, 400);
    // Registro con redirecciones peligrosas.
    for (const char* uri : {"javascript:alert(1)", "http://atacante.example/cb", "data:text/html,x"}) {
        const RespuestaHttp reg = e.pedir("POST", "/register", json({{"redirect_uris", {uri}}}).dump());
        VERIFICAR_IGUAL(reg.estado, 400);
    }
}

PRUEBA(oauth_bloquea_tras_varios_fallos) {
    Entorno e;
    std::int64_t reloj = 5000;
    e.oauth.fijarReloj([&] { return reloj; });
    const std::string cliente = e.registrar();
    for (int i = 0; i < Autorizacion::kMaxFallos; ++i) {
        e.pedir("POST", "/authorize", e.formularioAutorizar(cliente, "mala-mala-mala"));
    }
    // Bloqueado: ni la clave correcta entra.
    VERIFICAR_IGUAL(e.pedir("POST", "/authorize", e.formularioAutorizar(cliente, kClave)).estado, 429);
    reloj += Autorizacion::kBloqueoSegundos + 1;
    VERIFICAR_IGUAL(e.pedir("POST", "/authorize", e.formularioAutorizar(cliente, kClave)).estado, 302);
}

PRUEBA(oauth_loopback_y_cliente_confidencial) {
    Entorno e;
    // Claude Code: redireccion en loopback con un puerto distinto cada vez.
    const std::string cliente = e.registrar({{"redirect_uris", {"http://localhost/callback"}}});
    const std::string codigo = e.codigo(cliente, "http://localhost:53682/callback");
    VERIFICAR(!codigo.empty());
    // Cliente que pide secreto (client_secret_basic).
    RespuestaHttp reg = e.pedir("POST", "/register",
                                json({{"redirect_uris", {kRedireccion}}, {"token_endpoint_auth_method", "client_secret_basic"}}).dump());
    VERIFICAR_IGUAL(reg.estado, 201);
    const json c = json::parse(reg.cuerpo);
    const std::string id = c["client_id"], secreto = c["client_secret"];
    const std::string cod = e.codigo(id);
    RespuestaHttp sinSecreto = e.token("grant_type=authorization_code&code=" + cod + "&client_id=" + id + "&code_verifier=" + kVerificador);
    VERIFICAR_IGUAL(sinSecreto.estado, 401);
    const std::string cod2 = e.codigo(id);
    RespuestaHttp conSecreto = e.pedir("POST", "/token", "grant_type=authorization_code&code=" + cod2 + "&code_verifier=" + kVerificador,
                                       {{"authorization", "Basic " + texto::base64Codificar(id + ":" + secreto)}});
    VERIFICAR_IGUAL(conSecreto.estado, 200);
}

PRUEBA(http_sin_autenticacion_rechaza_tuneles) {
    Servidor s;
    OpcionesHttp o;
    SolicitudHttp pedido;
    pedido.metodo = "POST";
    pedido.ruta = "/mcp";
    pedido.cuerpo = json({{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/list"}}).dump();
    pedido.encabezados = {{"content-type", "application/json"}, {"host", "127.0.0.1:8765"}};
    VERIFICAR_IGUAL(procesarHttp(s, o, pedido).estado, 200);
    // Lo que llega por cloudflared o ngrok trae encabezados de proxy.
    auto tunel = pedido;
    tunel.encabezados["x-forwarded-for"] = "203.0.113.7";
    VERIFICAR_IGUAL(procesarHttp(s, o, tunel).estado, 403);
    auto conHost = pedido;
    conHost.encabezados["host"] = "algo.trycloudflare.com";
    VERIFICAR_IGUAL(procesarHttp(s, o, conHost).estado, 403);
    // Con token fijo si se acepta.
    o.token = "token-fijo";
    tunel.encabezados["authorization"] = "Bearer token-fijo";
    VERIFICAR_IGUAL(procesarHttp(s, o, tunel).estado, 200);
}

PRUEBA(http_url_base_desde_encabezados) {
    OpcionesHttp o;
    SolicitudHttp s;
    s.encabezados = {{"host", "abc.trycloudflare.com"}, {"x-forwarded-proto", "https"}};
    VERIFICAR_IGUAL(urlBase(o, s), std::string("https://abc.trycloudflare.com"));
    s.encabezados = {{"host", "127.0.0.1:8765"}, {"x-forwarded-host", "abc.ngrok-free.app"}, {"x-forwarded-proto", "https"}};
    VERIFICAR_IGUAL(urlBase(o, s), std::string("https://abc.ngrok-free.app"));
    o.urlPublica = "https://fija.example/";
    VERIFICAR_IGUAL(urlBase(o, s), std::string("https://fija.example"));
}
