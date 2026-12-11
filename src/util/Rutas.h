// Rutas dentro de un proyecto: todo lo que escribe o lee una herramienta queda
// encerrado en la carpeta src<Nombre> del proyecto (o la carpeta que se pida).
#ifndef FUNSHI_MCP_UTIL_RUTAS_H
#define FUNSHI_MCP_UTIL_RUTAS_H

#include <cstdint>
#include <filesystem>
#include <string>

namespace funshi::mcp::rutas {

namespace fs = std::filesystem;

// Las rutas que llegan por el protocolo son UTF-8; en Windows std::string se
// interpretaria con la pagina de codigos del sistema, por eso se convierte.
fs::path desdeUtf8(const std::string& texto);
std::string aUtf8(const fs::path& ruta);  // con '/' como separador

// Resuelve `relativa` (con '/' o '\\') dentro de `raiz`. Rechaza rutas
// absolutas, componentes "..", nombres con ':' y enlaces simbolicos que salgan
// de la raiz. Con permitirVacia, "" o "." devuelven la propia raiz.
bool resolverDentro(const fs::path& raiz, const std::string& relativa, fs::path& salida,
                    std::string& error, bool permitirVacia = false);

// Ruta de `ruta` relativa a `raiz`, con '/' (vacia si es la raiz misma).
std::string relativa(const fs::path& raiz, const fs::path& ruta);

std::string mimePorExtension(const fs::path& ruta);
// true si los bytes parecen binarios (NUL o UTF-8 invalido).
bool pareceBinario(const std::string& bytes);

bool leerArchivo(const fs::path& ruta, std::string& datos, std::uintmax_t limite,
                 std::string& error);
// Escritura atomica: <ruta>.tmp-mcp y renombrado. Crea las carpetas padre.
bool escribirAtomico(const fs::path& ruta, const std::string& datos, std::string& error);

}  // namespace funshi::mcp::rutas

#endif
