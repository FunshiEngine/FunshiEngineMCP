/*
    FunshiEngineMCP - Servidor MCP para FunshiEngine
    Copyright 2026 Gianfranco Ivan Enrique

    Licensed under the Apache License, Version 2.0 (the "License");
    you may not use this file except in compliance with the License.
    You may obtain a copy of the License at

        http://www.apache.org/licenses/LICENSE-2.0

    Unless required by applicable law or agreed to in writing, software
    distributed under the License is distributed on an "AS IS" BASIS,
    WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
    See the License for the specific language governing permissions and
    limitations under the License.

    SPDX-License-Identifier: Apache-2.0
*/
// Herramientas MCP para archivos de guardado del proyecto, alineadas con
// ProjectPaths::directorioGuardadoJuego() del motor (ambito "user") y el modo
// legacy Memory/Saves (ambito "memory").
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "Configuracion/ProjectPaths.h"
#include "herramientas/Comun.h"
#include "util/Rutas.h"

namespace funshi::mcp {

using namespace comun;

namespace {

constexpr std::uintmax_t kLimiteArchivoGuardado = 4ull * 1024ull * 1024ull;

struct DestinoGuardado {
    fs::path directorio;
    std::string ambitoEfectivo;
};

json propiedadAmbito() {
    return {{"type", "string"},
            {"enum", {"user", "memory"}},
            {"description",
             "Ubicacion de los guardados: 'user' usa el directorio de usuario del motor "
             "(default, respeta FUNSHI_SAVE_DIR) y 'memory' usa Memory/Saves."}};
}

json propiedadCarpetaGuardado() {
    return {{"type", "string"},
            {"minLength", 1},
            {"description", "Carpeta explicita de guardado (anula ambito)."}};
}

DestinoGuardado resolverDirectorioGuardado(const Proyecto& p, const json& a) {
    const std::string carpetaExplicita = a.value("carpetaGuardado", std::string());
    if (!carpetaExplicita.empty()) {
        return {rutas::desdeUtf8(carpetaExplicita), "custom"};
    }
    const std::string ambito = a.value("ambito", std::string("user"));
    if (ambito == "memory") {
        return {carpetaMemory(p) / "Saves", "memory"};
    }
    if (ambito != "user") {
        throw ErrorHerramienta("El campo 'ambito' debe ser 'user' o 'memory'");
    }
    return {rutas::desdeUtf8(ProjectPaths::directorioGuardadoJuego(p.nombre)), "user"};
}

bool esArchivoTemporalGuardado(const fs::path& ruta) {
    const std::string nombre = rutas::aUtf8(ruta.filename());
    if (nombre.size() >= 8 && nombre.compare(nombre.size() - 8, 8, ".tmp-mcp") == 0) return true;
    if (nombre.size() >= 4 && nombre.compare(nombre.size() - 4, 4, ".tmp") == 0) return true;
    return false;
}

std::vector<std::string> listarArchivosGuardado(const fs::path& raiz) {
    std::vector<std::string> archivos;
    std::error_code ec;
    if (!fs::is_directory(raiz, ec)) return archivos;
    for (auto it = fs::recursive_directory_iterator(raiz, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code ecEntry;
        if (!it->is_regular_file(ecEntry) || ecEntry) continue;
        if (esArchivoTemporalGuardado(it->path())) continue;
        archivos.push_back(rutas::relativa(raiz, it->path()));
    }
    std::sort(archivos.begin(), archivos.end());
    return archivos;
}

}  // namespace

void registrarGuardado(Catalogo& cat) {
    cat.agregar({
        "project_save_get",
        "Leer o listar archivos de guardado",
        "Lee un archivo de guardado del proyecto o lista todos los disponibles. Por defecto usa el "
        "directorio de guardado de usuario del motor (compatible con DatosPartida y FUNSHI_SAVE_DIR); "
        "con ambito 'memory' lee Memory/Saves.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"archivo",
                        {{"type", "string"},
                         {"minLength", 1},
                         {"description", "Ruta relativa dentro de la carpeta de guardado. Si se omite, lista los archivos."}}},
                       {"ambito", propiedadAmbito()},
                       {"carpetaGuardado", propiedadCarpetaGuardado()}},
                      {"proyecto"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"ambito", {{"type", "string"}}},
                       {"carpetaGuardado", {{"type", "string"}}},
                       {"existe", {{"type", "boolean"}}},
                       {"archivo", {{"type", "string"}}},
                       {"contenido", {{"type", "string"}}},
                       {"json", json::object()},
                       {"archivos", {{"type", "array"}, {"items", {{"type", "string"}}}}}},
                      {"proyecto", "ambito", "carpetaGuardado", "existe"}),
        true, false, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const DestinoGuardado dest = resolverDirectorioGuardado(p, a);
            const std::string archivo = a.value("archivo", std::string());

            json res = {{"proyecto", p.nombre},
                        {"ambito", dest.ambitoEfectivo},
                        {"carpetaGuardado", rutas::aUtf8(dest.directorio)}};

            if (archivo.empty()) {
                std::error_code ec;
                const bool existeDir = fs::is_directory(dest.directorio, ec);
                const std::vector<std::string> archivos = listarArchivosGuardado(dest.directorio);
                res["existe"] = existeDir && !archivos.empty();
                res["archivos"] = archivos;
                return ResultadoHerramienta{std::move(res), {}};
            }

            fs::path rutaDestino;
            std::string err;
            if (!rutas::resolverDentro(dest.directorio, archivo, rutaDestino, err, false)) {
                throw ErrorHerramienta("Ruta de guardado invalida: " + err);
            }
            const std::string archivoNorm = rutas::relativa(dest.directorio, rutaDestino);
            res["archivo"] = archivoNorm;

            std::error_code ec;
            if (!fs::is_regular_file(rutaDestino, ec)) {
                res["existe"] = false;
                res["contenido"] = "";
                res["json"] = nullptr;
                return ResultadoHerramienta{std::move(res), {}};
            }

            std::string contenido;
            if (!rutas::leerArchivo(rutaDestino, contenido, kLimiteArchivoGuardado, err)) {
                throw ErrorHerramienta("No se pudo leer el archivo de guardado: " + err);
            }
            res["existe"] = true;
            res["contenido"] = contenido;
            const json parseado = json::parse(contenido, nullptr, false);
            res["json"] = parseado.is_discarded() ? json(nullptr) : parseado;
            return ResultadoHerramienta{std::move(res), {}};
        },
    });

    cat.agregar({
        "project_save_set",
        "Escribir archivo de guardado",
        "Crea o sobrescribe de forma atomica un archivo de guardado del proyecto. Acepta texto plano "
        "o un valor JSON (que se serializa formateado). Por defecto escribe en el directorio de "
        "usuario del motor.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"archivo",
                        {{"type", "string"},
                         {"minLength", 1},
                         {"description", "Ruta relativa del archivo dentro de la carpeta de guardado."}}},
                       {"contenido",
                        {{"description", "Contenido completo a escribir (cadena de texto o valor JSON)."}}},
                       {"ambito", propiedadAmbito()},
                       {"carpetaGuardado", propiedadCarpetaGuardado()}},
                      {"proyecto", "archivo", "contenido"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"ambito", {{"type", "string"}}},
                       {"carpetaGuardado", {{"type", "string"}}},
                       {"archivo", {{"type", "string"}}},
                       {"bytes", {{"type", "integer"}}}},
                      {"proyecto", "ambito", "carpetaGuardado", "archivo", "bytes"}),
        false, true, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const DestinoGuardado dest = resolverDirectorioGuardado(p, a);
            const std::string archivo = a["archivo"].get<std::string>();

            fs::path rutaDestino;
            std::string err;
            if (!rutas::resolverDentro(dest.directorio, archivo, rutaDestino, err, false)) {
                throw ErrorHerramienta("Ruta de guardado invalida: " + err);
            }

            const json& valor = a["contenido"];
            const std::string bytes =
                valor.is_string() ? valor.get<std::string>() : valor.dump(2);
            if (bytes.size() > kLimiteArchivoGuardado) {
                throw ErrorHerramienta("El contenido supera el limite de 4 MiB");
            }
            if (!rutas::escribirAtomico(rutaDestino, bytes, err)) {
                throw ErrorHerramienta("No se pudo escribir el archivo de guardado: " + err);
            }
            return ResultadoHerramienta{
                {{"proyecto", p.nombre},
                 {"ambito", dest.ambitoEfectivo},
                 {"carpetaGuardado", rutas::aUtf8(dest.directorio)},
                 {"archivo", rutas::relativa(dest.directorio, rutaDestino)},
                 {"bytes", static_cast<std::int64_t>(bytes.size())}},
                {}};
        },
    });

    cat.agregar({
        "project_save_clear",
        "Eliminar archivos de guardado",
        "Borra un archivo de guardado concreto o todos los archivos de la carpeta de guardado del "
        "proyecto. Es idempotente: si el archivo o la carpeta no existen devuelve eliminados=0.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"archivo",
                        {{"type", "string"},
                         {"minLength", 1},
                         {"description", "Ruta relativa a borrar. Si se omite, borra todos los archivos de guardado."}}},
                       {"ambito", propiedadAmbito()},
                       {"carpetaGuardado", propiedadCarpetaGuardado()}},
                      {"proyecto"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"ambito", {{"type", "string"}}},
                       {"carpetaGuardado", {{"type", "string"}}},
                       {"eliminados", {{"type", "integer"}}}},
                      {"proyecto", "ambito", "carpetaGuardado", "eliminados"}),
        false, true, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const DestinoGuardado dest = resolverDirectorioGuardado(p, a);
            const std::string archivo = a.value("archivo", std::string());

            int eliminados = 0;
            if (!archivo.empty()) {
                fs::path rutaDestino;
                std::string err;
                if (!rutas::resolverDentro(dest.directorio, archivo, rutaDestino, err, false)) {
                    throw ErrorHerramienta("Ruta de guardado invalida: " + err);
                }
                std::error_code ec;
                if (fs::is_regular_file(rutaDestino, ec)) {
                    if (fs::remove(rutaDestino, ec) && !ec) {
                        eliminados = 1;
                    } else if (ec) {
                        throw ErrorHerramienta("No se pudo borrar el archivo de guardado: " + ec.message());
                    }
                }
            } else {
                std::error_code ec;
                if (fs::is_directory(dest.directorio, ec)) {
                    std::vector<fs::path> aBorrar;
                    for (auto it = fs::recursive_directory_iterator(
                             dest.directorio, fs::directory_options::skip_permission_denied, ec);
                         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
                        std::error_code ecEntry;
                        if (it->is_regular_file(ecEntry) && !ecEntry) {
                            aBorrar.push_back(it->path());
                        }
                    }
                    for (const auto& f : aBorrar) {
                        std::error_code ecDel;
                        if (fs::remove(f, ecDel) && !ecDel) ++eliminados;
                    }
                }
            }

            return ResultadoHerramienta{
                {{"proyecto", p.nombre},
                 {"ambito", dest.ambitoEfectivo},
                 {"carpetaGuardado", rutas::aUtf8(dest.directorio)},
                 {"eliminados", eliminados}},
                {}};
        },
    });
}

}  // namespace funshi::mcp
