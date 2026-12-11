// Herramientas de archivos del proyecto. Todas trabajan dentro de la carpeta
// de assets src<Nombre>: las rutas son relativas a ella y no pueden salir.
#include <algorithm>
#include <sstream>
#include <system_error>

#include "herramientas/Comun.h"
#include "util/Rutas.h"
#include "util/Texto.h"

namespace funshi::mcp {

using namespace comun;

namespace {

constexpr std::uintmax_t kMaximoLectura = 4u * 1024u * 1024u;   // 4 MiB
constexpr std::size_t kMaximoEscritura = 4u * 1024u * 1024u;    // 4 MiB

json propiedadRuta(const std::string& descripcion) {
    return {{"type", "string"}, {"minLength", 1}, {"description", descripcion}};
}

// Archivos internos que no son del usuario (temporales de escritura atomica).
bool esTemporal(const fs::path& p) {
    const std::string n = p.filename().string();
    return texto::terminaCon(n, ".tmp-mcp") || texto::terminaCon(n, ".tmp");
}

std::size_t contarLineas(const std::string& s) {
    if (s.empty()) return 0;
    std::size_t n = static_cast<std::size_t>(std::count(s.begin(), s.end(), '\n'));
    if (s.back() != '\n') ++n;
    return n;
}

fs::path resolver(const Proyecto& p, const std::string& rel, bool permitirVacia = false) {
    fs::path salida;
    std::string error;
    if (!rutas::resolverDentro(carpetaSrc(p), rel, salida, error, permitirVacia)) throw ErrorHerramienta(error);
    return salida;
}

std::string textoArchivo(const fs::path& ruta, const std::string& rel) {
    std::string datos;
    std::string error;
    if (!rutas::leerArchivo(ruta, datos, kMaximoLectura, error)) {
        std::error_code ec;
        if (fs::is_directory(ruta, ec)) throw ErrorHerramienta("'" + rel + "' es una carpeta: usa file_list");
        throw ErrorHerramienta(error);
    }
    if (rutas::pareceBinario(datos)) {
        throw ErrorHerramienta("'" + rel + "' es un archivo binario (" + rutas::mimePorExtension(ruta) +
                               "). Para imagenes, audio o modelos usa asset_info.");
    }
    return datos;
}

}  // namespace

void registrarArchivos(Catalogo& c) {
    c.agregar({
        "file_list",
        "Listar archivos del proyecto",
        "Lista archivos y carpetas dentro de la carpeta de assets del proyecto (src<Nombre>). "
        "Cada entrada trae su ruta relativa (la que piden file_read, file_write y asset_info), si "
        "es archivo o carpeta, su tipo de asset (imagen, audio, modelo, script...) y su tamano. "
        "Orden alfabetico. Si hay mas entradas que 'limite', truncado es true. No modifica nada.",
        esquemaObjeto(
            {{"proyecto", propiedadProyecto()},
             {"carpeta",
              {{"type", "string"},
               {"description", "Subcarpeta relativa a src<Nombre> desde donde listar. Vacio: la raiz."}}},
             {"recursivo", {{"type", "boolean"}, {"description", "Incluir subcarpetas. Por defecto true."}}},
             {"extension",
              {{"type", "string"},
               {"description", "Solo archivos con esta extension, por ejemplo '.png' o 'lua'."}}},
             {"limite",
              {{"type", "integer"},
               {"minimum", 1},
               {"maximum", 5000},
               {"description", "Maximo de entradas a devolver. Por defecto 500."}}}},
            {"proyecto"}),
        esquemaSalida({{"carpeta", {{"type", "string"}}},
                       {"total", {{"type", "integer"}}},
                       {"truncado", {{"type", "boolean"}}},
                       {"entradas",
                        {{"type", "array"},
                         {"items",
                          {{"type", "object"},
                           {"properties",
                            {{"ruta", {{"type", "string"}}},
                             {"esCarpeta", {{"type", "boolean"}}},
                             {"tipo", {{"type", "string"}}},
                             {"bytes", {{"type", "integer"}}}}},
                           {"required", {"ruta", "esCarpeta"}}}}}}},
                      {"carpeta", "total", "truncado", "entradas"}),
        true, false, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const std::string carpetaRel = a.value("carpeta", std::string());
            const fs::path base = resolver(p, carpetaRel, true);
            std::error_code ec;
            if (!fs::is_directory(base, ec)) throw ErrorHerramienta("No existe la carpeta '" + carpetaRel + "'");
            const bool recursivo = a.value("recursivo", true);
            const auto limite = static_cast<std::size_t>(a.value("limite", 500));
            std::string extension = texto::minusculas(a.value("extension", std::string()));
            if (!extension.empty() && extension.front() != '.') extension = "." + extension;

            const fs::path raiz = carpetaSrc(p);
            std::vector<json> entradas;
            auto agregar = [&](const fs::directory_entry& e) {
                if (esTemporal(e.path())) return;
                const bool carpeta = e.is_directory(ec);
                if (!extension.empty() &&
                    (carpeta || texto::minusculas(e.path().extension().string()) != extension))
                    return;
                json item = {{"ruta", rutas::relativa(raiz, e.path())}, {"esCarpeta", carpeta}};
                if (!carpeta) {
                    item["tipo"] = tipoAsset(e.path());
                    item["bytes"] = e.file_size(ec);
                }
                entradas.push_back(std::move(item));
            };
            if (recursivo) {
                for (auto it = fs::recursive_directory_iterator(base, fs::directory_options::skip_permission_denied, ec);
                     it != fs::recursive_directory_iterator(); it.increment(ec)) {
                    if (ec) break;
                    agregar(*it);
                }
            } else {
                for (const auto& e : fs::directory_iterator(base, ec)) agregar(e);
            }
            std::sort(entradas.begin(), entradas.end(), [](const json& x, const json& y) {
                return x["ruta"].get<std::string>() < y["ruta"].get<std::string>();
            });
            const std::size_t total = entradas.size();
            if (entradas.size() > limite) entradas.resize(limite);
            return ResultadoHerramienta{{{"carpeta", rutas::relativa(raiz, base)},
                                         {"total", total},
                                         {"truncado", total > limite},
                                         {"entradas", entradas}},
                                        {}};
        },
    });

    c.agregar({
        "file_read",
        "Leer archivo de texto",
        "Lee un archivo de texto UTF-8 del proyecto (scripts, JSON, shaders, prefabs...). Con "
        "'desdeLinea' y 'lineas' se lee solo un tramo; lineasTotales dice cuantas tiene. Devuelve "
        "error si el archivo es binario (para imagenes, audio y modelos usa asset_info) o si pesa "
        "mas de 4 MiB. No modifica nada.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"ruta", propiedadRuta("Ruta relativa a src<Nombre>, por ejemplo 'scripts/jugador.lua'.")},
                       {"desdeLinea",
                        {{"type", "integer"},
                         {"minimum", 1},
                         {"description", "Primera linea a devolver (empieza en 1). Por defecto 1."}}},
                       {"lineas",
                        {{"type", "integer"},
                         {"minimum", 1},
                         {"maximum", 20000},
                         {"description", "Cuantas lineas devolver. Por defecto todas, hasta 20000."}}}},
                      {"proyecto", "ruta"}),
        esquemaSalida({{"ruta", {{"type", "string"}}},
                       {"bytes", {{"type", "integer"}}},
                       {"lineasTotales", {{"type", "integer"}}},
                       {"desdeLinea", {{"type", "integer"}}},
                       {"hastaLinea", {{"type", "integer"}}},
                       {"truncado", {{"type", "boolean"}}},
                       {"contenido", {{"type", "string"}}}},
                      {"ruta", "bytes", "lineasTotales", "contenido"}),
        true, false, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const std::string rel = a["ruta"].get<std::string>();
            const fs::path ruta = resolver(p, rel);
            const std::string datos = textoArchivo(ruta, rel);
            const std::size_t total = contarLineas(datos);
            const auto desde = static_cast<std::size_t>(a.value("desdeLinea", 1));
            const auto cuantas = static_cast<std::size_t>(a.value("lineas", 20000));

            std::string tramo;
            std::size_t linea = 1;
            std::size_t pos = 0;
            std::size_t ultima = 0;
            while (pos < datos.size() && linea < desde + cuantas) {
                const std::size_t fin = datos.find('\n', pos);
                const std::size_t hasta = fin == std::string::npos ? datos.size() : fin + 1;
                if (linea >= desde) {
                    tramo.append(datos, pos, hasta - pos);
                    ultima = linea;
                }
                pos = hasta;
                ++linea;
            }
            return ResultadoHerramienta{{{"ruta", rutas::relativa(carpetaSrc(p), ruta)},
                                         {"bytes", datos.size()},
                                         {"lineasTotales", total},
                                         {"desdeLinea", desde},
                                         {"hastaLinea", ultima},
                                         {"truncado", ultima < total},
                                         {"contenido", tramo}},
                                        {}};
        },
    });

    c.agregar({
        "file_write",
        "Escribir archivo de texto",
        "Crea un archivo de texto en el proyecto (crea las carpetas que falten). Si el archivo ya "
        "existe falla, salvo que 'sobrescribir' sea true, en cuyo caso reemplaza todo su contenido. "
        "Para cambiar solo una parte de un archivo existente usa file_edit. Escritura atomica: "
        "nunca deja un archivo a medias. Maximo 4 MiB.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"ruta", propiedadRuta("Ruta relativa a src<Nombre>, por ejemplo 'scripts/enemigo.lua'.")},
                       {"contenido", {{"type", "string"}, {"description", "Texto completo del archivo (UTF-8)."}}},
                       {"sobrescribir",
                        {{"type", "boolean"},
                         {"description", "Reemplazar el archivo si ya existe. Por defecto false."}}}},
                      {"proyecto", "ruta", "contenido"}),
        esquemaSalida({{"ruta", {{"type", "string"}}},
                       {"bytes", {{"type", "integer"}}},
                       {"reemplazado", {{"type", "boolean"}}},
                       {"uri", {{"type", "string"}}}},
                      {"ruta", "bytes", "reemplazado", "uri"}),
        false, true, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const std::string rel = a["ruta"].get<std::string>();
            const fs::path ruta = resolver(p, rel);
            const std::string contenido = a["contenido"].get<std::string>();
            if (contenido.size() > kMaximoEscritura) throw ErrorHerramienta("El contenido pasa el limite de 4 MiB");
            std::error_code ec;
            if (fs::is_directory(ruta, ec)) throw ErrorHerramienta("'" + rel + "' es una carpeta");
            const bool existia = fs::exists(ruta, ec);
            if (existia && !a.value("sobrescribir", false)) {
                throw ErrorHerramienta("Ya existe '" + rel +
                                       "'. Usa sobrescribir=true para reemplazarlo o file_edit para cambiar una parte.");
            }
            std::string error;
            if (!rutas::escribirAtomico(ruta, contenido, error)) throw ErrorHerramienta(error);
            const std::string relNormal = rutas::relativa(carpetaSrc(p), ruta);
            return ResultadoHerramienta{{{"ruta", relNormal},
                                         {"bytes", contenido.size()},
                                         {"reemplazado", existia},
                                         {"uri", uriArchivo(p.nombre, relNormal)}},
                                        {enlaceArchivo(p.nombre, carpetaSrc(p), ruta)}};
        },
    });

    c.agregar({
        "file_edit",
        "Editar archivo de texto",
        "Reemplaza un fragmento exacto de texto en un archivo existente del proyecto. 'buscar' "
        "tiene que aparecer exactamente igual (espacios y saltos de linea incluidos). Si aparece "
        "mas de una vez falla y dice cuantas, salvo que 'todas' sea true. Devuelve cuantos "
        "reemplazos hizo. Para crear un archivo nuevo usa file_write.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"ruta", propiedadRuta("Ruta relativa a src<Nombre> de un archivo de texto existente.")},
                       {"buscar", {{"type", "string"}, {"minLength", 1}, {"description", "Texto exacto a reemplazar."}}},
                       {"reemplazo", {{"type", "string"}, {"description", "Texto nuevo (puede ser vacio para borrar)."}}},
                       {"todas",
                        {{"type", "boolean"},
                         {"description", "Reemplazar todas las apariciones. Por defecto false."}}}},
                      {"proyecto", "ruta", "buscar", "reemplazo"}),
        esquemaSalida({{"ruta", {{"type", "string"}}},
                       {"reemplazos", {{"type", "integer"}}},
                       {"bytes", {{"type", "integer"}}}},
                      {"ruta", "reemplazos", "bytes"}),
        false, true, false,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const std::string rel = a["ruta"].get<std::string>();
            const fs::path ruta = resolver(p, rel);
            std::string datos = textoArchivo(ruta, rel);
            const std::string buscar = a["buscar"].get<std::string>();
            const std::string reemplazo = a["reemplazo"].get<std::string>();

            std::size_t apariciones = 0;
            for (std::size_t pos = datos.find(buscar); pos != std::string::npos;
                 pos = datos.find(buscar, pos + buscar.size()))
                ++apariciones;
            if (apariciones == 0) {
                throw ErrorHerramienta("No se encontro el texto a reemplazar en '" + rel +
                                       "'. Lee el archivo con file_read y copia el fragmento exacto.");
            }
            if (apariciones > 1 && !a.value("todas", false)) {
                throw ErrorHerramienta("El texto aparece " + std::to_string(apariciones) + " veces en '" + rel +
                                       "'. Agrega contexto para que sea unico o usa todas=true.");
            }
            std::string resultado;
            resultado.reserve(datos.size());
            std::size_t desde = 0;
            for (std::size_t pos = datos.find(buscar); pos != std::string::npos;
                 pos = datos.find(buscar, desde)) {
                resultado.append(datos, desde, pos - desde);
                resultado += reemplazo;
                desde = pos + buscar.size();
            }
            resultado.append(datos, desde, std::string::npos);
            if (resultado.size() > kMaximoEscritura) throw ErrorHerramienta("El resultado pasa el limite de 4 MiB");
            std::string error;
            if (!rutas::escribirAtomico(ruta, resultado, error)) throw ErrorHerramienta(error);
            return ResultadoHerramienta{{{"ruta", rutas::relativa(carpetaSrc(p), ruta)},
                                         {"reemplazos", apariciones},
                                         {"bytes", resultado.size()}},
                                        {}};
        },
    });

    c.agregar({
        "file_delete",
        "Mandar a la papelera",
        "Mueve un archivo o una carpeta del proyecto a la papelera del proyecto (Memory/papelera), "
        "con el mismo indice que usa FunshiCLI: se puede recuperar con 'FunshiCLI trash.restore'. "
        "No quita las referencias que tengan los objetos de la escena a ese archivo: si un objeto "
        "lo usa, el editor lo va a mostrar como faltante. Devuelve el id de la entrada en la papelera.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"ruta", propiedadRuta("Ruta relativa a src<Nombre> del archivo o carpeta.")}},
                      {"proyecto", "ruta"}),
        esquemaSalida({{"ruta", {{"type", "string"}}},
                       {"papeleraId", {{"type", "integer"}}},
                       {"esCarpeta", {{"type", "boolean"}}}},
                      {"ruta", "papeleraId", "esCarpeta"}),
        false, true, false,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const std::string rel = a["ruta"].get<std::string>();
            const fs::path ruta = resolver(p, rel);
            std::error_code ec;
            if (!fs::exists(ruta, ec)) throw ErrorHerramienta("No existe '" + rel + "'");
            const bool carpeta = fs::is_directory(ruta, ec);
            const std::string relNormal = rutas::relativa(carpetaSrc(p), ruta);
            std::string error;
            const int id = moverAPapelera(p, relNormal, ruta, error);
            if (id < 0) throw ErrorHerramienta(error);
            return ResultadoHerramienta{{{"ruta", relNormal}, {"papeleraId", id}, {"esCarpeta", carpeta}}, {}};
        },
    });
}

}  // namespace funshi::mcp
