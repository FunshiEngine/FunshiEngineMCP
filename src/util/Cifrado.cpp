#include "util/Cifrado.h"

#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <system_error>

extern "C" {
#include "monocypher.h"
}

#include "util/Cripto.h"
#include "util/Entorno.h"
#include "util/Texto.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dpapi.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace funshi::mcp::cifrado {

namespace fs = std::filesystem;

namespace {

const std::string kMagia = std::string("FMCP") + '\x01';
constexpr std::size_t kNonce = 24;
constexpr std::size_t kMac = 16;
const std::string kMagiaLlave = "FMCPKEY1";

const std::uint8_t* u8(const std::string& s) { return reinterpret_cast<const std::uint8_t*>(s.data()); }
std::uint8_t* u8(std::string& s) { return reinterpret_cast<std::uint8_t*>(&s[0]); }

bool leerTodo(const fs::path& ruta, std::string& datos) {
    std::ifstream f(ruta, std::ios::binary);
    if (!f) return false;
    datos.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

std::optional<std::string> desdeBase64Url(std::string s) {
    for (char& c : s) {
        if (c == '-') c = '+';
        if (c == '_') c = '/';
    }
    while (s.size() % 4 != 0) s.push_back('=');
    return texto::base64Decodificar(s);
}

#ifdef _WIN32
bool protegerDpapi(const std::string& plano, std::string& salida) {
    DATA_BLOB entrada{static_cast<DWORD>(plano.size()), reinterpret_cast<BYTE*>(const_cast<char*>(plano.data()))};
    DATA_BLOB resultado{};
    if (!CryptProtectData(&entrada, L"FunshiMCP", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &resultado)) return false;
    salida.assign(reinterpret_cast<char*>(resultado.pbData), resultado.cbData);
    LocalFree(resultado.pbData);
    return true;
}
bool desprotegerDpapi(const std::string& protegido, std::string& salida) {
    DATA_BLOB entrada{static_cast<DWORD>(protegido.size()), reinterpret_cast<BYTE*>(const_cast<char*>(protegido.data()))};
    DATA_BLOB resultado{};
    if (!CryptUnprotectData(&entrada, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &resultado)) return false;
    salida.assign(reinterpret_cast<char*>(resultado.pbData), resultado.cbData);
    SecureZeroMemory(resultado.pbData, resultado.cbData);
    LocalFree(resultado.pbData);
    return true;
}
#endif

}  // namespace

void limpiar(std::string& datos) {
    if (!datos.empty()) crypto_wipe(u8(datos), datos.size());
    datos.clear();
}

std::string sellar(const std::string& llave, const std::string& plano, const std::string& contexto) {
    if (llave.size() != kLargoLlave) throw std::invalid_argument("llave de cifrado invalida");
    const std::string nonce = cripto::aleatorio(kNonce);
    std::string mac(kMac, '\0');
    std::string cifrado(plano.size(), '\0');
    crypto_aead_lock(plano.empty() ? nullptr : u8(cifrado), u8(mac), u8(llave), u8(nonce), u8(contexto), contexto.size(),
                     u8(plano), plano.size());
    return kMagia + nonce + mac + cifrado;
}

std::optional<std::string> abrir(const std::string& llave, const std::string& sobre, const std::string& contexto) {
    if (llave.size() != kLargoLlave || sobre.size() < kMagia.size() + kNonce + kMac) return std::nullopt;
    if (sobre.compare(0, kMagia.size(), kMagia) != 0) return std::nullopt;
    const std::string nonce = sobre.substr(kMagia.size(), kNonce);
    const std::string mac = sobre.substr(kMagia.size() + kNonce, kMac);
    const std::string cifrado = sobre.substr(kMagia.size() + kNonce + kMac);
    std::string plano(cifrado.size(), '\0');
    if (crypto_aead_unlock(plano.empty() ? nullptr : u8(plano), u8(mac), u8(llave), u8(nonce), u8(contexto), contexto.size(),
                           u8(cifrado), cifrado.size()) != 0) {
        return std::nullopt;
    }
    return plano;
}

void restringir(const fs::path& ruta, bool esCarpeta) {
#ifdef _WIN32
    (void)ruta;
    (void)esCarpeta;
#else
    std::error_code ec;
    fs::permissions(ruta, esCarpeta ? fs::perms::owner_all : (fs::perms::owner_read | fs::perms::owner_write),
                    fs::perm_options::replace, ec);
#endif
}

bool obtenerLlave(const fs::path& archivo, std::string& llave, std::string& error) {
    const std::string externa = entorno::leer("FUNSHI_MCP_LLAVE");
    if (!externa.empty()) {
        const auto d = desdeBase64Url(externa);
        if (!d || d->size() != kLargoLlave) {
            error = "FUNSHI_MCP_LLAVE debe ser base64url de 32 bytes";
            return false;
        }
        llave = *d;
        return true;
    }

    std::string guardado;
    if (leerTodo(archivo, guardado)) {
        if (guardado.compare(0, kMagiaLlave.size(), kMagiaLlave) != 0) {
            error = "El archivo de llave " + archivo.string() + " no es valido";
            return false;
        }
        std::string cuerpo = guardado.substr(kMagiaLlave.size());
#ifdef _WIN32
        if (!desprotegerDpapi(cuerpo, llave)) {
            error = "Windows no pudo abrir la llave (DPAPI). Solo el usuario de Windows que la creo puede usarla.";
            return false;
        }
#else
        llave = cuerpo;
        restringir(archivo, false);
#endif
        limpiar(cuerpo);
        if (llave.size() != kLargoLlave) {
            error = "La llave guardada tiene un largo incorrecto";
            return false;
        }
        return true;
    }

    // No existe: se crea.
    std::error_code ec;
    fs::create_directories(archivo.parent_path(), ec);
    restringir(archivo.parent_path(), true);
    llave = cripto::aleatorio(kLargoLlave);
    std::string cuerpo;
#ifdef _WIN32
    if (!protegerDpapi(llave, cuerpo)) {
        error = "Windows no pudo proteger la llave (DPAPI)";
        return false;
    }
    std::ofstream f(archivo, std::ios::binary | std::ios::trunc);
    f << kMagiaLlave << cuerpo;
    if (!f) {
        error = "No se pudo escribir " + archivo.string();
        return false;
    }
#else
    cuerpo = llave;
    const std::string datos = kMagiaLlave + cuerpo;
    const int fd = ::open(archivo.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
        error = "No se pudo crear " + archivo.string();
        return false;
    }
    const bool ok = ::write(fd, datos.data(), datos.size()) == static_cast<ssize_t>(datos.size());
    ::close(fd);
    if (!ok) {
        error = "No se pudo escribir " + archivo.string();
        return false;
    }
#endif
    return true;
}

}  // namespace funshi::mcp::cifrado
