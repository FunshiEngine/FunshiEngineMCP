#include "transporte/Http.h"

#include <algorithm>
#include <cstring>
#include <iostream>

#include "transporte/OAuth.h"
#include "util/Texto.h"

namespace funshi::mcp::transporte {

namespace {

constexpr std::size_t kMaxEncabezados = 64u * 1024u;
constexpr std::size_t kMaxCuerpo = 8u * 1024u * 1024u;
constexpr int kTimeoutMs = 10000;

const char* textoEstado(int estado) {
    switch (estado) {
        case 100: return "Continue";
        case 200: return "OK";
        case 201: return "Created";
        case 202: return "Accepted";
        case 302: return "Found";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 411: return "Length Required";
        case 413: return "Payload Too Large";
        case 415: return "Unsupported Media Type";
        case 429: return "Too Many Requests";
        case 431: return "Request Header Fields Too Large";
        default: return "Internal Server Error";
    }
}

std::string recortar(const std::string& s) {
    const auto a = s.find_first_not_of(" \t");
    if (a == std::string::npos) return {};
    const auto b = s.find_last_not_of(" \t");
    return s.substr(a, b - a + 1);
}

std::string encabezado(const SolicitudHttp& s, const std::string& nombre) {
    const auto it = s.encabezados.find(nombre);
    return it == s.encabezados.end() ? std::string() : it->second;
}

RespuestaHttp jsonRpc(int estado, const json& cuerpo) {
    RespuestaHttp r;
    r.estado = estado;
    r.encabezados["Content-Type"] = "application/json";
    r.cuerpo = serializar(cuerpo);
    return r;
}

RespuestaHttp textoPlano(int estado, const std::string& texto) {
    RespuestaHttp r;
    r.estado = estado;
    r.encabezados["Content-Type"] = "text/plain; charset=utf-8";
    r.cuerpo = texto + "\n";
    return r;
}

bool iguales(const std::string& a, const std::string& b) {
    // Comparacion en tiempo constante para el token.
    unsigned char diferencia = a.size() == b.size() ? 0 : 1;
    const std::size_t n = std::max(a.size(), b.size());
    for (std::size_t i = 0; i < n; ++i) {
        const unsigned char x = i < a.size() ? static_cast<unsigned char>(a[i]) : 0;
        const unsigned char y = i < b.size() ? static_cast<unsigned char>(b[i]) : 0;
        diferencia |= static_cast<unsigned char>(x ^ y);
    }
    return diferencia == 0;
}

// Host de un Origin "http://host:puerto" (sin corchetes para IPv6).
bool origenLocal(const std::string& origen) {
    const auto sep = origen.find("://");
    if (sep == std::string::npos) return false;
    const std::string esquema = texto::minusculas(origen.substr(0, sep));
    if (esquema != "http" && esquema != "https") return false;
    std::string resto = origen.substr(sep + 3);
    if (resto.find('/') != std::string::npos || resto.find('@') != std::string::npos) return false;
    std::string host;
    if (!resto.empty() && resto[0] == '[') {
        const auto cierre = resto.find(']');
        if (cierre == std::string::npos) return false;
        host = resto.substr(1, cierre - 1);
        resto = resto.substr(cierre + 1);
        if (!resto.empty() && resto[0] != ':') return false;
    } else {
        const auto dosPuntos = resto.find(':');
        host = resto.substr(0, dosPuntos);
        resto = dosPuntos == std::string::npos ? std::string() : resto.substr(dosPuntos);
    }
    if (!resto.empty()) {
        if (resto.size() < 2 || resto.find_first_not_of("0123456789", 1) != std::string::npos) return false;
    }
    host = texto::minusculas(host);
    return host == "localhost" || host == "127.0.0.1" || host == "::1";
}

bool origenPermitido(const OpcionesHttp& o, const std::string& origen) {
    if (origenLocal(origen)) return true;
    return std::find(o.origenesPermitidos.begin(), o.origenesPermitidos.end(), origen) != o.origenesPermitidos.end();
}

RespuestaHttp errorEncabezado(const json& id, const std::string& mensaje) {
    return jsonRpc(400, respuestaError(id, codigos::kEncabezadosNoCoinciden, mensaje));
}

}  // namespace

std::string decodificarEncabezadoMcp(const std::string& valor) {
    const std::string inicio = "=?base64?";
    const std::string fin = "?=";
    if (valor.size() >= inicio.size() + fin.size() && texto::empiezaCon(valor, inicio) && texto::terminaCon(valor, fin)) {
        const auto decodificado =
            texto::base64Decodificar(valor.substr(inicio.size(), valor.size() - inicio.size() - fin.size()));
        if (decodificado) return *decodificado;
    }
    return valor;
}

std::string urlBase(const OpcionesHttp& opciones, const SolicitudHttp& s) {
    if (!opciones.urlPublica.empty()) {
        std::string u = opciones.urlPublica;
        while (!u.empty() && u.back() == '/') u.pop_back();
        return u;
    }
    std::string host = recortar(encabezado(s, "x-forwarded-host"));
    host = recortar(host.substr(0, host.find(',')));
    if (host.empty()) host = recortar(encabezado(s, "host"));
    if (host.empty() || host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-:[]") !=
                            std::string::npos) {
        host = "127.0.0.1:" + std::to_string(opciones.puerto);
    }
    std::string esquema = texto::minusculas(recortar(encabezado(s, "x-forwarded-proto")));
    esquema = esquema.substr(0, esquema.find(','));
    if (esquema != "https") esquema = "http";
    return esquema + "://" + texto::minusculas(host);
}

bool vieneDeAfuera(const SolicitudHttp& s) {
    for (const char* h : {"x-forwarded-for", "x-forwarded-host", "x-forwarded-proto", "forwarded", "x-real-ip",
                          "cf-connecting-ip", "cf-ray", "true-client-ip"}) {
        if (s.encabezados.count(h)) return true;
    }
    std::string host = texto::minusculas(recortar(encabezado(s, "host")));
    if (host.empty()) return false;
    if (host[0] == '[') {
        host = host.substr(1, host.find(']') == std::string::npos ? std::string::npos : host.find(']') - 1);
    } else {
        host = host.substr(0, host.find(':'));
    }
    return !(host == "localhost" || host == "127.0.0.1" || host == "::1");
}

RespuestaHttp procesarHttp(Servidor& servidor, const OpcionesHttp& opciones, const SolicitudHttp& s, Autorizacion* oauth) {
    std::string ruta = s.ruta;
    const auto q = ruta.find('?');
    if (q != std::string::npos) ruta = ruta.substr(0, q);
    const bool conOAuth = opciones.oauth && oauth != nullptr;
    const bool conAutenticacion = conOAuth || !opciones.token.empty();
    const std::string base = urlBase(opciones, s);

    if (conOAuth) {
        if (auto r = oauth->atender(s, ruta, base)) return *r;
    }
    if (ruta != "/mcp") return textoPlano(404, "No encontrado. El endpoint MCP es /mcp");

    if (!conAutenticacion) {
        // Sin autenticacion el servidor es solo para esta maquina: se rechaza lo
        // que llega por un tunel o proxy, y los Origin de otros sitios (DNS
        // rebinding desde una pagina web).
        if (vieneDeAfuera(s)) {
            return textoPlano(403, "Esta solicitud llego por un tunel o proxy y el servidor no tiene autenticacion. "
                                   "Arranca FunshiMCP con --oauth (o --token) para exponerlo.");
        }
        const std::string origen = encabezado(s, "origin");
        if (!origen.empty() && !origenPermitido(opciones, origen)) {
            return textoPlano(403, "Origin no permitido: " + origen);
        }
    } else {
        const std::string auth = encabezado(s, "authorization");
        const std::string prefijo = "bearer ";
        std::string presentado;
        if (auth.size() > prefijo.size() && texto::minusculas(auth.substr(0, prefijo.size())) == prefijo) {
            presentado = recortar(auth.substr(prefijo.size()));
        }
        const bool valido = !presentado.empty() &&
                            ((!opciones.token.empty() && iguales(presentado, opciones.token)) ||
                             (conOAuth && oauth->tokenValido(presentado)));
        if (!valido) {
            RespuestaHttp r = textoPlano(401, "Falta el token de acceso o no es valido");
            r.encabezados["WWW-Authenticate"] = conOAuth ? Autorizacion::desafio(base, !presentado.empty())
                                                         : std::string("Bearer realm=\"FunshiEngine MCP\"");
            return r;
        }
        const std::string origen = encabezado(s, "origin");
        if (!origen.empty() && !origenPermitido(opciones, origen) && !conOAuth) {
            return textoPlano(403, "Origin no permitido: " + origen);
        }
    }
    if (s.metodo != "POST") {
        // Sin sesiones ni stream de servidor: GET y DELETE no aplican.
        RespuestaHttp r = textoPlano(405, "Solo se acepta POST");
        r.encabezados["Allow"] = "POST";
        return r;
    }
    const std::string tipo = texto::minusculas(encabezado(s, "content-type"));
    if (tipo.find("application/json") == std::string::npos) {
        return textoPlano(415, "El cuerpo debe ser application/json");
    }

    json mensaje;
    try {
        mensaje = json::parse(s.cuerpo);
    } catch (const json::parse_error& e) {
        return jsonRpc(400, respuestaError(nullptr, codigos::kErrorDeParseo, std::string("JSON invalido: ") + e.what()));
    }
    if (mensaje.is_array()) {
        return jsonRpc(400, respuestaError(nullptr, codigos::kSolicitudInvalida, "Este servidor no acepta lotes (batch) JSON-RPC"));
    }
    const bool esSolicitud = mensaje.is_object() && mensaje.contains("method") && mensaje.contains("id");
    if (!esSolicitud) {
        EstadoConexion estado;
        const auto r = servidor.procesar(mensaje, estado);
        if (!r) {
            RespuestaHttp vacia;
            vacia.estado = 202;
            return vacia;
        }
        return jsonRpc(400, *r);
    }

    const json id = mensaje["id"];
    const std::string versionCuerpo = Servidor::versionModernaDe(mensaje);
    const std::string versionEncabezado = recortar(encabezado(s, "mcp-protocol-version"));
    const std::string metodo = mensaje["method"].is_string() ? mensaje["method"].get<std::string>() : std::string();
    EstadoConexion estado;

    if (!versionCuerpo.empty()) {
        if (versionEncabezado != versionCuerpo) {
            return errorEncabezado(id, "El encabezado MCP-Protocol-Version ('" + versionEncabezado +
                                           "') no coincide con params._meta ('" + versionCuerpo + "')");
        }
        if (recortar(encabezado(s, "mcp-method")) != metodo) {
            return errorEncabezado(id, "El encabezado Mcp-Method no coincide con el metodo '" + metodo + "'");
        }
        const json params = mensaje.value("params", json::object());
        std::string nombre;
        bool llevaNombre = false;
        if (metodo == "tools/call" || metodo == "prompts/get") {
            llevaNombre = true;
            if (params.is_object() && params.contains("name") && params["name"].is_string()) nombre = params["name"];
        } else if (metodo == "resources/read") {
            llevaNombre = true;
            if (params.is_object() && params.contains("uri") && params["uri"].is_string()) nombre = params["uri"];
        }
        if (llevaNombre && decodificarEncabezadoMcp(recortar(encabezado(s, "mcp-name"))) != nombre) {
            return errorEncabezado(id, "El encabezado Mcp-Name no coincide con '" + nombre + "'");
        }
    } else if (!versionEncabezado.empty()) {
        if (esVersionLegacy(versionEncabezado)) {
            estado.versionLegacy = versionEncabezado;
        } else if (esVersionModerna(versionEncabezado)) {
            return errorEncabezado(id, "MCP-Protocol-Version " + versionEncabezado +
                                           " pide params._meta con la version de protocolo");
        } else {
            json soportadas = versionesModernas();
            for (const auto& v : versionesLegacy()) soportadas.push_back(v);
            return jsonRpc(400, respuestaError(id, codigos::kVersionNoSoportada,
                                               "Version de protocolo no soportada: " + versionEncabezado,
                                               {{"supported", soportadas}, {"requested", versionEncabezado}}));
        }
    }

    const auto respuesta = servidor.procesar(mensaje, estado);
    if (!respuesta) {
        RespuestaHttp vacia;
        vacia.estado = 202;
        return vacia;
    }
    int estadoHttp = 200;
    if (respuesta->contains("error")) {
        const int codigo = (*respuesta)["error"].value("code", 0);
        if (codigo == codigos::kMetodoNoEncontrado && !versionCuerpo.empty()) {
            estadoHttp = 404;
        } else if (codigo == codigos::kVersionNoSoportada || codigo == codigos::kEncabezadosNoCoinciden ||
                   codigo == codigos::kSolicitudInvalida || codigo == codigos::kErrorDeParseo) {
            estadoHttp = 400;
        }
    }
    return jsonRpc(estadoHttp, *respuesta);
}

std::string serializarRespuesta(const RespuestaHttp& r) {
    std::string salida = "HTTP/1.1 " + std::to_string(r.estado) + " " + textoEstado(r.estado) + "\r\n";
    for (const auto& [nombre, valor] : r.encabezados) salida += nombre + ": " + valor + "\r\n";
    salida += "Content-Length: " + std::to_string(r.cuerpo.size()) + "\r\n";
    salida += "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
    salida += r.cuerpo;
    return salida;
}

ServidorHttp::ServidorHttp(Servidor& servidor, OpcionesHttp opciones)
    : servidor_(servidor), opciones_(std::move(opciones)) {
    if (opciones_.oauth) oauth_ = std::make_unique<Autorizacion>(opciones_.clave);
}

ServidorHttp::~ServidorHttp() {
    if (escucha_ != sockets::kInvalido) sockets::cerrar(escucha_);
}

bool ServidorHttp::iniciar(std::string& error) {
    if (!sockets::iniciar()) {
        error = "No se pudo iniciar la red";
        return false;
    }
    escucha_ = sockets::escuchar(opciones_.host, opciones_.puerto, puertoReal_, error);
    if (escucha_ == sockets::kInvalido) return false;
    activo_ = true;
    return true;
}

void ServidorHttp::atender() {
    while (activo_) {
        const sockets::Socket cliente = sockets::aceptar(escucha_, 200);
        if (cliente == sockets::kInvalido) continue;
        try {
            atenderConexion(cliente);
        } catch (const std::exception& e) {
            std::cerr << "[FunshiMCP] error atendiendo una conexion: " << e.what() << "\n";
        }
        sockets::cerrar(cliente);
    }
}

void ServidorHttp::atenderConexion(sockets::Socket cliente) {
    sockets::fijarTimeout(cliente, kTimeoutMs);
    auto responder = [&](const RespuestaHttp& r) { sockets::enviarTodo(cliente, serializarRespuesta(r)); };

    std::string datos;
    char buffer[16384];
    std::size_t finEncabezados = std::string::npos;
    while (finEncabezados == std::string::npos) {
        const int n = sockets::recibir(cliente, buffer, sizeof(buffer));
        if (n <= 0) return;
        datos.append(buffer, static_cast<std::size_t>(n));
        finEncabezados = datos.find("\r\n\r\n");
        if (finEncabezados == std::string::npos && datos.size() > kMaxEncabezados) {
            responder(textoPlano(431, "Encabezados demasiado grandes"));
            return;
        }
    }

    SolicitudHttp s;
    {
        const std::string cabeza = datos.substr(0, finEncabezados);
        std::size_t pos = cabeza.find("\r\n");
        const std::string primera = cabeza.substr(0, pos);
        const auto e1 = primera.find(' ');
        const auto e2 = primera.find(' ', e1 == std::string::npos ? e1 : e1 + 1);
        if (e1 == std::string::npos || e2 == std::string::npos) {
            responder(textoPlano(400, "Linea de solicitud invalida"));
            return;
        }
        s.metodo = primera.substr(0, e1);
        s.ruta = primera.substr(e1 + 1, e2 - e1 - 1);
        while (pos != std::string::npos) {
            const std::size_t inicio = pos + 2;
            pos = cabeza.find("\r\n", inicio);
            const std::string linea = cabeza.substr(inicio, pos == std::string::npos ? std::string::npos : pos - inicio);
            const auto dosPuntos = linea.find(':');
            if (dosPuntos == std::string::npos) continue;
            s.encabezados[texto::minusculas(recortar(linea.substr(0, dosPuntos)))] = recortar(linea.substr(dosPuntos + 1));
        }
    }

    std::size_t largo = 0;
    if (s.metodo == "POST") {
        if (s.encabezados.count("transfer-encoding")) {
            responder(textoPlano(411, "Se necesita Content-Length (no se acepta chunked)"));
            return;
        }
        const std::string cl = encabezado(s, "content-length");
        if (cl.empty() || cl.find_first_not_of("0123456789") != std::string::npos || cl.size() > 12) {
            responder(textoPlano(411, "Falta Content-Length"));
            return;
        }
        largo = static_cast<std::size_t>(std::stoull(cl));
        if (largo > kMaxCuerpo) {
            responder(textoPlano(413, "Cuerpo demasiado grande"));
            return;
        }
        if (texto::minusculas(encabezado(s, "expect")) == "100-continue") {
            sockets::enviarTodo(cliente, "HTTP/1.1 100 Continue\r\n\r\n");
        }
    }
    s.cuerpo = datos.substr(finEncabezados + 4);
    while (s.cuerpo.size() < largo) {
        const int n = sockets::recibir(cliente, buffer, sizeof(buffer));
        if (n <= 0) return;
        s.cuerpo.append(buffer, static_cast<std::size_t>(n));
    }
    if (s.cuerpo.size() > largo) s.cuerpo.resize(largo);

    responder(procesarHttp(servidor_, opciones_, s, oauth_.get()));
}

}  // namespace funshi::mcp::transporte
