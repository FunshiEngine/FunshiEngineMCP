// Piezas criptograficas minimas para el OAuth del modo HTTP: SHA-256 (PKCE
// S256), bytes aleatorios del sistema y base64url sin relleno.
#ifndef FUNSHI_MCP_UTIL_CRIPTO_H
#define FUNSHI_MCP_UTIL_CRIPTO_H

#include <string>

namespace funshi::mcp::cripto {

// Resumen SHA-256 (32 bytes crudos).
std::string sha256(const std::string& datos);
std::string hex(const std::string& bytes);
// base64url (RFC 4648 seccion 5) sin '='.
std::string base64Url(const std::string& bytes);
// Bytes del generador seguro del sistema (BCryptGenRandom o /dev/urandom).
// Lanza std::runtime_error si no hay generador disponible.
std::string aleatorio(std::size_t cantidad);
// Texto aleatorio apto para tokens: base64url de `bytes` bytes.
std::string token(std::size_t bytes = 32);
// Clave legible para personas (grupos de 4 letras sin caracteres ambiguos).
std::string claveLegible();
// Comparacion en tiempo constante.
bool iguales(const std::string& a, const std::string& b);

}  // namespace funshi::mcp::cripto

#endif
