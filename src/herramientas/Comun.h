// Piezas compartidas por herramientas y recursos: proyectos, ecosistema,
// diagnosticos y papelera (con el mismo formato que la CLI).
#ifndef FUNSHI_MCP_HERRAMIENTAS_COMUN_H
#define FUNSHI_MCP_HERRAMIENTAS_COMUN_H

#include <filesystem>
#include <optional>
#include <string>

#include "Configuracion/ProjectManager.h"
#include "herramientas/Catalogo.h"

namespace funshi::mcp::comun {

namespace fs = std::filesystem;
using Proyecto = ProjectManager::Proyecto;

// Esquema de objeto cerrado (additionalProperties: false): un campo mal
// escrito se informa en vez de ignorarse en silencio.
inline json esquemaObjeto(json propiedades, json requeridos = json::array()) {
    json e = {{"type", "object"}, {"properties", std::move(propiedades)}, {"additionalProperties", false}};
    if (!requeridos.empty()) e["required"] = std::move(requeridos);
    return e;
}
// Esquema de salida (abierto: se pueden sumar campos sin romper clientes).
inline json esquemaSalida(json propiedades, json requeridos = json::array()) {
    json e = {{"type", "object"}, {"properties", std::move(propiedades)}};
    if (!requeridos.empty()) e["required"] = std::move(requeridos);
    return e;
}
inline json propiedadProyecto() {
    return {{"type", "string"},
            {"minLength", 1},
            {"description", "Nombre exacto del proyecto (como lo devuelve project_list)."}};
}

// Busca el proyecto por nombre exacto; si no existe lanza ErrorHerramienta con
// los nombres disponibles para que el modelo elija uno valido.
Proyecto requerirProyecto(const std::string& nombre);
std::optional<Proyecto> buscarProyecto(const std::string& nombre);
// Valida un nombre nuevo de proyecto. Vacio si sirve; si no, el motivo.
std::string problemaConNombre(const std::string& nombre);

fs::path carpetaSrc(const Proyecto& p);
fs::path carpetaMemory(const Proyecto& p);

json resumenProyecto(const Proyecto& p);    // nombre, valido, rutas
json detalleProyecto(const Proyecto& p);    // + .fnep, configuracion, conteos
json listaProyectos();
json infoEcosistema();

// Diagnosticos del proyecto (o globales si nombre esta vacio).
struct FiltroDiagnosticos {
    std::size_t limite = 50;
    std::string nivelMinimo;  // debug | info | warning | error | critical
    std::string modulo;
    std::string contiene;
};
json leerDiagnosticos(const std::string& proyecto, const FiltroDiagnosticos& filtro);
fs::path archivoDiagnosticos(const std::string& proyecto);

// URIs de los recursos MCP de este servidor (ver recursos/Recursos.h).
std::string uriProyecto(const std::string& proyecto);
std::string uriArchivo(const std::string& proyecto, const std::string& rutaRelativa);
// Bloque resource_link a un archivo del proyecto (para devolver lo creado).
json enlaceArchivo(const std::string& proyecto, const fs::path& raiz, const fs::path& archivo);

// Tipo de asset por extension, con los mismos nombres que usa la CLI.
std::string tipoAsset(const fs::path& ruta);

// Mueve un archivo o carpeta a <Memory>/papelera y lo anota en indice.json,
// el mismo formato que usan trash.list / trash.restore de FunshiCLI.
// Devuelve el id de la entrada o -1 con el motivo en error.
int moverAPapelera(const Proyecto& p, const std::string& rutaRelativa, const fs::path& rutaAbsoluta,
                   std::string& error);
// <Memory>/papelera, la misma carpeta que usa FunshiCLI.
fs::path carpetaPapelera(const Proyecto& p);
// Anota un objeto de la escena borrado, guardado como .prefab en `prefab`, con
// la misma entrada que FunshiCLI (kind "objeto"), asi trash.restore lo
// devuelve a la escena. Devuelve el id de la entrada o -1 con el motivo.
int anotarObjetoEnPapelera(const Proyecto& p, const std::string& nombre, int idObjeto, int padreId,
                           const fs::path& prefab, std::string& error);

}  // namespace funshi::mcp::comun

#endif
