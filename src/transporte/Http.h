// Transporte Streamable HTTP (opcional, con --http).
//
// Un unico endpoint POST /mcp que responde application/json. Pensado para uso
// local: escucha en 127.0.0.1, valida el encabezado Origin (proteccion contra
// DNS rebinding) y puede exigir un token Bearer. No usa sesiones: el estado de
// la era con initialize sale del encabezado MCP-Protocol-Version.
#ifndef FUNSHI_MCP_TRANSPORTE_HTTP_H
#define FUNSHI_MCP_TRANSPORTE_HTTP_H

#include <atomic>
#include <map>
#include <string>
#include <vector>

#include "protocolo/Servidor.h"
#include "util/Sockets.h"

namespace funshi::mcp::transporte {

struct OpcionesHttp {
    std::string host = "127.0.0.1";
    int puerto = 8765;            // 0: puerto libre elegido por el sistema
    std::string token;            // vacio: sin autenticacion
    std::vector<std::string> origenesPermitidos;  // ademas de localhost
};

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

// Logica HTTP sin sockets (se prueba directo).
RespuestaHttp procesarHttp(Servidor& servidor, const OpcionesHttp& opciones, const SolicitudHttp& solicitud);

// Decodifica un valor de Mcp-Name: texto plano o "=?base64?...?=".
std::string decodificarEncabezadoMcp(const std::string& valor);

std::string serializarRespuesta(const RespuestaHttp& r);

class ServidorHttp {
public:
    ServidorHttp(Servidor& servidor, OpcionesHttp opciones);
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
    sockets::Socket escucha_ = sockets::kInvalido;
    int puertoReal_ = 0;
    std::atomic<bool> activo_{false};
};

}  // namespace funshi::mcp::transporte

#endif
