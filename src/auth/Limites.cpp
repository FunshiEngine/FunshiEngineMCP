#include "auth/Limites.h"

#include <algorithm>

namespace funshi::mcp::auth {

std::int64_t Limites::espera(const std::string& clave, std::int64_t ahora) {
    std::lock_guard<std::mutex> b(mutex_);
    const auto it = entradas_.find(clave);
    if (it == entradas_.end() || it->second.hasta <= ahora) return 0;
    return it->second.hasta - ahora;
}

void Limites::fallo(const std::string& clave, std::int64_t ahora) {
    std::lock_guard<std::mutex> b(mutex_);
    if (entradas_.size() >= kMaxEntradas) podar(ahora);
    Entrada& e = entradas_[clave];
    // Un dia sin fallos olvida los anteriores.
    if (e.ultima != 0 && ahora - e.ultima > 24 * 3600) e = Entrada{};
    e.fallos++;
    e.ultima = ahora;
    if (e.fallos >= kLibres) {
        const int extra = std::min(e.fallos - kLibres, 10);
        const std::int64_t s = std::min<std::int64_t>(kEsperaInicial << extra, kEsperaMaxima);
        e.hasta = ahora + s;
    }
}

void Limites::acierto(const std::string& clave) {
    std::lock_guard<std::mutex> b(mutex_);
    entradas_.erase(clave);
}

void Limites::podar(std::int64_t ahora) {
    for (auto it = entradas_.begin(); it != entradas_.end();) {
        it = (ahora - it->second.ultima > 24 * 3600 || it->second.hasta <= ahora) ? entradas_.erase(it) : std::next(it);
    }
    while (entradas_.size() >= kMaxEntradas) entradas_.erase(entradas_.begin());
}

}  // namespace funshi::mcp::auth
