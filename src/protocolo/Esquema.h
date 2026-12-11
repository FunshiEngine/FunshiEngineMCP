// Validacion de argumentos contra JSON Schema (subconjunto de 2020-12).
//
// Cubre las palabras clave que usan los esquemas de este servidor: type
// (tambien lista de tipos), properties, required, additionalProperties
// (booleano o esquema), enum, const, minimum, maximum, minLength, maxLength,
// items, minItems y maxItems. Los errores vuelven como texto para el modelo:
// la especificacion pide informar la entrada invalida como error de ejecucion
// de la herramienta (isError) y no como error de protocolo, para que el
// modelo pueda corregirse (SEP-1303).
#ifndef FUNSHI_MCP_ESQUEMA_H
#define FUNSHI_MCP_ESQUEMA_H

#include <string>
#include <vector>

#include "protocolo/Protocolo.h"

namespace funshi::mcp::esquema {

// Lista de problemas; vacia si el valor cumple el esquema.
std::vector<std::string> validar(const json& esquema, const json& valor);

}  // namespace funshi::mcp::esquema

#endif
