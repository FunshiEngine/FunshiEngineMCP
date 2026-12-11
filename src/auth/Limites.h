// Espera creciente ante fallos repetidos (login, codigos), por clave: el correo
// o la IP de quien intenta. Despues de kLibres fallos hay que esperar 30 s, y
// el doble en cada fallo siguiente, hasta 15 minutos. Nunca bloquea para
// siempre (asi nadie te deja afuera a proposito) y un acierto lo reinicia.
#ifndef FUNSHI_MCP_AUTH_LIMITES_H
#define FUNSHI_MCP_AUTH_LIMITES_H

#include <cstdint>
#include <map>
#include <mutex>
#include <string>

namespace funshi::mcp::auth {

class Limites {
public:
    static constexpr int kLibres = 5;
    static constexpr std::int64_t kEsperaInicial = 30;
    static constexpr std::int64_t kEsperaMaxima = 15 * 60;
    static constexpr std::size_t kMaxEntradas = 10000;

    // Segundos que faltan para poder intentar (0: puede).
    std::int64_t espera(const std::string& clave, std::int64_t ahora);
    void fallo(const std::string& clave, std::int64_t ahora);
    void acierto(const std::string& clave);

private:
    struct Entrada {
        int fallos = 0;
        std::int64_t hasta = 0;
        std::int64_t ultima = 0;
    };
    void podar(std::int64_t ahora);
    std::mutex mutex_;
    std::map<std::string, Entrada> entradas_;
};

}  // namespace funshi::mcp::auth

#endif
