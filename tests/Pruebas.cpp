#include "Pruebas.h"

#include <chrono>
#include <iostream>
#include <stdexcept>
#include <vector>

#include "protocolo/Esquema.h"
#include "util/Entorno.h"

namespace pruebas {

namespace {

struct Caso {
    const char* nombre;
    std::function<void()> f;
};

std::vector<Caso>& casos() {
    static std::vector<Caso> c;
    return c;
}

struct FalloPrueba : std::runtime_error {
    using std::runtime_error::runtime_error;
};

int idSiguiente = 1;

}  // namespace

Registro::Registro(const char* nombre, std::function<void()> f) { casos().push_back({nombre, std::move(f)}); }

void fallo(const char* archivo, int linea, const std::string& mensaje) {
    throw FalloPrueba(std::string(archivo) + ":" + std::to_string(linea) + ": " + mensaje);
}

const std::filesystem::path& carpetaTemporal() {
    static const std::filesystem::path c = [] {
        const auto marca = std::chrono::steady_clock::now().time_since_epoch().count();
        auto p = std::filesystem::temp_directory_path() / ("funshi-mcp-pruebas-" + std::to_string(marca));
        std::filesystem::create_directories(p);
        return p;
    }();
    return c;
}

json metaModerna(const std::string& version) {
    return {{funshi::mcp::kMetaVersion, version},
            {funshi::mcp::kMetaCapacidades, json::object()},
            {funshi::mcp::kMetaCliente, {{"name", "pruebas"}, {"version", "1.0"}}}};
}

json solicitud(funshi::mcp::Servidor& s, funshi::mcp::EstadoConexion& e, const std::string& metodo, json params) {
    json m = {{"jsonrpc", "2.0"}, {"id", idSiguiente++}, {"method", metodo}, {"params", std::move(params)}};
    auto r = s.procesar(m, e);
    if (!r) fallo(__FILE__, __LINE__, "la solicitud " + metodo + " no tuvo respuesta");
    return *r;
}

json moderna(funshi::mcp::Servidor& s, const std::string& metodo, json params, const std::string& version) {
    params["_meta"] = metaModerna(version);
    funshi::mcp::EstadoConexion e;
    return solicitud(s, e, metodo, std::move(params));
}

json herramienta(funshi::mcp::Servidor& s, const std::string& nombre, json argumentos) {
    const json r = moderna(s, "tools/call", {{"name", nombre}, {"arguments", std::move(argumentos)}});
    if (!r.contains("result")) fallo(__FILE__, __LINE__, nombre + " devolvio error de protocolo: " + r.dump());
    const json& res = r["result"];
    if (!res.value("isError", false)) {
        const auto* h = s.catalogo().buscar(nombre);
        if (h && !h->esquemaSalida.is_null()) {
            if (!res.contains("structuredContent")) fallo(__FILE__, __LINE__, nombre + " no devolvio structuredContent");
            const auto problemas = funshi::mcp::esquema::validar(h->esquemaSalida, res["structuredContent"]);
            if (!problemas.empty()) {
                fallo(__FILE__, __LINE__, nombre + ": structuredContent no cumple outputSchema: " + problemas.front());
            }
            // El texto lleva el mismo JSON.
            if (json::parse(res["content"][0]["text"].get<std::string>()) != res["structuredContent"]) {
                fallo(__FILE__, __LINE__, nombre + ": el texto no coincide con structuredContent");
            }
        }
    }
    return res;
}

}  // namespace pruebas

int main() {
    namespace fs = std::filesystem;
    // Antes de cualquier uso del motor: ProjectPaths cachea la raiz de datos.
    const fs::path tmp = pruebas::carpetaTemporal();
    funshi::mcp::entorno::fijar("FUNSHI_DATA_DIR", (tmp / "FunshiEngine-DATA").string());
    funshi::mcp::entorno::fijar("FUNSHI_HOME", (tmp / "home").string());
    funshi::mcp::entorno::fijar("FUNSHI_SAVE_DIR", (tmp / "Saves").string());

    int fallidas = 0;
    for (const auto& c : pruebas::casos()) {
        try {
            c.f();
            std::cout << "[ ok ] " << c.nombre << "\n";
        } catch (const std::exception& e) {
            ++fallidas;
            std::cout << "[FALLA] " << c.nombre << "\n        " << e.what() << "\n";
        }
    }
    std::cout << "\n" << (pruebas::casos().size() - static_cast<std::size_t>(fallidas)) << "/" << pruebas::casos().size()
              << " pruebas pasaron\n";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    return fallidas == 0 ? 0 : 1;
}
