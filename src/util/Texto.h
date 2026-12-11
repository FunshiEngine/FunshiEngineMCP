// Utilidades de texto: Base64, codificacion de URIs, UTF-8 y fechas.
#ifndef FUNSHI_MCP_UTIL_TEXTO_H
#define FUNSHI_MCP_UTIL_TEXTO_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace funshi::mcp::texto {

std::string base64Codificar(const std::string& datos);
// nullopt si el texto no es Base64 valido.
std::optional<std::string> base64Decodificar(const std::string& texto);

// Codificacion porcentual de un segmento de URI (RFC 3986: deja sin tocar
// los caracteres no reservados). conBarras deja '/' tal cual (para rutas).
std::string uriCodificar(const std::string& texto, bool conBarras = false);
// nullopt si hay una secuencia %XX mal formada.
std::optional<std::string> uriDecodificar(const std::string& texto);

bool esUtf8Valido(const std::string& texto);
std::string minusculas(std::string texto);
bool empiezaCon(const std::string& texto, const std::string& prefijo);
bool terminaCon(const std::string& texto, const std::string& sufijo);

// Fecha y hora UTC en ISO 8601 (2026-12-11T20:15:00Z).
std::string ahoraIsoUtc();

}  // namespace funshi::mcp::texto

#endif
