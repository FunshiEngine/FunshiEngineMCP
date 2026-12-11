#include "transporte/Stdio.h"

#include <cstdio>
#include <iostream>
#include <string>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace funshi::mcp::transporte {

namespace {
// Un mensaje mas grande que esto se descarta (proteccion de memoria).
constexpr std::size_t kMaxLinea = 16u * 1024u * 1024u;
}  // namespace

void prepararConsola() {
#ifdef _WIN32
    // Sin esto Windows convierte "\n" en "\r\n" y algunos clientes se quejan.
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    std::ios::sync_with_stdio(false);
}

int atenderStdio(Servidor& servidor, std::istream& entrada, std::ostream& salida) {
    EstadoConexion estado;
    std::string linea;
    while (std::getline(entrada, linea)) {
        if (!linea.empty() && linea.back() == '\r') linea.pop_back();
        if (linea.find_first_not_of(" \t") == std::string::npos) continue;
        if (linea.size() > kMaxLinea) {
            salida << serializar(respuestaError(nullptr, codigos::kSolicitudInvalida, "Mensaje demasiado grande"))
                   << '\n';
            salida.flush();
            continue;
        }
        const auto respuesta = servidor.procesarTexto(linea, estado);
        if (respuesta) {
            salida << *respuesta << '\n';
            salida.flush();
        }
    }
    return 0;
}

}  // namespace funshi::mcp::transporte
