// FunshiMCP: servidor Model Context Protocol del ecosistema FunshiEngine.
//
// Sin argumentos atiende por stdio (lo que esperan Claude Desktop, Claude Code
// y FunshiEngineAI). Con --http atiende Streamable HTTP en 127.0.0.1.
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "Configuracion/ProjectPaths.h"
#include "Configuracion/UbicacionMotor.h"
#include "protocolo/Protocolo.h"
#include "protocolo/Servidor.h"
#include "transporte/Http.h"
#include "transporte/Stdio.h"
#include "util/Cripto.h"
#include "util/Entorno.h"
#include "util/Sockets.h"

using namespace funshi::mcp;

namespace {

void ayuda() {
    std::cout << "FunshiMCP " << kVersionServidor << " - servidor MCP de FunshiEngine\n\n"
                 "Uso: FunshiMCP [opciones]\n\n"
                 "Transporte:\n"
                 "  --stdio                 JSON-RPC por stdin/stdout (por defecto)\n"
                 "  --http                  Streamable HTTP en http://<host>:<puerto>/mcp\n"
                 "  --host H                Direccion de escucha (por defecto 127.0.0.1)\n"
                 "  --port P                Puerto (por defecto 8765; 0 elige uno libre)\n"
                 "  --token T               Exige 'Authorization: Bearer T' (o FUNSHI_MCP_TOKEN)\n"
                 "  --allow-origin O        Origin extra permitido, ademas de localhost (repetible)\n"
                 "  --oauth                 OAuth integrado para claude.ai, ChatGPT y otros clientes remotos\n"
                 "  --clave C               Clave que se pide al autorizar (o FUNSHI_MCP_CLAVE; si falta se genera)\n"
                 "  --public-url U          URL publica (por ejemplo la del tunel), sin /mcp\n\n"
                 "Datos:\n"
                 "  --data-dir D            Carpeta FunshiEngine-DATA (igual que FUNSHI_DATA_DIR)\n"
                 "  --funshi-home H         Carpeta del ecosistema (igual que FUNSHI_HOME)\n"
                 "  --read-only             Solo herramientas que no escriben\n\n"
                 "Otros:\n"
                 "  --register              Escribe <FUNSHI_HOME>/registry/mcp.json y sale\n"
                 "  --version               Muestra la version y sale\n"
                 "  --help                  Muestra esta ayuda\n";
}

int registrar() {
    UbicacionMotor::RegistroHerramienta reg;
    reg.tool = "mcp";
    reg.version = kVersionServidor;
    reg.ejecutable = entorno::rutaEjecutable();
    reg.comando = reg.ejecutable;
    reg.transporte = "stdio";
    reg.raizDatos = ProjectPaths::directorioBase();
    std::string error;
    const std::string archivo = UbicacionMotor::archivoRegistroHerramienta("mcp");
    if (archivo.empty() || !UbicacionMotor::anotarHerramienta(archivo, reg, error)) {
        std::cerr << "No se pudo escribir el registro: " << (error.empty() ? "sin carpeta del ecosistema" : error) << "\n";
        return 1;
    }
    std::cout << archivo << "\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    bool http = false;
    bool soloLectura = false;
    bool registro = false;
    transporte::OpcionesHttp opcionesHttp;
    opcionesHttp.token = entorno::leer("FUNSHI_MCP_TOKEN");
    opcionesHttp.clave = entorno::leer("FUNSHI_MCP_CLAVE");

    std::vector<std::string> args(argv + 1, argv + argc);
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        auto valor = [&](const char* opcion) -> std::string {
            if (i + 1 >= args.size()) {
                std::cerr << "Falta el valor de " << opcion << "\n";
                std::exit(2);
            }
            return args[++i];
        };
        if (a == "--stdio") {
            http = false;
        } else if (a == "--http") {
            http = true;
        } else if (a == "--host") {
            opcionesHttp.host = valor("--host");
        } else if (a == "--port") {
            const std::string p = valor("--port");
            if (p.empty() || p.size() > 5 || p.find_first_not_of("0123456789") != std::string::npos ||
                std::stoi(p) > 65535) {
                std::cerr << "Puerto invalido: " << p << "\n";
                return 2;
            }
            opcionesHttp.puerto = std::stoi(p);
        } else if (a == "--token") {
            opcionesHttp.token = valor("--token");
        } else if (a == "--oauth") {
            opcionesHttp.oauth = true;
        } else if (a == "--clave") {
            opcionesHttp.clave = valor("--clave");
        } else if (a == "--public-url") {
            opcionesHttp.urlPublica = valor("--public-url");
            if (opcionesHttp.urlPublica.rfind("https://", 0) != 0 && opcionesHttp.urlPublica.rfind("http://", 0) != 0) {
                std::cerr << "--public-url debe empezar con https://\n";
                return 2;
            }
        } else if (a == "--allow-origin") {
            opcionesHttp.origenesPermitidos.push_back(valor("--allow-origin"));
        } else if (a == "--data-dir") {
            // Antes de cualquier uso de ProjectPaths: el motor cachea la raiz.
            entorno::fijar("FUNSHI_DATA_DIR", valor("--data-dir"));
        } else if (a == "--funshi-home") {
            entorno::fijar("FUNSHI_HOME", valor("--funshi-home"));
        } else if (a == "--read-only") {
            soloLectura = true;
        } else if (a == "--register") {
            registro = true;
        } else if (a == "--version") {
            std::cout << "FunshiMCP " << kVersionServidor << "\n";
            return 0;
        } else if (a == "--help" || a == "-h") {
            ayuda();
            return 0;
        } else {
            std::cerr << "Opcion desconocida: " << a << " (ver --help)\n";
            return 2;
        }
    }

    if (registro) return registrar();

    Servidor servidor(OpcionesServidor{soloLectura});
    if (!http) {
        transporte::prepararConsola();
        return transporte::atenderStdio(servidor, std::cin, std::cout);
    }

    if (!sockets::esLoopback(opcionesHttp.host) && opcionesHttp.token.empty() && !opcionesHttp.oauth) {
        std::cerr << "Para escuchar en " << opcionesHttp.host
                  << " hace falta --oauth o --token: sin autenticacion cualquiera en la red podria usarlo.\n";
        return 2;
    }
    bool claveGenerada = false;
    if (opcionesHttp.oauth) {
        if (opcionesHttp.clave.empty()) {
            opcionesHttp.clave = cripto::claveLegible();
            claveGenerada = true;
        } else if (opcionesHttp.clave.size() < 12) {
            std::cerr << "La clave tiene que tener al menos 12 caracteres.\n";
            return 2;
        }
    }
    transporte::ServidorHttp servidorHttp(servidor, opcionesHttp);
    std::string error;
    if (!servidorHttp.iniciar(error)) {
        std::cerr << "No se pudo abrir el puerto: " << error << "\n";
        return 1;
    }
    std::cerr << "FunshiMCP escuchando en http://" << opcionesHttp.host << ":" << servidorHttp.puerto() << "/mcp"
              << (opcionesHttp.token.empty() ? "" : " (con token)") << (opcionesHttp.oauth ? " (con OAuth)" : "") << "\n";
    if (!opcionesHttp.urlPublica.empty()) std::cerr << "URL para los clientes: " << opcionesHttp.urlPublica << "/mcp\n";
    if (claveGenerada) {
        std::cerr << "Clave de acceso para autorizar clientes: " << opcionesHttp.clave
                  << "\n(Se genera una nueva cada vez que arranca. Para fijarla usa --clave o FUNSHI_MCP_CLAVE.)\n";
    }
    std::cerr.flush();
    servidorHttp.atender();
    return 0;
}
