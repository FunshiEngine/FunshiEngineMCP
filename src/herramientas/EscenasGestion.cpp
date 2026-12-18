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
// Herramientas MCP multi-escena (Memory/Escenas.json), auditoria integral
// (scenes_validate) y sistema Canvas UI (scene_canvas_*).
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <system_error>
#include <unordered_set>
#include <vector>

#include "Configuracion/ProjectPaths.h"
#include "funshi/escena/BanderaEditor.h"
#include "funshi/escena/Escena.h"
#include "funshi/escena/Escenas.h"
#include "funshi/escena/Indice.h"
#include "funshi/escena/Json.h"
#include "herramientas/Comun.h"
#include "util/Rutas.h"
#include "util/Texto.h"

namespace funshi::mcp {

using namespace comun;
namespace esc = funshi::escena;

namespace {

constexpr std::size_t kLargoMaximoNombre = esc::kLargoNombreMaximo - 1;

json propiedadEscenaOpcional() {
    return {{"type", "string"},
            {"description",
             "Nombre o id de la escena en Memory/Escenas.json. Vacio u omitido: escena principal."}};
}

std::string dirMemoryDe(const Proyecto& p) { return ProjectPaths::directorioMemory(p.nombre); }
std::string dirSrcDe(const Proyecto& p) { return ProjectPaths::directorioSrc(p.nombre); }

void verificarEditorLibre(const Proyecto& p) {
    const auto estado = esc::estadoEditor(dirMemoryDe(p));
    if (estado.cambiosSinGuardar) {
        throw ErrorHerramienta("El editor tiene cambios sin guardar en '" + p.nombre +
                               "'. Guarda en el editor y volve a intentar.");
    }
}

esc::escenas::Indice cargarIndice(const Proyecto& p) {
    esc::escenas::Indice indice;
    std::string err;
    if (!esc::escenas::leer(esc::escenas::rutaIndice(dirMemoryDe(p)), indice, err)) {
        throw ErrorHerramienta("No se pudo leer Memory/Escenas.json: " + err);
    }
    return indice;
}

void guardarIndice(const Proyecto& p, const esc::escenas::Indice& indice) {
    std::string err;
    if (!esc::escenas::escribir(esc::escenas::rutaIndice(dirMemoryDe(p)), indice, err)) {
        throw ErrorHerramienta("No se pudo escribir Memory/Escenas.json: " + err);
    }
}

const esc::escenas::Entrada& requerirEntrada(const esc::escenas::Indice& indice,
                                             const std::string& clave) {
    if (clave.empty()) throw ErrorHerramienta("Falta indicar la escena (id o nombre)");
    if (const auto* e = esc::escenas::buscarPorId(indice, clave)) return *e;
    if (const auto* e = esc::escenas::buscarPorNombre(indice, clave)) return *e;
    throw ErrorHerramienta("No existe la escena '" + clave + "' en Memory/Escenas.json");
}

json entradaEscenaJson(const Proyecto& p, const esc::escenas::Entrada& e,
                       const std::string& inicialId) {
    const esc::RutasEscena rutas = esc::RutasEscena::desdePrefijo(dirMemoryDe(p), e.prefijo);
    std::error_code ec;
    const bool tieneIndice = fs::is_regular_file(fs::u8path(rutas.indice()), ec);
    const bool tieneRaiz = fs::is_regular_file(fs::u8path(rutas.objeto(0)), ec);
    return {
        {"id", e.id},
        {"nombre", e.nombre},
        {"prefijo", e.prefijo},
        {"esInicial", e.id == inicialId},
        {"existe", tieneIndice && tieneRaiz},
        {"tieneIndice", tieneIndice},
        {"tieneRaiz", tieneRaiz},
    };
}

esc::RutasEscena rutasEscenaObjetivo(const Proyecto& p, const std::string& escenaRef,
                                     std::string& idOut, std::string& nombreOut) {
    const std::string mem = dirMemoryDe(p);
    const auto indice = cargarIndice(p);
    if (escenaRef.empty()) {
        if (const auto* pr = esc::escenas::buscarPorId(indice, esc::escenas::kIdPrincipal)) {
            idOut = pr->id;
            nombreOut = pr->nombre;
            return esc::RutasEscena::desdePrefijo(mem, pr->prefijo);
        }
        idOut = esc::escenas::kIdPrincipal;
        nombreOut = esc::escenas::kNombrePrincipal;
        return esc::RutasEscena::desdeMemoria(mem);
    }
    const auto& entrada = requerirEntrada(indice, escenaRef);
    idOut = entrada.id;
    nombreOut = entrada.nombre;
    return esc::RutasEscena::desdePrefijo(mem, entrada.prefijo);
}

bool existeAsset(const Proyecto& p, const std::string& ruta) {
    if (ruta.empty()) return true;
    std::error_code ec;
    const fs::path fp = fs::u8path(ruta);
    if (fp.is_absolute()) return fs::exists(fp, ec) && !ec;
    if (fs::exists(carpetaSrc(p) / fp, ec) && !ec) return true;
    return fs::exists(fs::u8path(p.ruta) / fp, ec) && !ec;
}

bool leerVec2(const json& j, float out[2]) {
    if (!j.is_array() || j.size() < 2 || !j[0].is_number() || !j[1].is_number()) return false;
    out[0] = static_cast<float>(j[0].get<double>());
    out[1] = static_cast<float>(j[1].get<double>());
    return true;
}

bool leerColor4(const json& j, float out[4]) {
    if (!j.is_array() || (j.size() != 3 && j.size() != 4)) return false;
    for (std::size_t i = 0; i < j.size(); ++i) {
        if (!j[i].is_number()) return false;
        out[i] = static_cast<float>(j[i].get<double>());
    }
    if (j.size() == 3) out[3] = 1.0f;
    return true;
}

json serializarNodoCanvas(const esc::NodoEscena& nodo, const std::string& raizAssets) {
    esc::Objeto copia = nodo.objeto;
    esc::relativizarRutasDeAssets(copia, raizAssets);
    json out = {
        {"id", copia.id},
        {"nombre", copia.nombre()},
        {"activo", copia.activo},
    };
    if (const auto* c = copia.datos<esc::Canvas>()) {
        out["canvas"] = esc::componenteAJson(esc::Componente{"Canvas", *c});
    }
    if (const auto* rt = copia.datos<esc::RectTransformUI>()) {
        out["rectTransform"] = esc::componenteAJson(esc::Componente{"RectTransformUI", *rt});
    }
    if (const auto* p = copia.datos<esc::PanelUI>()) {
        out["panel"] = esc::componenteAJson(esc::Componente{"PanelUI", *p});
    }
    if (const auto* b = copia.datos<esc::BotonUI>()) {
        out["boton"] = esc::componenteAJson(esc::Componente{"BotonUI", *b});
    }
    if (const auto* t = copia.datos<esc::TextoUI>()) {
        out["texto"] = esc::componenteAJson(esc::Componente{"TextoUI", *t});
    }
    if (const auto* im = copia.datos<esc::ImagenUI>()) {
        out["imagen"] = esc::componenteAJson(esc::Componente{"ImagenUI", *im});
    }
    json hijos = json::array();
    for (const auto& h : nodo.hijos) {
        if (h.cargado()) hijos.push_back(serializarNodoCanvas(h, raizAssets));
    }
    out["hijos"] = std::move(hijos);
    return out;
}

esc::NodoEscena* buscarPorNombreRec(esc::NodoEscena& nodo, const std::string& nombre) {
    if (nodo.cargado() && nodo.objeto.nombre() == nombre) return &nodo;
    for (auto& h : nodo.hijos) {
        if (auto* f = buscarPorNombreRec(h, nombre)) return f;
    }
    return nullptr;
}

void recolectarCanvasesRaiz(const esc::NodoEscena& nodo, bool dentroCanvas,
                            std::vector<const esc::NodoEscena*>& salida) {
    const bool esCanvas = nodo.cargado() && nodo.objeto.datos<esc::Canvas>() != nullptr;
    if (esCanvas && !dentroCanvas) {
        salida.push_back(&nodo);
        return;
    }
    for (const auto& h : nodo.hijos) {
        recolectarCanvasesRaiz(h, dentroCanvas || esCanvas, salida);
    }
}

struct RectUiMcp {
    float x = 0.0f;
    float y = 0.0f;
    float ancho = 0.0f;
    float alto = 0.0f;
};

float finitoMcp(float v, float defecto) { return std::isfinite(v) ? v : defecto; }
float fraccionMcp(float v) { return std::clamp(finitoMcp(v, 0.0f), 0.0f, 1.0f); }

void resolverEjeUiMcp(float padreInicio, float padreLargo, float anclaMin, float anclaMax,
                      float pivote, float posicion, float tamano, float escala,
                      float* inicio, float* largo) {
    const float minimo = fraccionMcp(anclaMin);
    const float maximo = (std::max)(minimo, fraccionMcp(anclaMax));
    const float piv = fraccionMcp(pivote);
    const float tramo = padreLargo * (maximo - minimo);
    *largo = (std::max)(0.0f, tramo + finitoMcp(tamano, 0.0f) * escala);
    const float referencia = padreInicio + padreLargo * (minimo + (maximo - minimo) * piv);
    *inicio = referencia + finitoMcp(posicion, 0.0f) * escala - piv * *largo;
}

RectUiMcp resolverRectTransformMcp(const esc::RectTransformUI& rt, const RectUiMcp& padre,
                                   float escala) {
    if (!std::isfinite(escala) || escala <= 0.0f) escala = 1.0f;
    RectUiMcp r;
    resolverEjeUiMcp(padre.x, padre.ancho, rt.anclaMin[0], rt.anclaMax[0], rt.pivote[0],
                     rt.posicion[0], rt.tamano[0], escala, &r.x, &r.ancho);
    resolverEjeUiMcp(padre.y, padre.alto, rt.anclaMin[1], rt.anclaMax[1], rt.pivote[1],
                     rt.posicion[1], rt.tamano[1], escala, &r.y, &r.alto);
    return r;
}

float factorEscalaCanvasMcp(const esc::Canvas& c, float anchoPantalla, float altoPantalla) {
    if (c.modoEscalado == 0) {
        return (std::isfinite(c.factorFijo) && c.factorFijo > 0.0f) ? c.factorFijo : 1.0f;
    }
    if (!(anchoPantalla > 0.0f) || !(altoPantalla > 0.0f) ||
        !(c.referencia[0] > 0.0f) || !(c.referencia[1] > 0.0f)) {
        return 1.0f;
    }
    const float m = fraccionMcp(c.mezcla);
    const float logAncho = std::log(anchoPantalla / c.referencia[0]);
    const float logAlto = std::log(altoPantalla / c.referencia[1]);
    const float f = std::exp(logAncho + (logAlto - logAncho) * m);
    return (std::isfinite(f) && f > 0.0f) ? f : 1.0f;
}

struct ElemAuditMcp {
    std::int32_t canvasId = 0;
    std::string canvasNombre;
    const esc::NodoEscena* nodo = nullptr;
    std::vector<std::int32_t> ancestros;
    RectUiMcp rect;
};

void recorrerCanvasAuditMcp(const esc::NodoEscena& nodo, std::int32_t canvasId,
                            const std::string& canvasNombre, const RectUiMcp& rectPadre,
                            float escala, bool soloVisibles,
                            std::vector<std::int32_t>& cadenaAncestros,
                            std::vector<ElemAuditMcp>& salida) {
    if (!nodo.cargado()) return;
    if (soloVisibles && !nodo.objeto.activo) return;
    RectUiMcp rectActual = rectPadre;
    if (const auto* rt = nodo.objeto.datos<esc::RectTransformUI>()) {
        rectActual = resolverRectTransformMcp(*rt, rectPadre, escala);
        salida.push_back({canvasId, canvasNombre, &nodo, cadenaAncestros, rectActual});
    }
    cadenaAncestros.push_back(nodo.objeto.id);
    for (const auto& h : nodo.hijos) {
        recorrerCanvasAuditMcp(h, canvasId, canvasNombre, rectActual, escala, soloVisibles,
                               cadenaAncestros, salida);
    }
    cadenaAncestros.pop_back();
}

bool tieneAncestroMcp(const ElemAuditMcp& posibleDescendiente, std::int32_t posibleAncestroId) {
    return std::find(posibleDescendiente.ancestros.begin(), posibleDescendiente.ancestros.end(),
                     posibleAncestroId) != posibleDescendiente.ancestros.end();
}

void aplicarPropiedadesCanvasObj(const Proyecto& p, esc::Objeto& obj, const json& a) {
    if (auto* c = obj.datos<esc::Canvas>()) {
        if (a.contains("modo")) {
            if (a["modo"].is_number_integer()) c->modo = static_cast<std::uint8_t>(a["modo"].get<int>());
            else if (a["modo"].is_string()) {
                const std::string m = texto::minusculas(a["modo"].get<std::string>());
                if (m == "camera" || m == "camara") c->modo = 1;
                else if (m == "world" || m == "mundo") c->modo = 2;
                else c->modo = 0;
            }
        }
        if (a.contains("orden")) c->orden = a["orden"].get<std::int32_t>();
        if (a.contains("modoEscalado")) {
            if (a["modoEscalado"].is_number_integer())
                c->modoEscalado = static_cast<std::uint8_t>(a["modoEscalado"].get<int>());
            else if (a["modoEscalado"].is_string()) {
                const std::string m = texto::minusculas(a["modoEscalado"].get<std::string>());
                c->modoEscalado = (m == "constant_pixels" || m == "fijo") ? 0 : 1;
            }
        }
        if (a.contains("referencia") && !leerVec2(a["referencia"], c->referencia)) {
            throw ErrorHerramienta("referencia debe ser [ancho, alto]");
        }
        if (a.contains("mezcla")) c->mezcla = static_cast<float>(a["mezcla"].get<double>());
        if (a.contains("factorFijo")) c->factorFijo = static_cast<float>(a["factorFijo"].get<double>());
        if (a.contains("camara")) c->camara = a["camara"].get<std::string>();
        if (a.contains("distancia")) c->distancia = static_cast<float>(a["distancia"].get<double>());
        if (a.contains("pixelesPorUnidad")) {
            c->pixelesPorUnidad = static_cast<float>(a["pixelesPorUnidad"].get<double>());
        }
    }
    if (auto* rt = obj.datos<esc::RectTransformUI>()) {
        if (a.contains("anclaMin") && !leerVec2(a["anclaMin"], rt->anclaMin)) {
            throw ErrorHerramienta("anclaMin debe ser [x, y]");
        }
        if (a.contains("anclaMax") && !leerVec2(a["anclaMax"], rt->anclaMax)) {
            throw ErrorHerramienta("anclaMax debe ser [x, y]");
        }
        if (a.contains("pivote") && !leerVec2(a["pivote"], rt->pivote)) {
            throw ErrorHerramienta("pivote debe ser [x, y]");
        }
        if (a.contains("posicion") && !leerVec2(a["posicion"], rt->posicion)) {
            throw ErrorHerramienta("posicion debe ser [x, y]");
        }
        if (a.contains("tamano") && !leerVec2(a["tamano"], rt->tamano)) {
            throw ErrorHerramienta("tamano debe ser [w, h]");
        }
    }
    if (auto* panel = obj.datos<esc::PanelUI>()) {
        if (a.contains("color") && !leerColor4(a["color"], panel->color)) {
            throw ErrorHerramienta("color debe ser [r, g, b, a]");
        }
        if (a.contains("bloqueaRaton")) panel->bloqueaRaton = a["bloqueaRaton"].get<bool>();
    }
    if (auto* btn = obj.datos<esc::BotonUI>()) {
        if (a.contains("interactivo")) btn->interactivo = a["interactivo"].get<bool>();
        if (a.contains("color") && !leerColor4(a["color"], btn->colorNormal)) {
            throw ErrorHerramienta("color debe ser [r, g, b, a]");
        }
        if (a.contains("colorNormal") && !leerColor4(a["colorNormal"], btn->colorNormal)) {
            throw ErrorHerramienta("colorNormal debe ser [r, g, b, a]");
        }
        if (a.contains("colorSobre") && !leerColor4(a["colorSobre"], btn->colorSobre)) {
            throw ErrorHerramienta("colorSobre debe ser [r, g, b, a]");
        }
        if (a.contains("colorPulsado") && !leerColor4(a["colorPulsado"], btn->colorPulsado)) {
            throw ErrorHerramienta("colorPulsado debe ser [r, g, b, a]");
        }
    }
    if (auto* txt = obj.datos<esc::TextoUI>()) {
        if (a.contains("texto")) txt->texto = a["texto"].get<std::string>();
        if (a.contains("tamanoFuente")) txt->tamanoFuente = static_cast<float>(a["tamanoFuente"].get<double>());
        if (a.contains("colorTexto") && !leerColor4(a["colorTexto"], txt->color)) {
            throw ErrorHerramienta("colorTexto debe ser [r, g, b, a]");
        } else if (a.contains("color") && !obj.datos<esc::PanelUI>() && !obj.datos<esc::BotonUI>() &&
                   !obj.datos<esc::ImagenUI>() && !leerColor4(a["color"], txt->color)) {
            throw ErrorHerramienta("color debe ser [r, g, b, a]");
        }
        if (a.contains("alineacion")) {
            if (a["alineacion"].is_number_integer()) {
                txt->alineacion = static_cast<std::uint8_t>(a["alineacion"].get<int>());
            } else if (a["alineacion"].is_string()) {
                const std::string al = texto::minusculas(a["alineacion"].get<std::string>());
                if (al == "left" || al == "izquierda") txt->alineacion = 0;
                else if (al == "right" || al == "derecha") txt->alineacion = 2;
                else txt->alineacion = 1;
            }
        }
        if (a.contains("ajustarLinea")) txt->ajustarLinea = a["ajustarLinea"].get<bool>();
    }
    if (auto* img = obj.datos<esc::ImagenUI>()) {
        if (a.contains("color") && !leerColor4(a["color"], img->color)) {
            throw ErrorHerramienta("color debe ser [r, g, b, a]");
        }
        if (a.contains("bloqueaRaton")) img->bloqueaRaton = a["bloqueaRaton"].get<bool>();
        if (a.contains("textura")) {
            const std::string raw = a["textura"].get<std::string>();
            if (raw.empty()) {
                img->rutaTextura.clear();
            } else {
                fs::path abs;
                std::string err;
                if (!rutas::resolverDentro(carpetaSrc(p), raw, abs, err)) {
                    throw ErrorHerramienta("textura invalida: " + err);
                }
                std::error_code ec;
                if (!fs::is_regular_file(abs, ec)) {
                    throw ErrorHerramienta("No existe la textura '" + raw + "' en src" + p.nombre);
                }
                img->rutaTextura = dirSrcDe(p) + "/" + rutas::relativa(carpetaSrc(p), abs);
            }
        }
    }
    if (a.contains("activo")) obj.activo = a["activo"].get<bool>();
}

}  // namespace

void registrarEscenasGestionYCanvas(Catalogo& cat) {
    cat.agregar({
        "scenes_list",
        "Listar escenas del proyecto",
        "Lee Memory/Escenas.json y lista todas las escenas registradas del proyecto, indicando cual es "
        "la escena inicial y si sus archivos existen en disco. No modifica nada.",
        esquemaObjeto({{"proyecto", propiedadProyecto()}}, {"proyecto"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"inicial", {{"type", "string"}}},
                       {"total", {{"type", "integer"}}},
                       {"escenas", {{"type", "array"}, {"items", {{"type", "object"}}}}}},
                      {"proyecto", "inicial", "total", "escenas"}),
        true, false, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const auto indice = cargarIndice(p);
            json lista = json::array();
            for (const auto& e : indice.escenas) {
                lista.push_back(entradaEscenaJson(p, e, indice.inicial));
            }
            return ResultadoHerramienta{
                {{"proyecto", p.nombre},
                 {"inicial", indice.inicial},
                 {"total", lista.size()},
                 {"escenas", std::move(lista)}},
                {}};
        },
    });

    cat.agregar({
        "scenes_create",
        "Crear una escena en el proyecto",
        "Registra una escena nueva en Memory/Escenas.json y crea su archivo de indice y ObjectN0.db "
        "iniciales. Opcionalmente la marca como escena inicial.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"nombre", {{"type", "string"}, {"minLength", 1}, {"description", "Nombre unico de la escena."}}},
                       {"esInicial", {{"type", "boolean"}, {"description", "Marcar como escena inicial (false por defecto)."}}}},
                      {"proyecto", "nombre"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"inicial", {{"type", "string"}}},
                       {"escena", {{"type", "object"}}}},
                      {"proyecto", "inicial", "escena"}),
        false, false, false,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            verificarEditorLibre(p);
            auto indice = cargarIndice(p);
            esc::escenas::Entrada nueva;
            std::string err;
            if (!esc::escenas::crear(indice, a["nombre"].get<std::string>(), nueva, err)) {
                throw ErrorHerramienta(err);
            }
            if (a.value("esInicial", false)) esc::escenas::marcarInicial(indice, nueva.id, err);
            guardarIndice(p, indice);

            const esc::RutasEscena rutas = esc::RutasEscena::desdePrefijo(dirMemoryDe(p), nueva.prefijo);
            esc::Escena escena = esc::Escena::nueva({dirSrcDe(p)});
            const auto st = escena.guardar(rutas);
            if (!st) throw ErrorHerramienta("No se pudo inicializar la escena: " + st.error());

            return ResultadoHerramienta{
                {{"proyecto", p.nombre},
                 {"inicial", indice.inicial},
                 {"escena", entradaEscenaJson(p, nueva, indice.inicial)}},
                {}};
        },
    });

    cat.agregar({
        "scenes_delete",
        "Eliminar una escena del proyecto",
        "Elimina una escena de Memory/Escenas.json (no permite borrar la ultima escena) y borra sus "
        "archivos salvo que eliminarArchivos sea false.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"escena", {{"type", "string"}, {"minLength", 1}, {"description", "Id o nombre de la escena a eliminar."}}},
                       {"eliminarArchivos", {{"type", "boolean"}, {"description", "Eliminar archivos en disco (true por defecto)."}}}},
                      {"proyecto", "escena"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"eliminada", {{"type", "boolean"}}},
                       {"id", {{"type", "string"}}},
                       {"nombre", {{"type", "string"}}},
                       {"inicial", {{"type", "string"}}}},
                      {"proyecto", "eliminada", "id", "nombre", "inicial"}),
        false, true, false,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            verificarEditorLibre(p);
            auto indice = cargarIndice(p);
            const auto borrada = requerirEntrada(indice, a["escena"].get<std::string>());
            std::string err;
            if (!esc::escenas::borrar(indice, borrada.id, err)) throw ErrorHerramienta(err);
            guardarIndice(p, indice);

            if (a.value("eliminarArchivos", true)) {
                const esc::RutasEscena rutas = esc::RutasEscena::desdePrefijo(dirMemoryDe(p), borrada.prefijo);
                std::error_code ec;
                if (borrada.prefijo != esc::escenas::kPrefijoPrincipal) {
                    fs::remove_all(fs::u8path(rutas.prefijo).parent_path(), ec);
                } else {
                    fs::remove(fs::u8path(rutas.indice()), ec);
                    fs::remove(fs::u8path(rutas.manifiesto()), ec);
                    fs::remove_all(fs::u8path(rutas.directorioObjetos()), ec);
                }
            }
            return ResultadoHerramienta{
                {{"proyecto", p.nombre},
                 {"eliminada", true},
                 {"id", borrada.id},
                 {"nombre", borrada.nombre},
                 {"inicial", indice.inicial}},
                {}};
        },
    });

    cat.agregar({
        "scenes_rename",
        "Renombrar una escena",
        "Cambia el nombre visible de una escena en Memory/Escenas.json sin mover sus archivos.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"escena", {{"type", "string"}, {"minLength", 1}, {"description", "Id o nombre actual de la escena."}}},
                       {"nuevoNombre", {{"type", "string"}, {"minLength", 1}, {"description", "Nuevo nombre unico."}}}},
                      {"proyecto", "escena", "nuevoNombre"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"nombreAnterior", {{"type", "string"}}},
                       {"escena", {{"type", "object"}}}},
                      {"proyecto", "nombreAnterior", "escena"}),
        false, false, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            verificarEditorLibre(p);
            auto indice = cargarIndice(p);
            const auto entrada = requerirEntrada(indice, a["escena"].get<std::string>());
            std::string err;
            if (!esc::escenas::renombrar(indice, entrada.id, a["nuevoNombre"].get<std::string>(), err)) {
                throw ErrorHerramienta(err);
            }
            guardarIndice(p, indice);
            const auto* act = esc::escenas::buscarPorId(indice, entrada.id);
            return ResultadoHerramienta{
                {{"proyecto", p.nombre},
                 {"nombreAnterior", entrada.nombre},
                 {"escena", entradaEscenaJson(p, *act, indice.inicial)}},
                {}};
        },
    });

    cat.agregar({
        "scenes_set_initial",
        "Marcar escena inicial",
        "Fija la escena inicial del proyecto en Memory/Escenas.json.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"escena", {{"type", "string"}, {"minLength", 1}, {"description", "Id o nombre de la escena inicial."}}}},
                      {"proyecto", "escena"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"inicial", {{"type", "string"}}},
                       {"escena", {{"type", "object"}}}},
                      {"proyecto", "inicial", "escena"}),
        false, false, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            verificarEditorLibre(p);
            auto indice = cargarIndice(p);
            const auto entrada = requerirEntrada(indice, a["escena"].get<std::string>());
            std::string err;
            if (!esc::escenas::marcarInicial(indice, entrada.id, err)) throw ErrorHerramienta(err);
            guardarIndice(p, indice);
            const auto* act = esc::escenas::buscarPorId(indice, entrada.id);
            return ResultadoHerramienta{
                {{"proyecto", p.nombre},
                 {"inicial", indice.inicial},
                 {"escena", entradaEscenaJson(p, *act, indice.inicial)}},
                {}};
        },
    });

    cat.agregar({
        "scenes_validate",
        "Auditar integridad de las escenas del proyecto",
        "Verifica en todas las escenas de Memory/Escenas.json: existencia de BBDDObjetos.txt y "
        "ObjectN0.db, rutas de assets en componentes y SceneAssets.json, camaraActivaId en "
        "ConfiguracionProyecto.json, ObjectN*.db huerfanos y nombres truncados en v1. No modifica nada.",
        esquemaObjeto({{"proyecto", propiedadProyecto()}}, {"proyecto"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"valido", {{"type", "boolean"}}},
                       {"errores", {{"type", "integer"}}},
                       {"avisos", {{"type", "integer"}}},
                       {"escenasRevisadas", {{"type", "integer"}}},
                       {"problemas", {{"type", "array"}, {"items", {{"type", "object"}}}}}},
                      {"proyecto", "valido", "errores", "avisos", "escenasRevisadas", "problemas"}),
        true, false, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const auto indice = cargarIndice(p);
            json problemas = json::array();
            int errores = 0;
            int avisos = 0;
            auto emitir = [&](const std::string& sev, const std::string& codigo,
                              const esc::escenas::Entrada& e, const std::string& msg,
                              std::int32_t objId = -1, const std::string& ruta = "") {
                json item = {{"severidad", sev}, {"codigo", codigo},
                             {"escenaId", e.id}, {"escenaNombre", e.nombre}, {"mensaje", msg}};
                if (objId >= 0) item["objetoId"] = objId;
                if (!ruta.empty()) item["ruta"] = ruta;
                problemas.push_back(std::move(item));
                if (sev == "error") ++errores;
                else ++avisos;
            };

            // Leer ConfiguracionProyecto.json si existe para auditar camaraActivaId.
            json cfgJson = json::object();
            {
                std::ifstream cf(carpetaMemory(p) / "ConfiguracionProyecto.json");
                if (cf.is_open()) {
                    const json parsed = json::parse(cf, nullptr, false);
                    if (parsed.is_object()) cfgJson = parsed;
                }
            }
            const std::string abiertaId = cfgJson.value("escenaAbierta", std::string()).empty()
                                              ? std::string(esc::escenas::kIdPrincipal)
                                              : cfgJson.value("escenaAbierta", std::string());

            for (const auto& e : indice.escenas) {
                const esc::RutasEscena rutas = esc::RutasEscena::desdePrefijo(dirMemoryDe(p), e.prefijo);
                std::error_code ec;
                const bool hayIdx = fs::is_regular_file(fs::u8path(rutas.indice()), ec);
                const bool hayRoot = fs::is_regular_file(fs::u8path(rutas.objeto(0)), ec);
                if (!hayIdx) emitir("error", "missing_scene_index", e, "Falta BBDDObjetos.txt", -1, rutas.indice());
                if (!hayRoot) emitir("error", "missing_root_object", e, "Falta ObjectN0.db", 0, rutas.objeto(0));
                if (!hayIdx || !hayRoot) continue;

                auto res = esc::Escena::cargar(rutas, {dirSrcDe(p)});
                if (!res) {
                    emitir("error", "scene_load_failed", e, res.error());
                    continue;
                }
                esc::Escena escena = std::move(res).valor();
                const auto idsVec = escena.ids();
                std::set<std::int32_t> idsSet(idsVec.begin(), idsVec.end());

                // Detectar ObjectN*.db huerfanos.
                const fs::path dirObjs = fs::u8path(rutas.directorioObjetos());
                if (fs::is_directory(dirObjs, ec)) {
                    for (const auto& entry : fs::directory_iterator(dirObjs, ec)) {
                        if (!entry.is_regular_file(ec)) continue;
                        const std::string fn = rutas::aUtf8(entry.path().filename());
                        if (!texto::empiezaCon(fn, "ObjectN") || entry.path().extension() != ".db") continue;
                        try {
                            const auto idDb = static_cast<std::int32_t>(std::stoi(fn.substr(7, fn.size() - 10)));
                            if (idsSet.find(idDb) == idsSet.end()) {
                                emitir("warning", "orphan_object_db", e,
                                       "ObjectN*.db huerfano no listado en BBDDObjetos.txt", idDb,
                                       rutas::aUtf8(entry.path()));
                            }
                        } catch (...) {}
                    }
                }

                // Auditar camaraActivaId.
                int camId = -1;
                if (e.id == abiertaId && cfgJson.contains("camaraActivaId") &&
                    cfgJson["camaraActivaId"].is_number_integer()) {
                    camId = cfgJson["camaraActivaId"].get<int>();
                } else if (cfgJson.contains("escenas") && cfgJson["escenas"].is_object() &&
                           cfgJson["escenas"].contains(e.id) &&
                           cfgJson["escenas"][e.id].contains("camaraActivaId") &&
                           cfgJson["escenas"][e.id]["camaraActivaId"].is_number_integer()) {
                    camId = cfgJson["escenas"][e.id]["camaraActivaId"].get<int>();
                }
                if (camId >= 0) {
                    const esc::NodoEscena* camNodo = escena.buscar(camId);
                    if (!camNodo || !camNodo->cargado()) {
                        emitir("error", "invalid_active_camera", e,
                               "camaraActivaId apunta a un objeto inexistente", camId);
                    } else if (!camNodo->objeto.datos<esc::CameraComponent>()) {
                        emitir("error", "camera_missing_component", e,
                               "camaraActivaId apunta a un objeto sin CameraComponent", camId);
                    }
                }

                // Auditar objetos, nombres truncados en v1 y rutas de assets.
                for (std::int32_t id : idsVec) {
                    const esc::NodoEscena* n = escena.buscar(id);
                    if (!n || !n->cargado()) {
                        emitir("error", "object_load_failed", e,
                               n ? n->errorCarga : "Objeto ilegible", id);
                        continue;
                    }
                    if (n->objeto.formato == esc::FormatoObjeto::V1 &&
                        n->objeto.nombre().size() >= esc::kLargoNombre - 1) {
                        emitir("warning", "truncated_object_name", e,
                               "Nombre alcanza el limite legado de 24 bytes en objeto v1", id,
                               n->objeto.nombre());
                    }
                    auto revisarRuta = [&](const std::string& ruta) {
                        if (!ruta.empty() && !existeAsset(p, ruta)) {
                            emitir("error", "missing_asset", e,
                                   "Ruta de asset referenciada en objeto no existe en disco", id, ruta);
                        }
                    };
                    for (const auto& comp : n->objeto.componentes) {
                        if (const auto* m = std::get_if<esc::Model>(&comp.datos)) revisarRuta(m->ruta);
                        else if (const auto* mat = std::get_if<esc::Material>(&comp.datos)) {
                            revisarRuta(mat->mapaDifuso);
                            revisarRuta(mat->mapaEspecular);
                            revisarRuta(mat->mapaNormal);
                            revisarRuta(mat->mapaEmision);
                        } else if (const auto* sp = std::get_if<esc::SpriteRenderer>(&comp.datos)) {
                            revisarRuta(sp->textura);
                        } else if (const auto* im = std::get_if<esc::ImagenUI>(&comp.datos)) {
                            revisarRuta(im->rutaTextura);
                        } else if (const auto* au = std::get_if<esc::AudioSource>(&comp.datos)) {
                            revisarRuta(au->clip);
                        } else if (const auto* sc = std::get_if<esc::Script>(&comp.datos)) {
                            revisarRuta(sc->ruta);
                        }
                    }
                }

                // Auditar manifiesto SceneAssets.json si existe.
                const fs::path manPath = fs::u8path(rutas.manifiesto());
                if (fs::is_regular_file(manPath, ec)) {
                    std::ifstream mf(manPath);
                    const json man = json::parse(mf, nullptr, false);
                    auto checkArr = [&](const json& arr) {
                        if (!arr.is_array()) return;
                        for (const auto& item : arr) {
                            std::string r;
                            if (item.is_string()) r = item.get<std::string>();
                            else if (item.is_object() && item.contains("path") && item["path"].is_string())
                                r = item["path"].get<std::string>();
                            if (!r.empty() && !existeAsset(p, r)) {
                                emitir("error", "missing_manifest_asset", e,
                                       "Ruta en SceneAssets.json no existe en disco", -1, r);
                            }
                        }
                    };
                    if (man.is_object()) {
                        if (man.contains("assets")) checkArr(man["assets"]);
                        if (man.contains("rutas")) checkArr(man["rutas"]);
                    }
                }
            }

            return ResultadoHerramienta{
                {{"proyecto", p.nombre},
                 {"valido", errores == 0},
                 {"errores", errores},
                 {"avisos", avisos},
                 {"escenasRevisadas", static_cast<int>(indice.escenas.size())},
                 {"problemas", std::move(problemas)}},
                {}};
        },
    });

    cat.agregar({
        "scene_canvas_tree",
        "Leer arbol de Canvas UI",
        "Devuelve todos los objetos Canvas de la escena con su jerarquia de elementos UI "
        "(RectTransformUI, PanelUI, BotonUI, TextoUI, ImagenUI). No modifica nada.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"escena", propiedadEscenaOpcional()}},
                      {"proyecto"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"escenaId", {{"type", "string"}}},
                       {"total", {{"type", "integer"}}},
                       {"canvases", {{"type", "array"}, {"items", {{"type", "object"}}}}}},
                      {"proyecto", "escenaId", "total", "canvases"}),
        true, false, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            std::string idEsc, nomEsc;
            const auto rutas = rutasEscenaObjetivo(p, a.value("escena", std::string()), idEsc, nomEsc);
            auto res = esc::Escena::cargar(rutas, {dirSrcDe(p)});
            if (!res) throw ErrorHerramienta(res.error());
            const esc::Escena& escena = res.valor();
            std::vector<const esc::NodoEscena*> canvases;
            if (const auto* raiz = escena.raiz()) recolectarCanvasesRaiz(*raiz, false, canvases);
            std::stable_sort(canvases.begin(), canvases.end(),
                             [](const esc::NodoEscena* x, const esc::NodoEscena* y) {
                                 return x->objeto.datos<esc::Canvas>()->orden <
                                        y->objeto.datos<esc::Canvas>()->orden;
                             });
            json arboles = json::array();
            for (const auto* c : canvases) arboles.push_back(serializarNodoCanvas(*c, dirSrcDe(p)));
            return ResultadoHerramienta{
                {{"proyecto", p.nombre},
                 {"escenaId", idEsc},
                 {"total", arboles.size()},
                 {"canvases", std::move(arboles)}},
                {}};
        },
    });

    cat.agregar({
        "scene_canvas_element_add",
        "Agregar Canvas o elemento UI",
        "Crea un Canvas (tipo=canvas) o un elemento hijo con RectTransformUI y componente visual "
        "(tipo=panel|button|text|image|container) en la escena indicada.",
        esquemaObjeto(
            {{"proyecto", propiedadProyecto()},
             {"escena", propiedadEscenaOpcional()},
             {"tipo", {{"type", "string"}, {"enum", {"canvas", "panel", "button", "text", "image", "container"}}}},
             {"nombre", {{"type", "string"}, {"minLength", 1}, {"maxLength", kLargoMaximoNombre}}},
             {"padreId", {{"type", "integer"}, {"minimum", 0}}},
             {"modo", {{"type", {"string", "integer"}}}},
             {"orden", {{"type", "integer"}}},
             {"modoEscalado", {{"type", {"string", "integer"}}}},
             {"referencia", {{"type", "array"}}},
             {"mezcla", {{"type", "number"}}},
             {"factorFijo", {{"type", "number"}}},
             {"camara", {{"type", "string"}}},
             {"distancia", {{"type", "number"}}},
             {"pixelesPorUnidad", {{"type", "number"}}},
             {"anclaMin", {{"type", "array"}}},
             {"anclaMax", {{"type", "array"}}},
             {"pivote", {{"type", "array"}}},
             {"posicion", {{"type", "array"}}},
             {"tamano", {{"type", "array"}}},
             {"color", {{"type", "array"}}},
             {"colorNormal", {{"type", "array"}}},
             {"colorSobre", {{"type", "array"}}},
             {"colorPulsado", {{"type", "array"}}},
             {"colorTexto", {{"type", "array"}}},
             {"texto", {{"type", "string"}}},
             {"tamanoFuente", {{"type", "number"}}},
             {"alineacion", {{"type", {"string", "integer"}}}},
             {"ajustarLinea", {{"type", "boolean"}}},
             {"textura", {{"type", "string"}}},
             {"interactivo", {{"type", "boolean"}}},
             {"bloqueaRaton", {{"type", "boolean"}}},
             {"activo", {{"type", "boolean"}}}},
            {"proyecto", "tipo", "nombre"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"escenaId", {{"type", "string"}}},
                       {"elemento", {{"type", "object"}}}},
                      {"proyecto", "escenaId", "elemento"}),
        false, false, false,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            verificarEditorLibre(p);
            std::string idEsc, nomEsc;
            const auto rutas = rutasEscenaObjetivo(p, a.value("escena", std::string()), idEsc, nomEsc);
            auto res = esc::Escena::cargar(rutas, {dirSrcDe(p)});
            if (!res || res.valor().vacia()) {
                throw ErrorHerramienta("La escena no existe o esta vacia");
            }
            esc::Escena escena = std::move(res).valor();

            const std::string tipo = texto::minusculas(a["tipo"].get<std::string>());
            std::optional<std::int32_t> padreId;
            if (a.contains("padreId")) {
                padreId = a["padreId"].get<std::int32_t>();
                if (!escena.buscar(*padreId)) {
                    throw ErrorHerramienta("No existe el padreId " + std::to_string(*padreId));
                }
            } else if (tipo != "canvas") {
                std::vector<const esc::NodoEscena*> canvases;
                if (const auto* raiz = escena.raiz()) recolectarCanvasesRaiz(*raiz, false, canvases);
                if (canvases.empty()) {
                    throw ErrorHerramienta("No hay ningun Canvas en la escena; crea uno primero con tipo=canvas");
                }
                padreId = canvases.front()->objeto.id;
            }

            auto creado = escena.crear(a["nombre"].get<std::string>(), padreId);
            if (!creado) throw ErrorHerramienta(creado.error());
            esc::Objeto& obj = creado.valor()->objeto;
            if (tipo == "canvas") {
                obj.agregar(esc::Canvas{});
            } else {
                obj.agregar(esc::RectTransformUI{});
                if (tipo == "panel") obj.agregar(esc::PanelUI{});
                else if (tipo == "button") {
                    obj.agregar(esc::BotonUI{});
                    if (a.contains("texto")) obj.agregar(esc::TextoUI{});
                } else if (tipo == "text") obj.agregar(esc::TextoUI{});
                else if (tipo == "image") obj.agregar(esc::ImagenUI{});
            }
            aplicarPropiedadesCanvasObj(p, obj, a);

            const auto st = escena.guardar(rutas);
            if (!st) throw ErrorHerramienta("No se pudo guardar la escena: " + st.error());

            return ResultadoHerramienta{
                {{"proyecto", p.nombre},
                 {"escenaId", idEsc},
                 {"elemento", serializarNodoCanvas(*creado.valor(), dirSrcDe(p))}},
                {}};
        },
    });

    cat.agregar({
        "scene_canvas_element_set",
        "Editar Canvas o elemento UI",
        "Modifica propiedades de Canvas, RectTransformUI, PanelUI, BotonUI, TextoUI o ImagenUI "
        "en un objeto existente identificado por id o nombre.",
        esquemaObjeto(
            {{"proyecto", propiedadProyecto()},
             {"escena", propiedadEscenaOpcional()},
             {"id", {{"type", "integer"}, {"minimum", 0}}},
             {"nombre", {{"type", "string"}, {"minLength", 1}}},
             {"nuevoNombre", {{"type", "string"}, {"minLength", 1}, {"maxLength", kLargoMaximoNombre}}},
             {"modo", {{"type", {"string", "integer"}}}},
             {"orden", {{"type", "integer"}}},
             {"modoEscalado", {{"type", {"string", "integer"}}}},
             {"referencia", {{"type", "array"}}},
             {"mezcla", {{"type", "number"}}},
             {"factorFijo", {{"type", "number"}}},
             {"camara", {{"type", "string"}}},
             {"distancia", {{"type", "number"}}},
             {"pixelesPorUnidad", {{"type", "number"}}},
             {"anclaMin", {{"type", "array"}}},
             {"anclaMax", {{"type", "array"}}},
             {"pivote", {{"type", "array"}}},
             {"posicion", {{"type", "array"}}},
             {"tamano", {{"type", "array"}}},
             {"color", {{"type", "array"}}},
             {"colorNormal", {{"type", "array"}}},
             {"colorSobre", {{"type", "array"}}},
             {"colorPulsado", {{"type", "array"}}},
             {"colorTexto", {{"type", "array"}}},
             {"texto", {{"type", "string"}}},
             {"tamanoFuente", {{"type", "number"}}},
             {"alineacion", {{"type", {"string", "integer"}}}},
             {"ajustarLinea", {{"type", "boolean"}}},
             {"textura", {{"type", "string"}}},
             {"interactivo", {{"type", "boolean"}}},
             {"bloqueaRaton", {{"type", "boolean"}}},
             {"activo", {{"type", "boolean"}}}},
            {"proyecto"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"escenaId", {{"type", "string"}}},
                       {"elemento", {{"type", "object"}}}},
                      {"proyecto", "escenaId", "elemento"}),
        false, false, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            verificarEditorLibre(p);
            std::string idEsc, nomEsc;
            const auto rutas = rutasEscenaObjetivo(p, a.value("escena", std::string()), idEsc, nomEsc);
            auto res = esc::Escena::cargar(rutas, {dirSrcDe(p)});
            if (!res || res.valor().vacia()) {
                throw ErrorHerramienta("La escena no existe o esta vacia");
            }
            esc::Escena escena = std::move(res).valor();

            esc::NodoEscena* nodo = nullptr;
            if (a.contains("id")) {
                nodo = escena.buscar(a["id"].get<std::int32_t>());
            } else if (a.contains("nombre")) {
                if (auto* raiz = escena.raiz()) {
                    nodo = buscarPorNombreRec(*raiz, a["nombre"].get<std::string>());
                }
            } else {
                throw ErrorHerramienta("Se requiere id o nombre del elemento UI");
            }
            if (!nodo || !nodo->cargado()) {
                throw ErrorHerramienta("No se encontro el elemento UI en la escena");
            }
            if (a.contains("nuevoNombre")) {
                nodo->objeto.ponerNombre(a["nuevoNombre"].get<std::string>());
            }
            aplicarPropiedadesCanvasObj(p, nodo->objeto, a);

            const auto st = escena.guardar(rutas);
            if (!st) throw ErrorHerramienta("No se pudo guardar la escena: " + st.error());

            return ResultadoHerramienta{
                {{"proyecto", p.nombre},
                 {"escenaId", idEsc},
                 {"elemento", serializarNodoCanvas(*nodo, dirSrcDe(p))}},
                {}};
        },
    });

    cat.agregar({
        "scenes_duplicate",
        "Duplicar una escena del proyecto",
        "Crea una copia completa de una escena existente en Memory/Escenas.json copiando su "
        "BBDDObjetos.txt, todos sus ObjectN*.db y su SceneAssets.json.",
        esquemaObjeto(
            {{"proyecto", propiedadProyecto()},
             {"escena", {{"type", "string"}, {"minLength", 1}, {"description", "Id o nombre de la escena origen."}}},
             {"nuevoNombre", {{"type", "string"}, {"minLength", 1}, {"description", "Nombre unico para la escena duplicada."}}},
             {"esInicial", {{"type", "boolean"}, {"description", "Marcar la copia como escena inicial (false por defecto)."}}}},
            {"proyecto", "escena", "nuevoNombre"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"duplicada", {{"type", "boolean"}}},
                       {"origenId", {{"type", "string"}}},
                       {"origenNombre", {{"type", "string"}}},
                       {"archivosCopiados", {{"type", "integer"}}},
                       {"inicial", {{"type", "string"}}},
                       {"escena", {{"type", "object"}}}},
                      {"proyecto", "duplicada", "origenId", "origenNombre", "archivosCopiados",
                       "inicial", "escena"}),
        false, false, false,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            verificarEditorLibre(p);
            auto indice = cargarIndice(p);
            const auto origen = requerirEntrada(indice, a["escena"].get<std::string>());

            esc::escenas::Entrada nueva;
            std::string err;
            if (!esc::escenas::crear(indice, a["nuevoNombre"].get<std::string>(), nueva, err)) {
                throw ErrorHerramienta(err);
            }
            if (a.value("esInicial", false)) esc::escenas::marcarInicial(indice, nueva.id, err);

            const esc::RutasEscena rutasOrigen =
                esc::RutasEscena::desdePrefijo(dirMemoryDe(p), origen.prefijo);
            const esc::RutasEscena rutasDest =
                esc::RutasEscena::desdePrefijo(dirMemoryDe(p), nueva.prefijo);

            std::error_code ec;
            const fs::path dirDest = fs::u8path(rutasDest.directorioObjetos());
            fs::create_directories(dirDest.parent_path(), ec);
            fs::create_directories(dirDest, ec);
            if (ec) {
                throw ErrorHerramienta("No se pudo crear la carpeta de la escena duplicada: " +
                                       ec.message());
            }

            int copiados = 0;
            auto copiarSiExiste = [&](const fs::path& src, const fs::path& dst) {
                std::error_code ecLocal;
                if (!fs::is_regular_file(src, ecLocal) || ecLocal) return;
                fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ecLocal);
                if (ecLocal) {
                    throw ErrorHerramienta("No se pudo copiar " + rutas::aUtf8(src) + ": " +
                                           ecLocal.message());
                }
                ++copiados;
            };

            copiarSiExiste(fs::u8path(rutasOrigen.indice()), fs::u8path(rutasDest.indice()));
            copiarSiExiste(fs::u8path(rutasOrigen.manifiesto()), fs::u8path(rutasDest.manifiesto()));

            const fs::path dirOrigen = fs::u8path(rutasOrigen.directorioObjetos());
            if (fs::is_directory(dirOrigen, ec) && !ec) {
                for (const auto& entry : fs::recursive_directory_iterator(dirOrigen, ec)) {
                    if (ec) break;
                    const fs::path rel = fs::relative(entry.path(), dirOrigen, ec);
                    if (ec) break;
                    const fs::path dst = dirDest / rel;
                    if (entry.is_directory(ec)) {
                        fs::create_directories(dst, ec);
                    } else if (entry.is_regular_file(ec)) {
                        fs::create_directories(dst.parent_path(), ec);
                        fs::copy_file(entry.path(), dst, fs::copy_options::overwrite_existing, ec);
                        if (ec) {
                            throw ErrorHerramienta("No se pudo copiar " + rutas::aUtf8(entry.path()) +
                                                   ": " + ec.message());
                        }
                        ++copiados;
                    }
                }
            }

            guardarIndice(p, indice);

            if (!fs::is_regular_file(fs::u8path(rutasDest.indice()), ec) ||
                !fs::is_regular_file(fs::u8path(rutasDest.objeto(0)), ec)) {
                esc::Escena escena = esc::Escena::nueva({dirSrcDe(p)});
                const auto st = escena.guardar(rutasDest);
                if (!st) throw ErrorHerramienta("No se pudo inicializar la copia: " + st.error());
            }

            return ResultadoHerramienta{
                {{"proyecto", p.nombre},
                 {"duplicada", true},
                 {"origenId", origen.id},
                 {"origenNombre", origen.nombre},
                 {"archivosCopiados", copiados},
                 {"inicial", indice.inicial},
                 {"escena", entradaEscenaJson(p, nueva, indice.inicial)}},
                {}};
        },
    });

    cat.agregar({
        "scene_ui_audit",
        "Auditar layout visual de Canvas UI",
        "Resuelve los rectangulos de Canvas y RectTransformUI para multiples resoluciones "
        "(por defecto 1920x1080 y 1280x720) y reporta elementos fuera de pantalla (out_of_bounds), "
        "solapamientos entre BotonUI/TextoUI (overlap) y texturas faltantes en ImagenUI "
        "(missing_texture). No modifica nada.",
        esquemaObjeto(
            {{"proyecto", propiedadProyecto()},
             {"escena", propiedadEscenaOpcional()},
             {"resoluciones",
              {{"type", "array"},
               {"items", {{"type", "array"}, {"items", {{"type", "integer"}, {"minimum", 1}}}, {"minItems", 2}, {"maxItems", 2}}},
               {"description", "Lista de resoluciones [ancho, alto]. Por defecto [[1920,1080],[1280,720]]."}}},
             {"soloVisibles", {{"type", "boolean"}, {"description", "Evaluar solo Canvas y elementos activos (true por defecto)."}}}},
            {"proyecto"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"escenaId", {{"type", "string"}}},
                       {"valido", {{"type", "boolean"}}},
                       {"canvases", {{"type", "integer"}}},
                       {"errores", {{"type", "integer"}}},
                       {"avisos", {{"type", "integer"}}},
                       {"problemas", {{"type", "array"}, {"items", {{"type", "object"}}}}}},
                      {"proyecto", "escenaId", "valido", "canvases", "errores", "avisos",
                       "problemas"}),
        true, false, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            std::string idEsc, nomEsc;
            const auto rutas = rutasEscenaObjetivo(p, a.value("escena", std::string()), idEsc, nomEsc);
            auto res = esc::Escena::cargar(rutas, {dirSrcDe(p)});
            if (!res) throw ErrorHerramienta(res.error());
            const esc::Escena& escena = res.valor();

            std::vector<std::pair<int, int>> resoluciones;
            if (a.contains("resoluciones") && a["resoluciones"].is_array()) {
                for (const auto& r : a["resoluciones"]) {
                    if (r.is_array() && r.size() == 2 &&
                        r[0].is_number_integer() && r[1].is_number_integer()) {
                        const int rw = r[0].get<int>();
                        const int rh = r[1].get<int>();
                        if (rw > 0 && rh > 0) resoluciones.emplace_back(rw, rh);
                    }
                }
            }
            if (resoluciones.empty()) resoluciones = {{1920, 1080}, {1280, 720}};
            const bool soloVisibles = a.value("soloVisibles", true);

            std::vector<const esc::NodoEscena*> canvases;
            if (const auto* raiz = escena.raiz()) recolectarCanvasesRaiz(*raiz, false, canvases);

            json problemas = json::array();
            std::unordered_set<std::int32_t> texturasReportadas;
            int errores = 0;
            int avisos = 0;

            auto emitir = [&](json item) {
                if (item.value("severidad", std::string("warning")) == "error") ++errores;
                else ++avisos;
                problemas.push_back(std::move(item));
            };

            for (const auto& [rw, rh] : resoluciones) {
                const float fW = static_cast<float>(rw);
                const float fH = static_cast<float>(rh);
                const RectUiMcp rectPantalla{0.0f, 0.0f, fW, fH};

                struct ElemColision {
                    ElemAuditMcp base;
                    std::string tipo;
                };
                std::vector<ElemColision> interactivos;

                for (const esc::NodoEscena* cNodo : canvases) {
                    if (!cNodo || !cNodo->cargado()) continue;
                    if (soloVisibles && !cNodo->objeto.activo) continue;
                    const auto* cDatos = cNodo->objeto.datos<esc::Canvas>();
                    if (!cDatos) continue;
                    const float escala = factorEscalaCanvasMcp(*cDatos, fW, fH);
                    std::vector<ElemAuditMcp> elems;
                    std::vector<std::int32_t> ancestros{cNodo->objeto.id};
                    for (const auto& hijo : cNodo->hijos) {
                        recorrerCanvasAuditMcp(hijo, cNodo->objeto.id, cNodo->objeto.nombre(),
                                               rectPantalla, escala, soloVisibles, ancestros, elems);
                    }

                    for (const auto& el : elems) {
                        const esc::Objeto& obj = el.nodo->objeto;
                        const bool esBoton = obj.datos<esc::BotonUI>() != nullptr;
                        const bool esTexto = obj.datos<esc::TextoUI>() != nullptr;
                        const auto* img = obj.datos<esc::ImagenUI>();
                        const bool esImagen = img != nullptr;
                        const bool esPanel = obj.datos<esc::PanelUI>() != nullptr;
                        if (!esBoton && !esTexto && !esImagen && !esPanel) continue;

                        const RectUiMcp& r = el.rect;
                        if (r.x < -0.5f || r.y < -0.5f || r.x + r.ancho > fW + 0.5f ||
                            r.y + r.alto > fH + 0.5f) {
                            emitir({
                                {"tipo", "out_of_bounds"},
                                {"severidad", "warning"},
                                {"resolucion", {rw, rh}},
                                {"canvasId", el.canvasId},
                                {"objetoId", obj.id},
                                {"nombre", obj.nombre()},
                                {"rect", {r.x, r.y, r.ancho, r.alto}},
                            });
                        }

                        if (esImagen && !img->rutaTextura.empty() &&
                            texturasReportadas.count(obj.id) == 0) {
                            if (!existeAsset(p, img->rutaTextura)) {
                                texturasReportadas.insert(obj.id);
                                emitir({
                                    {"tipo", "missing_texture"},
                                    {"severidad", "error"},
                                    {"canvasId", el.canvasId},
                                    {"objetoId", obj.id},
                                    {"nombre", obj.nombre()},
                                    {"textura", img->rutaTextura},
                                });
                            }
                        }

                        if ((esBoton || esTexto) && r.ancho > 0.5f && r.alto > 0.5f) {
                            interactivos.push_back({el, esBoton ? "button" : "text"});
                        }
                    }
                }

                for (std::size_t i = 0; i < interactivos.size(); ++i) {
                    for (std::size_t j = i + 1; j < interactivos.size(); ++j) {
                        const auto& aEl = interactivos[i];
                        const auto& bEl = interactivos[j];
                        const std::int32_t idA = aEl.base.nodo->objeto.id;
                        const std::int32_t idB = bEl.base.nodo->objeto.id;
                        if (idA == idB) continue;
                        if (tieneAncestroMcp(aEl.base, idB) || tieneAncestroMcp(bEl.base, idA)) {
                            continue;
                        }
                        const RectUiMcp& ra = aEl.base.rect;
                        const RectUiMcp& rb = bEl.base.rect;
                        const float ox = (std::min)(ra.x + ra.ancho, rb.x + rb.ancho) -
                                         (std::max)(ra.x, rb.x);
                        const float oy = (std::min)(ra.y + ra.alto, rb.y + rb.alto) -
                                         (std::max)(ra.y, rb.y);
                        if (ox > 0.5f && oy > 0.5f) {
                            emitir({
                                {"tipo", "overlap"},
                                {"severidad", "warning"},
                                {"resolucion", {rw, rh}},
                                {"objetoIdA", idA},
                                {"nombreA", aEl.base.nodo->objeto.nombre()},
                                {"claseA", aEl.tipo},
                                {"objetoIdB", idB},
                                {"nombreB", bEl.base.nodo->objeto.nombre()},
                                {"claseB", bEl.tipo},
                                {"solapamientoAncho", ox},
                                {"solapamientoAlto", oy},
                            });
                        }
                    }
                }
            }

            return ResultadoHerramienta{
                {{"proyecto", p.nombre},
                 {"escenaId", idEsc},
                 {"valido", problemas.empty()},
                 {"canvases", canvases.size()},
                 {"errores", errores},
                 {"avisos", avisos},
                 {"problemas", std::move(problemas)}},
                {}};
        },
    });
}

}  // namespace funshi::mcp
