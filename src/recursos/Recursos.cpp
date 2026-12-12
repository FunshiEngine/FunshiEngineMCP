#include "recursos/Recursos.h"

#include <system_error>
#include <vector>

#include "herramientas/Comun.h"
#include "util/Rutas.h"
#include "util/Texto.h"

namespace funshi::mcp::recursos {

using namespace comun;

namespace {

constexpr const char* kPrefijo = "funshi://";
constexpr std::uintmax_t kLimiteArchivo = 4u * 1024u * 1024u;

[[noreturn]] void noEncontrado(const std::string& uri, const std::string& motivo) {
    throw ErrorRpc(codigos::kParametrosInvalidos, "Resource not found: " + motivo, {{"uri", uri}});
}

json textoJson(const std::string& uri, const json& valor) {
    return json::array({{{"uri", uri}, {"mimeType", "application/json"}, {"text", valor.dump(2, ' ', false, json::error_handler_t::replace)}}});
}

std::vector<std::string> separar(const std::string& texto) {
    std::vector<std::string> partes;
    std::string actual;
    for (char c : texto) {
        if (c == '/') {
            partes.push_back(actual);
            actual.clear();
        } else {
            actual += c;
        }
    }
    partes.push_back(actual);
    return partes;
}

Proyecto proyectoDe(const std::string& uri, const std::string& codificado) {
    const auto nombre = texto::uriDecodificar(codificado);
    if (!nombre || nombre->empty()) noEncontrado(uri, "nombre de proyecto invalido");
    const auto p = buscarProyecto(*nombre);
    if (!p) noEncontrado(uri, "no existe el proyecto '" + *nombre + "'");
    return *p;
}

json leerArchivoProyecto(const std::string& uri, const Proyecto& p, const std::string& rutaCodificada) {
    const auto rel = texto::uriDecodificar(rutaCodificada);
    if (!rel || rel->empty()) noEncontrado(uri, "ruta invalida");
    fs::path ruta;
    std::string error;
    if (!rutas::resolverDentro(carpetaSrc(p), *rel, ruta, error)) noEncontrado(uri, error);
    std::error_code ec;
    if (!fs::is_regular_file(ruta, ec)) noEncontrado(uri, "no existe el archivo '" + *rel + "'");
    std::string datos;
    if (!rutas::leerArchivo(ruta, datos, kLimiteArchivo, error)) {
        throw ErrorRpc(codigos::kErrorInterno, "No se pudo leer el archivo: " + error, {{"uri", uri}});
    }
    const std::string mime = rutas::mimePorExtension(ruta);
    if (rutas::pareceBinario(datos)) {
        return json::array({{{"uri", uri}, {"mimeType", mime}, {"blob", texto::base64Codificar(datos)}}});
    }
    return json::array({{{"uri", uri}, {"mimeType", mime}, {"text", datos}}});
}

}  // namespace

json listar() {
    json lista = json::array();
    lista.push_back({{"uri", "funshi://ecosistema"},
                     {"name", "ecosistema"},
                     {"title", "Ecosistema FunshiEngine"},
                     {"description", "Carpetas de datos, registro y herramientas instaladas (motor, CLI, Assets, AI, MCP)."},
                     {"mimeType", "application/json"}});
    lista.push_back({{"uri", "funshi://proyectos"},
                     {"name", "proyectos"},
                     {"title", "Proyectos"},
                     {"description", "Proyectos de la carpeta de datos con sus rutas."},
                     {"mimeType", "application/json"}});
    const json proyectos = listaProyectos();
    for (const auto& p : proyectos["proyectos"]) {
        const std::string nombre = p["nombre"].get<std::string>();
        const std::string base = uriProyecto(nombre);
        lista.push_back({{"uri", base},
                         {"name", "proyecto/" + nombre},
                         {"title", "Proyecto " + nombre},
                         {"description", "Archivo .fnep, configuracion, conteo de archivos, escena y diagnosticos."},
                         {"mimeType", "application/json"}});
        lista.push_back({{"uri", base + "/configuracion"},
                         {"name", "proyecto/" + nombre + "/configuracion"},
                         {"title", "Configuracion de " + nombre},
                         {"mimeType", "application/json"}});
        lista.push_back({{"uri", base + "/diagnosticos"},
                         {"name", "proyecto/" + nombre + "/diagnosticos"},
                         {"title", "Diagnosticos de " + nombre},
                         {"description", "Ultimos 200 eventos que registro el motor para este proyecto."},
                         {"mimeType", "application/json"}});
        lista.push_back({{"uri", base + "/escena"},
                         {"name", "proyecto/" + nombre + "/escena"},
                         {"title", "Escena de " + nombre},
                         {"description", "Objetos de la escena guardada, como scene_read sin filtros."},
                         {"mimeType", "application/json"}});
    }
    return lista;
}

json plantillas() {
    return json::array({
        {{"uriTemplate", "funshi://proyecto/{nombre}"},
         {"name", "proyecto"},
         {"title", "Proyecto"},
         {"description", "Detalle de un proyecto por nombre."},
         {"mimeType", "application/json"}},
        {{"uriTemplate", "funshi://proyecto/{nombre}/configuracion"},
         {"name", "configuracion"},
         {"title", "Configuracion de un proyecto"},
         {"mimeType", "application/json"}},
        {{"uriTemplate", "funshi://proyecto/{nombre}/diagnosticos"},
         {"name", "diagnosticos"},
         {"title", "Diagnosticos de un proyecto"},
         {"mimeType", "application/json"}},
        {{"uriTemplate", "funshi://proyecto/{nombre}/escena"},
         {"name", "escena"},
         {"title", "Escena de un proyecto"},
         {"description", "Objetos de la escena guardada, como scene_read sin filtros."},
         {"mimeType", "application/json"}},
        {{"uriTemplate", "funshi://proyecto/{nombre}/archivo/{+ruta}"},
         {"name", "archivo"},
         {"title", "Archivo de un proyecto"},
         {"description", "Un archivo de src<Nombre>. Texto tal cual; binarios (imagenes, audio) en base64."}},
    });
}

json leer(const std::string& uri) {
    if (!texto::empiezaCon(uri, kPrefijo)) noEncontrado(uri, "el esquema debe ser funshi://");
    std::string resto = uri.substr(std::string(kPrefijo).size());
    const auto corte = resto.find_first_of("?#");
    if (corte != std::string::npos) resto = resto.substr(0, corte);

    if (resto == "ecosistema") return textoJson(uri, infoEcosistema());
    if (resto == "proyectos") return textoJson(uri, listaProyectos());

    const auto partes = separar(resto);
    if (partes.size() < 2 || partes[0] != "proyecto") noEncontrado(uri, "recurso desconocido");
    const Proyecto p = proyectoDe(uri, partes[1]);
    if (partes.size() == 2) return textoJson(uri, detalleProyecto(p));
    if (partes.size() == 3 && partes[2] == "configuracion") {
        const json detalle = detalleProyecto(p);
        return textoJson(uri, detalle.value("configuracion", json(nullptr)));
    }
    if (partes.size() == 3 && partes[2] == "diagnosticos") {
        FiltroDiagnosticos filtro;
        filtro.limite = 200;
        return textoJson(uri, leerDiagnosticos(p.nombre, filtro));
    }
    if (partes.size() == 3 && partes[2] == "escena") {
        try {
            return textoJson(uri, leerEscenaCompleta(p.nombre));
        } catch (const ErrorHerramienta& e) {
            throw ErrorRpc(codigos::kErrorInterno, e.what(), {{"uri", uri}});
        }
    }
    if (partes.size() >= 4 && partes[2] == "archivo") {
        const std::string prefijo = "proyecto/" + partes[1] + "/archivo/";
        return leerArchivoProyecto(uri, p, resto.substr(prefijo.size()));
    }
    noEncontrado(uri, "recurso desconocido");
}

}  // namespace funshi::mcp::recursos
