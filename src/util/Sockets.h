// Sockets TCP minimos (POSIX y Winsock) para el transporte HTTP local.
#ifndef FUNSHI_MCP_UTIL_SOCKETS_H
#define FUNSHI_MCP_UTIL_SOCKETS_H

#include <cstdint>
#include <string>

namespace funshi::mcp::sockets {

#ifdef _WIN32
using Socket = std::uintptr_t;
#else
using Socket = int;
#endif
extern const Socket kInvalido;

bool iniciar();
void cerrar(Socket s);

// Escucha en host:puerto (IPv4; "localhost" equivale a 127.0.0.1). Con puerto 0
// el sistema elige uno libre y se devuelve en puertoReal.
Socket escuchar(const std::string& host, int puerto, int& puertoReal, std::string& error);
// Espera una conexion hasta esperaMs; kInvalido si no llego ninguna.
Socket aceptar(Socket servidor, int esperaMs);
bool fijarTimeout(Socket s, int ms);
bool enviarTodo(Socket s, const std::string& datos);
// >0 bytes leidos, 0 conexion cerrada, <0 error o timeout.
int recibir(Socket s, char* buffer, int capacidad);
Socket conectar(const std::string& host, int puerto);

bool esLoopback(const std::string& host);

}  // namespace funshi::mcp::sockets

#endif
