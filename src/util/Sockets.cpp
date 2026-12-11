#include "util/Sockets.h"

#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace funshi::mcp::sockets {

#ifdef _WIN32
const Socket kInvalido = static_cast<Socket>(INVALID_SOCKET);
#else
const Socket kInvalido = -1;
#endif

namespace {
bool direccion(const std::string& host, int puerto, sockaddr_in& dir) {
    std::memset(&dir, 0, sizeof(dir));
    dir.sin_family = AF_INET;
    dir.sin_port = htons(static_cast<unsigned short>(puerto));
    const std::string h = (host.empty() || host == "localhost") ? "127.0.0.1" : host;
    return inet_pton(AF_INET, h.c_str(), &dir.sin_addr) == 1;
}
}  // namespace

bool iniciar() {
#ifdef _WIN32
    static const bool listo = [] {
        WSADATA datos;
        return WSAStartup(MAKEWORD(2, 2), &datos) == 0;
    }();
    return listo;
#else
    return true;
#endif
}

void cerrar(Socket s) {
    if (s == kInvalido) return;
#ifdef _WIN32
    closesocket(static_cast<SOCKET>(s));
#else
    ::close(s);
#endif
}

Socket escuchar(const std::string& host, int puerto, int& puertoReal, std::string& error) {
    if (!iniciar()) {
        error = "No se pudo iniciar Winsock";
        return kInvalido;
    }
    sockaddr_in dir;
    if (!direccion(host, puerto, dir)) {
        error = "Direccion IPv4 invalida: " + host;
        return kInvalido;
    }
    const auto s = static_cast<Socket>(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (s == kInvalido) {
        error = "No se pudo crear el socket";
        return kInvalido;
    }
#ifndef _WIN32
    int si = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &si, sizeof(si));
#endif
    if (::bind(s, reinterpret_cast<sockaddr*>(&dir), sizeof(dir)) != 0) {
        error = "No se pudo abrir el puerto " + std::to_string(puerto) + " en " + host;
        cerrar(s);
        return kInvalido;
    }
    if (::listen(s, 16) != 0) {
        error = "No se pudo escuchar en el puerto " + std::to_string(puerto);
        cerrar(s);
        return kInvalido;
    }
    sockaddr_in real;
    socklen_t largo = sizeof(real);
    if (getsockname(s, reinterpret_cast<sockaddr*>(&real), &largo) == 0) {
        puertoReal = ntohs(real.sin_port);
    } else {
        puertoReal = puerto;
    }
    return s;
}

Socket aceptar(Socket servidor, int esperaMs) {
#ifdef _WIN32
    WSAPOLLFD p{};
    p.fd = static_cast<SOCKET>(servidor);
    p.events = POLLRDNORM;
    if (WSAPoll(&p, 1, esperaMs) <= 0) return kInvalido;
    return static_cast<Socket>(::accept(static_cast<SOCKET>(servidor), nullptr, nullptr));
#else
    pollfd p{};
    p.fd = servidor;
    p.events = POLLIN;
    if (::poll(&p, 1, esperaMs) <= 0) return kInvalido;
    return ::accept(servidor, nullptr, nullptr);
#endif
}

bool fijarTimeout(Socket s, int ms) {
#ifdef _WIN32
    const DWORD t = static_cast<DWORD>(ms);
    const char* v = reinterpret_cast<const char*>(&t);
    return setsockopt(static_cast<SOCKET>(s), SOL_SOCKET, SO_RCVTIMEO, v, sizeof(t)) == 0 &&
           setsockopt(static_cast<SOCKET>(s), SOL_SOCKET, SO_SNDTIMEO, v, sizeof(t)) == 0;
#else
    timeval t{};
    t.tv_sec = ms / 1000;
    t.tv_usec = (ms % 1000) * 1000;
    return setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof(t)) == 0 &&
           setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof(t)) == 0;
#endif
}

bool enviarTodo(Socket s, const std::string& datos) {
    std::size_t enviado = 0;
    while (enviado < datos.size()) {
#ifdef _WIN32
        const int n = ::send(static_cast<SOCKET>(s), datos.data() + enviado,
                             static_cast<int>(datos.size() - enviado), 0);
#else
        const auto n = ::send(s, datos.data() + enviado, datos.size() - enviado, MSG_NOSIGNAL);
#endif
        if (n <= 0) return false;
        enviado += static_cast<std::size_t>(n);
    }
    return true;
}

int recibir(Socket s, char* buffer, int capacidad) {
#ifdef _WIN32
    return ::recv(static_cast<SOCKET>(s), buffer, capacidad, 0);
#else
    return static_cast<int>(::recv(s, buffer, static_cast<std::size_t>(capacidad), 0));
#endif
}

Socket conectar(const std::string& host, int puerto) {
    if (!iniciar()) return kInvalido;
    sockaddr_in dir;
    if (!direccion(host, puerto, dir)) return kInvalido;
    const auto s = static_cast<Socket>(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (s == kInvalido) return kInvalido;
    if (::connect(s, reinterpret_cast<sockaddr*>(&dir), sizeof(dir)) != 0) {
        cerrar(s);
        return kInvalido;
    }
    return s;
}

bool esLoopback(const std::string& host) {
    if (host.empty() || host == "localhost") return true;
    sockaddr_in dir;
    if (!direccion(host, 0, dir)) return false;
    return (ntohl(dir.sin_addr.s_addr) >> 24) == 127;
}

}  // namespace funshi::mcp::sockets
