#include "util/Argon2.h"

#include <cstdlib>
#include <stdexcept>
#include <vector>

extern "C" {
#include "monocypher.h"
}

#include "util/Cripto.h"
#include "util/Texto.h"

namespace funshi::mcp::argon2 {

namespace {

// PHC usa base64 estandar sin '='.
std::string b64(const std::string& bytes) {
    std::string s = texto::base64Codificar(bytes);
    while (!s.empty() && s.back() == '=') s.pop_back();
    return s;
}

bool desdeB64(std::string s, std::string& salida) {
    if (s.empty() || s.size() > 512) return false;
    if (s.size() % 4 == 1) return false;
    while (s.size() % 4 != 0) s.push_back('=');
    const auto d = texto::base64Decodificar(s);
    if (!d) return false;
    salida = *d;
    return true;
}

struct Partes {
    std::uint32_t m = 0, t = 0, p = 0;
    std::string sal, hash;
};

bool numero(const std::string& texto, const char* prefijo, std::uint32_t& valor) {
    const std::string pre = prefijo;
    if (texto.compare(0, pre.size(), pre) != 0) return false;
    const std::string n = texto.substr(pre.size());
    if (n.empty() || n.size() > 9 || n.find_first_not_of("0123456789") != std::string::npos) return false;
    valor = static_cast<std::uint32_t>(std::strtoul(n.c_str(), nullptr, 10));
    return true;
}

bool parsear(const std::string& phc, Partes& partes) {
    // "", "argon2id", "v=19", "m=..,t=..,p=..", sal, hash
    std::vector<std::string> trozos;
    std::size_t i = 0;
    while (true) {
        const auto j = phc.find('$', i);
        trozos.push_back(phc.substr(i, j == std::string::npos ? std::string::npos : j - i));
        if (j == std::string::npos) break;
        i = j + 1;
    }
    if (trozos.size() != 6 || !trozos[0].empty() || trozos[1] != "argon2id" || trozos[2] != "v=19") return false;
    const std::string& params = trozos[3];
    const auto c1 = params.find(',');
    const auto c2 = c1 == std::string::npos ? std::string::npos : params.find(',', c1 + 1);
    if (c2 == std::string::npos) return false;
    if (!numero(params.substr(0, c1), "m=", partes.m) || !numero(params.substr(c1 + 1, c2 - c1 - 1), "t=", partes.t) ||
        !numero(params.substr(c2 + 1), "p=", partes.p)) {
        return false;
    }
    // Limites para que un archivo manipulado no pida gigas de memoria.
    if (partes.p < 1 || partes.p > 16 || partes.t < 1 || partes.t > 20 || partes.m < 8 * partes.p || partes.m > 1024 * 1024) {
        return false;
    }
    if (!desdeB64(trozos[4], partes.sal) || !desdeB64(trozos[5], partes.hash)) return false;
    return partes.sal.size() >= 8 && partes.hash.size() >= 16 && partes.hash.size() <= 64;
}

}  // namespace

std::string crudo(const std::string& clave, const std::string& sal, std::uint32_t memoriaKiB, std::uint32_t pasadas,
                  std::uint32_t lineas, std::size_t largo, const std::string& secreto, const std::string& datosAsociados) {
    if (clave.size() > 0xffffffffu || sal.size() < 8 || lineas == 0 || memoriaKiB < 8 * lineas) {
        throw std::invalid_argument("parametros de Argon2 invalidos");
    }
    // Monocypher redondea hacia abajo a un multiplo de 4 * lineas, como la
    // implementacion de referencia.
    std::vector<std::uint8_t> trabajo(static_cast<std::size_t>(memoriaKiB) * 1024u);
    std::string salida(largo, '\0');

    crypto_argon2_config config;
    config.algorithm = CRYPTO_ARGON2_ID;
    config.nb_blocks = memoriaKiB;
    config.nb_passes = pasadas;
    config.nb_lanes = lineas;
    crypto_argon2_inputs entradas;
    entradas.pass = reinterpret_cast<const std::uint8_t*>(clave.data());
    entradas.pass_size = static_cast<std::uint32_t>(clave.size());
    entradas.salt = reinterpret_cast<const std::uint8_t*>(sal.data());
    entradas.salt_size = static_cast<std::uint32_t>(sal.size());
    crypto_argon2_extras extras = crypto_argon2_no_extras;
    if (!secreto.empty()) {
        extras.key = reinterpret_cast<const std::uint8_t*>(secreto.data());
        extras.key_size = static_cast<std::uint32_t>(secreto.size());
    }
    if (!datosAsociados.empty()) {
        extras.ad = reinterpret_cast<const std::uint8_t*>(datosAsociados.data());
        extras.ad_size = static_cast<std::uint32_t>(datosAsociados.size());
    }
    crypto_argon2(reinterpret_cast<std::uint8_t*>(&salida[0]), static_cast<std::uint32_t>(largo), trabajo.data(), config,
                  entradas, extras);
    crypto_wipe(trabajo.data(), trabajo.size());
    return salida;
}

std::string hashear(const std::string& clave) {
    const std::string sal = cripto::aleatorio(kLargoSal);
    const std::string h = crudo(clave, sal, kMemoriaKiB, kPasadas, kLineas, kLargoHash);
    return "$argon2id$v=19$m=" + std::to_string(kMemoriaKiB) + ",t=" + std::to_string(kPasadas) +
           ",p=" + std::to_string(kLineas) + "$" + b64(sal) + "$" + b64(h);
}

bool verificar(const std::string& clave, const std::string& phc) {
    Partes p;
    if (!parsear(phc, p)) return false;
    try {
        return cripto::iguales(crudo(clave, p.sal, p.m, p.t, p.p, p.hash.size()), p.hash);
    } catch (...) {
        return false;
    }
}

bool necesitaRehash(const std::string& phc) {
    Partes p;
    if (!parsear(phc, p)) return true;
    return p.m < kMemoriaKiB || p.t < kPasadas || p.hash.size() < kLargoHash;
}

}  // namespace funshi::mcp::argon2
