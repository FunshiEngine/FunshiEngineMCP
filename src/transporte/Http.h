// Transporte Streamable HTTP (opcional, con --http).
//
// Un unico endpoint POST /mcp que responde application/json. Pensado para uso
// local: escucha en 127.0.0.1 y valida el encabezado Origin (proteccion contra
// DNS rebinding). Con --oauth exige un token Bearer de una cuenta (OAuth o
// personal). No usa sesiones: el estado de la era con initialize sale del
// encabezado MCP-Protocol-Version.
#ifndef FUNSHI_MCP_TRANSPORTE_HTTP_H
#define FUNSHI_MCP_TRANSPORTE_HTTP_H

#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "protocolo/Servidor.h"
#include "util/Sockets.h"

namespace funshi::mcp::transporte {

struct OpcionesHttp {
    std::string host = "127.0.0.1";
    int puerto = 8765;            // 0: puerto libre elegido por el sistema
    std::vector<std::string> origenesPermitidos;  // ademas de localhost
    // Cuentas y OAuth integrado (lo que usan claude.ai y ChatGPT): cada
    // persona entra con su correo y su clave. Hace falta un Autorizacion.
    bool oauth = false;
    // Servidor para las cuentas de solo lectura. nullptr: esas cuentas no
    // pueden usar /mcp.
    Servidor* servidorLectura = nullptr;
    // URL publica (por ejemplo la del tunel). Vacia: se deduce de Host y
    // X-Forwarded-Proto de cada solicitud.
    std::string urlPublica;
};

class Autorizacion;

struct SolicitudHttp {
    std::string metodo;
    std::string ruta;
    std::map<std::string, std::string> encabezados;  // nombres en minuscula
    std::string cuerpo;
};

struct RespuestaHttp {
    int estado = 200;
    std::map<std::string, std::string> encabezados;
    std::string cuerpo;
};

// Logica HTTP sin sockets (se prueba directo). `oauth` es obligatorio si
// opciones.oauth es true; `servidor` atiende a las cuentas con escritura.
RespuestaHttp procesarHttp(Servidor& servidor, const OpcionesHttp& opciones, const SolicitudHttp& solicitud,
                           Autorizacion* oauth = nullptr);

// URL publica del servidor para esta solicitud, sin barra final.
std::string urlBase(const OpcionesHttp& opciones, const SolicitudHttp& solicitud);
// true si la solicitud llego por un proxy o tunel (o con un Host que no es
// esta maquina). Sin autenticacion esas solicitudes se rechazan.
bool vieneDeAfuera(const SolicitudHttp& solicitud);

// Decodifica un valor de Mcp-Name: texto plano o "=?base64?...?=".
std::string decodificarEncabezadoMcp(const std::string& valor);

std::string serializarRespuesta(const RespuestaHttp& r);

class ServidorHttp {
public:
    ServidorHttp(Servidor& servidor, OpcionesHttp opciones, Autorizacion* oauth = nullptr);
    ServidorHttp(const ServidorHttp&) = delete;
    ServidorHttp& operator=(const ServidorHttp&) = delete;
    ~ServidorHttp();
    bool iniciar(std::string& error);
    int puerto() const { return puertoReal_; }
    // Atiende conexiones hasta detener().
    void atender();
    void detener() { activo_ = false; }

private:
    void atenderConexion(sockets::Socket cliente);

    Servidor& servidor_;
    OpcionesHttp opciones_;
    Autorizacion* oauth_;
    sockets::Socket escucha_ = sockets::kInvalido;
    int puertoReal_ = 0;
    std::atomic<bool> activo_{false};
};

}  // namespace funshi::mcp::transporte

#endif
