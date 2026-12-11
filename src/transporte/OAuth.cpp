#include "transporte/OAuth.h"

#include <algorithm>
#include <chrono>

#include "util/Cripto.h"
#include "util/Texto.h"

namespace funshi::mcp::transporte {

namespace {

constexpr std::int64_t kVidaCodigo = 300;              // 5 minutos
constexpr std::int64_t kVidaAcceso = 3600;             // 1 hora
constexpr std::int64_t kVidaRefresco = 30 * 24 * 3600; // 30 dias
constexpr std::size_t kMaxTokens = 2000;
constexpr std::size_t kMaxCodigos = 500;
constexpr std::size_t kRegistrosPorHora = 60;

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

std::string recortar(const std::string& s) {
    const auto a = s.find_first_not_of(" \t");
    if (a == std::string::npos) return {};
    const auto b = s.find_last_not_of(" \t");
    return s.substr(a, b - a + 1);
}

std::string conParametros(const std::string& uri, const std::vector<std::pair<std::string, std::string>>& params) {
    std::string r = uri;
    char sep = uri.find('?') == std::string::npos ? '?' : '&';
    for (const auto& [k, v] : params) {
        if (v.empty()) continue;
        r += sep;
        r += k + "=" + texto::uriCodificar(v);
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

// Los clientes conocidos: si la redireccion va a otro lado, la pagina avisa.
bool clienteConocido(const std::string& redireccion) {
    std::string ignorado;
    if (esLoopbackHttp(redireccion, ignorado)) return true;
    const std::string host = texto::minusculas(hostDe(redireccion));
    return texto::empiezaCon(redireccion, "https://") &&
           (host == "claude.ai" || host == "chatgpt.com" || host == "chat.openai.com");
}

bool redireccionValida(const auth::ClienteOAuth& c, const std::string& uri) {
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

std::string textoEspera(std::int64_t segundos) {
    if (segundos < 90) return std::to_string(segundos) + " segundos";
    return std::to_string((segundos + 59) / 60) + " minutos";
}

bool pasoConocido(const std::string& paso) {
    return paso == "entrar" || paso == "registrar" || paso == "olvido" || paso == "restablecer";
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

std::string origenDeSolicitud(const SolicitudHttp& s) {
    // Cloudflare pisa CF-Connecting-IP con la IP real. Si no, la ultima entrada
    // de X-Forwarded-For es la que agrego el tunel (las anteriores las puede
    // inventar cualquiera).
    std::string ip = recortar(encabezado(s, "cf-connecting-ip"));
    if (ip.empty()) {
        const std::string xff = encabezado(s, "x-forwarded-for");
        const auto coma = xff.rfind(',');
        ip = recortar(coma == std::string::npos ? xff : xff.substr(coma + 1));
    }
    if (ip.empty()) return "local";
    if (ip.size() > 45 || ip.find_first_not_of("0123456789abcdefABCDEF.:[]") != std::string::npos) return "desconocido";
    return texto::minusculas(ip);
}

bool recursoDeEsteServidor(const std::string& recurso, const std::string& base) {
    if (recurso.empty()) return true;
    std::string r = texto::minusculas(recurso);
    while (!r.empty() && r.back() == '/') r.pop_back();
    const std::string b = texto::minusculas(base);
    return r == b || r == b + "/mcp";
}

Autorizacion::Autorizacion(auth::Cuentas& cuentas, auth::ColaCorreo* correo)
    : cuentas_(cuentas), correo_(correo), reloj_([] {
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
        return emitirToken(s, base);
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
    for (auto it = accesos_.begin(); it != accesos_.end();) it = it->second.vence <= t ? accesos_.erase(it) : std::next(it);
    for (auto it = codigos_.begin(); it != codigos_.end();) it = it->second.vence <= t ? codigos_.erase(it) : std::next(it);
    while (accesos_.size() >= kMaxTokens) accesos_.erase(accesos_.begin());
    while (codigos_.size() >= kMaxCodigos) codigos_.erase(codigos_.begin());
    registros_.erase(std::remove_if(registros_.begin(), registros_.end(), [&](std::int64_t x) { return x <= t - 3600; }),
                     registros_.end());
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
    auth::ClienteOAuth c;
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
    // El registro es abierto (asi lo piden los clientes); se limita cuantos
    // por hora para que nadie desplace a los clientes que estan en uso.
    if (registros_.size() >= kRegistrosPorHora) {
        return errorOAuth(429, "temporarily_unavailable", "Demasiados registros de clientes; proba en un rato");
    }
    registros_.push_back(ahora());
    c.id = "funshi-" + cripto::token(16);
    std::string secreto;
    if (metodo != "none") {
        secreto = cripto::token(32);
        c.secretoSha = auth::Cuentas::sha(secreto);
    }
    const std::string nombre = pedido.value("client_name", std::string());
    c.nombre = texto::esUtf8Valido(nombre) ? nombre.substr(0, 100) : std::string();
    if (!texto::esUtf8Valido(c.nombre)) c.nombre.clear();  // por si el corte partio un caracter
    c.creado = ahora();
    cuentas_.guardarCliente(c);

    json r = {{"client_id", c.id},
              {"client_id_issued_at", c.creado},
              {"redirect_uris", c.redirecciones},
              {"grant_types", {"authorization_code", "refresh_token"}},
              {"response_types", {"code"}},
              {"token_endpoint_auth_method", metodo},
              {"scope", kAlcance}};
    if (!c.nombre.empty()) r["client_name"] = c.nombre;
    if (!secreto.empty()) {
        r["client_secret"] = secreto;
        r["client_secret_expires_at"] = 0;
    }
    return jsonRespuesta(201, r);
}

RespuestaHttp Autorizacion::pagina(const std::map<std::string, std::string>& p, const auth::ClienteOAuth& c,
                                   const Vista& v) const {
    const std::string redireccion = valor(p, "redirect_uri");
    std::string ocultos;
    for (const char* campo : {"response_type", "client_id", "redirect_uri", "state", "scope", "code_challenge",
                              "code_challenge_method", "resource"}) {
        ocultos += "<input type=\"hidden\" name=\"" + std::string(campo) + "\" value=\"" + escaparHtml(valor(p, campo)) + "\">\n";
    }
    ocultos += "<input type=\"hidden\" name=\"paso\" value=\"" + escaparHtml(v.paso) + "\">\n";
    const std::string correo = escaparHtml(v.correo);
    auto campoCorreo = [&](bool foco) {
        return "<label for=\"correo\">Correo</label><input id=\"correo\" type=\"email\" name=\"correo\" value=\"" + correo +
               "\" autocomplete=\"username\" maxlength=\"254\"" + (foco ? " autofocus" : "") + ">";
    };
    auto campoClaveNueva = [] {
        return std::string(
            "<label for=\"clave\">Clave nueva (al menos 12 caracteres; puede ser una frase)</label>"
            "<input id=\"clave\" type=\"password\" name=\"clave\" autocomplete=\"new-password\" maxlength=\"256\">"
            "<label for=\"clave2\">Repet&iacute; la clave</label>"
            "<input id=\"clave2\" type=\"password\" name=\"clave2\" autocomplete=\"new-password\" maxlength=\"256\">");
    };
    auto boton = [](const std::string& nombre, const std::string& valorBoton, const std::string& texto, bool principal) {
        return "<button type=\"submit\" name=\"" + nombre + "\" value=\"" + valorBoton + "\"" +
               (principal ? " class=\"principal\"" : "") + ">" + texto + "</button>";
    };
    const bool focoEnCorreo = v.correo.empty();

    std::string titulo, cuerpo;
    if (v.paso == "registrar") {
        titulo = "Primera vez: eleg&iacute; tu clave";
        cuerpo = "<p>Escrib&iacute; tu correo, el c&oacute;digo de invitaci&oacute;n que te pas&oacute; quien administra "
                 "este servidor y la clave que quieras usar de ahora en m&aacute;s.</p>" +
                 campoCorreo(focoEnCorreo) +
                 "<label for=\"codigo\">C&oacute;digo de invitaci&oacute;n</label>"
                 "<input id=\"codigo\" name=\"codigo\" autocomplete=\"one-time-code\" maxlength=\"64\"" +
                 std::string(focoEnCorreo ? "" : " autofocus") + ">" + campoClaveNueva() +
                 "<div>" + boton("accion", "enviar", "Crear clave y autorizar", true) +
                 boton("ir", "entrar", "Ya tengo clave", false) + boton("accion", "cancelar", "Cancelar", false) + "</div>";
    } else if (v.paso == "olvido") {
        titulo = "Me olvid&eacute; la clave";
        cuerpo = "<p>Te mandamos un c&oacute;digo de 8 d&iacute;gitos al correo de tu cuenta. Con ese c&oacute;digo "
                 "eleg&iacute;s una clave nueva y se cierran las sesiones abiertas.</p>" +
                 campoCorreo(true) + "<div>" + boton("accion", "enviar", "Mandarme el c&oacute;digo", true) +
                 boton("ir", "restablecer", "Ya tengo un c&oacute;digo", false) + boton("ir", "entrar", "Volver", false) +
                 "</div>";
    } else if (v.paso == "restablecer") {
        titulo = "Eleg&iacute; una clave nueva";
        cuerpo = campoCorreo(focoEnCorreo) +
                 "<label for=\"codigo\">C&oacute;digo que lleg&oacute; por correo</label>"
                 "<input id=\"codigo\" name=\"codigo\" inputmode=\"numeric\" autocomplete=\"one-time-code\" maxlength=\"16\"" +
                 std::string(focoEnCorreo ? "" : " autofocus") + ">" + campoClaveNueva() + "<div>" +
                 boton("accion", "enviar", "Cambiar la clave", true) + boton("ir", "olvido", "Pedir otro c&oacute;digo", false) +
                 boton("ir", "entrar", "Volver", false) + "</div>";
    } else {
        titulo = "Entr&aacute; para autorizar";
        cuerpo = campoCorreo(focoEnCorreo) +
                 "<label for=\"clave\">Clave</label><input id=\"clave\" type=\"password\" name=\"clave\" "
                 "autocomplete=\"current-password\" maxlength=\"256\"" +
                 std::string(focoEnCorreo ? "" : " autofocus") + ">" + "<div>" +
                 boton("accion", "enviar", "Entrar y autorizar", true) + boton("accion", "cancelar", "Cancelar", false) +
                 "</div><div class=\"secundario\">" +
                 boton("ir", "registrar", "Es mi primera vez (tengo un c&oacute;digo de invitaci&oacute;n)", false) +
                 boton("ir", "olvido", "Me olvid&eacute; la clave", false) + "</div>";
    }

    std::string html =
        "<!DOCTYPE html><html lang=\"es\"><head><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        "<title>FunshiEngine MCP</title>"
        "<style>body{font-family:system-ui,sans-serif;max-width:32rem;margin:3rem auto;padding:0 1rem;line-height:1.5}"
        "label{display:block;margin-top:.8rem}"
        "input{width:100%;padding:.6rem;font-size:1rem;box-sizing:border-box}"
        "button{padding:.6rem 1rem;font-size:1rem;margin:.8rem .5rem 0 0}"
        "button.principal{font-weight:600}.secundario button{font-size:.9rem}"
        ".error{color:#b00020}.aviso{color:#1b5e20}.ojo{background:#fff3cd;padding:.6rem;border-radius:4px}"
        "code{background:#eee;padding:.1rem .3rem;border-radius:3px}</style></head><body>"
        "<h1>" + titulo + "</h1>"
        "<p><strong>" + escaparHtml(c.nombre.empty() ? std::string("Una aplicaci\xc3\xb3n") : c.nombre) +
        "</strong> quiere usar el servidor MCP de FunshiEngine: ver y modificar tus proyectos y generar assets. "
        "Despu&eacute;s vas a volver a <code>" + escaparHtml(hostDe(redireccion)) + "</code>.</p>";
    if (!clienteConocido(redireccion)) {
        html += "<p class=\"ojo\">Esta conexi&oacute;n no vuelve a Claude ni a ChatGPT. Segu&iacute; solo si vos la "
                "iniciaste y reconoc&eacute;s esa direcci&oacute;n.</p>";
    }
    if (!v.aviso.empty()) html += "<p class=\"aviso\">" + escaparHtml(v.aviso) + "</p>";
    if (!v.error.empty()) html += "<p class=\"error\">" + escaparHtml(v.error) + "</p>";
    html += "<form method=\"post\" action=\"/authorize\">\n" + ocultos + cuerpo + "</form></body></html>";
    RespuestaHttp r;
    r.estado = v.estado;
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
    const auto cliente = cuentas_.cliente(valor(p, "client_id"));
    if (!cliente) return errorOAuth(400, "invalid_client", "client_id desconocido; registra el cliente de nuevo");
    const auth::ClienteOAuth& c = *cliente;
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
    const std::string recurso = valor(p, "resource");
    if (!recursoDeEsteServidor(recurso, base)) {
        return volverConError("invalid_target", "resource no es este servidor: " + base + "/mcp");
    }

    Vista v;
    v.correo = auth::Cuentas::normalizarCorreo(valor(p, "correo")).substr(0, 254);
    if (s.metodo == "GET") return pagina(p, c, v);

    if (valor(p, "accion") == "cancelar") return volverConError("access_denied", "La persona cancelo");
    const std::string ir = valor(p, "ir");
    if (pasoConocido(ir)) {
        v.paso = ir;
        return pagina(p, c, v);
    }
    v.paso = pasoConocido(valor(p, "paso")) ? valor(p, "paso") : std::string("entrar");

    const std::string origen = origenDeSolicitud(s);
    const std::string porOrigen = "ip:" + origen;
    const std::string porCorreo = "correo:" + v.correo;
    const std::string pedidosDeCorreo = "olvido:" + origen;
    const auto t = ahora();
    const std::int64_t espera =
        v.paso == "olvido" ? limites_.espera(pedidosDeCorreo, t)
                           : std::max(limites_.espera(porOrigen, t), v.correo.empty() ? 0 : limites_.espera(porCorreo, t));
    if (espera > 0) {
        v.error = "Hubo demasiados intentos fallidos. Esper\xc3\xa1 " + textoEspera(espera) + " y prob\xc3\xa1 de nuevo.";
        v.estado = 429;
        return pagina(p, c, v);
    }
    auto fallo = [&](const std::string& mensaje, int codigo) {
        limites_.fallo(porOrigen, t);
        if (!v.correo.empty()) limites_.fallo(porCorreo, t);
        v.error = mensaje;
        v.estado = codigo;
        return pagina(p, c, v);
    };
    auto claveNuevaConProblema = [&]() -> std::string {
        if (valor(p, "clave") != valor(p, "clave2")) return "Las dos claves no son iguales.";
        return auth::Cuentas::problemaDeClave(valor(p, "clave"), v.correo);
    };

    std::optional<auth::Identidad> identidad;
    if (v.paso == "entrar") {
        identidad = cuentas_.entrar(v.correo, valor(p, "clave"));
        if (!identidad) return fallo("El correo o la clave no son correctos.", 401);
    } else if (v.paso == "registrar") {
        const std::string problema = claveNuevaConProblema();
        if (!problema.empty()) {
            v.error = problema;
            v.estado = 400;
            return pagina(p, c, v);
        }
        auth::Identidad nueva;
        std::string error;
        if (!cuentas_.completarInvitacion(v.correo, valor(p, "codigo"), valor(p, "clave"), t, nueva, error)) {
            return fallo(error, 401);
        }
        identidad = nueva;
    } else if (v.paso == "olvido") {
        // Cada pedido cuenta como intento: frena a quien quiera llenar de
        // correos una casilla ajena.
        limites_.fallo(pedidosDeCorreo, t);
        if (!correo_) {
            v.error = "Este servidor no tiene configurado el env\xc3\xado de correos. Pedile a quien lo administra "
                      "que te restablezca la clave; te va a dar un c\xc3\xb3" "digo nuevo para elegirla.";
            v.estado = 503;
            return pagina(p, c, v);
        }
        if (!auth::Cuentas::correoValido(v.correo)) {
            v.error = "Escrib\xc3\xad un correo v\xc3\xa1lido.";
            v.estado = 400;
            return pagina(p, c, v);
        }
        if (const auto codigo = cuentas_.pedirRecuperacion(v.correo, t)) {
            auth::Mensaje m;
            m.para = v.correo;
            m.asunto = "Tu c\xc3\xb3" "digo para cambiar la clave de FunshiEngine MCP";
            m.cuerpo = "Pediste cambiar la clave de tu cuenta en el servidor FunshiEngine MCP de " + hostDe(base) +
                       ".\n\nC\xc3\xb3" "digo: " + *codigo +
                       "\n\nVence en 15 minutos. Escribilo en la p\xc3\xa1gina donde lo pediste.\n\n"
                       "Si no fuiste vos, ignor\xc3\xa1 este correo: tu clave sigue igual.\n";
            correo_->encolar(std::move(m));
        }
        // La misma respuesta exista o no la cuenta.
        v.paso = "restablecer";
        v.aviso = "Si ese correo tiene una cuenta, te mandamos un c\xc3\xb3" "digo de 8 d\xc3\xad" "gitos. "
                  "Vence en 15 minutos. Revis\xc3\xa1 tambi\xc3\xa9n la carpeta de spam.";
        return pagina(p, c, v);
    } else {  // restablecer
        const std::string problema = claveNuevaConProblema();
        if (!problema.empty()) {
            v.error = problema;
            v.estado = 400;
            return pagina(p, c, v);
        }
        std::string error;
        if (!cuentas_.recuperar(v.correo, valor(p, "codigo"), valor(p, "clave"), t, error)) return fallo(error, 401);
        limites_.acierto(porCorreo);
        // Sin entrar automaticamente: la persona vuelve a escribir la clave.
        v.paso = "entrar";
        v.aviso = "Listo, cambiaste la clave y se cerraron las sesiones abiertas. Entr\xc3\xa1 con la clave nueva.";
        return pagina(p, c, v);
    }

    limites_.acierto(porOrigen);
    limites_.acierto(porCorreo);
    limpiar();
    Codigo codigo;
    codigo.cliente = c.id;
    codigo.redireccion = redireccion;
    codigo.desafioPkce = valor(p, "code_challenge");
    codigo.recurso = recurso;
    codigo.cuenta = identidad->cuenta;
    codigo.generacion = identidad->generacion;
    codigo.vence = t + kVidaCodigo;
    const std::string id = cripto::token(32);
    codigos_[auth::Cuentas::sha(id)] = codigo;
    return redirigir(conParametros(redireccion, {{"code", id}, {"state", estado}, {"iss", base}}));
}

json Autorizacion::parDeTokens(const std::string& cliente, const std::string& recurso, const auth::Identidad& id,
                               const std::string& familia) {
    limpiar();
    const auto t = ahora();
    const std::string acceso = cripto::token(32);
    const std::string refresco = cripto::token(32);
    accesos_[auth::Cuentas::sha(acceso)] = {cliente, recurso, id.cuenta, id.generacion, t + kVidaAcceso};
    auth::Refresco r;
    r.sha = auth::Cuentas::sha(refresco);
    r.cuenta = id.cuenta;
    r.cliente = cliente;
    r.recurso = recurso;
    r.familia = familia.empty() ? cripto::token(12) : familia;
    r.generacion = id.generacion;
    r.vence = t + kVidaRefresco;
    cuentas_.guardarRefresco(r, t);
    return {{"access_token", acceso},
            {"token_type", "Bearer"},
            {"expires_in", kVidaAcceso},
            {"refresh_token", refresco},
            {"scope", kAlcance}};
}

RespuestaHttp Autorizacion::emitirToken(const SolicitudHttp& s, const std::string& base) {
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
    const auto cliente = cuentas_.cliente(clienteId);
    if (!cliente) return errorOAuth(401, "invalid_client", "Cliente desconocido");
    const auth::ClienteOAuth& c = *cliente;
    if (!c.secretoSha.empty() && !cripto::iguales(auth::Cuentas::sha(secreto), c.secretoSha)) {
        return errorOAuth(401, "invalid_client", "Secreto incorrecto");
    }
    const std::string recursoPedido = valor(p, "resource");
    if (!recursoDeEsteServidor(recursoPedido, base)) {
        return errorOAuth(400, "invalid_target", "resource no es este servidor");
    }

    const std::string tipo = valor(p, "grant_type");
    if (tipo == "authorization_code") {
        const auto cod = codigos_.find(auth::Cuentas::sha(valor(p, "code")));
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
        const auto id = cuentas_.identidad(codigo.cuenta, codigo.generacion);
        if (!id) return errorOAuth(400, "invalid_grant", "La cuenta ya no esta activa");
        const std::string recurso = codigo.recurso.empty() ? recursoPedido : codigo.recurso;
        return jsonRespuesta(200, parDeTokens(c.id, recurso, *id, ""));
    }
    if (tipo == "refresh_token") {
        auth::Refresco r;
        switch (cuentas_.usarRefresco(valor(p, "refresh_token"), c.id, ahora(), r)) {
            case auth::UsoRefresco::Reusado:
                return errorOAuth(400, "invalid_grant",
                                  "Ese token de refresco ya se habia usado: por seguridad se cerro esa sesion. "
                                  "Volve a conectar el cliente.");
            case auth::UsoRefresco::Invalido:
                return errorOAuth(400, "invalid_grant", "El token de refresco no es valido");
            case auth::UsoRefresco::Ok:
                break;
        }
        const auto id = cuentas_.identidad(r.cuenta, r.generacion);
        if (!id) return errorOAuth(400, "invalid_grant", "La sesion se cerro");
        return jsonRespuesta(200, parDeTokens(c.id, r.recurso, *id, r.familia));
    }
    return errorOAuth(400, "unsupported_grant_type", "Solo authorization_code y refresh_token");
}

std::optional<auth::Identidad> Autorizacion::identidadDeToken(const std::string& token, const std::string& base) {
    if (token.empty() || token.size() > 512) return std::nullopt;
    if (texto::empiezaCon(token, "fmcp_")) return cuentas_.identidadDeTokenPersonal(token);
    Acceso a;
    {
        std::lock_guard<std::mutex> bloqueo(mutex_);
        const auto it = accesos_.find(auth::Cuentas::sha(token));
        if (it == accesos_.end() || it->second.vence <= ahora()) return std::nullopt;
        a = it->second;
    }
    if (!recursoDeEsteServidor(a.recurso, base)) return std::nullopt;
    return cuentas_.identidad(a.cuenta, a.generacion);
}

}  // namespace funshi::mcp::transporte
