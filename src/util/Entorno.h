#ifndef FUNSHI_MCP_UTIL_ENTORNO_H
#define FUNSHI_MCP_UTIL_ENTORNO_H

#include <string>

namespace funshi::mcp::entorno {

// Fija una variable de entorno del proceso. Hay que hacerlo antes de la primera
// consulta a ProjectPaths: el motor resuelve la raiz de datos una sola vez.
bool fijar(const std::string& nombre, const std::string& valor);
std::string leer(const std::string& nombre);

// Ruta absoluta del ejecutable actual (vacia si no se pudo saber).
std::string rutaEjecutable();

}  // namespace funshi::mcp::entorno

#endif
