// Herramientas de diagnosticos: el registro estructurado (JSON Lines) que el
// editor escribe en Memory/Diagnosticos/diagnosticos.jsonl de cada proyecto.
#include <algorithm>
#include <deque>
#include <fstream>
#include <system_error>
#include <vector>

#include "Configuracion/ProjectPaths.h"
#include "Configuracion/UbicacionMotor.h"
#include "Diagnosticos/RegistroDiagnosticos.h"
#include "herramientas/Comun.h"
#include "util/Rutas.h"
#include "util/Texto.h"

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

bool lineaCoincide(const std::string& linea, const std::string& moduloLower,
                   const std::string& contieneLower) {
    if (moduloLower.empty() && contieneLower.empty()) return true;
    const std::string low = texto::minusculas(linea);
    if (!moduloLower.empty()) {
        const std::string conCorchetes = "[" + moduloLower + "]";
        if (low.find(conCorchetes) == std::string::npos &&
            low.find(moduloLower) == std::string::npos) {
            return false;
        }
    }
    if (!contieneLower.empty() && low.find(contieneLower) == std::string::npos) return false;
    return true;
}

std::deque<std::string> leerUltimasLineas(const fs::path& archivo, std::size_t cantidad,
                                          const std::string& modulo, const std::string& contiene,
                                          bool& truncado) {
    std::deque<std::string> lineas;
    truncado = false;
    std::ifstream in(archivo, std::ios::binary);
    if (!in) return lineas;
    std::string modNorm = modulo;
    if (modNorm.size() >= 2 && modNorm.front() == '[' && modNorm.back() == ']') {
        modNorm = modNorm.substr(1, modNorm.size() - 2);
    }
    const std::string modLower = texto::minusculas(modNorm);
    const std::string contLower = texto::minusculas(contiene);

    in.seekg(0, std::ios::end);
    std::streamoff fin = in.tellg();
    std::string resto;
    constexpr std::streamoff kBloque = 64 * 1024;
    bool primero = true;
    while (fin > 0 && lineas.size() <= cantidad) {
        const std::streamoff ini = std::max<std::streamoff>(0, fin - kBloque);
        std::string bloque(static_cast<std::size_t>(fin - ini), '\0');
        in.seekg(ini);
        in.read(bloque.data(), static_cast<std::streamsize>(bloque.size()));
        bloque += resto;
        if (primero && !bloque.empty() && bloque.back() == '\n') bloque.pop_back();
        primero = false;
        std::size_t finLinea = bloque.size();
        for (std::size_t i = bloque.size(); i-- > 0;) {
            if (bloque[i] != '\n') continue;
            std::string linea = bloque.substr(i + 1, finLinea - i - 1);
            while (!linea.empty() && linea.back() == '\r') linea.pop_back();
            if (lineaCoincide(linea, modLower, contLower)) lineas.push_front(std::move(linea));
            finLinea = i;
        }
        resto = bloque.substr(0, finLinea);
        fin = ini;
    }
    if (fin == 0 && !resto.empty()) {
        while (!resto.empty() && resto.back() == '\r') resto.pop_back();
        if (lineaCoincide(resto, modLower, contLower)) lineas.push_front(resto);
    }
    while (lineas.size() > cantidad) {
        lineas.pop_front();
        truncado = true;
    }
    if (fin > 0) truncado = true;
    return lineas;
}

fs::path buscarLogMotorMasReciente(std::vector<std::string>& buscadas) {
    UbicacionMotor::Datos motor;
    const bool hayMotor = UbicacionMotor::leer(UbicacionMotor::archivoPorDefecto(), motor);
    std::error_code ec;
    auto agregar = [&](const fs::path& p) {
        if (p.empty()) return;
        const std::string s = rutas::aUtf8(p);
        if (std::find(buscadas.begin(), buscadas.end(), s) == buscadas.end()) buscadas.push_back(s);
    };
    agregar(fs::u8path(ProjectPaths::directorioBase()) / "logs");
    if (hayMotor && !motor.raizDatos.empty()) agregar(fs::u8path(motor.raizDatos) / "logs");
    if (hayMotor && !motor.ejecutable.empty()) {
        agregar(fs::u8path(motor.ejecutable).parent_path() / "logs");
    }
    const fs::path tmp = fs::temp_directory_path(ec);
    if (!ec && !tmp.empty()) agregar(tmp / "FunshiEngineGL" / "logs");

    fs::path elegido;
    fs::file_time_type fechaElegida{};
    for (const std::string& carpeta : buscadas) {
        for (fs::directory_iterator it(fs::u8path(carpeta), ec), fin; !ec && it != fin; it.increment(ec)) {
            const std::string nombre = rutas::aUtf8(it->path().filename());
            if (!texto::empiezaCon(nombre, "FunshiEngineGL_") || it->path().extension() != ".log") continue;
            const auto fecha = it->last_write_time(ec);
            if (!ec && (elegido.empty() || fecha > fechaElegida)) {
                elegido = it->path();
                fechaElegida = fecha;
            }
        }
        ec.clear();
    }
    return elegido;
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

    c.agregar({
        "logs_tail",
        "Leer ultimas lineas del log del motor",
        "Lee las ultimas N lineas del archivo FunshiEngineGL_*.log mas reciente, con filtros opcionales "
        "por modulo (ej. Audio, SpriteRenderer, escena, script) y subcadena. No modifica nada.",
        esquemaObjeto({{"lineas",
                        {{"type", "integer"},
                         {"minimum", 1},
                         {"maximum", 1000},
                         {"description", "Cantidad maxima de lineas a devolver (50 por defecto)."}}},
                       {"modulo",
                        {{"type", "string"},
                         {"description", "Filtrar por modulo (ej. Audio, SpriteRenderer, escena, script)."}}},
                       {"contiene",
                        {{"type", "string"},
                         {"description", "Filtrar lineas que contengan este texto (sin distinguir mayusculas)."}}}}),
        esquemaSalida({{"existe", {{"type", "boolean"}}},
                       {"archivo", {{"type", "string"}}},
                       {"total", {{"type", "integer"}}},
                       {"truncado", {{"type", "boolean"}}},
                       {"lineas", {{"type", "array"}, {"items", {{"type", "string"}}}}},
                       {"buscadas", {{"type", "array"}, {"items", {{"type", "string"}}}}}},
                      {"existe", "archivo", "total", "truncado", "lineas"}),
        true, false, true,
        [](const json& a) {
            const std::size_t cantidad = static_cast<std::size_t>(a.value("lineas", 50));
            const std::string modulo = a.value("modulo", std::string());
            const std::string contiene = a.value("contiene", std::string());
            std::vector<std::string> buscadas;
            const fs::path archivo = buscarLogMotorMasReciente(buscadas);
            std::error_code ec;
            if (archivo.empty() || !fs::is_regular_file(archivo, ec)) {
                return ResultadoHerramienta{
                    {{"existe", false},
                     {"archivo", std::string()},
                     {"total", 0},
                     {"truncado", false},
                     {"lineas", json::array()},
                     {"buscadas", buscadas}},
                    {}};
            }
            bool truncado = false;
            const auto lineas = leerUltimasLineas(archivo, cantidad, modulo, contiene, truncado);
            return ResultadoHerramienta{
                {{"existe", true},
                 {"archivo", rutas::aUtf8(archivo)},
                 {"total", lineas.size()},
                 {"truncado", truncado},
                 {"lineas", json(std::vector<std::string>(lineas.begin(), lineas.end()))},
                 {"buscadas", buscadas}},
                {}};
        },
    });
}

}  // namespace funshi::mcp
