// Servidor de autorizacion OAuth 2.1 integrado al modo HTTP, con cuentas.
//
// Es lo que piden los conectores remotos de claude.ai y de ChatGPT para un
// servidor que no es publico: descubrimiento (RFC 9728 y RFC 8414), registro
// dinamico de clientes (RFC 7591), codigo de autorizacion con PKCE S256,
// recurso atado al token (RFC 8707) y tokens de refresco que rotan.
//
// Cada persona entra con su correo y su clave (ver auth/Cuentas.h). La pagina
// de /authorize tiene cuatro pasos: entrar, primera vez (codigo de invitacion),
// olvide mi clave y restablecer con el codigo que llega por correo.
#ifndef FUNSHI_MCP_TRANSPORTE_OAUTH_H
#define FUNSHI_MCP_TRANSPORTE_OAUTH_H

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "auth/Correo.h"
#include "auth/Cuentas.h"
#include "auth/Limites.h"
#include "transporte/Http.h"

namespace funshi::mcp::transporte {

class Autorizacion {
public:
    // `correo` puede ser nullptr: sin correos, "olvide mi clave" explica que hay
    // que pedirle al administrador que la restablezca.
    Autorizacion(auth::Cuentas& cuentas, auth::ColaCorreo* correo);

    // Atiende las rutas de OAuth (/.well-known/..., /register, /authorize,
    // /token). nullopt si la ruta no es de OAuth. `base` es la URL publica
    // del servidor, sin barra final (por ejemplo https://x.ts.net).
    std::optional<RespuestaHttp> atender(const SolicitudHttp& s, const std::string& ruta, const std::string& base);

    // Quien presenta este token de acceso (OAuth o personal "fmcp_..."), si
    // sigue valido y fue emitido para este servidor.
    std::optional<auth::Identidad> identidadDeToken(const std::string& token, const std::string& base);
    // Valor de WWW-Authenticate para un 401 en /mcp.
    static std::string desafio(const std::string& base, bool tokenInvalido);

    // Para pruebas: reloj en segundos.
    void fijarReloj(std::function<std::int64_t()> reloj) { reloj_ = std::move(reloj); }

    static constexpr const char* kAlcance = "funshi";

private:
    struct Codigo {
        std::string cliente, redireccion, desafioPkce, recurso, cuenta;
        std::uint32_t generacion = 0;
        std::int64_t vence = 0;
    };
    struct Acceso {
        std::string cliente, recurso, cuenta;
        std::uint32_t generacion = 0;
        std::int64_t vence = 0;
    };
    struct Vista {
        std::string paso = "entrar";
        std::string aviso;
        std::string error;
        std::string correo;
        int estado = 200;
    };

    RespuestaHttp metadatosRecurso(const std::string& base) const;
    RespuestaHttp metadatosServidor(const std::string& base) const;
    RespuestaHttp registrar(const SolicitudHttp& s);
    RespuestaHttp autorizar(const SolicitudHttp& s, const std::string& base);
    RespuestaHttp emitirToken(const SolicitudHttp& s, const std::string& base);
    RespuestaHttp pagina(const std::map<std::string, std::string>& p, const auth::ClienteOAuth& c, const Vista& v) const;
    json parDeTokens(const std::string& cliente, const std::string& recurso, const auth::Identidad& id,
                     const std::string& familia);
    void limpiar();
    std::int64_t ahora() const { return reloj_(); }

    auth::Cuentas& cuentas_;
    auth::ColaCorreo* correo_;
    auth::Limites limites_;
    std::function<std::int64_t()> reloj_;
    std::mutex mutex_;
    std::map<std::string, Codigo> codigos_;  // clave: SHA-256 del codigo
    std::map<std::string, Acceso> accesos_;  // clave: SHA-256 del token
    std::vector<std::int64_t> registros_;     // cuando se registro cada cliente (ultima hora)
};

// application/x-www-form-urlencoded (tambien sirve para la query de una URL).
std::map<std::string, std::string> parsearFormulario(const std::string& texto);
std::string escaparHtml(const std::string& texto);
// Para limitar intentos por origen: la IP que agrego el tunel, o "local".
std::string origenDeSolicitud(const SolicitudHttp& s);
// true si el recurso pedido (RFC 8707) es este servidor (o no se indico).
bool recursoDeEsteServidor(const std::string& recurso, const std::string& base);

}  // namespace funshi::mcp::transporte

#endif
