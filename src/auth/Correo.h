// Correos de invitacion y de recuperacion de clave.
//
// Dos formas de mandarlos, configuradas por quien corre el servidor (nunca hay
// credenciales en el codigo):
//   - SMTP (recomendada), si FunshiMCP se compilo con libcurl:
//       FUNSHI_MCP_SMTP_URL      smtps://smtp.gmail.com:465 o smtp://host:587
//       FUNSHI_MCP_SMTP_USUARIO  usuario de la cuenta de correo
//       FUNSHI_MCP_SMTP_CLAVE    contrasena de aplicacion (no tu clave real)
//       FUNSHI_MCP_SMTP_DE       remitente (por defecto, el usuario)
//     smtp:// exige STARTTLS; nunca se manda en claro.
//   - Un comando que recibe el mensaje completo por stdin (msmtp -t, sendmail -t):
//       FUNSHI_MCP_COMANDO_CORREO, FUNSHI_MCP_CORREO_DE
// Sin ninguna de las dos, no hay correos: las invitaciones se ven solo en la
// terminal y la recuperacion se hace con --restablecer-usuario.
#ifndef FUNSHI_MCP_AUTH_CORREO_H
#define FUNSHI_MCP_AUTH_CORREO_H

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace funshi::mcp::auth {

struct Mensaje {
    std::string para;
    std::string asunto;
    std::string cuerpo;  // texto plano UTF-8
};

class Enviador {
public:
    virtual ~Enviador() = default;
    virtual bool enviar(const Mensaje& m, std::string& error) = 0;
    virtual std::string descripcion() const = 0;
};

// nullptr si no hay nada configurado. Con `error` no vacio, la configuracion
// existe pero esta incompleta o no se puede usar en este binario.
std::unique_ptr<Enviador> enviadorDesdeEntorno(std::string& error);
bool hayCurl();

// Texto RFC 5322 listo para SMTP o para sendmail -t.
std::string armarMensaje(const std::string& de, const Mensaje& m, std::int64_t ahora);

// Manda en un hilo aparte: una conexion SMTP puede tardar varios segundos y el
// servidor HTTP atiende de a una solicitud.
class ColaCorreo {
public:
    explicit ColaCorreo(std::unique_ptr<Enviador> enviador);
    ~ColaCorreo();
    ColaCorreo(const ColaCorreo&) = delete;
    ColaCorreo& operator=(const ColaCorreo&) = delete;
    void encolar(Mensaje m);

private:
    void trabajar();
    std::unique_ptr<Enviador> enviador_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<Mensaje> pendientes_;
    bool fin_ = false;
    std::thread hilo_;
};

}  // namespace funshi::mcp::auth

#endif
