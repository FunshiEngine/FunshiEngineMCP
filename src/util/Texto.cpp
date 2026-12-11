#include "util/Texto.h"

#include <algorithm>
#include <cctype>
#include <ctime>

namespace funshi::mcp::texto {

namespace {
const char kAlfabeto[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int valorBase64(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

int valorHex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
}  // namespace

std::string base64Codificar(const std::string& datos) {
    std::string salida;
    salida.reserve(((datos.size() + 2) / 3) * 4);
    std::size_t i = 0;
    while (i + 2 < datos.size()) {
        const auto a = static_cast<unsigned char>(datos[i]);
        const auto b = static_cast<unsigned char>(datos[i + 1]);
        const auto c = static_cast<unsigned char>(datos[i + 2]);
        salida.push_back(kAlfabeto[a >> 2]);
        salida.push_back(kAlfabeto[((a & 0x03) << 4) | (b >> 4)]);
        salida.push_back(kAlfabeto[((b & 0x0F) << 2) | (c >> 6)]);
        salida.push_back(kAlfabeto[c & 0x3F]);
        i += 3;
    }
    const std::size_t resto = datos.size() - i;
    if (resto == 1) {
        const auto a = static_cast<unsigned char>(datos[i]);
        salida.push_back(kAlfabeto[a >> 2]);
        salida.push_back(kAlfabeto[(a & 0x03) << 4]);
        salida += "==";
    } else if (resto == 2) {
        const auto a = static_cast<unsigned char>(datos[i]);
        const auto b = static_cast<unsigned char>(datos[i + 1]);
        salida.push_back(kAlfabeto[a >> 2]);
        salida.push_back(kAlfabeto[((a & 0x03) << 4) | (b >> 4)]);
        salida.push_back(kAlfabeto[(b & 0x0F) << 2]);
        salida.push_back('=');
    }
    return salida;
}

std::optional<std::string> base64Decodificar(const std::string& texto) {
    if (texto.size() % 4 != 0) return std::nullopt;
    std::string salida;
    salida.reserve(texto.size() / 4 * 3);
    for (std::size_t i = 0; i < texto.size(); i += 4) {
        int v[4];
        int relleno = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = texto[i + static_cast<std::size_t>(k)];
            if (c == '=') {
                // El relleno solo puede ir al final del ultimo bloque.
                if (i + 4 != texto.size() || k < 2) return std::nullopt;
                v[k] = 0;
                ++relleno;
            } else {
                if (relleno > 0) return std::nullopt;
                v[k] = valorBase64(c);
                if (v[k] < 0) return std::nullopt;
            }
        }
        salida.push_back(static_cast<char>((v[0] << 2) | (v[1] >> 4)));
        if (relleno < 2) salida.push_back(static_cast<char>(((v[1] & 0x0F) << 4) | (v[2] >> 2)));
        if (relleno < 1) salida.push_back(static_cast<char>(((v[2] & 0x03) << 6) | v[3]));
    }
    return salida;
}

std::string uriCodificar(const std::string& texto, bool conBarras) {
    static const char kHex[] = "0123456789ABCDEF";
    std::string salida;
    for (const char ch : texto) {
        const auto c = static_cast<unsigned char>(ch);
        const bool noReservado = std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~';
        if (noReservado || (conBarras && c == '/')) {
            salida.push_back(ch);
        } else {
            salida.push_back('%');
            salida.push_back(kHex[c >> 4]);
            salida.push_back(kHex[c & 0x0F]);
        }
    }
    return salida;
}

std::optional<std::string> uriDecodificar(const std::string& texto) {
    std::string salida;
    for (std::size_t i = 0; i < texto.size(); ++i) {
        if (texto[i] != '%') {
            salida.push_back(texto[i]);
            continue;
        }
        if (i + 2 >= texto.size()) return std::nullopt;
        const int alto = valorHex(texto[i + 1]);
        const int bajo = valorHex(texto[i + 2]);
        if (alto < 0 || bajo < 0) return std::nullopt;
        salida.push_back(static_cast<char>((alto << 4) | bajo));
        i += 2;
    }
    return salida;
}

bool esUtf8Valido(const std::string& texto) {
    std::size_t i = 0;
    const std::size_t n = texto.size();
    while (i < n) {
        const auto c = static_cast<unsigned char>(texto[i]);
        std::size_t largo = 0;
        std::uint32_t punto = 0;
        if (c < 0x80) {
            ++i;
            continue;
        } else if ((c & 0xE0) == 0xC0) {
            largo = 2;
            punto = c & 0x1F;
        } else if ((c & 0xF0) == 0xE0) {
            largo = 3;
            punto = c & 0x0F;
        } else if ((c & 0xF8) == 0xF0) {
            largo = 4;
            punto = c & 0x07;
        } else {
            return false;
        }
        if (i + largo > n) return false;
        for (std::size_t k = 1; k < largo; ++k) {
            const auto s = static_cast<unsigned char>(texto[i + k]);
            if ((s & 0xC0) != 0x80) return false;
            punto = (punto << 6) | (s & 0x3F);
        }
        // Rechaza formas demasiado largas, sustitutos y valores fuera de rango.
        if ((largo == 2 && punto < 0x80) || (largo == 3 && punto < 0x800) ||
            (largo == 4 && punto < 0x10000) || punto > 0x10FFFF ||
            (punto >= 0xD800 && punto <= 0xDFFF)) {
            return false;
        }
        i += largo;
    }
    return true;
}

std::string minusculas(std::string texto) {
    std::transform(texto.begin(), texto.end(), texto.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return texto;
}

bool empiezaCon(const std::string& texto, const std::string& prefijo) {
    return texto.size() >= prefijo.size() && texto.compare(0, prefijo.size(), prefijo) == 0;
}

bool terminaCon(const std::string& texto, const std::string& sufijo) {
    return texto.size() >= sufijo.size() &&
           texto.compare(texto.size() - sufijo.size(), sufijo.size(), sufijo) == 0;
}

std::string ahoraIsoUtc() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

}  // namespace funshi::mcp::texto
