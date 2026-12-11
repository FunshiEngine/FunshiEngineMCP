// Despacho de mensajes MCP, independiente del transporte.
//
// Recibe un mensaje JSON-RPC ya parseado y devuelve la respuesta (o nada si
// era una notificacion). Reconoce las dos eras del protocolo:
//   - moderna: la solicitud trae params._meta["io.modelcontextprotocol/protocolVersion"];
//   - con initialize: el cliente negocia la version una vez por conexion.
#ifndef FUNSHI_MCP_PROTOCOLO_SERVIDOR_H
#define FUNSHI_MCP_PROTOCOLO_SERVIDOR_H

#include <optional>
#include <string>

#include "herramientas/Catalogo.h"

namespace funshi::mcp {

// Estado por conexion de la era con initialize. En stdio dura todo el
// proceso; en HTTP se arma por solicitud a partir del encabezado
// MCP-Protocol-Version (el servidor no usa sesiones).
struct EstadoConexion {
    std::string versionLegacy;  // vacia: todavia no hubo initialize
};

struct OpcionesServidor {
    bool soloLectura = false;
};

class Servidor {
public:
    explicit Servidor(OpcionesServidor opciones = {});

    // Respuesta al mensaje, o nullopt si no corresponde responder
    // (notificaciones y respuestas del cliente).
    std::optional<json> procesar(const json& mensaje, EstadoConexion& estado);

    // Igual, pero desde texto: un JSON roto se responde con -32700.
    std::optional<std::string> procesarTexto(const std::string& texto, EstadoConexion& estado);

    // Version moderna que pide la solicitud (vacia si es de la era con initialize).
    static std::string versionModernaDe(const json& mensaje);

    const Catalogo& catalogo() const { return catalogo_; }
    bool soloLectura() const { return opciones_.soloLectura; }

private:
    json despachar(const std::string& metodo, const json& params, const Contexto& ctx, EstadoConexion& estado);
    json capacidades() const;
    std::string instrucciones() const;

    OpcionesServidor opciones_;
    Catalogo catalogo_;
};

// Serializa una respuesta sin fallar con texto que no sea UTF-8 valido.
std::string serializar(const json& valor);

}  // namespace funshi::mcp

#endif
