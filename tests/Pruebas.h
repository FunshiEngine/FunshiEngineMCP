// Mini marco de pruebas sin dependencias externas.
#ifndef FUNSHI_MCP_PRUEBAS_H
#define FUNSHI_MCP_PRUEBAS_H

#include <filesystem>
#include <functional>
#include <sstream>
#include <string>

#include "protocolo/Servidor.h"

namespace pruebas {

using json = funshi::mcp::json;

struct Registro {
    Registro(const char* nombre, std::function<void()> f);
};

void fallo(const char* archivo, int linea, const std::string& mensaje);

// Carpeta temporal de esta corrida (FUNSHI_DATA_DIR y FUNSHI_HOME viven aca).
const std::filesystem::path& carpetaTemporal();

// Solicitud de la era con initialize.
json solicitud(funshi::mcp::Servidor& s, funshi::mcp::EstadoConexion& e, const std::string& metodo,
               json params = json::object());
// Solicitud de la era moderna (agrega params._meta).
json moderna(funshi::mcp::Servidor& s, const std::string& metodo, json params = json::object(),
             const std::string& version = "2026-07-28");
json metaModerna(const std::string& version = "2026-07-28");

// tools/call en la era moderna; devuelve el resultado y verifica que
// structuredContent cumpla el outputSchema declarado.
json herramienta(funshi::mcp::Servidor& s, const std::string& nombre, json argumentos);

}  // namespace pruebas

#define PRUEBA(nombre)                                                    \
    static void nombre();                                                 \
    static ::pruebas::Registro registro_##nombre(#nombre, &nombre);       \
    static void nombre()

#define VERIFICAR(cond)                                                                         \
    do {                                                                                        \
        if (!(cond)) ::pruebas::fallo(__FILE__, __LINE__, "no se cumple: " #cond);              \
    } while (0)

#define VERIFICAR_IGUAL(a, b)                                                                   \
    do {                                                                                        \
        const auto va_ = (a);                                                                   \
        const auto vb_ = (b);                                                                   \
        if (!(va_ == vb_)) {                                                                    \
            std::ostringstream os_;                                                             \
            os_ << #a " == " #b " (" << ::pruebas::json(va_).dump() << " != "                   \
                << ::pruebas::json(vb_).dump() << ")";                                          \
            ::pruebas::fallo(__FILE__, __LINE__, os_.str());                                    \
        }                                                                                       \
    } while (0)

#endif
