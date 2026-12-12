#include "herramientas/Comun.h"

#include <algorithm>
#include <ctime>
#include <fstream>
#include <system_error>

#include "Configuracion/ProjectPaths.h"
#include "Configuracion/Proyecto/ArchivoProyecto.h"
#include "Configuracion/UbicacionMotor.h"
#include "Diagnosticos/RegistroDiagnosticos.h"
#include "util/Rutas.h"
#include "util/Texto.h"

namespace funshi::mcp::comun {

std::optional<Proyecto> buscarProyecto(const std::string& nombre) {
    if (nombre.empty()) return std::nullopt;
    for (const auto& p : ProjectManager::descubrirProyectos()) {
        if (p.nombre == nombre) return p;
    }
    return std::nullopt;
}

Proyecto requerirProyecto(const std::string& nombre) {
    if (auto p = buscarProyecto(nombre)) {
        if (!p->valido) {
            throw ErrorHerramienta("El proyecto '" + nombre +
                                   "' esta incompleto: le falta Memory/ o src" + nombre + "/");
        }
        return *p;
    }
    std::string disponibles;
    for (const auto& p : ProjectManager::descubrirProyectos()) {
        if (!disponibles.empty()) disponibles += ", ";
        disponibles += p.nombre;
    }
    throw ErrorHerramienta("No existe el proyecto '" + nombre + "'. " +
                           (disponibles.empty() ? std::string("No hay proyectos todavia (crea uno con project_create).")
                                                : "Proyectos disponibles: " + disponibles));
}

std::string problemaConNombre(const std::string& nombre) {
    if (nombre.empty()) return "El nombre no puede estar vacio";
    if (nombre == "." || nombre == ".." || nombre.find("..") != std::string::npos) {
        return "El nombre no puede contener '..'";
    }
    if (nombre.front() == ' ' || nombre.back() == ' ' || nombre.back() == '.') {
        return "El nombre no puede empezar o terminar con espacio, ni terminar con punto";
    }
    for (const char c : nombre) {
        if (static_cast<unsigned char>(c) < 0x20) return "El nombre no puede tener caracteres de control";
    }
    if (!texto::esUtf8Valido(nombre)) return "El nombre no es UTF-8 valido";
    if (!ProjectPaths::esNombreValido(nombre)) {
        return "El nombre no sirve como carpeta (no uses / \\ : * ? \" < > | ni nombres reservados como "
               "Proyects, Mods o cache)";
    }
    return {};
}

fs::path carpetaSrc(const Proyecto& p) { return fs::path(p.rutaSrc); }
fs::path carpetaMemory(const Proyecto& p) { return fs::path(ProjectPaths::directorioMemory(p.nombre)); }

json resumenProyecto(const Proyecto& p) {
    return {{"nombre", p.nombre}, {"valido", p.valido}, {"ruta", p.ruta}, {"rutaSrc", p.rutaSrc}};
}

namespace {

json leerJsonArchivo(const fs::path& ruta) {
    std::ifstream f(ruta, std::ios::binary);
    if (!f) return nullptr;
    json j = json::parse(f, nullptr, false);
    return j.is_discarded() ? json(nullptr) : j;
}

struct Conteo {
    std::uintmax_t archivos = 0;
    std::uintmax_t carpetas = 0;
    std::uintmax_t bytes = 0;
};

Conteo contar(const fs::path& raiz) {
    Conteo c;
    std::error_code ec;
    if (!fs::is_directory(raiz, ec)) return c;
    for (auto it = fs::recursive_directory_iterator(raiz, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (it->is_directory(ec)) {
            ++c.carpetas;
        } else if (it->is_regular_file(ec)) {
            ++c.archivos;
            c.bytes += it->file_size(ec);
        }
    }
    return c;
}

int nivelNumerico(const std::string& nivel) {
    const std::string n = texto::minusculas(nivel);
    if (n == "debug" || n == "depuracion") return 0;
    if (n == "info" || n == "informacion") return 1;
    if (n == "warning" || n == "advertencia") return 2;
    if (n == "error") return 3;
    if (n == "critical" || n == "critico") return 4;
    return 0;
}

}  // namespace

json detalleProyecto(const Proyecto& p) {
    json d = resumenProyecto(p);
    d["rutaMemory"] = ProjectPaths::directorioMemory(p.nombre);

    std::string error;
    const auto fnep = ArchivoProyecto::leer(ArchivoProyecto::rutaDe(p.nombre), error);
    if (fnep) {
        d["archivoProyecto"] = {{"ruta", ArchivoProyecto::rutaDe(p.nombre)},
                                {"version", fnep->version},
                                {"motor", fnep->motor}};
    } else {
        d["archivoProyecto"] = nullptr;
    }

    d["configuracion"] = leerJsonArchivo(ProjectPaths::rutaConfiguracionProyecto(p.nombre));

    const Conteo src = contar(fs::path(p.rutaSrc));
    d["src"] = {{"archivos", src.archivos}, {"carpetas", src.carpetas}, {"bytes", src.bytes}};

    // Cada objeto de la escena se guarda como ObjectN<k>.db en Binarios/Scene.
    std::uintmax_t objetos = 0;
    std::error_code ec;
    const fs::path escena(ProjectPaths::rutaSceneDir(p.nombre));
    if (fs::is_directory(escena, ec)) {
        for (const auto& e : fs::directory_iterator(escena, ec)) {
            const std::string nombre = e.path().filename().string();
            if (texto::empiezaCon(nombre, "ObjectN") && texto::terminaCon(nombre, ".db")) ++objetos;
        }
    }
    d["escena"] = {{"carpeta", escena.string()},
                   {"existe", fs::exists(fs::u8path(ProjectPaths::rutaSceneBBDD(p.nombre)), ec)},
                   {"objetos", objetos}};

    const auto eventos = RegistroDiagnosticos::leerArchivo(archivoDiagnosticos(p.nombre), 100000);
    std::size_t errores = 0;
    for (const auto& e : eventos) {
        if (e.nivel == NivelDiagnostico::Error || e.nivel == NivelDiagnostico::Critico) ++errores;
    }
    d["diagnosticos"] = {{"eventos", eventos.size()}, {"errores", errores}};
    return d;
}

json listaProyectos() {
    auto proyectos = ProjectManager::descubrirProyectos();
    std::sort(proyectos.begin(), proyectos.end(),
              [](const Proyecto& a, const Proyecto& b) { return a.nombre < b.nombre; });
    json lista = json::array();
    for (const auto& p : proyectos) lista.push_back(resumenProyecto(p));
    return {{"carpetaProyectos", ProjectPaths::directorioProyects()},
            {"cantidad", lista.size()},
            {"proyectos", std::move(lista)}};
}

json infoEcosistema() {
    json herramientas = json::object();
    for (const char* tool : {"engine", "cli", "assets", "ai", "mcp"}) {
        const std::string archivo = UbicacionMotor::archivoRegistroHerramienta(tool);
        UbicacionMotor::RegistroHerramienta reg;
        json h = {{"registro", archivo}};
        if (UbicacionMotor::leerHerramienta(archivo, reg)) {
            std::error_code ec;
            h["instalada"] = true;
            h["version"] = reg.version;
            h["ejecutable"] = reg.ejecutable;
            h["ejecutableExiste"] = !reg.ejecutable.empty() && fs::exists(fs::path(reg.ejecutable), ec);
            h["transporte"] = reg.transporte;
            h["raizDatos"] = reg.raizDatos;
        } else {
            h["instalada"] = false;
        }
        herramientas[tool] = std::move(h);
    }
    return {{"funshiHome", ProjectPaths::directorioFunshiHome()},
            {"carpetaDatos", ProjectPaths::directorioBase()},
            {"carpetaProyectos", ProjectPaths::directorioProyects()},
            {"carpetaExportaciones", ProjectPaths::directorioExportaciones()},
            {"carpetaMods", ProjectPaths::directorioMods()},
            {"registro", UbicacionMotor::directorioRegistro()},
            {"herramientas", std::move(herramientas)},
            {"servidor", infoServidor()}};
}

fs::path archivoDiagnosticos(const std::string& proyecto) {
    return RegistroDiagnosticos::archivoDeProyecto(proyecto);
}

json leerDiagnosticos(const std::string& proyecto, const FiltroDiagnosticos& filtro) {
    const fs::path archivo = archivoDiagnosticos(proyecto);
    // Se lee todo y se filtra: el filtro se aplica antes del limite para que
    // "los ultimos 20 errores" no queden tapados por eventos de otro nivel.
    const auto eventos = RegistroDiagnosticos::leerArchivo(archivo, 100000);
    const int minimo = filtro.nivelMinimo.empty() ? 0 : nivelNumerico(filtro.nivelMinimo);
    const std::string modulo = texto::minusculas(filtro.modulo);
    const std::string contiene = texto::minusculas(filtro.contiene);

    std::vector<const EventoDiagnostico*> elegidos;
    std::size_t porNivel[5] = {0, 0, 0, 0, 0};
    for (const auto& e : eventos) {
        const int n = static_cast<int>(e.nivel);
        if (n >= 0 && n < 5) ++porNivel[n];
        if (n < minimo) continue;
        if (!modulo.empty() && texto::minusculas(e.modulo) != modulo) continue;
        if (!contiene.empty() && texto::minusculas(e.mensaje).find(contiene) == std::string::npos) continue;
        elegidos.push_back(&e);
    }
    const std::size_t desde = elegidos.size() > filtro.limite ? elegidos.size() - filtro.limite : 0;
    json lista = json::array();
    for (std::size_t i = desde; i < elegidos.size(); ++i) {
        const auto& e = *elegidos[i];
        json item = {{"fecha", e.fechaUtc},
                     {"nivel", RegistroDiagnosticos::nombreNivel(e.nivel)},
                     {"modulo", e.modulo},
                     {"mensaje", e.mensaje}};
        if (!e.proyecto.empty()) item["proyecto"] = e.proyecto;
        if (!e.tipoExcepcion.empty()) item["tipoExcepcion"] = e.tipoExcepcion;
        if (!e.traza.empty()) item["traza"] = e.traza;
        lista.push_back(std::move(item));
    }
    return {{"proyecto", proyecto.empty() ? json(nullptr) : json(proyecto)},
            {"archivo", archivo.string()},
            {"total", eventos.size()},
            {"porNivel",
             {{"debug", porNivel[0]},
              {"info", porNivel[1]},
              {"warning", porNivel[2]},
              {"error", porNivel[3]},
              {"critical", porNivel[4]}}},
            {"coincidencias", elegidos.size()},
            {"devueltos", lista.size()},
            {"eventos", std::move(lista)}};
}

std::string uriProyecto(const std::string& proyecto) {
    return "funshi://proyecto/" + texto::uriCodificar(proyecto);
}

std::string uriArchivo(const std::string& proyecto, const std::string& rutaRelativa) {
    return uriProyecto(proyecto) + "/archivo/" + texto::uriCodificar(rutaRelativa, true);
}

json enlaceArchivo(const std::string& proyecto, const fs::path& raiz, const fs::path& archivo) {
    const std::string rel = rutas::relativa(raiz, archivo);
    json enlace = {{"type", "resource_link"},
                   {"uri", uriArchivo(proyecto, rel)},
                   {"name", rutas::aUtf8(archivo.filename())},
                   {"mimeType", rutas::mimePorExtension(archivo)}};
    std::error_code ec;
    const auto tam = fs::file_size(archivo, ec);
    if (!ec) enlace["size"] = tam;
    return enlace;
}

std::string tipoAsset(const fs::path& ruta) {
    const std::string ext = texto::minusculas(ruta.extension().string());
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga") return "imagen";
    if (ext == ".wav" || ext == ".ogg" || ext == ".mp3") return "audio";
    if (ext == ".obj" || ext == ".fbx" || ext == ".gltf" || ext == ".glb") return "modelo";
    if (ext == ".ftern") return "terreno";
    if (ext == ".lua" || ext == ".py" || ext == ".js" || ext == ".java" || ext == ".kt" || ext == ".rs" ||
        ext == ".cs" || ext == ".cpp")
        return "script";
    if (ext == ".prefab") return "prefab";
    if (ext == ".json") return "json";
    return "archivo";
}

namespace {

std::string ahoraLocalIso() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);
    return buf;
}

}  // namespace

namespace {

// Agrega una entrada a <Memory>/papelera/indice.json con el siguiente id,
// como `anotar` de FunshiCLI. Devuelve el id o -1 con el motivo en error.
int anotarEnPapelera(const Proyecto& p, json entrada, std::string& error) {
    const fs::path indiceRuta = carpetaPapelera(p) / "indice.json";
    json indice = leerJsonArchivo(indiceRuta);
    if (!indice.is_object()) indice = json::object();
    if (!indice.contains("entradas") || !indice["entradas"].is_array()) indice["entradas"] = json::array();
    if (!indice.contains("siguiente") || !indice["siguiente"].is_number_integer()) indice["siguiente"] = 1;
    const int id = indice["siguiente"].get<int>();
    indice["siguiente"] = id + 1;
    entrada["id"] = id;
    entrada["deletedAt"] = ahoraLocalIso();
    indice["entradas"].push_back(std::move(entrada));
    if (!rutas::escribirAtomico(indiceRuta, indice.dump(2), error)) return -1;
    return id;
}

int siguienteIdPapelera(const Proyecto& p) {
    const json indice = leerJsonArchivo(carpetaPapelera(p) / "indice.json");
    if (indice.is_object() && indice.contains("siguiente") && indice["siguiente"].is_number_integer())
        return indice["siguiente"].get<int>();
    return 1;
}

}  // namespace

fs::path carpetaPapelera(const Proyecto& p) {
    // FunshiCLI: dirname(<Memory>/undo_history.json) / "papelera".
    return carpetaMemory(p) / "papelera";
}

int moverAPapelera(const Proyecto& p, const std::string& rutaRelativa, const fs::path& rutaAbsoluta,
                   std::string& error) {
    const fs::path papelera = carpetaPapelera(p);
    std::error_code ec;
    fs::create_directories(papelera, ec);

    const int id = siguienteIdPapelera(p);
    const bool esCarpeta = fs::is_directory(rutaAbsoluta, ec);
    const fs::path guardado = papelera / std::to_string(id) / rutaAbsoluta.filename();
    fs::create_directories(guardado.parent_path(), ec);
    ec.clear();
    fs::rename(rutaAbsoluta, guardado, ec);
    if (ec) {
        ec.clear();
        fs::copy(rutaAbsoluta, guardado, fs::copy_options::recursive, ec);
        if (ec) {
            error = "No se pudo mover " + rutaRelativa + " a la papelera: " + ec.message();
            return -1;
        }
        fs::remove_all(rutaAbsoluta, ec);
    }

    return anotarEnPapelera(p,
                            {{"kind", "archivo"},
                             {"path", rutaRelativa},
                             {"type", esCarpeta ? "directory" : "file"},
                             {"stored", rutas::aUtf8(guardado.lexically_relative(papelera))},
                             {"references", json::array()}},
                            error);
}

int anotarObjetoEnPapelera(const Proyecto& p, const std::string& nombre, int idObjeto, int padreId,
                           const fs::path& prefab, std::string& error) {
    return anotarEnPapelera(p,
                            {{"kind", "objeto"},
                             {"name", nombre},
                             {"type", "Objeto"},
                             {"objectId", idObjeto},
                             {"parentId", padreId},
                             {"prefab", rutas::aUtf8(prefab)}},
                            error);
}

}  // namespace funshi::mcp::comun
