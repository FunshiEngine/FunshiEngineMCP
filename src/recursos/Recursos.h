// Recursos MCP: datos de solo lectura que el cliente puede adjuntar al
// contexto del modelo sin llamar a una herramienta.
//
//   funshi://ecosistema                              estado del ecosistema
//   funshi://proyectos                               lista de proyectos
//   funshi://proyecto/{nombre}                       detalle de un proyecto
//   funshi://proyecto/{nombre}/configuracion         configuracion del proyecto
//   funshi://proyecto/{nombre}/diagnosticos          ultimos diagnosticos
//   funshi://proyecto/{nombre}/archivo/{+ruta}       un archivo de src<Nombre>
//
// Los nombres y las rutas van codificados con porcentaje (RFC 3986).
#ifndef FUNSHI_MCP_RECURSOS_H
#define FUNSHI_MCP_RECURSOS_H

#include "protocolo/Protocolo.h"

namespace funshi::mcp::recursos {

json listar();
json plantillas();
// Contenidos de resources/read. Lanza ErrorRpc(-32602, datos {uri}) si no existe.
json leer(const std::string& uri);

}  // namespace funshi::mcp::recursos

#endif
