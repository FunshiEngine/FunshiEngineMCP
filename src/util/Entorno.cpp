#include "util/Entorno.h"

#include <cstdlib>

#ifdef _WIN32
#include <windows.h>
#else
#include <climits>
#include <unistd.h>
#endif

namespace funshi::mcp::entorno {

bool fijar(const std::string& nombre, const std::string& valor) {
#ifdef _WIN32
    return _putenv_s(nombre.c_str(), valor.c_str()) == 0;
#else
    return setenv(nombre.c_str(), valor.c_str(), 1) == 0;
#endif
}

std::string leer(const std::string& nombre) {
#ifdef _WIN32
    char* valor = nullptr;
    std::size_t largo = 0;
    if (_dupenv_s(&valor, &largo, nombre.c_str()) != 0 || valor == nullptr) return {};
    std::string resultado(valor);
    std::free(valor);
    return resultado;
#else
    const char* valor = std::getenv(nombre.c_str());
    return valor ? std::string(valor) : std::string();
#endif
}

std::string rutaEjecutable() {
#ifdef _WIN32
    char buffer[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameA(nullptr, buffer, static_cast<DWORD>(sizeof(buffer)));
    if (n == 0 || n >= sizeof(buffer)) return {};
    return std::string(buffer, n);
#elif defined(__APPLE__)
    return {};
#else
    char buffer[PATH_MAX];
    const ssize_t n = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (n <= 0) return {};
    return std::string(buffer, static_cast<std::size_t>(n));
#endif
}

}  // namespace funshi::mcp::entorno
