// OAuth integrado del modo HTTP: el flujo que hacen claude.ai y ChatGPT
// (descubrimiento, registro dinamico, autorizacion con PKCE, tokens), la pagina
// con cuentas (entrar, primera vez, olvide la clave) y el rechazo de
// solicitudes por tunel cuando no hay autenticacion.
#include "Pruebas.h"

#include <chrono>
#include <ctime>
#include <mutex>
#include <thread>

#include "transporte/Http.h"
#include "transporte/OAuth.h"
#include "auth/Cuentas.h"
#include "util/Cripto.h"
#include "util/Texto.h"

using namespace funshi::mcp;
using namespace funshi::mcp::transporte;
using pruebas::json;

namespace {

const std::string kBase = "https://ejemplo.trycloudflare.com";
const std::string kCorreo = "ana@ejemplo.com";
const std::string kClave = "una clave de prueba larga";
const std::string kRedireccion = "https://claude.ai/api/mcp/auth_callback";
// Verificador y desafio S256 (calculado aparte con hashlib de Python).
const std::string kVerificador = "funshi-verificador-de-prueba-0123456789abcdef";
const std::string kDesafio = "g_6m268B1jtPZ2eUyV7ec69VR6THuaGP_b6BkPKouM0";

// Fallos en Argon2/en la invitacion detienen la prueba enseguida.
std::unique_ptr<auth::Cuentas> cuentasConAna() {
    auto c = auth::Cuentas::enMemoria();
    std::string codigo, error;
    if (!c->invitar(kCorreo, false, 1000, codigo, error)) pruebas::fallo(__FILE__, __LINE__, error);
    auth::Identidad id;
    if (!c->completarInvitacion(kCorreo, codigo, kClave, 1000, id, error)) pruebas::fallo(__FILE__, __LINE__, error);
    return c;
}

// Guarda los correos en vez de mandarlos.
struct Buzon {
    std::mutex mutex;
    std::vector<auth::Mensaje> mensajes;
    // Espera (hasta 5 s) a que la cola mande `n` correos.
    bool esperar(std::size_t n) {
        for (int i = 0; i < 500; ++i) {
            {
                std::lock_guard<std::mutex> b(mutex);
                if (mensajes.size() >= n) return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }
};

class EnviadorFalso : public auth::Enviador {
public:
    explicit EnviadorFalso(std::shared_ptr<Buzon> b) : buzon_(std::move(b)) {}
    bool enviar(const auth::Mensaje& m, std::string&) override {
        std::lock_guard<std::mutex> b(buzon_->mutex);
        buzon_->mensajes.push_back(m);
        return true;
    }
    std::string descripcion() const override { return "falso"; }

private:
    std::shared_ptr<Buzon> buzon_;
};

struct Entorno {
    Servidor servidor;
    Servidor lectura{OpcionesServidor{true}};
    OpcionesHttp opciones;
    std::unique_ptr<auth::Cuentas> cuentas = cuentasConAna();
    std::shared_ptr<Buzon> buzon = std::make_shared<Buzon>();
    std::unique_ptr<auth::ColaCorreo> cola;
    Autorizacion oauth;
    explicit Entorno(bool conCorreo = false)
        : cola(conCorreo ? std::make_unique<auth::ColaCorreo>(std::make_unique<EnviadorFalso>(buzon)) : nullptr),
          oauth(*cuentas, cola.get()) {
        opciones.oauth = true;
        opciones.urlPublica = kBase;
        opciones.servidorLectura = &lectura;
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
    static std::string parametros(const std::string& cliente, const std::string& redireccion = kRedireccion) {
        return "response_type=code&client_id=" + cliente + "&redirect_uri=" + texto::uriCodificar(redireccion) +
               "&state=xyz&scope=funshi&code_challenge=" + kDesafio + "&code_challenge_method=S256&resource=" +
               texto::uriCodificar(kBase + "/mcp");
    }
    std::string formularioAutorizar(const std::string& cliente, const std::string& clave, const std::string& redireccion = kRedireccion,
                                    const std::string& correo = kCorreo) {
        return parametros(cliente, redireccion) + "&paso=entrar&accion=enviar&correo=" + texto::uriCodificar(correo) +
               "&clave=" + texto::uriCodificar(clave);
    }
    // Codigo de autorizacion (despues de entrar con la clave correcta).
    std::string codigo(const std::string& cliente, const std::string& redireccion = kRedireccion,
                       const std::string& correo = kCorreo, const std::string& clave = kClave) {
        const RespuestaHttp r = pedir("POST", "/authorize", formularioAutorizar(cliente, clave, redireccion, correo),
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
    RespuestaHttp formulario(const std::string& cliente, const std::string& campos) {
        return pedir("POST", "/authorize", parametros(cliente) + "&" + campos,
                     {{"content-type", "application/x-www-form-urlencoded"}});
    }
    json tokensDe(const std::string& cliente, const std::string& codigoAutorizacion) {
        const RespuestaHttp t = token("grant_type=authorization_code&code=" + codigoAutorizacion + "&client_id=" + cliente +
                                      "&code_verifier=" + kVerificador);
        if (t.estado != 200) pruebas::fallo(__FILE__, __LINE__, "token: " + t.cuerpo);
        return json::parse(t.cuerpo);
    }
    RespuestaHttp refrescar(const std::string& cliente, const std::string& refresco) {
        return token("grant_type=refresh_token&refresh_token=" + refresco + "&client_id=" + cliente);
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
    VERIFICAR(r.cuerpo.find("no son correctos") != std::string::npos);
    // Correo que no existe: la misma respuesta.
    r = e.pedir("POST", "/authorize", e.formularioAutorizar(cliente, kClave, kRedireccion, "nadie@ejemplo.com"));
    VERIFICAR_IGUAL(r.estado, 401);
    VERIFICAR(r.cuerpo.find("no son correctos") != std::string::npos);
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
    cancelar.replace(cancelar.find("accion=enviar"), 13, "accion=cancelar");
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
    for (int i = 0; i < auth::Limites::kLibres; ++i) {
        VERIFICAR_IGUAL(e.pedir("POST", "/authorize", e.formularioAutorizar(cliente, "mala-mala-mala")).estado, 401);
    }
    // En espera: ni la clave correcta entra.
    VERIFICAR_IGUAL(e.pedir("POST", "/authorize", e.formularioAutorizar(cliente, kClave)).estado, 429);
    reloj += auth::Limites::kEsperaInicial + 1;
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
    // Con una cuenta y su token personal si se acepta.
    auto cuentas = cuentasConAna();
    Autorizacion oauth(*cuentas, nullptr);
    std::string token, error;
    VERIFICAR(cuentas->crearTokenPersonal(kCorreo, "prueba", 2000, token, error));
    o.oauth = true;
    tunel.encabezados["authorization"] = "Bearer " + token;
    VERIFICAR_IGUAL(procesarHttp(s, o, tunel, &oauth).estado, 200);
    tunel.encabezados["authorization"] = "Bearer fmcp_inventado";
    VERIFICAR_IGUAL(procesarHttp(s, o, tunel, &oauth).estado, 401);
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

namespace {

std::string codigoDeRedireccion(const RespuestaHttp& r) {
    const auto it = r.encabezados.find("Location");
    if (r.estado != 302 || it == r.encabezados.end()) return {};
    const auto q = parsearFormulario(it->second.substr(it->second.find('?') + 1));
    const auto c = q.find("code");
    return c == q.end() ? std::string() : c->second;
}

std::string uri(const std::string& s) { return texto::uriCodificar(s); }

// Los 8 digitos del correo de recuperacion.
std::string codigoDelCorreo(const auth::Mensaje& m) {
    const auto p = m.cuerpo.find(": ", m.cuerpo.find("digo"));
    return p == std::string::npos ? std::string() : m.cuerpo.substr(p + 2, 8);
}

std::size_t herramientas(const RespuestaHttp& r) { return json::parse(r.cuerpo)["result"]["tools"].size(); }

}  // namespace

PRUEBA(oauth_primera_vez_con_invitacion) {
    Entorno e;
    std::string invitacion, error;
    // La pagina usa el reloj real: la invitacion se crea ahora.
    VERIFICAR(e.cuentas->invitar("Beto@Ejemplo.com", false, static_cast<std::int64_t>(std::time(nullptr)), invitacion, error));
    const std::string cliente = e.registrar();
    // Navegar a "primera vez" muestra el formulario con el codigo.
    RespuestaHttp r = e.formulario(cliente, "paso=entrar&ir=registrar");
    VERIFICAR_IGUAL(r.estado, 200);
    VERIFICAR(r.cuerpo.find("name=\"codigo\"") != std::string::npos);
    VERIFICAR(r.cuerpo.find("value=\"registrar\"") != std::string::npos);
    const std::string base = "paso=registrar&accion=enviar&correo=" + uri("beto@ejemplo.com") + "&codigo=" + uri(invitacion);
    // Las dos claves tienen que coincidir y la clave tiene que ser larga.
    VERIFICAR_IGUAL(e.formulario(cliente, base + "&clave=" + uri("otra clave muy larga") + "&clave2=" + uri("distinta clave larga")).estado, 400);
    VERIFICAR_IGUAL(e.formulario(cliente, base + "&clave=corta&clave2=corta").estado, 400);
    // Codigo equivocado.
    VERIFICAR_IGUAL(e.formulario(cliente, "paso=registrar&accion=enviar&correo=beto%40ejemplo.com&codigo=ABCD-EFGH-IJKL-MNOP-QRST&clave=" +
                                              uri("la clave de beto 2026") + "&clave2=" + uri("la clave de beto 2026")).estado,
                    401);
    // Todo bien: vuelve al cliente con un codigo de autorizacion.
    const std::string codigo = codigoDeRedireccion(
        e.formulario(cliente, base + "&clave=" + uri("la clave de beto 2026") + "&clave2=" + uri("la clave de beto 2026")));
    VERIFICAR(!codigo.empty());
    VERIFICAR_IGUAL(e.llamarMcp(e.tokensDe(cliente, codigo)["access_token"]).estado, 200);
    // La invitacion es de un solo uso; despues se entra con la clave.
    VERIFICAR_IGUAL(e.formulario(cliente, base + "&clave=" + uri("otra clave de beto 26") + "&clave2=" + uri("otra clave de beto 26")).estado, 401);
    VERIFICAR(!e.codigo(cliente, kRedireccion, "beto@ejemplo.com", "la clave de beto 2026").empty());
}

PRUEBA(oauth_olvide_la_clave) {
    Entorno e(true);
    const std::string cliente = e.registrar();
    const json antes = e.tokensDe(cliente, e.codigo(cliente));
    // Para un correo sin cuenta la respuesta es la misma, y no sale ningun correo.
    RespuestaHttp sinCuenta = e.formulario(cliente, "paso=olvido&accion=enviar&correo=" + uri("nadie@ejemplo.com"));
    RespuestaHttp conCuenta = e.formulario(cliente, "paso=olvido&accion=enviar&correo=" + uri(kCorreo));
    VERIFICAR_IGUAL(sinCuenta.estado, 200);
    VERIFICAR_IGUAL(conCuenta.estado, 200);
    VERIFICAR(conCuenta.cuerpo.find("Si ese correo tiene una cuenta") != std::string::npos);
    const auto quitarCorreo = [](std::string t, const std::string& correo) {
        for (auto p = t.find(correo); p != std::string::npos; p = t.find(correo)) t.erase(p, correo.size());
        return t;
    };
    VERIFICAR(quitarCorreo(sinCuenta.cuerpo, "nadie@ejemplo.com") == quitarCorreo(conCuenta.cuerpo, kCorreo));
    VERIFICAR(e.buzon->esperar(1));
    std::string codigo;
    {
        std::lock_guard<std::mutex> b(e.buzon->mutex);
        VERIFICAR_IGUAL(e.buzon->mensajes.size(), static_cast<std::size_t>(1));
        VERIFICAR_IGUAL(e.buzon->mensajes[0].para, kCorreo);
        codigo = codigoDelCorreo(e.buzon->mensajes[0]);
    }
    VERIFICAR_IGUAL(codigo.size(), static_cast<std::size_t>(8));
    VERIFICAR(codigo.find_first_not_of("0123456789") == std::string::npos);

    const std::string nueva = "mi clave nueva de verdad";
    const std::string campos = "paso=restablecer&accion=enviar&correo=" + uri(kCorreo) + "&clave=" + uri(nueva) + "&clave2=" + uri(nueva);
    VERIFICAR_IGUAL(e.formulario(cliente, campos + "&codigo=" + (codigo == "00000000" ? "11111111" : "00000000")).estado, 401);
    RespuestaHttp listo = e.formulario(cliente, campos + "&codigo=" + codigo);
    VERIFICAR_IGUAL(listo.estado, 200);
    VERIFICAR(listo.cuerpo.find("Listo") != std::string::npos);
    // No entra sola: vuelve a "entrar". El codigo no sirve dos veces.
    VERIFICAR(listo.cuerpo.find("value=\"entrar\"") != std::string::npos);
    VERIFICAR_IGUAL(e.formulario(cliente, campos + "&codigo=" + codigo).estado, 401);
    // Las sesiones de antes se cerraron.
    VERIFICAR_IGUAL(e.llamarMcp(antes["access_token"]).estado, 401);
    VERIFICAR_IGUAL(e.refrescar(cliente, antes["refresh_token"]).estado, 400);
    // La clave vieja ya no entra; la nueva si.
    VERIFICAR_IGUAL(e.pedir("POST", "/authorize", e.formularioAutorizar(cliente, kClave)).estado, 401);
    VERIFICAR(!e.codigo(cliente, kRedireccion, kCorreo, nueva).empty());
}

PRUEBA(oauth_olvide_la_clave_sin_correo) {
    Entorno e;  // sin correo configurado
    const std::string cliente = e.registrar();
    RespuestaHttp r = e.formulario(cliente, "paso=olvido&accion=enviar&correo=" + uri(kCorreo));
    VERIFICAR_IGUAL(r.estado, 503);
    VERIFICAR(r.cuerpo.find("administra") != std::string::npos);
}

PRUEBA(oauth_refresco_reusado_cierra_la_sesion) {
    Entorno e;
    const std::string cliente = e.registrar();
    const json t1 = e.tokensDe(cliente, e.codigo(cliente));
    RespuestaHttp r2 = e.refrescar(cliente, t1["refresh_token"]);
    VERIFICAR_IGUAL(r2.estado, 200);
    const json t2 = json::parse(r2.cuerpo);
    // Alguien usa el refresco viejo: se cierra toda esa sesion, tambien el nuevo.
    VERIFICAR_IGUAL(e.refrescar(cliente, t1["refresh_token"]).estado, 400);
    VERIFICAR_IGUAL(e.refrescar(cliente, t2["refresh_token"]).estado, 400);
    // Otra sesion de la misma cuenta sigue viva.
    const json otra = e.tokensDe(cliente, e.codigo(cliente));
    VERIFICAR_IGUAL(e.refrescar(cliente, otra["refresh_token"]).estado, 200);
    // El refresco es de un cliente: otro no lo puede usar.
    const std::string intruso = e.registrar();
    const json t3 = e.tokensDe(cliente, e.codigo(cliente));
    VERIFICAR_IGUAL(e.refrescar(intruso, t3["refresh_token"]).estado, 400);
}

PRUEBA(oauth_token_atado_al_servidor) {
    Entorno e;
    const std::string cliente = e.registrar();
    const json t = e.tokensDe(cliente, e.codigo(cliente));
    VERIFICAR_IGUAL(e.llamarMcp(t["access_token"]).estado, 200);
    // El mismo token presentado a otro servidor (otra URL publica) no sirve.
    e.opciones.urlPublica = "https://otro.example";
    VERIFICAR_IGUAL(e.llamarMcp(t["access_token"]).estado, 401);
    e.opciones.urlPublica = kBase;
    // Pedir un token para otro recurso: error que vuelve al cliente.
    RespuestaHttp r = e.pedir("GET", "/authorize?response_type=code&client_id=" + cliente + "&redirect_uri=" + uri(kRedireccion) +
                                         "&code_challenge=" + kDesafio + "&code_challenge_method=S256&resource=" +
                                         uri("https://otro.example/mcp"));
    VERIFICAR_IGUAL(r.estado, 302);
    VERIFICAR(r.encabezados["Location"].find("error=invalid_target") != std::string::npos);
}

PRUEBA(oauth_cerrar_sesiones_y_quitar) {
    Entorno e;
    const std::string cliente = e.registrar();
    const json t = e.tokensDe(cliente, e.codigo(cliente));
    std::string personal, error;
    VERIFICAR(e.cuentas->crearTokenPersonal(kCorreo, "prueba", 2000, personal, error));
    VERIFICAR_IGUAL(e.llamarMcp(personal).estado, 200);
    VERIFICAR_IGUAL(e.cuentas->cerrarSesiones(kCorreo), 1);
    VERIFICAR_IGUAL(e.llamarMcp(t["access_token"]).estado, 401);
    VERIFICAR_IGUAL(e.llamarMcp(personal).estado, 401);
    VERIFICAR_IGUAL(e.refrescar(cliente, t["refresh_token"]).estado, 400);
    // La clave sigue sirviendo; despues de quitar la cuenta, no.
    const json t2 = e.tokensDe(cliente, e.codigo(cliente));
    VERIFICAR(e.cuentas->quitar(kCorreo, error));
    VERIFICAR_IGUAL(e.llamarMcp(t2["access_token"]).estado, 401);
    VERIFICAR_IGUAL(e.pedir("POST", "/authorize", e.formularioAutorizar(cliente, kClave)).estado, 401);
}

PRUEBA(oauth_cuenta_de_solo_lectura) {
    Entorno e;
    std::string invitacion, error, token, tokenAna;
    VERIFICAR(e.cuentas->invitar("lector@ejemplo.com", true, 1000, invitacion, error));
    auth::Identidad id;
    VERIFICAR(e.cuentas->completarInvitacion("lector@ejemplo.com", invitacion, "la clave del lector", 1000, id, error));
    VERIFICAR(id.soloLectura);
    VERIFICAR(e.cuentas->crearTokenPersonal("lector@ejemplo.com", "prueba", 1000, token, error));
    VERIFICAR(e.cuentas->crearTokenPersonal(kCorreo, "prueba", 1000, tokenAna, error));
    const std::size_t lector = herramientas(e.llamarMcp(token));
    const std::size_t completa = herramientas(e.llamarMcp(tokenAna));
    VERIFICAR(lector > 0);
    VERIFICAR(lector < completa);
    // Sin servidor de solo lectura, esa cuenta no entra.
    e.opciones.servidorLectura = nullptr;
    VERIFICAR_IGUAL(e.llamarMcp(token).estado, 403);
}

PRUEBA(oauth_pagina_avisa_cliente_desconocido) {
    Entorno e;
    const std::string conocido = e.registrar();
    const std::string raro = e.registrar({{"redirect_uris", {"https://app.example/cb"}}});
    const std::string aviso = "no vuelve a Claude ni a ChatGPT";
    RespuestaHttp a = e.formulario(conocido, "ir=entrar");
    VERIFICAR(a.cuerpo.find(aviso) == std::string::npos);
    RespuestaHttp b = e.pedir("GET", "/authorize?" + Entorno::parametros(raro, "https://app.example/cb"));
    VERIFICAR_IGUAL(b.estado, 200);
    VERIFICAR(b.cuerpo.find(aviso) != std::string::npos);
    VERIFICAR(b.cuerpo.find("app.example") != std::string::npos);
}
