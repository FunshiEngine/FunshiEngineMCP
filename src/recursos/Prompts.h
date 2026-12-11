// Prompts MCP: plantillas de pedido que el usuario elige desde el cliente
// (por ejemplo como comando con barra).
#ifndef FUNSHI_MCP_PROMPTS_H
#define FUNSHI_MCP_PROMPTS_H

#include "protocolo/Protocolo.h"

namespace funshi::mcp::prompts {

json listar();
// Resultado de prompts/get. Lanza ErrorRpc(-32602) si el prompt no existe o
// falta un argumento requerido.
json obtener(const std::string& nombre, const json& argumentos);

}  // namespace funshi::mcp::prompts

#endif
