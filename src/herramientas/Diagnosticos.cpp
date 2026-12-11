// Herramientas de diagnosticos: el registro estructurado (JSON Lines) que el
// editor escribe en Memory/Diagnosticos/diagnosticos.jsonl de cada proyecto.
#include "Diagnosticos/RegistroDiagnosticos.h"
#include "herramientas/Comun.h"

namespace funshi::mcp {

using namespace comun;

namespace {
json propiedadProyectoOpcional() {
    return {{"type", "string"},
            {"description",
             "Proyecto del que leer. Vacio u omitido: el registro global del motor (fuera de un proyecto)."}};
}

std::string proyectoDe(const json& a) {
    const std::string nombre = a.value("proyecto", std::string());
    if (nombre.empty()) return nombre;
    return requerirProyecto(nombre).nombre;
}
}  // namespace

void registrarDiagnosticos(Catalogo& c) {
    c.agregar({
        "diagnostics_read",
        "Leer diagnosticos",
        "Lee los eventos de diagnostico que registro el motor (errores de scripts, excepciones, "
        "advertencias de carga de assets...) de un proyecto o del registro global. Devuelve los "
        "ultimos 'limite' eventos que cumplen los filtros, del mas viejo al mas nuevo, y cuantos hay "
        "por nivel. Usala para entender por que algo fallo en el editor. No modifica nada.",
        esquemaObjeto({{"proyecto", propiedadProyectoOpcional()},
                       {"nivelMinimo",
                        {{"type", "string"},
                         {"enum", {"debug", "info", "warning", "error", "critical"}},
                         {"description", "Solo eventos de este nivel o mas graves."}}},
                       {"modulo", {{"type", "string"}, {"description", "Solo eventos de este modulo (exacto)."}}},
                       {"contiene",
                        {{"type", "string"}, {"description", "Solo eventos cuyo mensaje contiene este texto."}}},
                       {"limite",
                        {{"type", "integer"},
                         {"minimum", 1},
                         {"maximum", 1000},
                         {"description", "Maximo de eventos a devolver. Por defecto 50."}}}}),
        esquemaSalida({{"proyecto", {{"type", {"string", "null"}}}},
                       {"total", {{"type", "integer"}}},
                       {"porNivel", {{"type", "object"}}},
                       {"coincidencias", {{"type", "integer"}}},
                       {"devueltos", {{"type", "integer"}}},
                       {"eventos", {{"type", "array"}}}},
                      {"total", "porNivel", "coincidencias", "devueltos", "eventos"}),
        true, false, true,
        [](const json& a) {
            FiltroDiagnosticos f;
            f.limite = static_cast<std::size_t>(a.value("limite", 50));
            f.nivelMinimo = a.value("nivelMinimo", std::string());
            f.modulo = a.value("modulo", std::string());
            f.contiene = a.value("contiene", std::string());
            return ResultadoHerramienta{leerDiagnosticos(proyectoDe(a), f), {}};
        },
    });

    c.agregar({
        "diagnostics_clear",
        "Vaciar diagnosticos",
        "Borra todos los eventos de diagnostico de un proyecto (o del registro global si no se da "
        "proyecto). No se puede deshacer. Util para limpiar antes de reproducir un error y leer "
        "solo los eventos nuevos con diagnostics_read. Devuelve cuantos eventos habia.",
        esquemaObjeto({{"proyecto", propiedadProyectoOpcional()}}),
        esquemaSalida({{"proyecto", {{"type", {"string", "null"}}}}, {"borrados", {{"type", "integer"}}}},
                      {"borrados"}),
        false, true, true,
        [](const json& a) {
            const std::string proyecto = proyectoDe(a);
            const auto archivo = archivoDiagnosticos(proyecto);
            const auto antes = RegistroDiagnosticos::leerArchivo(archivo, 1000000).size();
            RegistroDiagnosticos registro(archivo);
            if (!registro.limpiarTodo()) throw ErrorHerramienta("No se pudo vaciar " + archivo.string());
            return ResultadoHerramienta{
                {{"proyecto", proyecto.empty() ? json(nullptr) : json(proyecto)}, {"borrados", antes}}, {}};
        },
    });
}

}  // namespace funshi::mcp
