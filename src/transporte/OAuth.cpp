#include "transporte/OAuth.h"

#include <chrono>

#include "util/Cripto.h"
#include "util/Texto.h"

namespace funshi::mcp::transporte {

namespace {

constexpr std::int64_t kVidaCodigo = 300;              // 5 minutos
constexpr std::int64_t kVidaAcceso = 3600;             // 1 hora
constexpr std::int64_t kVidaRefresco = 30 * 24 * 3600; // 30 dias
constexpr std::size_t kMaxClientes = 200;
constexpr std::size_t kMaxTokens = 2000;

RespuestaHttp jsonRespuesta(int estado, const json& cuerpo) {
    RespuestaHttp r;
    r.estado = estado;
    r.encabezados["Content-Type"] = "application/json";
    r.encabezados["Pragma"] = "no-cache";
    r.cuerpo = cuerpo.dump(-1, ' ', false, json::error_handler_t::replace);
    return r;
}

RespuestaHttp errorOAuth(int estado, const std::string& codigo, const std::string& descripcion) {
    return jsonRespuesta(estado, {{"error", codigo}, {"error_description", descripcion}});
}

std::string valor(const std::map<std::string, std::string>& m, const std::string& clave) {
    const auto it = m.find(clave);
    return it == m.end() ? std::string() : it->second;
}

std::string encabezado(const SolicitudHttp& s, const std::string& nombre) {
    const auto it = s.encabezados.find(nombre);
    return it == s.encabezados.end() ? std::string() : it->second;
}

std::string codificarQuery(const std::string& texto) { return texto::uriCodificar(texto); }

std::string conParametros(const std::string& uri, const std::vector<std::pair<std::string, std::string>>& params) {
    std::string r = uri;
    char sep = uri.find('?') == std::string::npos ? '?' : '&';
    for (const auto& [k, v] : params) {
        if (v.empty()) continue;
        r += sep;
        r += k + "=" + codificarQuery(v);
        sep = '&';
    }
    return r;
}

RespuestaHttp redirigir(const std::string& destino) {
    RespuestaHttp r;
    r.estado = 302;
    r.encabezados["Location"] = destino;
    return r;
}

bool esLoopbackHttp(const std::string& uri, std::string& sinPuerto) {
    for (const char* host : {"http://127.0.0.1", "http://localhost", "http://[::1]"}) {
        const std::string h = host;
        if (!texto::empiezaCon(uri, h)) continue;
        std::string resto = uri.substr(h.size());
        if (!resto.empty() && resto[0] == ':') {
            const auto fin = resto.find_first_not_of("0123456789", 1);
            resto = fin == std::string::npos ? std::string() : resto.substr(fin);
        }
        if (!resto.empty() && resto[0] != '/' && resto[0] != '?') return false;
        sinPuerto = h + resto;
        return true;
    }
    return false;
}

// https a cualquier host, http solo a la propia maquina, o un esquema propio de
// una app de escritorio (cursor://, vscode://...). Nunca javascript:, data:...
bool redireccionAceptable(const std::string& uri) {
    if (uri.empty() || uri.size() > 2000) return false;
    for (char c : uri) {
        if (static_cast<unsigned char>(c) <= 0x20 || c == '"' || c == '<' || c == '>' || c == '\\') return false;
    }
    if (uri.find('#') != std::string::npos) return false;
    if (texto::empiezaCon(uri, "https://")) return uri.size() > 8;
    std::string ignorado;
    if (esLoopbackHttp(uri, ignorado)) return true;
    const auto dosPuntos = uri.find(':');
    if (dosPuntos == std::string::npos || dosPuntos == 0) return false;
    const std::string esquema = texto::minusculas(uri.substr(0, dosPuntos));
    if (esquema.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789+.-") != std::string::npos) return false;
    for (const char* malo : {"http", "javascript", "data", "file", "vbscript", "blob", "about", "ftp", "ws", "wss"}) {
        if (esquema == malo) return false;
    }
    return true;
}

std::string hostDe(const std::string& uri) {
    const auto sep = uri.find("://");
    std::string resto = sep == std::string::npos ? uri.substr(uri.find(':') + 1) : uri.substr(sep + 3);
    return resto.substr(0, resto.find_first_of("/?"));
}

}  // namespace

std::map<std::string, std::string> parsearFormulario(const std::string& texto) {
    std::map<std::string, std::string> r;
    std::size_t i = 0;
    while (i <= texto.size()) {
        const std::size_t fin = std::min(texto.find('&', i), texto.size());
        const std::string par = texto.substr(i, fin - i);
        if (!par.empty()) {
            const auto igual = par.find('=');
            std::string k = par.substr(0, igual);
            std::string v = igual == std::string::npos ? std::string() : par.substr(igual + 1);
            for (auto* s : {&k, &v}) {
                for (char& c : *s) {
                    if (c == '+') c = ' ';
                }
                *s = texto::uriDecodificar(*s).value_or(std::string());
            }
            if (!k.empty() && !r.count(k)) r[k] = v;
        }
        i = fin + 1;
    }
    return r;
}

std::string escaparHtml(const std::string& t) {
    std::string r;
    for (char c : t) {
        switch (c) {
            case '&': r += "&amp;"; break;
            case '<': r += "&lt;"; break;
            case '>': r += "&gt;"; break;
            case '"': r += "&quot;"; break;
            case '\'': r += "&#39;"; break;
            default: r += c;
        }
    }
    return r;
}

Autorizacion::Autorizacion(std::string clave)
    : clave_(std::move(clave)), reloj_([] {
          return static_cast<std::int64_t>(std::chrono::duration_cast<std::chrono::seconds>(
                                                std::chrono::system_clock::now().time_since_epoch())
                                                .count());
      }) {}

std::string Autorizacion::desafio(const std::string& base, bool tokenInvalido) {
    std::string d = "Bearer resource_metadata=\"" + base + "/.well-known/oauth-protected-resource/mcp\", scope=\"" +
                    kAlcance + "\"";
    if (tokenInvalido) d += ", error=\"invalid_token\"";
    return d;
}

std::optional<RespuestaHttp> Autorizacion::atender(const SolicitudHttp& s, const std::string& ruta, const std::string& base) {
    std::lock_guard<std::mutex> bloqueo(mutex_);
    if (ruta == "/.well-known/oauth-protected-resource" || ruta == "/.well-known/oauth-protected-resource/mcp") {
        return metadatosRecurso(base);
    }
    if (texto::empiezaCon(ruta, "/.well-known/oauth-authorization-server") ||
        texto::empiezaCon(ruta, "/.well-known/openid-configuration")) {
        return metadatosServidor(base);
    }
    if (ruta == "/register") {
        if (s.metodo != "POST") return errorOAuth(405, "invalid_request", "Usa POST");
        return registrar(s);
    }
    if (ruta == "/authorize") return autorizar(s, base);
    if (ruta == "/token") {
        if (s.metodo != "POST") return errorOAuth(405, "invalid_request", "Usa POST");
        return emitirToken(s);
    }
    return std::nullopt;
}

RespuestaHttp Autorizacion::metadatosRecurso(const std::string& base) const {
    return jsonRespuesta(200, {{"resource", base + "/mcp"},
                               {"authorization_servers", {base}},
                               {"scopes_supported", {kAlcance}},
                               {"bearer_methods_supported", {"header"}},
                               {"resource_name", "FunshiEngine MCP"}});
}

RespuestaHttp Autorizacion::metadatosServidor(const std::string& base) const {
    return jsonRespuesta(200, {{"issuer", base},
                               {"authorization_endpoint", base + "/authorize"},
                               {"token_endpoint", base + "/token"},
                               {"registration_endpoint", base + "/register"},
                               {"response_types_supported", {"code"}},
                               {"response_modes_supported", {"query"}},
                               {"grant_types_supported", {"authorization_code", "refresh_token"}},
                               {"code_challenge_methods_supported", {"S256"}},
                               {"token_endpoint_auth_methods_supported", {"none", "client_secret_post", "client_secret_basic"}},
                               {"scopes_supported", {kAlcance}},
                               {"authorization_response_iss_parameter_supported", true}});
}

void Autorizacion::limpiar() {
    const auto t = ahora();
    for (auto* m : {&accesos_, &refrescos_}) {
        for (auto it = m->begin(); it != m->end();) it = it->second.vence <= t ? m->erase(it) : std::next(it);
    }
    for (auto it = codigos_.begin(); it != codigos_.end();) it = it->second.vence <= t ? codigos_.erase(it) : std::next(it);
    while (clientes_.size() >= kMaxClientes) {
        auto viejo = clientes_.begin();
        for (auto it = clientes_.begin(); it != clientes_.end(); ++it) {
            if (it->second.creado < viejo->second.creado) viejo = it;
        }
        clientes_.erase(viejo);
    }
}

RespuestaHttp Autorizacion::registrar(const SolicitudHttp& s) {
    json pedido;
    try {
        pedido = json::parse(s.cuerpo);
    } catch (...) {
        return errorOAuth(400, "invalid_client_metadata", "El cuerpo debe ser JSON");
    }
    if (!pedido.is_object() || !pedido.contains("redirect_uris") || !pedido["redirect_uris"].is_array() ||
        pedido["redirect_uris"].empty() || pedido["redirect_uris"].size() > 10) {
        return errorOAuth(400, "invalid_redirect_uri", "Falta redirect_uris");
    }
    Cliente c;
    for (const auto& u : pedido["redirect_uris"]) {
        if (!u.is_string() || !redireccionAceptable(u.get<std::string>())) {
            return errorOAuth(400, "invalid_redirect_uri", "redirect_uri no permitida: " + (u.is_string() ? u.get<std::string>() : u.dump()));
        }
        c.redirecciones.push_back(u.get<std::string>());
    }
    if (pedido.contains("grant_types") && pedido["grant_types"].is_array()) {
        for (const auto& g : pedido["grant_types"]) {
            if (g != "authorization_code" && g != "refresh_token") {
                return errorOAuth(400, "invalid_client_metadata", "grant_type no soportado: " + g.dump());
            }
        }
    }
    const std::string metodo = pedido.value("token_endpoint_auth_method", std::string("none"));
    if (metodo != "none" && metodo != "client_secret_post" && metodo != "client_secret_basic") {
        return errorOAuth(400, "invalid_client_metadata", "token_endpoint_auth_method no soportado: " + metodo);
    }
    limpiar();
    c.id = "funshi-" + cripto::token(16);
    if (metodo != "none") c.secreto = cripto::token(32);
    const std::string nombre = pedido.value("client_name", std::string());
    c.nombre = texto::esUtf8Valido(nombre) ? nombre.substr(0, 100) : std::string();
    c.creado = ahora();
    clientes_[c.id] = c;

    json r = {{"client_id", c.id},
              {"client_id_issued_at", c.creado},
              {"redirect_uris", c.redirecciones},
              {"grant_types", {"authorization_code", "refresh_token"}},
              {"response_types", {"code"}},
              {"token_endpoint_auth_method", metodo},
              {"scope", kAlcance}};
    if (!c.nombre.empty()) r["client_name"] = c.nombre;
    if (!c.secreto.empty()) {
        r["client_secret"] = c.secreto;
        r["client_secret_expires_at"] = 0;
    }
    return jsonRespuesta(201, r);
}

bool Autorizacion::redireccionValida(const Cliente& c, const std::string& uri) const {
    std::string pedidaSinPuerto;
    const bool pedidaLoopback = esLoopbackHttp(uri, pedidaSinPuerto);
    for (const auto& r : c.redirecciones) {
        if (r == uri) return true;
        // Las apps nativas (Claude Code) usan un puerto distinto en cada
        // sesion: en loopback se compara sin el puerto (RFC 8252 7.3).
        std::string registradaSinPuerto;
        if (pedidaLoopback && esLoopbackHttp(r, registradaSinPuerto) && registradaSinPuerto == pedidaSinPuerto) return true;
    }
    return false;
}

RespuestaHttp Autorizacion::pagina(const std::map<std::string, std::string>& p, const Cliente& c, const std::string& error,
                                   int estado) const {
    const std::string redireccion = valor(p, "redirect_uri");
    std::string ocultos;
    for (const char* campo : {"response_type", "client_id", "redirect_uri", "state", "scope", "code_challenge",
                              "code_challenge_method", "resource"}) {
        ocultos += "<input type=\"hidden\" name=\"" + std::string(campo) + "\" value=\"" + escaparHtml(valor(p, campo)) + "\">\n";
    }
    std::string html =
        "<!DOCTYPE html><html lang=\"es\"><head><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        "<title>FunshiEngine MCP: autorizar acceso</title>"
        "<style>body{font-family:system-ui,sans-serif;max-width:32rem;margin:3rem auto;padding:0 1rem;line-height:1.5}"
        "input[type=password]{width:100%;padding:.6rem;font-size:1rem;box-sizing:border-box}"
        "button{padding:.6rem 1.2rem;font-size:1rem;margin:.8rem .5rem 0 0}.error{color:#b00020}"
        "code{background:#eee;padding:.1rem .3rem;border-radius:3px}</style></head><body>"
        "<h1>Autorizar acceso a FunshiEngine</h1>"
        "<p><strong>" + escaparHtml(c.nombre.empty() ? std::string("Una aplicacion") : c.nombre) +
        "</strong> quiere usar el servidor MCP de FunshiEngine de esta computadora: ver y modificar tus proyectos "
        "y generar assets.</p>"
        "<p>Despues de autorizar, vas a volver a <code>" + escaparHtml(hostDe(redireccion)) + "</code>. "
        "Si no reconoces esa direccion, cancela.</p>";
    if (!error.empty()) html += "<p class=\"error\">" + escaparHtml(error) + "</p>";
    html += "<form method=\"post\" action=\"/authorize\">\n" + ocultos +
            "<label for=\"clave\">Clave de acceso (la muestra FunshiMCP al arrancar)</label>"
            "<input id=\"clave\" type=\"password\" name=\"clave\" autocomplete=\"current-password\" autofocus>"
            "<button type=\"submit\" name=\"accion\" value=\"permitir\">Autorizar</button>"
            "<button type=\"submit\" name=\"accion\" value=\"cancelar\">Cancelar</button>"
            "</form></body></html>";
    RespuestaHttp r;
    r.estado = estado;
    r.encabezados["Content-Type"] = "text/html; charset=utf-8";
    r.encabezados["X-Frame-Options"] = "DENY";
    // Sin form-action: algunos navegadores lo aplican tambien a la redireccion
    // final, que puede ir a una app de escritorio (cursor://, vscode://...).
    r.encabezados["Content-Security-Policy"] = "default-src 'none'; style-src 'unsafe-inline'; frame-ancestors 'none'";
    r.encabezados["Referrer-Policy"] = "no-referrer";
    r.cuerpo = html;
    return r;
}

RespuestaHttp Autorizacion::autorizar(const SolicitudHttp& s, const std::string& base) {
    std::map<std::string, std::string> p;
    if (s.metodo == "GET") {
        const auto q = s.ruta.find('?');
        if (q != std::string::npos) p = parsearFormulario(s.ruta.substr(q + 1));
    } else if (s.metodo == "POST") {
        p = parsearFormulario(s.cuerpo);
    } else {
        return errorOAuth(405, "invalid_request", "Usa GET o POST");
    }

    // Sin cliente o redireccion validos no se redirige a ningun lado.
    const auto it = clientes_.find(valor(p, "client_id"));
    if (it == clientes_.end()) return errorOAuth(400, "invalid_client", "client_id desconocido; registra el cliente de nuevo");
    const Cliente& c = it->second;
    if (valor(p, "redirect_uri").empty() && c.redirecciones.size() == 1) p["redirect_uri"] = c.redirecciones.front();
    const std::string redireccion = valor(p, "redirect_uri");
    if (!redireccionValida(c, redireccion)) return errorOAuth(400, "invalid_request", "redirect_uri no registrada para este cliente");

    const std::string estado = valor(p, "state");
    auto volverConError = [&](const std::string& error, const std::string& descripcion) {
        return redirigir(conParametros(redireccion, {{"error", error}, {"error_description", descripcion}, {"state", estado}, {"iss", base}}));
    };
    if (valor(p, "response_type") != "code") return volverConError("unsupported_response_type", "Solo response_type=code");
    if (valor(p, "code_challenge").size() < 43 || valor(p, "code_challenge_method") != "S256") {
        return volverConError("invalid_request", "Se necesita PKCE con code_challenge_method=S256");
    }
    const std::string alcance = valor(p, "scope");
    if (!alcance.empty()) {
        // Se aceptan alcances extra que pida el cliente (offline_access...),
        // pero el token solo da acceso a "funshi".
        if (alcance.find(kAlcance) == std::string::npos && alcance.find("offline_access") == std::string::npos) {
            return volverConError("invalid_scope", std::string("El unico alcance es ") + kAlcance);
        }
    }

    if (s.metodo == "GET") return pagina(p, c, "", 200);

    if (valor(p, "accion") == "cancelar") return volverConError("access_denied", "La persona cancelo");
    if (bloqueadoHasta_ > ahora()) {
        return pagina(p, c, "Demasiados intentos con una clave equivocada. Espera un minuto y proba de nuevo.", 429);
    }
    if (!cripto::iguales(valor(p, "clave"), clave_)) {
        if (++fallos_ >= kMaxFallos) {
            fallos_ = 0;
            bloqueadoHasta_ = ahora() + kBloqueoSegundos;
        }
        return pagina(p, c, "La clave no es correcta.", 401);
    }
    fallos_ = 0;

    limpiar();
    Codigo codigo;
    codigo.cliente = c.id;
    codigo.redireccion = redireccion;
    codigo.desafioPkce = valor(p, "code_challenge");
    codigo.alcance = kAlcance;
    codigo.recurso = valor(p, "resource");
    codigo.vence = ahora() + kVidaCodigo;
    const std::string id = cripto::token(32);
    codigos_[id] = codigo;
    return redirigir(conParametros(redireccion, {{"code", id}, {"state", estado}, {"iss", base}}));
}

json Autorizacion::parDeTokens(const std::string& cliente, const std::string& alcance) {
    limpiar();
    if (accesos_.size() >= kMaxTokens) accesos_.erase(accesos_.begin());
    if (refrescos_.size() >= kMaxTokens) refrescos_.erase(refrescos_.begin());
    const std::string acceso = cripto::token(32);
    const std::string refresco = cripto::token(32);
    accesos_[acceso] = {cliente, alcance, ahora() + kVidaAcceso};
    refrescos_[refresco] = {cliente, alcance, ahora() + kVidaRefresco};
    return {{"access_token", acceso},
            {"token_type", "Bearer"},
            {"expires_in", kVidaAcceso},
            {"refresh_token", refresco},
            {"scope", alcance}};
}

RespuestaHttp Autorizacion::emitirToken(const SolicitudHttp& s) {
    const auto p = parsearFormulario(s.cuerpo);
    std::string clienteId = valor(p, "client_id");
    std::string secreto = valor(p, "client_secret");
    const std::string auth = encabezado(s, "authorization");
    if (texto::minusculas(auth.substr(0, 6)) == "basic ") {
        const auto decodificado = texto::base64Decodificar(auth.substr(6));
        if (decodificado) {
            const auto dosPuntos = decodificado->find(':');
            clienteId = texto::uriDecodificar(decodificado->substr(0, dosPuntos)).value_or(std::string());
            if (dosPuntos != std::string::npos) {
                secreto = texto::uriDecodificar(decodificado->substr(dosPuntos + 1)).value_or(std::string());
            }
        }
    }
    const auto it = clientes_.find(clienteId);
    if (it == clientes_.end()) return errorOAuth(401, "invalid_client", "Cliente desconocido");
    const Cliente& c = it->second;
    if (!c.secreto.empty() && !cripto::iguales(secreto, c.secreto)) return errorOAuth(401, "invalid_client", "Secreto incorrecto");

    const std::string tipo = valor(p, "grant_type");
    if (tipo == "authorization_code") {
        const auto cod = codigos_.find(valor(p, "code"));
        if (cod == codigos_.end() || cod->second.vence <= ahora()) {
            return errorOAuth(400, "invalid_grant", "El codigo no existe, vencio o ya se uso");
        }
        const Codigo codigo = cod->second;
        codigos_.erase(cod);  // un solo uso
        if (codigo.cliente != c.id) return errorOAuth(400, "invalid_grant", "El codigo es de otro cliente");
        const std::string redireccion = valor(p, "redirect_uri");
        if (!redireccion.empty() && redireccion != codigo.redireccion) {
            return errorOAuth(400, "invalid_grant", "redirect_uri distinta a la de la autorizacion");
        }
        const std::string verificador = valor(p, "code_verifier");
        if (verificador.size() < 43 || verificador.size() > 128 ||
            !cripto::iguales(cripto::base64Url(cripto::sha256(verificador)), codigo.desafioPkce)) {
            return errorOAuth(400, "invalid_grant", "code_verifier no coincide con el code_challenge");
        }
        return jsonRespuesta(200, parDeTokens(c.id, codigo.alcance));
    }
    if (tipo == "refresh_token") {
        const auto ref = refrescos_.find(valor(p, "refresh_token"));
        if (ref == refrescos_.end() || ref->second.vence <= ahora() || ref->second.cliente != c.id) {
            return errorOAuth(400, "invalid_grant", "El token de refresco no es valido");
        }
        const std::string alcance = ref->second.alcance;
        refrescos_.erase(ref);  // rota: el viejo deja de servir
        return jsonRespuesta(200, parDeTokens(c.id, alcance));
    }
    return errorOAuth(400, "unsupported_grant_type", "Solo authorization_code y refresh_token");
}

bool Autorizacion::tokenValido(const std::string& token) {
    std::lock_guard<std::mutex> bloqueo(mutex_);
    const auto it = accesos_.find(token);
    return it != accesos_.end() && it->second.vence > ahora();
}

}  // namespace funshi::mcp::transporte
