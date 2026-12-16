// Herramientas del ecosistema y de proyectos.
#include <system_error>

#include "Configuracion/ProjectManager.h"
#include "Configuracion/ProjectPaths.h"
#include "Configuracion/Proyecto/ImportarProyecto.h"
#include "herramientas/Comun.h"

namespace funshi::mcp {

using namespace comun;

namespace {

json salidaProyectoResumen() {
    return {{"type", "object"},
            {"properties",
             {{"nombre", {{"type", "string"}}},
              {"valido", {{"type", "boolean"}}},
              {"ruta", {{"type", "string"}}},
              {"rutaSrc", {{"type", "string"}}}}},
            {"required", {"nombre", "valido", "ruta", "rutaSrc"}}};
}

std::string textoProblemaImportar(ImportarProyecto::Problema p) {
    using P = ImportarProyecto::Problema;
    switch (p) {
        case P::Ninguno: return "";
        case P::NoExiste: return "La ruta no existe";
        case P::NoEsProyecto: return "La carpeta no es un proyecto de FunshiEngine (le falta Memory/ o src<Nombre>/)";
        case P::YaEstaEnProyectos: return "El proyecto ya esta dentro de la carpeta de proyectos";
        case P::NombreInvalido: return "El nombre no sirve como nombre de carpeta";
        case P::NombreRepetido: return "Ya hay un proyecto con ese nombre";
        case P::ErrorCopia: return "Fallo el disco al copiar o renombrar";
    }
    return "Error desconocido";
}

}  // namespace

void registrarEcosistemaYProyectos(Catalogo& c) {
    c.agregar({
        "ecosystem_info",
        "Estado del ecosistema FunshiEngine",
        "Devuelve donde viven los datos de FunshiEngine en esta maquina (FUNSHI_HOME, carpeta "
        "FunshiEngine-DATA, carpeta de proyectos) y que herramientas del ecosistema estan "
        "registradas (motor, CLI, Assets, AI, MCP) con su version y ejecutable. Usala primero si "
        "no sabes si el motor esta instalado o donde estan los proyectos. No modifica nada.",
        esquemaObjeto(json::object()),
        esquemaSalida({{"funshiHome", {{"type", "string"}}},
                       {"carpetaDatos", {{"type", "string"}}},
                       {"carpetaProyectos", {{"type", "string"}}},
                       {"herramientas", {{"type", "object"}}}},
                      {"funshiHome", "carpetaDatos", "carpetaProyectos", "herramientas"}),
        true, false, true,
        [](const json&) { return ResultadoHerramienta{infoEcosistema(), {}}; },
    });

    c.agregar({
        "project_list",
        "Listar proyectos",
        "Lista los proyectos de la carpeta de proyectos del motor, ordenados por nombre. Cada uno "
        "trae nombre, si esta completo (valido) y sus rutas. Los nombres que devuelve son los que "
        "piden las demas herramientas en el campo 'proyecto'. No modifica nada.",
        esquemaObjeto(json::object()),
        esquemaSalida({{"carpetaProyectos", {{"type", "string"}}},
                       {"cantidad", {{"type", "integer"}}},
                       {"proyectos", {{"type", "array"}, {"items", salidaProyectoResumen()}}}},
                      {"carpetaProyectos", "cantidad", "proyectos"}),
        true, false, true,
        [](const json&) { return ResultadoHerramienta{listaProyectos(), {}}; },
    });

    c.agregar({
        "project_info",
        "Detalle de un proyecto",
        "Devuelve el detalle de un proyecto: rutas (raiz, src, Memory), datos del archivo .fnep "
        "(version de formato y del motor que lo creo), la configuracion del proyecto "
        "(ConfiguracionProyecto.json, o null si el editor todavia no la escribio), cuantos archivos "
        "y bytes hay en src, cuantos objetos tiene la escena guardada y cuantos diagnosticos y "
        "errores hay registrados. No modifica nada.",
        esquemaObjeto({{"proyecto", propiedadProyecto()}}, {"proyecto"}),
        esquemaSalida({{"nombre", {{"type", "string"}}},
                       {"valido", {{"type", "boolean"}}},
                       {"ruta", {{"type", "string"}}},
                       {"rutaSrc", {{"type", "string"}}},
                       {"rutaMemory", {{"type", "string"}}},
                       {"archivoProyecto", {{"type", {"object", "null"}}}},
                       {"configuracion", {{"type", {"object", "array", "string", "number", "boolean", "null"}}}},
                       {"src", {{"type", "object"}}},
                       {"escena", {{"type", "object"}}},
                       {"diagnosticos", {{"type", "object"}}}},
                      {"nombre", "valido", "ruta", "rutaSrc", "src", "escena", "diagnosticos"}),
        true, false, true,
        [](const json& a) {
            return ResultadoHerramienta{detalleProyecto(requerirProyecto(a["proyecto"].get<std::string>())), {}};
        },
    });

    c.agregar({
        "project_create",
        "Crear proyecto",
        "Crea un proyecto vacio con la misma estructura que el editor: <ubicacion>/<nombre>/ "
        "(por defecto <Proyects>/<nombre>/) con Memory/Binarios/Scene/, la carpeta de assets "
        "src<nombre>/ y el archivo <nombre>.fnep, y lo registra en proyectos.json. Falla si ya "
        "existe un proyecto con ese nombre (no pisa nada). El nombre no puede tener "
        "/ \\ : * ? \" < > | ni '..'. Devuelve el proyecto creado; despues se le agregan archivos "
        "con file_write y assets con las herramientas asset_*.",
        esquemaObjeto({{"nombre",
                        {{"type", "string"},
                         {"minLength", 1},
                         {"maxLength", 100},
                         {"description", "Nombre del proyecto nuevo, por ejemplo 'MiJuego'."}}},
                       {"ubicacion",
                        {{"type", "string"},
                         {"minLength", 1},
                         {"description",
                          "Carpeta padre opcional donde crear el proyecto (por defecto Proyects/)."}}}},
                      {"nombre"}),
        salidaProyectoResumen(),
        false, false, false,
        [](const json& a) {
            const std::string nombre = a["nombre"].get<std::string>();
            const std::string ubicacion = a.value("ubicacion", std::string());
            const std::string problema = problemaConNombre(nombre);
            if (!problema.empty()) throw ErrorHerramienta(problema);
            if (buscarProyecto(nombre)) throw ErrorHerramienta("Ya existe un proyecto llamado '" + nombre + "'");
            std::error_code ec;
#ifdef FUNSHI_MCP_TIENE_REGISTRO_PROYECTOS
            const bool creado = ProjectManager::crearProyectoNuevo(nombre, ec, ubicacion);
#else
            if (!ubicacion.empty()) {
                throw ErrorHerramienta(
                    "Esta compilacion del motor no soporta ubicaciones externas (actualiza FunshiEngineOpenGL)");
            }
            const bool creado = ProjectManager::crearProyectoNuevo(nombre, ec);
#endif
            if (!creado) {
                throw ErrorHerramienta("No se pudo crear el proyecto '" + nombre + "': " +
                                       (ec ? ec.message() : std::string("error desconocido")));
            }
            const auto p = buscarProyecto(nombre);
            if (!p) throw ErrorHerramienta("El proyecto se creo pero no aparece en la lista");
            return ResultadoHerramienta{resumenProyecto(*p), {}};
        },
    });

    c.agregar({
        "project_import",
        "Importar proyecto",
        "Importa un proyecto existente ubicado en otro lugar del disco registrandolo en "
        "proyectos.json. Con 'vincular': true lo registra en su ubicacion actual sin copiar "
        "archivos; con 'vincular': false (por defecto) lo copia a 'ubicacion' (o a Proyects/ si "
        "no se indica) sin modificar el origen. 'origen' es la ruta absoluta a la carpeta del "
        "proyecto o a su archivo .fnep.",
        esquemaObjeto({{"origen",
                        {{"type", "string"},
                         {"minLength", 1},
                         {"description", "Ruta absoluta a la carpeta del proyecto o a su .fnep."}}},
                       {"nombre",
                        {{"type", "string"},
                         {"minLength", 1},
                         {"maxLength", 100},
                         {"description", "Nombre con el que entra. Por defecto, el del origen."}}},
                       {"vincular",
                        {{"type", "boolean"},
                         {"description",
                          "Si es true, registra el proyecto en su ubicacion actual sin copiar archivos."}}},
                       {"ubicacion",
                        {{"type", "string"},
                         {"minLength", 1},
                         {"description",
                          "Carpeta padre destino cuando se copia (vincular=false). Por defecto Proyects/."}}}},
                      {"origen"}),
        salidaProyectoResumen(),
        false, false, false,
        [](const json& a) {
            const std::string rutaOrigen = a["origen"].get<std::string>();
            const bool vincular = a.value("vincular", false);
            const std::string ubicacion = a.value("ubicacion", std::string());
#ifdef FUNSHI_MCP_TIENE_REGISTRO_PROYECTOS
            const auto origen = ImportarProyecto::analizarParaRegistro(rutaOrigen);
            if (!origen.valido()) throw ErrorHerramienta(textoProblemaImportar(origen.problema));
            const std::string nombre = a.value("nombre", origen.nombre);
            const std::string problema = problemaConNombre(nombre);
            if (!problema.empty()) throw ErrorHerramienta(problema);
            const auto resultado =
                vincular ? ImportarProyecto::vincular(origen, nombre)
                         : ImportarProyecto::importarEn(
                               origen, nombre,
                               ubicacion.empty() ? ProjectPaths::directorioProyects() : ubicacion);
#else
            if (vincular || !ubicacion.empty()) {
                throw ErrorHerramienta(
                    "Esta compilacion del motor no soporta vincular ni ubicaciones externas");
            }
            const std::string raiz = ProjectPaths::directorioProyects();
            const auto origen = ImportarProyecto::analizar(rutaOrigen, raiz);
            if (!origen.valido()) throw ErrorHerramienta(textoProblemaImportar(origen.problema));
            const std::string nombre = a.value("nombre", origen.nombre);
            const std::string problema = problemaConNombre(nombre);
            if (!problema.empty()) throw ErrorHerramienta(problema);
            const auto resultado = ImportarProyecto::importar(origen, nombre, raiz);
#endif
            if (resultado != ImportarProyecto::Problema::Ninguno) {
                throw ErrorHerramienta(textoProblemaImportar(resultado));
            }
            const auto p = buscarProyecto(nombre);
            if (!p) throw ErrorHerramienta("El proyecto se importo pero no aparece en la lista");
            return ResultadoHerramienta{resumenProyecto(*p), {}};
        },
    });
}

}  // namespace funshi::mcp
