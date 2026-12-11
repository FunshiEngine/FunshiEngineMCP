// Constantes y tipos de JSON-RPC 2.0 y del Model Context Protocol.
//
// El servidor es de "doble era" (ver specification/2026-07-28/basic/versioning):
//   - Era moderna (2026-07-28): sin handshake; cada solicitud trae en
//     params._meta la version, las capacidades y los datos del cliente.
//     server/discover anuncia lo que soporta el servidor.
//   - Era con initialize (2025-11-25, 2025-06-18, 2025-03-26): el cliente
//     negocia la version con initialize y despues manda solicitudes sin _meta.
#ifndef FUNSHI_MCP_PROTOCOLO_H
#define FUNSHI_MCP_PROTOCOLO_H

#include <nlohmann/json.hpp>

#include <stdexcept>
#include <string>
#include <vector>

namespace funshi::mcp {

using json = nlohmann::json;

inline constexpr const char* kNombreServidor = "funshi-engine-mcp";
inline constexpr const char* kTituloServidor = "FunshiEngine MCP";
#ifdef FUNSHI_MCP_VERSION
inline constexpr const char* kVersionServidor = FUNSHI_MCP_VERSION;
#else
inline constexpr const char* kVersionServidor = "0.0.0";
#endif

inline constexpr const char* kMetaVersion = "io.modelcontextprotocol/protocolVersion";
inline constexpr const char* kMetaCapacidades = "io.modelcontextprotocol/clientCapabilities";
inline constexpr const char* kMetaCliente = "io.modelcontextprotocol/clientInfo";
inline constexpr const char* kMetaServidor = "io.modelcontextprotocol/serverInfo";

// Versiones de la era moderna, de la mas nueva a la mas vieja.
const std::vector<std::string>& versionesModernas();
// Versiones que se negocian con initialize, de la mas nueva a la mas vieja.
const std::vector<std::string>& versionesLegacy();
bool esVersionModerna(const std::string& version);
bool esVersionLegacy(const std::string& version);

namespace codigos {
inline constexpr int kErrorDeParseo = -32700;
inline constexpr int kSolicitudInvalida = -32600;
inline constexpr int kMetodoNoEncontrado = -32601;
inline constexpr int kParametrosInvalidos = -32602;
inline constexpr int kErrorInterno = -32603;
// Reservados por MCP (rango -32020 a -32099).
inline constexpr int kEncabezadosNoCoinciden = -32020;
inline constexpr int kFaltaCapacidadDelCliente = -32021;
inline constexpr int kVersionNoSoportada = -32022;
// Recurso inexistente en las versiones con initialize (en 2026-07-28 es -32602).
inline constexpr int kRecursoNoEncontradoLegacy = -32002;
}  // namespace codigos

// Error de protocolo: se responde como error JSON-RPC.
struct ErrorRpc : std::runtime_error {
    int codigo;
    json datos;
    ErrorRpc(int c, const std::string& mensaje, json d = nullptr)
        : std::runtime_error(mensaje), codigo(c), datos(std::move(d)) {}
};

json respuestaExito(const json& id, json resultado);
json respuestaError(const json& id, int codigo, const std::string& mensaje,
                    const json& datos = nullptr);
json infoServidor();

}  // namespace funshi::mcp

#endif
