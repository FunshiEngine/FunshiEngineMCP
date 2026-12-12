// Prueba de punta a punta: lanza FunshiMCP como lo haria un cliente MCP
// (stdio, un JSON por linea) y revisa las respuestas y los archivos creados.
//
// Uso: funshi-mcp-e2e <ruta a FunshiMCP>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

int fallas = 0;

void verificar(bool cond, const std::string& que) {
    std::cout << (cond ? "[ ok ] " : "[FALLA] ") << que << "\n";
    if (!cond) ++fallas;
}

std::string comillas(const fs::path& p) { return "\"" + p.string() + "\""; }

int ejecutar(const std::string& comando) {
#ifdef _WIN32
    // cmd.exe /c quita el primer y el ultimo par de comillas: se envuelve todo
    // en un par extra para que las rutas con comillas sobrevivan.
    return std::system(("\"" + comando + "\"").c_str());
#else
    return std::system(comando.c_str());
#endif
}

std::string leerTodo(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream os;
    os << f.rdbuf();
    return os.str();
}

json meta() {
    return {{"io.modelcontextprotocol/protocolVersion", "2026-07-28"},
            {"io.modelcontextprotocol/clientCapabilities", json::object()},
            {"io.modelcontextprotocol/clientInfo", {{"name", "e2e"}, {"version", "1"}}}};
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Uso: funshi-mcp-e2e <ruta a FunshiMCP>\n";
        return 2;
    }
    const fs::path binario = fs::absolute(argv[1]);
    const auto marca = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path tmp = fs::temp_directory_path() / ("funshi-mcp-e2e-" + std::to_string(marca));
    fs::create_directories(tmp);
    const fs::path datos = tmp / "FunshiEngine-DATA";
    const fs::path home = tmp / "home";
    const std::string opciones = " --data-dir " + comillas(datos) + " --funshi-home " + comillas(home);

    // --version
    ejecutar(comillas(binario) + " --version > " + comillas(tmp / "version.txt"));
    verificar(leerTodo(tmp / "version.txt").find("FunshiMCP") != std::string::npos, "--version imprime el nombre");

    // Sesion stdio: era con initialize y era moderna en el mismo proceso.
    std::vector<json> entrada = {
        {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"},
         {"params", {{"protocolVersion", "2025-11-25"}, {"capabilities", json::object()},
                     {"clientInfo", {{"name", "e2e"}, {"version", "1"}}}}}},
        {{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}},
        {{"jsonrpc", "2.0"}, {"id", 2}, {"method", "tools/list"}},
        {{"jsonrpc", "2.0"}, {"id", 3}, {"method", "tools/call"},
         {"params", {{"name", "project_create"}, {"arguments", {{"nombre", "Juego E2E"}}}}}},
        {{"jsonrpc", "2.0"}, {"id", 4}, {"method", "tools/call"},
         {"params", {{"name", "asset_sound_create"},
                     {"arguments", {{"proyecto", "Juego E2E"}, {"ruta", "sonidos/moneda.wav"}, {"onda", "square"},
                                    {"frecuencia", 900}, {"frecuenciaFinal", 1800}, {"duracion", 0.1}}}}}},
        {{"jsonrpc", "2.0"}, {"id", 5}, {"method", "server/discover"}, {"params", {{"_meta", meta()}}}},
        {{"jsonrpc", "2.0"}, {"id", 6}, {"method", "resources/read"},
         {"params", {{"uri", "funshi://proyecto/Juego%20E2E"}, {"_meta", meta()}}}},
        {{"jsonrpc", "2.0"}, {"id", 7}, {"method", "tools/call"},
         {"params", {{"name", "scene_create"}, {"arguments", {{"proyecto", "Juego E2E"}}}}}},
        {{"jsonrpc", "2.0"}, {"id", 8}, {"method", "tools/call"},
         {"params", {{"name", "scene_object_create"},
                     {"arguments", {{"proyecto", "Juego E2E"},
                                    {"objetos", {{{"nombre", "Moneda"},
                                                  {"componentes", {{{"type", "AudioSource"}, {"clip", "sonidos/moneda.wav"}}}}}}}}}}}},
    };
    {
        std::ofstream f(tmp / "entrada.jsonl", std::ios::binary);
        for (const auto& m : entrada) f << m.dump() << "\n";
        f << "esto no es json\n";
    }
    const int codigo = ejecutar(comillas(binario) + opciones + " < " + comillas(tmp / "entrada.jsonl") + " > " +
                                comillas(tmp / "salida.jsonl") + " 2> " + comillas(tmp / "stderr.txt"));
    verificar(codigo == 0, "FunshiMCP termina bien al cerrarse stdin");

    std::vector<json> salida;
    {
        std::istringstream in(leerTodo(tmp / "salida.jsonl"));
        std::string linea;
        bool todasJson = true;
        bool sinRetorno = true;
        while (std::getline(in, linea)) {
            if (!linea.empty() && linea.back() == '\r') sinRetorno = false;
            try {
                salida.push_back(json::parse(linea));
            } catch (...) {
                todasJson = false;
            }
        }
        verificar(todasJson, "stdout solo tiene JSON-RPC");
        verificar(sinRetorno, "las lineas terminan en \\n, sin \\r");
    }
    verificar(salida.size() == 9, "una respuesta por solicitud y ninguna por la notificacion");
    if (salida.size() == 9) {
        verificar(salida[0]["result"]["protocolVersion"] == "2025-11-25", "initialize negocia 2025-11-25");
        verificar(salida[1]["result"]["tools"].size() >= 18, "tools/list trae las herramientas");
        verificar(salida[2]["result"]["isError"] == false, "project_create funciona");
        verificar(salida[3]["result"]["structuredContent"]["detalle"]["durationSeconds"].get<double>() > 0.05,
                  "asset_sound_create genera el WAV");
        verificar(salida[4]["result"]["resultType"] == "complete", "server/discover responde en la era moderna");
        const json proyecto = json::parse(salida[5]["result"]["contents"][0]["text"].get<std::string>());
        verificar(proyecto["nombre"] == "Juego E2E", "resources/read devuelve el proyecto");
        verificar(salida[6]["result"]["isError"] == false, "scene_create crea la escena");
        verificar(salida[7]["result"]["structuredContent"]["ids"].size() == 1, "scene_object_create crea el objeto");
        verificar(salida[8]["error"]["code"] == -32700, "una linea rota se responde con -32700");
    }
    verificar(fs::is_regular_file(datos / "Proyects" / "Juego E2E" / "srcJuego E2E" / "sonidos" / "moneda.wav"),
              "el WAV quedo en la carpeta del proyecto");
    verificar(fs::is_regular_file(datos / "Proyects" / "Juego E2E" / "Memory" / "Binarios" / "SceneBBDDObjetos.txt"),
              "la escena quedo en Memory/Binarios");

    // --register escribe el registro del ecosistema.
    ejecutar(comillas(binario) + opciones + " --register > " + comillas(tmp / "registro.txt"));
    const fs::path registro = home / "registry" / "mcp.json";
    verificar(fs::is_regular_file(registro), "--register escribe registry/mcp.json");
    if (fs::is_regular_file(registro)) {
        const json r = json::parse(leerTodo(registro));
        verificar(r.value("tool", "") == "mcp" && r.value("transport", "") == "stdio", "mcp.json declara stdio");
        verificar(fs::equivalent(fs::u8path(r.value("executable", "")), binario), "mcp.json apunta a este binario");
    }

    std::error_code ec;
    fs::remove_all(tmp, ec);
    std::cout << (fallas == 0 ? "\nTodo bien\n" : "\nHubo fallas\n");
    return fallas == 0 ? 0 : 1;
}
