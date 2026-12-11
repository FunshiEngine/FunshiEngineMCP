// Servidor de autorizacion OAuth 2.1 minimo, integrado al modo HTTP.
//
// Es lo que piden los conectores remotos de claude.ai y de ChatGPT para un
// servidor que no es publico: descubrimiento (RFC 9728 y RFC 8414), registro
// dinamico de clientes (RFC 7591), codigo de autorizacion con PKCE S256 y
// tokens de refresco que rotan. No hay cuentas de usuario: la persona que
// conecta el cliente escribe la clave de acceso que el dueno del servidor
// eligio (o que FunshiMCP genero al arrancar). Todo vive en memoria: al
// reiniciar FunshiMCP los clientes vuelven a pedir la clave.
#ifndef FUNSHI_MCP_TRANSPORTE_OAUTH_H
#define FUNSHI_MCP_TRANSPORTE_OAUTH_H

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "transporte/Http.h"

namespace funshi::mcp::transporte {

class Autorizacion {
public:
    explicit Autorizacion(std::string clave);

    // Atiende las rutas de OAuth (/.well-known/..., /register, /authorize,
    // /token). nullopt si la ruta no es de OAuth. `base` es la URL publica
    // del servidor, sin barra final (por ejemplo https://x.trycloudflare.com).
    std::optional<RespuestaHttp> atender(const SolicitudHttp& s, const std::string& ruta, const std::string& base);

    bool tokenValido(const std::string& token);
    // Valor de WWW-Authenticate para un 401 en /mcp.
    static std::string desafio(const std::string& base, bool tokenInvalido);

    // Para pruebas: reloj en segundos.
    void fijarReloj(std::function<std::int64_t()> reloj) { reloj_ = std::move(reloj); }

    static constexpr const char* kAlcance = "funshi";
    static constexpr int kMaxFallos = 5;
    static constexpr std::int64_t kBloqueoSegundos = 60;

private:
    struct Cliente {
        std::string id;
        std::string secreto;  // vacio: cliente publico
        std::string nombre;
        std::vector<std::string> redirecciones;
        std::int64_t creado = 0;
    };
    struct Codigo {
        std::string cliente, redireccion, desafioPkce, alcance, recurso;
        std::int64_t vence = 0;
    };
    struct Token {
        std::string cliente, alcance;
        std::int64_t vence = 0;
    };

    RespuestaHttp metadatosRecurso(const std::string& base) const;
    RespuestaHttp metadatosServidor(const std::string& base) const;
    RespuestaHttp registrar(const SolicitudHttp& s);
    RespuestaHttp autorizar(const SolicitudHttp& s, const std::string& base);
    RespuestaHttp emitirToken(const SolicitudHttp& s);
    RespuestaHttp pagina(const std::map<std::string, std::string>& p, const Cliente& c, const std::string& error, int estado) const;
    bool redireccionValida(const Cliente& c, const std::string& uri) const;
    json parDeTokens(const std::string& cliente, const std::string& alcance);
    void limpiar();
    std::int64_t ahora() const { return reloj_(); }

    std::string clave_;
    std::function<std::int64_t()> reloj_;
    std::mutex mutex_;
    std::map<std::string, Cliente> clientes_;
    std::map<std::string, Codigo> codigos_;
    std::map<std::string, Token> accesos_;
    std::map<std::string, Token> refrescos_;
    int fallos_ = 0;
    std::int64_t bloqueadoHasta_ = 0;
};

// application/x-www-form-urlencoded (tambien sirve para la query de una URL).
std::map<std::string, std::string> parsearFormulario(const std::string& texto);
std::string escaparHtml(const std::string& texto);

}  // namespace funshi::mcp::transporte

#endif
