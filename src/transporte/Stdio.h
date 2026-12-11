// Transporte stdio: un mensaje JSON-RPC por linea en stdin y stdout.
// stdout queda reservado para el protocolo; los avisos van a stderr.
#ifndef FUNSHI_MCP_TRANSPORTE_STDIO_H
#define FUNSHI_MCP_TRANSPORTE_STDIO_H

#include <iosfwd>

#include "protocolo/Servidor.h"

namespace funshi::mcp::transporte {

// Atiende hasta que se cierra la entrada. Devuelve el codigo de salida.
int atenderStdio(Servidor& servidor, std::istream& entrada, std::ostream& salida);

// Prepara stdin/stdout del proceso (modo binario en Windows, sin
// sincronizacion con stdio de C).
void prepararConsola();

}  // namespace funshi::mcp::transporte

#endif
