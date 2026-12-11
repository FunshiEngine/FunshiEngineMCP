// Cifrado en disco del archivo de usuarios: XChaCha20-Poly1305 (Monocypher)
// con una llave de 32 bytes que vive aparte. En Windows la llave queda
// protegida con DPAPI (solo tu usuario de Windows la puede abrir); en Linux y
// macOS es un archivo con permisos 0600. FUNSHI_MCP_LLAVE (base64url de 32
// bytes) la reemplaza, para quien prefiera guardarla en otro lado.
#ifndef FUNSHI_MCP_UTIL_CIFRADO_H
#define FUNSHI_MCP_UTIL_CIFRADO_H

#include <filesystem>
#include <optional>
#include <string>

namespace funshi::mcp::cifrado {

constexpr std::size_t kLargoLlave = 32;

// Sobre: "FMCP" 0x01 + nonce (24) + mac (16) + texto cifrado. `contexto` va
// como dato asociado: un sobre de otro archivo no se abre aca.
std::string sellar(const std::string& llave, const std::string& plano, const std::string& contexto);
std::optional<std::string> abrir(const std::string& llave, const std::string& sobre, const std::string& contexto);

// Lee la llave de `archivo` o la crea si no existe.
bool obtenerLlave(const std::filesystem::path& archivo, std::string& llave, std::string& error);

// Permisos solo para el usuario actual (0600 / 0700). En Windows no hace nada:
// la carpeta del perfil ya es privada.
void restringir(const std::filesystem::path& ruta, bool esCarpeta);

// Borra memoria sensible.
void limpiar(std::string& datos);

}  // namespace funshi::mcp::cifrado

#endif
