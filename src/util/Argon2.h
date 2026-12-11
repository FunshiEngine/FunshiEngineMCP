// Claves de usuario guardadas como hash Argon2id (RFC 9106) en formato PHC:
//   $argon2id$v=19$m=19456,t=2,p=1$<sal>$<hash>
// Los parametros son los minimos que recomienda OWASP. Como quedan escritos en
// el propio texto, se pueden subir mas adelante sin romper claves viejas
// (necesitaRehash avisa cuando conviene volver a calcular el hash).
#ifndef FUNSHI_MCP_UTIL_ARGON2_H
#define FUNSHI_MCP_UTIL_ARGON2_H

#include <cstdint>
#include <string>

namespace funshi::mcp::argon2 {

constexpr std::uint32_t kMemoriaKiB = 19456;
constexpr std::uint32_t kPasadas = 2;
constexpr std::uint32_t kLineas = 1;
constexpr std::size_t kLargoSal = 16;
constexpr std::size_t kLargoHash = 32;

// Hash PHC de `clave` con sal aleatoria.
std::string hashear(const std::string& clave);
// true si `clave` corresponde al hash. Texto PHC malformado o con parametros
// fuera de rango: false (nunca lanza).
bool verificar(const std::string& clave, const std::string& phc);
bool necesitaRehash(const std::string& phc);

// Argon2id crudo, para las pruebas con los vectores de RFC 9106.
std::string crudo(const std::string& clave, const std::string& sal, std::uint32_t memoriaKiB, std::uint32_t pasadas,
                  std::uint32_t lineas, std::size_t largo, const std::string& secreto = {},
                  const std::string& datosAsociados = {});

}  // namespace funshi::mcp::argon2

#endif
