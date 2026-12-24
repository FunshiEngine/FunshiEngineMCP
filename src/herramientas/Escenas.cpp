// Herramientas de escenas: leen y editan la escena guardada de un proyecto
// (Memory/Binarios/Scene) con FunshiEngineSceneSerialization, la biblioteca
// que usa el motor para el mismo formato. No hace falta el motor ni OpenGL.
//
// Reglas de escritura:
//  - si el editor tiene la escena abierta con cambios sin guardar
//    (Memory/.editor_dirty con un proceso vivo), no se escribe nada;
//  - un mutex por proyecto evita que dos llamadas pisen la misma escena;
//  - cada llamada vuelve a leer la escena del disco;
//  - las rutas de assets se piden relativas a src<Nombre> y tienen que existir.
#include <algorithm>
#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <system_error>

#include "funshi/escena/BanderaEditor.h"
#include "funshi/escena/Escena.h"
#include "funshi/escena/Escenas.h"
#include "funshi/escena/Json.h"
#include "funshi/escena/Prefab.h"
#include "herramientas/Comun.h"
#include "util/Rutas.h"
#include "util/Texto.h"

namespace funshi::mcp {

using namespace comun;
namespace esc = funshi::escena;

namespace {

constexpr std::size_t kMaxObjetosPorLlamada = 200;
constexpr std::size_t kLargoMaximoNombre = esc::kLargoNombreMaximo - 1;

// --- Proyecto y escena -------------------------------------------------------

struct CtxEscena {
    Proyecto proyecto;
    esc::RutasEscena rutas;
    std::string raizAssets;  // src<Nombre>, como EditorConfig::raizAssets del editor
    fs::path src;
    fs::path memory;
    std::string escenaId;
    std::string escenaNombre;
};

json propiedadEscenaOpcional() {
    return {{"type", "string"},
            {"description",
             "Nombre o id de la escena dentro de Memory/Escenas.json. Vacio u omitido: escena principal."}};
}

CtxEscena contextoDe(const std::string& nombre, const std::string& escenaRef = "") {
    CtxEscena c{requerirProyecto(nombre), {}, {}, {}, {}, {}, {}};
    c.memory = carpetaMemory(c.proyecto);
    c.src = carpetaSrc(c.proyecto);
    c.raizAssets = ProjectPaths::directorioSrc(c.proyecto.nombre);
    const std::string dirMem = ProjectPaths::directorioMemory(c.proyecto.nombre);

    esc::escenas::Indice indice;
    std::string errIndice;
    if (!esc::escenas::leer(esc::escenas::rutaIndice(dirMem), indice, errIndice)) {
        if (!escenaRef.empty()) {
            throw ErrorHerramienta("No se pudo leer Memory/Escenas.json: " + errIndice);
        }
        indice = esc::escenas::porDefecto();
    }

    if (escenaRef.empty()) {
        if (const auto* principal = esc::escenas::buscarPorId(indice, esc::escenas::kIdPrincipal)) {
            c.rutas = esc::RutasEscena::desdePrefijo(dirMem, principal->prefijo);
            c.escenaId = principal->id;
            c.escenaNombre = principal->nombre;
        } else {
            c.rutas = esc::RutasEscena::desdeMemoria(dirMem);
            c.escenaId = esc::escenas::kIdPrincipal;
            c.escenaNombre = esc::escenas::kNombrePrincipal;
        }
        return c;
    }

    const esc::escenas::Entrada* entrada = esc::escenas::buscarPorId(indice, escenaRef);
    if (!entrada) entrada = esc::escenas::buscarPorNombre(indice, escenaRef);
    if (!entrada) {
        throw ErrorHerramienta("No existe la escena '" + escenaRef + "' en Memory/Escenas.json de '" +
                               c.proyecto.nombre + "'");
    }
    c.rutas = esc::RutasEscena::desdePrefijo(dirMem, entrada->prefijo);
    c.escenaId = entrada->id;
    c.escenaNombre = entrada->nombre;
    return c;
}

std::mutex& mutexDe(const std::string& proyecto) {
    static std::mutex guardia;
    static std::map<std::string, std::unique_ptr<std::mutex>> mutexes;
    std::lock_guard<std::mutex> l(guardia);
    auto& m = mutexes[proyecto];
    if (!m) m = std::make_unique<std::mutex>();
    return *m;
}

bool existeEscena(const CtxEscena& c) {
    std::error_code ec;
    return fs::exists(fs::u8path(c.rutas.indice()), ec);
}

esc::Escena cargar(const CtxEscena& c) {
    auto escena = esc::Escena::cargar(c.rutas, {c.raizAssets});
    if (!escena) throw ErrorHerramienta("No se pudo leer la escena de '" + c.proyecto.nombre + "': " + escena.error());
    return std::move(escena).valor();
}

// Escena para editar: tiene que existir.
esc::Escena cargarExistente(const CtxEscena& c) {
    if (!existeEscena(c)) {
        throw ErrorHerramienta("El proyecto '" + c.proyecto.nombre +
                               "' todavia no tiene escena guardada. Creala con scene_create.");
    }
    esc::Escena escena = cargar(c);
    if (escena.vacia()) throw ErrorHerramienta("La escena de '" + c.proyecto.nombre + "' no tiene objeto raiz");
    return escena;
}

void verificarEditor(const CtxEscena& c) {
    const auto estado = esc::estadoEditor(rutas::aUtf8(c.memory));
    if (estado.cambiosSinGuardar) {
        throw ErrorHerramienta("El editor tiene la escena de '" + c.proyecto.nombre +
                               "' abierta con cambios sin guardar. Guarda en el editor y volve a intentar.");
    }
}

void guardar(const CtxEscena& c, esc::Escena& escena) {
    const auto estado = escena.guardar(c.rutas);
    if (!estado) throw ErrorHerramienta("No se pudo guardar la escena: " + estado.error());
}

json avisos(const esc::Escena& escena) {
    json a = json::array();
    for (const auto& aviso : escena.avisos()) a.push_back(aviso);
    return a;
}

// --- Objetos ---------------------------------------------------------------

esc::NodoEscena& requerirNodo(esc::Escena& escena, std::int32_t id) {
    esc::NodoEscena* nodo = escena.buscar(id);
    if (nodo == nullptr) {
        throw ErrorHerramienta("No hay un objeto con id " + std::to_string(id) +
                               " en la escena (mira los ids con scene_read)");
    }
    return *nodo;
}

esc::NodoEscena& requerirEditable(esc::Escena& escena, std::int32_t id) {
    esc::NodoEscena& nodo = requerirNodo(escena, id);
    if (!nodo.cargado()) {
        throw ErrorHerramienta("El objeto " + std::to_string(id) + " no se pudo leer (" + nodo.errorCarga +
                               ") y no se puede editar");
    }
    return nodo;
}

std::int32_t idPadre(esc::Escena& escena, std::int32_t id) {
    const esc::NodoEscena* padre = escena.padreDe(id);
    return padre ? padre->objeto.id : -1;
}

// Objeto como JSON con las rutas de assets relativas a src<Nombre>.
json objetoJson(const CtxEscena& c, const esc::Objeto& objeto) {
    esc::Objeto copia = objeto;
    esc::relativizarRutasDeAssets(copia, c.raizAssets);
    return esc::objetoAJson(copia);
}

json transformJson(const esc::Objeto& objeto) {
    const auto* t = objeto.datos<esc::Transform>();
    if (t == nullptr) return nullptr;
    json j = esc::componenteAJson(esc::Componente{"Transform", *t});
    j.erase("type");
    return j;
}

// Fila de scene_read: lo necesario para ubicarse sin traer todos los campos.
json resumenNodo(const esc::NodoEscena& nodo, std::int32_t padre, int profundidad) {
    json fila = {{"id", nodo.objeto.id}, {"parentId", padre >= 0 ? json(padre) : json(nullptr)}, {"depth", profundidad}};
    json hijos = json::array();
    for (const auto& h : nodo.hijos) hijos.push_back(h.objeto.id);
    fila["children"] = std::move(hijos);
    if (!nodo.cargado()) {
        fila["loadError"] = nodo.errorCarga;
        return fila;
    }
    const esc::Objeto& o = nodo.objeto;
    fila["name"] = o.nombre();
    fila["tag"] = o.tag;
    fila["active"] = o.activo;
    fila["transform"] = transformJson(o);
    json tipos = json::array();
    for (const auto& comp : o.componentes) tipos.push_back(comp.tipo());
    fila["components"] = std::move(tipos);
    if (o.tieneOpacos()) {
        fila["unsupportedComponents"] = {{"count", o.cantidadOpacos}, {"firstType", o.primerTipoOpaco}};
    }
    return fila;
}

struct FiltroLectura {
    std::string nombre;  // contiene, sin distinguir mayusculas
    std::string tag;     // exacto
    int profundidad = -1;
    std::size_t limite = 500;
};

json leerEscena(const CtxEscena& c, const FiltroLectura& filtro) {
    json r = {{"proyecto", c.proyecto.nombre}};
    if (!existeEscena(c)) {
        r["existe"] = false;
        r["total"] = 0;
        r["objetos"] = json::array();
        r["truncado"] = false;
        r["avisos"] = json::array();
        return r;
    }
    esc::Escena escena = cargar(c);
    r["existe"] = true;
    json objetos = json::array();
    std::size_t total = 0;
    const std::string buscado = texto::minusculas(filtro.nombre);

    struct Pendiente {
        const esc::NodoEscena* nodo;
        std::int32_t padre;
        int profundidad;
    };
    std::vector<Pendiente> pila;
    if (const esc::NodoEscena* raiz = escena.raiz()) pila.push_back({raiz, -1, 0});
    while (!pila.empty()) {
        const Pendiente p = pila.back();
        pila.pop_back();
        bool coincide = true;
        if (!buscado.empty())
            coincide = p.nodo->cargado() &&
                       texto::minusculas(p.nodo->objeto.nombre()).find(buscado) != std::string::npos;
        if (coincide && !filtro.tag.empty()) coincide = p.nodo->cargado() && p.nodo->objeto.tag == filtro.tag;
        if (coincide) {
            ++total;
            if (objetos.size() < filtro.limite) objetos.push_back(resumenNodo(*p.nodo, p.padre, p.profundidad));
        }
        if (filtro.profundidad >= 0 && p.profundidad >= filtro.profundidad) continue;
        for (auto it = p.nodo->hijos.rbegin(); it != p.nodo->hijos.rend(); ++it)
            pila.push_back({&*it, p.nodo->objeto.id, p.profundidad + 1});
    }
    r["total"] = total;
    r["truncado"] = total > objetos.size();
    r["objetos"] = std::move(objetos);
    r["avisos"] = avisos(escena);
    return r;
}

std::string validarNombre(const std::string& nombre) {
    if (nombre.empty()) throw ErrorHerramienta("El nombre del objeto no puede estar vacio");
    if (nombre.size() > kLargoMaximoNombre) {
        throw ErrorHerramienta("El nombre '" + nombre + "' tiene " + std::to_string(nombre.size()) +
                               " bytes; el motor guarda hasta " + std::to_string(kLargoMaximoNombre));
    }
    if (nombre.find('\0') != std::string::npos) throw ErrorHerramienta("El nombre no puede tener el caracter NUL");
    return nombre;
}

std::string validarTag(const std::string& tag) { return tag.empty() ? std::string("Untagged") : tag; }

// --- Componentes y rutas de assets -----------------------------------------

std::vector<std::string*> rutasDe(esc::DatosComponente& datos) {
    std::vector<std::string*> r;
    if (auto* m = std::get_if<esc::Model>(&datos)) r = {&m->ruta};
    if (auto* m = std::get_if<esc::Material>(&datos))
        r = {&m->mapaDifuso, &m->mapaEspecular, &m->mapaNormal, &m->mapaEmision};
    if (auto* s = std::get_if<esc::SpriteRenderer>(&datos)) r = {&s->textura};
    if (auto* i = std::get_if<esc::ImagenUI>(&datos)) r = {&i->rutaTextura};
    if (auto* a = std::get_if<esc::AudioSource>(&datos)) r = {&a->clip};
    if (auto* s = std::get_if<esc::Script>(&datos)) r = {&s->ruta};
    return r;
}

json tiposSoportadosJson() {
    json t = json::array();
    for (const auto& tipo : esc::tiposSoportados()) t.push_back(tipo);
    return t;
}

std::string listaTipos() {
    std::string s;
    for (const auto& tipo : esc::tiposSoportados()) s += (s.empty() ? "" : ", ") + tipo;
    return s;
}

// Aplica `cambios` (campos del componente, rutas relativas a src) sobre
// `datos` (rutas absolutas, como las tiene la escena en memoria). Las rutas
// que cambian tienen que caer dentro de src<Nombre> y existir.
void aplicarCambios(const CtxEscena& c, const json& cambios, esc::DatosComponente& datos) {
    // Se trabaja sobre una copia con las rutas relativas, como las ve el modelo.
    esc::Objeto temporal;
    temporal.componentes.clear();
    temporal.agregar(datos);
    esc::relativizarRutasDeAssets(temporal, c.raizAssets);
    esc::DatosComponente& relativo = temporal.componentes.front().datos;
    std::vector<std::string> antes;
    for (auto* r : rutasDe(relativo)) antes.push_back(*r);

    const auto estado = esc::aplicarJson(cambios, relativo);
    if (!estado) {
        throw ErrorHerramienta(estado.error() + ". Campos de " + esc::nombreTipoDe(relativo) + ": " +
                               esc::esquemaComponente(esc::nombreTipoDe(relativo)).dump());
    }

    const auto despues = rutasDe(relativo);
    for (std::size_t i = 0; i < despues.size(); ++i) {
        std::string& ruta = *despues[i];
        if (ruta == antes[i] || ruta.empty()) continue;
        fs::path absoluta;
        std::string error;
        if (!rutas::resolverDentro(c.src, ruta, absoluta, error)) {
            throw ErrorHerramienta("La ruta '" + ruta + "' no sirve: " + error +
                                   ". Las rutas de assets son relativas a src" + c.proyecto.nombre + ".");
        }
        std::error_code ec;
        if (!fs::is_regular_file(absoluta, ec)) {
            throw ErrorHerramienta("No existe el archivo '" + ruta + "' en src" + c.proyecto.nombre +
                                   " (mira los archivos con file_list)");
        }
        ruta = c.raizAssets + "/" + rutas::relativa(c.src, absoluta);
    }
    // Las rutas que no cambiaron vuelven a su forma original.
    for (std::size_t i = 0; i < despues.size(); ++i) {
        if (*despues[i] == antes[i]) *despues[i] = *rutasDe(datos)[i];
    }
    datos = std::move(relativo);
}

// Agrega un componente nuevo o cambia el que ya tiene el objeto.
std::string ponerComponente(const CtxEscena& c, esc::Objeto& objeto, const json& componente) {
    if (!componente.is_object() || !componente.contains("type") || !componente["type"].is_string()) {
        throw ErrorHerramienta("Cada componente es un objeto con 'type' (" + listaTipos() + ") y sus campos");
    }
    const std::string tipo = componente["type"].get<std::string>();
    esc::DatosComponente vacio;
    if (!esc::componentePorDefecto(tipo, vacio)) {
        throw ErrorHerramienta("El tipo de componente '" + tipo + "' no se puede editar desde aca. Tipos: " +
                               listaTipos());
    }
    json campos = componente;
    campos.erase("type");
    if (esc::Componente* existente = objeto.buscar(tipo)) {
        aplicarCambios(c, campos, existente->datos);
        return "cambiado";
    }
    aplicarCambios(c, campos, vacio);
    objeto.agregar(std::move(vacio));
    return "agregado";
}

void ponerTransform(esc::Objeto& objeto, const json& transform) {
    esc::Transform* t = objeto.datos<esc::Transform>();
    if (t == nullptr) {
        objeto.agregar(esc::Transform{});
        t = objeto.datos<esc::Transform>();
    }
    esc::DatosComponente datos = *t;
    const auto estado = esc::aplicarJson(transform, datos);
    if (!estado) {
        throw ErrorHerramienta(estado.error() + ". Campos del transform: " + esc::esquemaComponente("Transform").dump());
    }
    *t = std::get<esc::Transform>(datos);
}

// --- Esquemas ----------------------------------------------------------------

json propiedadId(const std::string& descripcion) {
    return {{"type", "integer"}, {"minimum", 0}, {"description", descripcion}};
}

json esquemaTransform() {
    return {{"type", "object"},
            {"description",
             "Transform local (relativo al padre). Solo cambian las claves que se pasen: position [x, y, z], "
             "rotation [angulo en grados, ejeX, ejeY, ejeZ], scale [x, y, z], freezeChildren (bool)."}};
}

json esquemaComponenteEntrada() {
    return {{"type", "object"},
            {"properties", {{"type", {{"type", "string"}, {"enum", tiposSoportadosJson()}}}}},
            {"required", {"type"}},
            {"description",
             "Componente con 'type' y los campos a fijar (los que falten quedan como los deja el editor). Las "
             "rutas (modelPath, scriptPath, texture, clip, diffuseMap...) son relativas a src<Nombre> y el "
             "archivo tiene que existir. scene_object_get muestra los campos de cada tipo."}};
}

json salidaEscena() {
    return esquemaSalida({{"proyecto", {{"type", "string"}}},
                          {"existe", {{"type", "boolean"}}},
                          {"total", {{"type", "integer"}}},
                          {"truncado", {{"type", "boolean"}}},
                          {"objetos", {{"type", "array"}, {"items", {{"type", "object"}}}}},
                          {"avisos", {{"type", "array"}, {"items", {{"type", "string"}}}}}},
                         {"proyecto", "existe", "total", "truncado", "objetos", "avisos"});
}

json salidaIds() {
    return esquemaSalida({{"ids", {{"type", "array"}, {"items", {{"type", "integer"}}}}},
                          {"objetos", {{"type", "array"}, {"items", {{"type", "object"}}}}}},
                         {"ids", "objetos"});
}

FiltroLectura filtroDe(const json& a) {
    FiltroLectura f;
    f.nombre = a.value("nombre", std::string());
    f.tag = a.value("tag", std::string());
    f.profundidad = a.value("profundidad", -1);
    f.limite = a.value("limite", static_cast<std::size_t>(500));
    return f;
}

}  // namespace

json leerEscenaCompleta(const std::string& proyecto) { return leerEscena(contextoDe(proyecto), FiltroLectura{}); }

void registrarEscenasGestionYCanvas(Catalogo& cat);

void registrarEscenas(Catalogo& cat) {
    cat.agregar({
        "scene_read",
        "Leer la escena",
        "Lista los objetos de la escena guardada de un proyecto en preorden (el mismo orden que la "
        "jerarquia del editor): id, nombre, tag, si esta activo, padre, hijos, transform local y tipos de "
        "componentes. Con 'nombre' (contiene, sin distinguir mayusculas) o 'tag' (exacto) filtra; con "
        "'profundidad' corta el arbol (0 = solo la raiz). Si el proyecto no tiene escena devuelve "
        "existe: false. Para ver los campos de un objeto usa scene_object_get. No modifica nada.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"escena", propiedadEscenaOpcional()},
                       {"nombre", {{"type", "string"}, {"description", "Solo objetos cuyo nombre contiene este texto."}}},
                       {"tag", {{"type", "string"}, {"description", "Solo objetos con este tag."}}},
                       {"profundidad", {{"type", "integer"}, {"minimum", 0}, {"description", "Profundidad maxima."}}},
                       {"limite",
                        {{"type", "integer"}, {"minimum", 1}, {"maximum", 5000}, {"description", "Maximo de objetos (500 por defecto)."}}}},
                      {"proyecto"}),
        salidaEscena(),
        true, false, true,
        [](const json& a) {
            const CtxEscena c = contextoDe(a["proyecto"].get<std::string>(), a.value("escena", std::string()));
            std::lock_guard<std::mutex> l(mutexDe(c.proyecto.nombre));
            return ResultadoHerramienta{leerEscena(c, filtroDe(a)), {}};
        },
    });

    cat.agregar({
        "scene_object_get",
        "Detalle de un objeto de la escena",
        "Devuelve un objeto de la escena con todos sus componentes y campos (las rutas de assets, relativas "
        "a src<Nombre>), su padre y sus hijos. Los componentes que este servidor todavia no sabe leer se "
        "conservan y salen en unsupportedComponents. 'esquemas' trae los campos que acepta "
        "scene_component_set para cada tipo. No modifica nada.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"escena", propiedadEscenaOpcional()},
                       {"id", propiedadId("Id del objeto (0 es la raiz).")}},
                      {"proyecto", "id"}),
        esquemaSalida({{"objeto", {{"type", "object"}}},
                       {"parentId", {{"type", {"integer", "null"}}}},
                       {"children", {{"type", "array"}, {"items", {{"type", "object"}}}}},
                       {"esquemas", {{"type", "object"}}}},
                      {"objeto", "parentId", "children", "esquemas"}),
        true, false, true,
        [](const json& a) {
            const CtxEscena c = contextoDe(a["proyecto"].get<std::string>(), a.value("escena", std::string()));
            std::lock_guard<std::mutex> l(mutexDe(c.proyecto.nombre));
            esc::Escena escena = cargarExistente(c);
            const auto id = a["id"].get<std::int32_t>();
            esc::NodoEscena& nodo = requerirNodo(escena, id);
            json r;
            r["objeto"] = nodo.cargado() ? objetoJson(c, nodo.objeto) : esc::nodoAJson(nodo, false);
            const std::int32_t padre = idPadre(escena, id);
            r["parentId"] = padre >= 0 ? json(padre) : json(nullptr);
            json hijos = json::array();
            for (const auto& h : nodo.hijos) {
                hijos.push_back({{"id", h.objeto.id}, {"name", h.cargado() ? h.objeto.nombre() : std::string()}});
            }
            r["children"] = std::move(hijos);
            json esquemas = json::object();
            for (const auto& tipo : esc::tiposSoportados()) esquemas[tipo] = esc::esquemaComponente(tipo);
            r["esquemas"] = std::move(esquemas);
            return ResultadoHerramienta{r, {}};
        },
    });

    cat.agregar({
        "scene_create",
        "Crear la escena",
        "Crea la escena de un proyecto que todavia no tiene: solo el objeto raiz 'Scene' (id 0), igual que "
        "un proyecto nuevo en el editor. Si ya hay escena falla, salvo reemplazar: true, que manda la "
        "escena anterior a la papelera (carpeta Memory/papelera) y empieza de cero.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"escena", propiedadEscenaOpcional()},
                       {"reemplazar",
                        {{"type", "boolean"}, {"description", "Reemplazar una escena existente. Por defecto false."}}}},
                      {"proyecto"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"reemplazada", {{"type", "boolean"}}},
                       {"papeleraId", {{"type", {"integer", "null"}}}}},
                      {"proyecto", "reemplazada"}),
        false, true, false,
        [](const json& a) {
            const CtxEscena c = contextoDe(a["proyecto"].get<std::string>(), a.value("escena", std::string()));
            std::lock_guard<std::mutex> l(mutexDe(c.proyecto.nombre));
            verificarEditor(c);
            json r = {{"proyecto", c.proyecto.nombre}, {"reemplazada", false}, {"papeleraId", nullptr}};
            if (existeEscena(c)) {
                if (!a.value("reemplazar", false)) {
                    throw ErrorHerramienta("El proyecto '" + c.proyecto.nombre +
                                           "' ya tiene escena. Usa reemplazar: true para empezar de cero.");
                }
                // La escena vieja entera (indice, .db y manifiesto) va a la
                // papelera como una carpeta, para poder recuperarla a mano.
                const fs::path temporal = c.memory / ("escena-reemplazada-" +
                    std::to_string(std::chrono::system_clock::now().time_since_epoch().count()));
                std::error_code ec;
                fs::create_directories(temporal, ec);
                for (const std::string& archivo : {c.rutas.indice(), c.rutas.manifiesto()}) {
                    const fs::path p = fs::u8path(archivo);
                    if (fs::exists(p, ec)) fs::rename(p, temporal / p.filename(), ec);
                    if (ec) throw ErrorHerramienta("No se pudo mover " + rutas::aUtf8(p) + ": " + ec.message());
                }
                const fs::path dirObjetos = fs::u8path(c.rutas.directorioObjetos());
                if (fs::is_directory(dirObjetos, ec)) {
                    fs::rename(dirObjetos, temporal / "Scene", ec);
                    if (ec) throw ErrorHerramienta("No se pudo mover la carpeta de la escena: " + ec.message());
                }
                std::string error;
                const int id = moverAPapelera(c.proyecto, "escena-reemplazada", temporal, error);
                if (id < 0) throw ErrorHerramienta(error);
                r["reemplazada"] = true;
                r["papeleraId"] = id;
            }
            esc::Escena escena = esc::Escena::nueva({c.raizAssets});
            guardar(c, escena);
            return ResultadoHerramienta{r, {}};
        },
    });

    cat.agregar({
        "scene_object_create",
        "Crear objetos en la escena",
        "Crea uno o varios objetos (hasta 200 por llamada) en la escena guardada. Cada uno lleva nombre "
        "(1 a 255 bytes), y opcionalmente padreId (un objeto que ya existe; por defecto la raiz) o "
        "padreIndice (la posicion de otro objeto de esta misma lista, que tiene que venir antes), tag, "
        "activo, transform y componentes. Devuelve los ids nuevos en el mismo orden. Si algo falla no se "
        "guarda nada.",
        esquemaObjeto(
            {{"proyecto", propiedadProyecto()},
             {"escena", propiedadEscenaOpcional()},
             {"objetos",
              {{"type", "array"},
               {"minItems", 1},
               {"maxItems", kMaxObjetosPorLlamada},
               {"items",
                esquemaObjeto({{"nombre", {{"type", "string"}, {"minLength", 1}, {"maxLength", kLargoMaximoNombre}}},
                               {"padreId", propiedadId("Padre que ya existe en la escena (0 = raiz).")},
                               {"padreIndice", {{"type", "integer"}, {"minimum", 0}, {"description", "Padre creado antes en esta misma llamada."}}},
                               {"tag", {{"type", "string"}, {"description", "Tag; vacio o ausente = Untagged."}}},
                               {"activo", {{"type", "boolean"}}},
                               {"transform", esquemaTransform()},
                               {"componentes", {{"type", "array"}, {"items", esquemaComponenteEntrada()}}}},
                              {"nombre"})}}}},
            {"proyecto", "objetos"}),
        salidaIds(),
        false, false, false,
        [](const json& a) {
            const CtxEscena c = contextoDe(a["proyecto"].get<std::string>(), a.value("escena", std::string()));
            std::lock_guard<std::mutex> l(mutexDe(c.proyecto.nombre));
            verificarEditor(c);
            esc::Escena escena = cargarExistente(c);
            json ids = json::array();
            json objetos = json::array();
            std::vector<std::int32_t> creados;
            const json& lista = a["objetos"];
            for (std::size_t i = 0; i < lista.size(); ++i) {
                const json& o = lista[i];
                const std::string prefijo = "objetos[" + std::to_string(i) + "]: ";
                try {
                    std::optional<std::int32_t> padre;
                    if (o.contains("padreId") && o.contains("padreIndice"))
                        throw ErrorHerramienta("usa padreId o padreIndice, no los dos");
                    if (o.contains("padreId")) {
                        padre = o["padreId"].get<std::int32_t>();
                        requerirEditable(escena, *padre);
                    } else if (o.contains("padreIndice")) {
                        const auto k = o["padreIndice"].get<std::size_t>();
                        if (k >= creados.size())
                            throw ErrorHerramienta("padreIndice " + std::to_string(k) + " no es un objeto anterior de la lista");
                        padre = creados[k];
                    }
                    auto nodo = escena.crear(validarNombre(o["nombre"].get<std::string>()), padre);
                    if (!nodo) throw ErrorHerramienta(nodo.error());
                    esc::Objeto& objeto = nodo.valor()->objeto;
                    objeto.tag = validarTag(o.value("tag", std::string()));
                    objeto.activo = o.value("activo", true);
                    if (o.contains("transform")) ponerTransform(objeto, o["transform"]);
                    if (o.contains("componentes")) {
                        for (const auto& comp : o["componentes"]) ponerComponente(c, objeto, comp);
                    }
                    creados.push_back(objeto.id);
                    ids.push_back(objeto.id);
                    objetos.push_back({{"id", objeto.id}, {"name", objeto.nombre()}});
                } catch (const ErrorHerramienta& e) {
                    throw ErrorHerramienta(prefijo + e.what() + ". No se guardo nada.");
                }
            }
            guardar(c, escena);
            return ResultadoHerramienta{{{"ids", ids}, {"objetos", objetos}}, {}};
        },
    });

    cat.agregar({
        "scene_object_update",
        "Editar objetos de la escena",
        "Cambia nombre, tag, activo, transform (solo las claves que se pasen) o padre de uno o varios "
        "objetos. padreId mueve el objeto con sus hijos (0 = raiz); no se puede mover un objeto dentro de "
        "si mismo o de un hijo suyo. Si algo falla no se guarda nada.",
        esquemaObjeto(
            {{"proyecto", propiedadProyecto()},
             {"escena", propiedadEscenaOpcional()},
             {"objetos",
              {{"type", "array"},
               {"minItems", 1},
               {"maxItems", kMaxObjetosPorLlamada},
               {"items",
                esquemaObjeto({{"id", propiedadId("Objeto a editar.")},
                               {"nombre", {{"type", "string"}, {"minLength", 1}, {"maxLength", kLargoMaximoNombre}}},
                               {"tag", {{"type", "string"}}},
                               {"activo", {{"type", "boolean"}}},
                               {"transform", esquemaTransform()},
                               {"padreId", propiedadId("Nuevo padre (0 = raiz).")}},
                              {"id"})}}}},
            {"proyecto", "objetos"}),
        salidaIds(),
        false, false, true,
        [](const json& a) {
            const CtxEscena c = contextoDe(a["proyecto"].get<std::string>(), a.value("escena", std::string()));
            std::lock_guard<std::mutex> l(mutexDe(c.proyecto.nombre));
            verificarEditor(c);
            esc::Escena escena = cargarExistente(c);
            json ids = json::array();
            json objetos = json::array();
            const json& lista = a["objetos"];
            for (std::size_t i = 0; i < lista.size(); ++i) {
                const json& o = lista[i];
                try {
                    const auto id = o["id"].get<std::int32_t>();
                    esc::Objeto& objeto = requerirEditable(escena, id).objeto;
                    if (o.contains("nombre")) objeto.ponerNombre(validarNombre(o["nombre"].get<std::string>()));
                    if (o.contains("tag")) objeto.tag = validarTag(o["tag"].get<std::string>());
                    if (o.contains("activo")) objeto.activo = o["activo"].get<bool>();
                    if (o.contains("transform")) ponerTransform(objeto, o["transform"]);
                    const std::string nombre = objeto.nombre();
                    if (o.contains("padreId")) {
                        const auto padre = o["padreId"].get<std::int32_t>();
                        requerirEditable(escena, padre);
                        if (idPadre(escena, id) != padre) {
                            const auto estado = escena.mover(id, padre);
                            if (!estado) throw ErrorHerramienta(estado.error());
                        }
                    }
                    ids.push_back(id);
                    objetos.push_back({{"id", id}, {"name", nombre}, {"parentId", idPadre(escena, id)}});
                } catch (const ErrorHerramienta& e) {
                    throw ErrorHerramienta("objetos[" + std::to_string(i) + "]: " + e.what() + ". No se guardo nada.");
                }
            }
            guardar(c, escena);
            return ResultadoHerramienta{{{"ids", ids}, {"objetos", objetos}}, {}};
        },
    });

    cat.agregar({
        "scene_object_delete",
        "Borrar objetos de la escena",
        "Borra objetos de la escena con todos sus hijos. Cada uno va a la papelera del proyecto como "
        ".prefab, con la misma entrada que usa FunshiCLI, asi 'FunshiCLI trash.restore' lo devuelve. Un "
        "objeto con componentes que este servidor no sabe leer no se puede pasar a .prefab: para borrarlo "
        "igual hace falta sinPapelera: true. La raiz (id 0) no se borra.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"escena", propiedadEscenaOpcional()},
                       {"ids",
                        {{"type", "array"},
                         {"minItems", 1},
                         {"maxItems", kMaxObjetosPorLlamada},
                         {"items", propiedadId("Objeto a borrar.")}}},
                       {"sinPapelera",
                        {{"type", "boolean"},
                         {"description", "Borrar sin copia en la papelera los objetos que no se pueden pasar a .prefab."}}}},
                      {"proyecto", "ids"}),
        esquemaSalida({{"borrados",
                        {{"type", "array"},
                         {"items", esquemaSalida({{"id", {{"type", "integer"}}},
                                                  {"name", {{"type", "string"}}},
                                                  {"objetosBorrados", {{"type", "integer"}}},
                                                  {"papeleraId", {{"type", {"integer", "null"}}}}})}}}},
                      {"borrados"}),
        false, true, false,
        [](const json& a) {
            const CtxEscena c = contextoDe(a["proyecto"].get<std::string>(), a.value("escena", std::string()));
            std::lock_guard<std::mutex> l(mutexDe(c.proyecto.nombre));
            verificarEditor(c);
            esc::Escena escena = cargarExistente(c);
            const bool sinPapelera = a.value("sinPapelera", false);

            struct Borrado {
                std::int32_t id;
                std::int32_t padre;
                std::string nombre;
                std::size_t objetos;
                std::optional<esc::Bytes> prefab;
            };
            std::vector<Borrado> borrados;
            std::set<std::int32_t> vistos;
            for (const auto& valor : a["ids"]) {
                const auto id = valor.get<std::int32_t>();
                if (id == 0) throw ErrorHerramienta("La raiz de la escena (id 0) no se puede borrar");
                if (vistos.count(id)) continue;  // repetido, o hijo de uno ya borrado
                requerirNodo(escena, id);
                const std::int32_t padre = idPadre(escena, id);
                auto quitado = escena.quitar(id);
                if (!quitado) throw ErrorHerramienta(quitado.error());
                Borrado b{id, padre, quitado->cargado() ? quitado->objeto.nombre() : std::string(), 0, std::nullopt};
                std::vector<const esc::NodoEscena*> pila{&quitado.valor()};
                while (!pila.empty()) {
                    const esc::NodoEscena* n = pila.back();
                    pila.pop_back();
                    vistos.insert(n->objeto.id);
                    ++b.objetos;
                    for (const auto& h : n->hijos) pila.push_back(&h);
                }
                // Como FunshiCLI: rutas absolutas en el .prefab de la papelera.
                auto prefab = esc::escribirPrefab(quitado.valor());
                if (prefab) {
                    b.prefab = std::move(prefab).valor();
                } else if (!sinPapelera) {
                    throw ErrorHerramienta("El objeto " + std::to_string(id) + " no se puede guardar en la papelera (" +
                                           prefab.error() +
                                           "). Para borrarlo sin copia usa sinPapelera: true. No se borro nada.");
                }
                borrados.push_back(std::move(b));
            }
            // Los ids que estaban debajo de otro borrado de la misma lista ya se fueron con el.
            const fs::path papelera = carpetaPapelera(c.proyecto);
            const auto marca = std::chrono::system_clock::now().time_since_epoch().count();
            std::vector<fs::path> escritos;
            for (const auto& b : borrados) {
                if (!b.prefab) {
                    escritos.emplace_back();
                    continue;
                }
                const fs::path copia =
                    papelera / ("objeto-" + std::to_string(b.id) + "-" + std::to_string(marca) + ".prefab");
                std::string error;
                if (!rutas::escribirAtomico(copia, std::string(b.prefab->begin(), b.prefab->end()), error)) {
                    std::error_code ec;
                    for (const auto& e : escritos)
                        if (!e.empty()) fs::remove(e, ec);
                    throw ErrorHerramienta("No se pudo escribir la copia en la papelera: " + error + ". No se borro nada.");
                }
                escritos.push_back(copia);
            }
            try {
                guardar(c, escena);
            } catch (...) {
                std::error_code ec;
                for (const auto& e : escritos)
                    if (!e.empty()) fs::remove(e, ec);
                throw;
            }
            json salida = json::array();
            for (std::size_t i = 0; i < borrados.size(); ++i) {
                const auto& b = borrados[i];
                json fila = {{"id", b.id}, {"name", b.nombre}, {"objetosBorrados", b.objetos}, {"papeleraId", nullptr}};
                if (!escritos[i].empty()) {
                    std::string error;
                    const int id = anotarObjetoEnPapelera(c.proyecto, b.nombre, b.id, b.padre > 0 ? b.padre : 0, escritos[i], error);
                    if (id >= 0) fila["papeleraId"] = id;
                }
                salida.push_back(std::move(fila));
            }
            return ResultadoHerramienta{{{"borrados", salida}}, {}};
        },
    });

    cat.agregar({
        "scene_component_set",
        "Agregar o editar componentes",
        "Agrega un componente a un objeto o, si ya lo tiene, cambia solo los campos que se pasen. Tipos: " +
            listaTipos() +
            ". Las rutas de assets son relativas a src<Nombre> y el archivo tiene que existir. "
            "scene_object_get devuelve los campos de cada tipo en 'esquemas'. Si algo falla no se guarda nada.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"escena", propiedadEscenaOpcional()},
                       {"cambios",
                        {{"type", "array"},
                         {"minItems", 1},
                         {"maxItems", kMaxObjetosPorLlamada},
                         {"items", esquemaObjeto({{"id", propiedadId("Objeto.")},
                                                  {"componente", esquemaComponenteEntrada()}},
                                                 {"id", "componente"})}}}},
                      {"proyecto", "cambios"}),
        esquemaSalida({{"resultados", {{"type", "array"}, {"items", {{"type", "object"}}}}}}, {"resultados"}),
        false, false, true,
        [](const json& a) {
            const CtxEscena c = contextoDe(a["proyecto"].get<std::string>(), a.value("escena", std::string()));
            std::lock_guard<std::mutex> l(mutexDe(c.proyecto.nombre));
            verificarEditor(c);
            esc::Escena escena = cargarExistente(c);
            json resultados = json::array();
            const json& cambios = a["cambios"];
            for (std::size_t i = 0; i < cambios.size(); ++i) {
                try {
                    const auto id = cambios[i]["id"].get<std::int32_t>();
                    esc::Objeto& objeto = requerirEditable(escena, id).objeto;
                    const std::string accion = ponerComponente(c, objeto, cambios[i]["componente"]);
                    const std::string tipo = cambios[i]["componente"]["type"].get<std::string>();
                    esc::Objeto temporal;
                    temporal.componentes.clear();
                    temporal.agregar(objeto.buscar(tipo)->datos);
                    esc::relativizarRutasDeAssets(temporal, c.raizAssets);
                    resultados.push_back({{"id", id}, {"accion", accion},
                                          {"componente", esc::componenteAJson(temporal.componentes.front())}});
                } catch (const ErrorHerramienta& e) {
                    throw ErrorHerramienta("cambios[" + std::to_string(i) + "]: " + e.what() + ". No se guardo nada.");
                }
            }
            guardar(c, escena);
            return ResultadoHerramienta{{{"resultados", resultados}}, {}};
        },
    });

    cat.agregar({
        "scene_component_remove",
        "Quitar componentes",
        "Quita componentes de uno o varios objetos, por tipo. El Transform no se quita (todo objeto tiene "
        "uno). Si un objeto no tiene un tipo pedido, falla y no se guarda nada.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"escena", propiedadEscenaOpcional()},
                       {"cambios",
                        {{"type", "array"},
                         {"minItems", 1},
                         {"maxItems", kMaxObjetosPorLlamada},
                         {"items", esquemaObjeto({{"id", propiedadId("Objeto.")},
                                                  {"tipos",
                                                   {{"type", "array"},
                                                    {"minItems", 1},
                                                    {"items", {{"type", "string"}, {"minLength", 1}}}}}},
                                                 {"id", "tipos"})}}}},
                      {"proyecto", "cambios"}),
        esquemaSalida({{"resultados", {{"type", "array"}, {"items", {{"type", "object"}}}}}}, {"resultados"}),
        false, true, false,
        [](const json& a) {
            const CtxEscena c = contextoDe(a["proyecto"].get<std::string>(), a.value("escena", std::string()));
            std::lock_guard<std::mutex> l(mutexDe(c.proyecto.nombre));
            verificarEditor(c);
            esc::Escena escena = cargarExistente(c);
            json resultados = json::array();
            const json& cambios = a["cambios"];
            for (std::size_t i = 0; i < cambios.size(); ++i) {
                try {
                    const auto id = cambios[i]["id"].get<std::int32_t>();
                    esc::Objeto& objeto = requerirEditable(escena, id).objeto;
                    json quitados = json::array();
                    for (const auto& t : cambios[i]["tipos"]) {
                        const std::string tipo = t.get<std::string>();
                        if (esc::nombreSimpleTipo(tipo) == "Transform")
                            throw ErrorHerramienta("el Transform no se puede quitar");
                        if (!objeto.quitar(tipo)) {
                            const bool opaco = objeto.tieneOpacos() && objeto.primerTipoOpaco == tipo;
                            throw ErrorHerramienta("el objeto " + std::to_string(id) + " no tiene un componente '" + tipo + "'" +
                                                   (opaco ? " que este servidor sepa quitar" : ""));
                        }
                        quitados.push_back(tipo);
                    }
                    resultados.push_back({{"id", id}, {"quitados", quitados}});
                } catch (const ErrorHerramienta& e) {
                    throw ErrorHerramienta("cambios[" + std::to_string(i) + "]: " + e.what() + ". No se guardo nada.");
                }
            }
            guardar(c, escena);
            return ResultadoHerramienta{{{"resultados", resultados}}, {}};
        },
    });

    cat.agregar({
        "scene_object_copy_to_scene",
        "Copiar objeto entre escenas",
        "Copia un objeto (y opcionalmente todo su subarbol de hijos y componentes) desde una escena a "
        "otra escena del proyecto (o dentro de la misma escena). Permite renombrar la raiz copiada y "
        "reemplazar en destino objetos existentes con el mismo nombre. Devuelve el mapa de ids.",
        esquemaObjeto(
            {{"proyecto", propiedadProyecto()},
             {"escenaOrigen", propiedadEscenaOpcional()},
             {"escenaDestino",
              {{"type", "string"},
               {"minLength", 1},
               {"description", "Nombre o id de la escena destino en Memory/Escenas.json."}}},
             {"id", propiedadId("ID del objeto origen (alternativo a 'nombre').")},
             {"nombre",
              {{"type", "string"},
               {"minLength", 1},
               {"description", "Nombre del objeto origen (alternativo a 'id')."}}},
             {"incluirHijos",
              {{"type", "boolean"},
               {"description", "Copiar recursivamente todos los hijos del objeto (default true)."}}},
             {"reemplazarPorNombre",
              {{"type", "boolean"},
               {"description", "Eliminar en destino los objetos no raiz con el mismo nombre antes de insertar (default false)."}}},
             {"padreId", propiedadId("ID del objeto padre en la escena destino (default 0 = raiz).")},
             {"nuevoNombre",
              {{"type", "string"},
               {"minLength", 1},
               {"maxLength", kLargoMaximoNombre},
               {"description", "Nombre opcional para la raiz copiada (1 a 255 bytes)."}}}},
            {"proyecto", "escenaDestino"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"escenaOrigen", {{"type", "string"}}},
                       {"escenaDestino", {{"type", "string"}}},
                       {"copiados", {{"type", "integer"}}},
                       {"idRaizNueva", {{"type", "integer"}}},
                       {"reemplazados", {{"type", "integer"}}},
                       {"mapaIds", {{"type", "object"}}}},
                      {"proyecto", "escenaOrigen", "escenaDestino", "copiados", "idRaizNueva", "reemplazados", "mapaIds"}),
        false, false, false,
        [](const json& a) {
            if (!a.contains("id") && !a.contains("nombre")) {
                throw ErrorHerramienta("Indica 'id' o 'nombre' del objeto origen a copiar");
            }
            const std::string proyecto = a["proyecto"].get<std::string>();
            const CtxEscena cOrigen = contextoDe(proyecto, a.value("escenaOrigen", std::string()));
            const CtxEscena cDestino = contextoDe(proyecto, a["escenaDestino"].get<std::string>());
            std::lock_guard<std::mutex> l(mutexDe(cOrigen.proyecto.nombre));
            verificarEditor(cDestino);

            const bool mismaEscena = (cOrigen.escenaId == cDestino.escenaId);
            esc::Escena escOrigen = cargarExistente(cOrigen);
            std::optional<esc::Escena> escDestinoPropia;
            if (!mismaEscena) {
                escDestinoPropia = cargarExistente(cDestino);
            }
            esc::Escena& escDestino = mismaEscena ? escOrigen : *escDestinoPropia;

            const esc::NodoEscena* origen = nullptr;
            if (a.contains("id")) {
                origen = escOrigen.buscar(a["id"].get<std::int32_t>());
                if (!origen) {
                    throw ErrorHerramienta("No existe un objeto con id " +
                                           std::to_string(a["id"].get<std::int32_t>()) + " en la escena origen");
                }
            } else {
                const std::string buscado = a["nombre"].get<std::string>();
                std::function<const esc::NodoEscena*(const esc::NodoEscena&)> buscarNombre =
                    [&](const esc::NodoEscena& n) -> const esc::NodoEscena* {
                    if (n.objeto.id != 0 && n.cargado() && n.objeto.nombre() == buscado) return &n;
                    for (const auto& h : n.hijos) {
                        if (const auto* r = buscarNombre(h)) return r;
                    }
                    return nullptr;
                };
                if (const auto* r = escOrigen.raiz()) origen = buscarNombre(*r);
                if (!origen) {
                    throw ErrorHerramienta("No existe un objeto llamado '" + buscado + "' en la escena origen");
                }
            }

            if (origen->objeto.id == 0) {
                throw ErrorHerramienta("No se puede copiar el objeto raiz (id 0)");
            }

            const bool incluirHijos = a.value("incluirHijos", true);
            std::function<void(const esc::NodoEscena&, bool)> verificarCargado =
                [&](const esc::NodoEscena& n, bool recursivo) {
                    if (!n.cargado()) {
                        throw ErrorHerramienta("El objeto " + std::to_string(n.objeto.id) +
                                               " del subarbol no se pudo cargar (" + n.errorCarga +
                                               ") y no se puede copiar");
                    }
                    if (!recursivo) return;
                    for (const auto& h : n.hijos) verificarCargado(h, true);
                };
            verificarCargado(*origen, incluirHijos);

            esc::NodoEscena clon = *origen;
            if (!incluirHijos) clon.hijos.clear();
            if (a.contains("nuevoNombre")) {
                clon.objeto.ponerNombre(validarNombre(a["nuevoNombre"].get<std::string>()));
            }

            std::vector<std::int32_t> idsViejos;
            std::function<void(esc::NodoEscena&)> prepararIds = [&](esc::NodoEscena& n) {
                idsViejos.push_back(n.objeto.id);
                n.objeto.id = 0;
                for (auto& h : n.hijos) prepararIds(h);
            };
            prepararIds(clon);

            const std::int32_t padreId = a.value("padreId", std::int32_t{0});
            requerirEditable(escDestino, padreId);

            int reemplazados = 0;
            if (a.value("reemplazarPorNombre", false)) {
                const std::string nombreObjetivo = clon.objeto.nombre();
                std::set<std::int32_t> protegidos;
                for (std::int32_t cur = padreId; cur >= 0;) {
                    protegidos.insert(cur);
                    const esc::NodoEscena* p = escDestino.padreDe(cur);
                    cur = p ? p->objeto.id : -1;
                }
                std::vector<std::int32_t> aQuitar;
                std::function<void(const esc::NodoEscena&)> recolectar = [&](const esc::NodoEscena& n) {
                    if (n.objeto.id != 0 && n.cargado() && n.objeto.nombre() == nombreObjetivo &&
                        !protegidos.count(n.objeto.id)) {
                        aQuitar.push_back(n.objeto.id);
                        return;
                    }
                    for (const auto& h : n.hijos) recolectar(h);
                };
                if (const auto* r = escDestino.raiz()) recolectar(*r);
                for (const std::int32_t idViejo : aQuitar) {
                    if (escDestino.buscar(idViejo) != nullptr) {
                        auto q = escDestino.quitar(idViejo);
                        if (!q) throw ErrorHerramienta(q.error());
                        ++reemplazados;
                    }
                }
            }

            auto insertado = escDestino.insertar(std::move(clon), padreId);
            if (!insertado) throw ErrorHerramienta(insertado.error());

            json mapaIds = json::object();
            std::size_t idx = 0;
            std::function<void(const esc::NodoEscena&)> mapear = [&](const esc::NodoEscena& n) {
                if (idx < idsViejos.size()) {
                    mapaIds[std::to_string(idsViejos[idx])] = n.objeto.id;
                }
                ++idx;
                for (const auto& h : n.hijos) mapear(h);
            };
            mapear(*insertado.valor());

            guardar(cDestino, escDestino);
            return ResultadoHerramienta{
                {{"proyecto", cOrigen.proyecto.nombre},
                 {"escenaOrigen", cOrigen.escenaNombre},
                 {"escenaDestino", cDestino.escenaNombre},
                 {"copiados", static_cast<int>(idsViejos.size())},
                 {"idRaizNueva", insertado.valor()->objeto.id},
                 {"reemplazados", reemplazados},
                 {"mapaIds", std::move(mapaIds)}},
                {}};
        },
    });

    registrarEscenasGestionYCanvas(cat);
}

}  // namespace funshi::mcp
