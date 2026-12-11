// FunshiMCP: servidor Model Context Protocol del ecosistema FunshiEngine.
//
// Sin argumentos atiende por stdio (lo que esperan Claude Desktop, Claude Code
// y FunshiEngineAI). Con --http atiende Streamable HTTP en 127.0.0.1.
#include <cstdlib>
#include <ctime>
#include <memory>
#include <iostream>
#include <string>
#include <vector>

#include "Configuracion/ProjectPaths.h"
#include "Configuracion/UbicacionMotor.h"
#include "protocolo/Protocolo.h"
#include "protocolo/Servidor.h"
#include "transporte/Http.h"
#include "transporte/Stdio.h"
#include "auth/Correo.h"
#include "auth/Cuentas.h"
#include "transporte/OAuth.h"
#include "util/Rutas.h"
#include "util/Entorno.h"
#include "util/Sockets.h"

using namespace funshi::mcp;

namespace {

void ayuda() {
    std::cout << "FunshiMCP " << kVersionServidor << " - servidor MCP de FunshiEngine\n\n"
                 "Uso: FunshiMCP [opciones]\n\n"
                 "Transporte:\n"
                 "  --stdio                    JSON-RPC por stdin/stdout (por defecto)\n"
                 "  --http                     Streamable HTTP en http://<host>:<puerto>/mcp\n"
                 "  --host H                   Direccion de escucha (por defecto 127.0.0.1)\n"
                 "  --port P                   Puerto (por defecto 8765; 0 elige uno libre)\n"
                 "  --allow-origin O           Origin extra permitido, ademas de localhost (repetible)\n"
                 "  --oauth                    Cuentas y OAuth para claude.ai, ChatGPT y otros clientes remotos\n"
                 "  --public-url U             URL publica (por ejemplo la del tunel), sin /mcp\n\n"
                 "Cuentas (para --oauth; se guardan cifradas en --usuarios):\n"
                 "  --usuarios D               Carpeta de las cuentas (o FUNSHI_MCP_USUARIOS)\n"
                 "  --agregar-usuario CORREO   Invita a una persona (muestra el codigo de invitacion)\n"
                 "  --agregar-lector CORREO    Igual, pero la cuenta solo puede leer\n"
                 "  --restablecer-usuario C    Borra la clave de esa cuenta y da un codigo nuevo\n"
                 "  --quitar-usuario CORREO    Borra la cuenta y sus sesiones\n"
                 "  --listar-usuarios          Muestra las cuentas\n"
                 "  --hay-usuarios             Sale con 0 si hay al menos una cuenta y con 1 si no\n"
                 "  --cerrar-sesiones C|todos  Cierra las sesiones abiertas de una cuenta o de todas\n"
                 "  --token-personal CORREO    Crea un token fijo (fmcp_...) para clientes sin OAuth\n"
                 "  --probar-correo CORREO     Manda un correo de prueba con la configuracion actual\n\n"
                 "Correo (opcional; para invitaciones y para 'me olvide la clave'):\n"
                 "  FUNSHI_MCP_SMTP_URL, FUNSHI_MCP_SMTP_USUARIO, FUNSHI_MCP_SMTP_CLAVE, FUNSHI_MCP_SMTP_DE\n"
                 "  o FUNSHI_MCP_COMANDO_CORREO y FUNSHI_MCP_CORREO_DE (ver README)\n\n"
                 "Datos:\n"
                 "  --data-dir D               Carpeta FunshiEngine-DATA (igual que FUNSHI_DATA_DIR)\n"
                 "  --funshi-home H            Carpeta del ecosistema (igual que FUNSHI_HOME)\n"
                 "  --read-only                Solo herramientas que no escriben\n\n"
                 "Otros:\n"
                 "  --register                 Escribe <FUNSHI_HOME>/registry/mcp.json y sale\n"
                 "  --version                  Muestra la version y sale\n"
                 "  --help                     Muestra esta ayuda\n";
}

std::int64_t ahora() { return static_cast<std::int64_t>(std::time(nullptr)); }

std::unique_ptr<auth::Cuentas> abrirCuentas(const std::string& carpeta) {
    std::string error;
    const auto ruta = carpeta.empty() ? auth::Cuentas::carpetaPorDefecto() : rutas::desdeUtf8(carpeta);
    auto cuentas = auth::Cuentas::abrir(ruta, error);
    if (!cuentas) std::cerr << "No se pudieron abrir las cuentas: " << error << "\n";
    return cuentas;
}

// nullptr y mensaje si la configuracion de correo existe pero esta mal.
bool enviadorDeCorreo(std::unique_ptr<auth::Enviador>& enviador) {
    std::string error;
    enviador = auth::enviadorDesdeEntorno(error);
    if (!error.empty()) {
        std::cerr << "Configuracion de correo incompleta: " << error << "\n";
        return false;
    }
    return true;
}

std::string fecha(std::int64_t t) {
    if (t <= 0) return "-";
    const std::time_t x = static_cast<std::time_t>(t);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &x);
#else
    localtime_r(&x, &local);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &local);
    return buf;
}

int mostrarInvitacion(auth::Cuentas& cuentas, const std::string& correo, const std::string& codigo, bool nueva) {
    std::cout << (nueva ? "Invitacion para " : "Codigo nuevo para ") << auth::Cuentas::normalizarCorreo(correo)
              << "\n\n  Codigo: " << codigo << "\n\n"
              << "Vence en 7 dias. La primera vez que conecte su cliente (claude.ai, ChatGPT...), en la pagina de\n"
                 "FunshiMCP elige \"Es mi primera vez\", escribe su correo, este codigo y la clave que quiera.\n";
    std::unique_ptr<auth::Enviador> enviador;
    if (!enviadorDeCorreo(enviador)) return 1;
    if (!enviador) {
        std::cout << "(No hay correo configurado: pasale el codigo por un canal privado.)\n";
        return 0;
    }
    if (!cuentas.puedeRecibirCorreo(correo, ahora())) {
        std::cout << "(No se mando el correo: ya se mandaron varios a esa direccion en la ultima hora.)\n";
        return 0;
    }
    auth::Mensaje m;
    m.para = auth::Cuentas::normalizarCorreo(correo);
    m.asunto = "Tu invitaci\xc3\xb3n a FunshiEngine MCP";
    m.cuerpo = "Te invitaron a usar el servidor MCP de FunshiEngine.\n\n"
               "C\xc3\xb3" "digo de invitaci\xc3\xb3n: " + codigo +
               "\n\nCuando conectes tu cliente (claude.ai, ChatGPT u otro) se abre la p\xc3\xa1gina de FunshiMCP. "
               "Eleg\xc3\xad \"Es mi primera vez\", escrib\xc3\xad tu correo, este c\xc3\xb3" "digo y la clave que quieras usar.\n\n"
               "El c\xc3\xb3" "digo vence en 7 d\xc3\xad" "as y sirve una sola vez.\n";
    std::string error;
    if (enviador->enviar(m, error)) {
        std::cout << "Tambien se mando por correo (" << enviador->descripcion() << ").\n";
    } else {
        std::cout << "No se pudo mandar el correo: " << error << "\nPasale el codigo por un canal privado.\n";
    }
    return 0;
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
    std::string carpetaUsuarios;
    std::string comando, argumento;  // administracion de cuentas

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
        auto administrar = [&](bool conArgumento) {
            if (!comando.empty()) {
                std::cerr << "Usa una sola opcion de cuentas a la vez (" << comando << " y " << a << ")\n";
                std::exit(2);
            }
            comando = a;
            if (conArgumento) argumento = valor(a.c_str());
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
        } else if (a == "--token" || a == "--clave") {
            std::cerr << a << " ya no existe: ahora cada persona tiene su cuenta. Crea una con --agregar-usuario "
                               "y, para clientes sin OAuth, un token con --token-personal (ver --help).\n";
            return 2;
        } else if (a == "--oauth") {
            opcionesHttp.oauth = true;
        } else if (a == "--public-url") {
            opcionesHttp.urlPublica = valor("--public-url");
            if (opcionesHttp.urlPublica.rfind("https://", 0) != 0 && opcionesHttp.urlPublica.rfind("http://", 0) != 0) {
                std::cerr << "--public-url debe empezar con https://\n";
                return 2;
            }
        } else if (a == "--allow-origin") {
            opcionesHttp.origenesPermitidos.push_back(valor("--allow-origin"));
        } else if (a == "--usuarios") {
            carpetaUsuarios = valor("--usuarios");
        } else if (a == "--agregar-usuario" || a == "--agregar-lector" || a == "--restablecer-usuario" ||
                   a == "--quitar-usuario" || a == "--cerrar-sesiones" || a == "--token-personal" ||
                   a == "--probar-correo") {
            administrar(true);
        } else if (a == "--listar-usuarios" || a == "--hay-usuarios") {
            administrar(false);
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

    if (comando == "--probar-correo") {
        std::unique_ptr<auth::Enviador> enviador;
        if (!enviadorDeCorreo(enviador)) return 1;
        if (!enviador) {
            std::cerr << "No hay correo configurado (FUNSHI_MCP_SMTP_URL o FUNSHI_MCP_COMANDO_CORREO).\n";
            return 1;
        }
        auth::Mensaje m{argumento, "Prueba de FunshiEngine MCP",
                        "Si te llego este correo, FunshiMCP ya puede mandar invitaciones y c\xc3\xb3" "digos de recuperaci\xc3\xb3n.\n"};
        std::string error;
        if (!enviador->enviar(m, error)) {
            std::cerr << "No se pudo mandar: " << error << "\n";
            return 1;
        }
        std::cout << "Correo de prueba mandado con " << enviador->descripcion() << ".\n";
        return 0;
    }
    if (!comando.empty()) {
        auto cuentas = abrirCuentas(carpetaUsuarios);
        if (!cuentas) return 1;
        std::string error, codigo;
        if (comando == "--hay-usuarios") return cuentas->hayCuentas() ? 0 : 1;
        if (comando == "--listar-usuarios") {
            const auto lista = cuentas->listar();
            if (lista.empty()) std::cout << "No hay cuentas. Crea una con --agregar-usuario CORREO.\n";
            for (const auto& c : lista) {
                std::cout << c.correo << "  " << (c.activa() ? "activa" : "invitada") << (c.soloLectura ? ", solo lectura" : "")
                          << "  creada " << fecha(c.creada) << "\n";
            }
            std::cout << "Archivo: " << rutas::aUtf8(cuentas->carpeta()) << "\n";
            return 0;
        }
        if (comando == "--agregar-usuario" || comando == "--agregar-lector") {
            if (!cuentas->invitar(argumento, comando == "--agregar-lector", ahora(), codigo, error)) {
                std::cerr << error << "\n";
                return 1;
            }
            return mostrarInvitacion(*cuentas, argumento, codigo, true);
        }
        if (comando == "--restablecer-usuario") {
            if (!cuentas->restablecer(argumento, ahora(), codigo, error)) {
                std::cerr << error << "\n";
                return 1;
            }
            return mostrarInvitacion(*cuentas, argumento, codigo, false);
        }
        if (comando == "--quitar-usuario") {
            if (!cuentas->quitar(argumento, error)) {
                std::cerr << error << "\n";
                return 1;
            }
            std::cout << "Se borro la cuenta " << auth::Cuentas::normalizarCorreo(argumento) << " y sus sesiones.\n";
            return 0;
        }
        if (comando == "--cerrar-sesiones") {
            const bool todas = argumento == "todos" || argumento == "todas";
            const int n = cuentas->cerrarSesiones(todas ? std::string() : argumento);
            if (n < 0) {
                std::cerr << "No hay ninguna cuenta con el correo " << argumento << "\n";
                return 1;
            }
            std::cout << "Sesiones cerradas (" << n << (n == 1 ? " cuenta" : " cuentas")
                      << "). Los clientes van a tener que autorizar de nuevo.\n";
            return 0;
        }
        if (comando == "--token-personal") {
            std::string token;
            if (!cuentas->crearTokenPersonal(argumento, "terminal", ahora(), token, error)) {
                std::cerr << error << "\n";
                return 1;
            }
            std::cout << token << "\n";
            std::cerr << "Guardalo como un secreto: se muestra una sola vez. Usalo como 'Authorization: Bearer <token>'.\n"
                         "Deja de servir si esa persona cambia la clave o si usas --cerrar-sesiones.\n";
            return 0;
        }
    }

    Servidor servidor(OpcionesServidor{soloLectura});
    if (!http) {
        transporte::prepararConsola();
        return transporte::atenderStdio(servidor, std::cin, std::cout);
    }

    if (!sockets::esLoopback(opcionesHttp.host) && !opcionesHttp.oauth) {
        std::cerr << "Para escuchar en " << opcionesHttp.host
                  << " hace falta --oauth: sin autenticacion cualquiera en la red podria usarlo.\n";
        return 2;
    }
    std::unique_ptr<auth::Cuentas> cuentas;
    std::unique_ptr<auth::ColaCorreo> cola;
    std::unique_ptr<transporte::Autorizacion> oauth;
    std::unique_ptr<Servidor> servidorLectura;
    std::string descripcionCorreo;
    if (opcionesHttp.oauth) {
        cuentas = abrirCuentas(carpetaUsuarios);
        if (!cuentas) return 1;
        if (!cuentas->hayCuentas()) {
            std::cerr << "Todavia no hay cuentas. Crea la tuya primero:\n\n  FunshiMCP --agregar-usuario tu@correo\n\n"
                         "Eso muestra un codigo de invitacion; la primera vez que conectes un cliente elegis tu clave con el.\n";
            return 2;
        }
        std::unique_ptr<auth::Enviador> enviador;
        if (!enviadorDeCorreo(enviador)) return 2;
        if (enviador) {
            descripcionCorreo = enviador->descripcion();
            cola = std::make_unique<auth::ColaCorreo>(std::move(enviador));
        }
        oauth = std::make_unique<transporte::Autorizacion>(*cuentas, cola.get());
        if (!soloLectura) {
            servidorLectura = std::make_unique<Servidor>(OpcionesServidor{true});
            opcionesHttp.servidorLectura = servidorLectura.get();
        } else {
            opcionesHttp.servidorLectura = &servidor;
        }
    }
    transporte::ServidorHttp servidorHttp(servidor, opcionesHttp, oauth.get());
    std::string error;
    if (!servidorHttp.iniciar(error)) {
        std::cerr << "No se pudo abrir el puerto: " << error << "\n";
        return 1;
    }
    std::cerr << "FunshiMCP escuchando en http://" << opcionesHttp.host << ":" << servidorHttp.puerto() << "/mcp"
              << (opcionesHttp.oauth ? " (con cuentas y OAuth)" : "") << "\n";
    if (!opcionesHttp.urlPublica.empty()) std::cerr << "URL para los clientes: " << opcionesHttp.urlPublica << "/mcp\n";
    if (opcionesHttp.oauth) {
        std::cerr << "Cuentas: " << rutas::aUtf8(cuentas->carpeta()) << "\n"
                  << "Correo: " << (descripcionCorreo.empty() ? "sin configurar (la recuperacion de clave la haces vos con --restablecer-usuario)" : descripcionCorreo)
                  << "\n";
    }
    std::cerr.flush();
    servidorHttp.atender();
    return 0;
}
