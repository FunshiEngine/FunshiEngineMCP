// Herramientas de escenas contra una carpeta de datos temporal.
#include "Pruebas.h"

#include <fstream>
#include <iterator>
#include <set>

#ifdef _WIN32
#include <process.h>
#define getpid _getpid
#else
#include <unistd.h>
#endif

#include "funshi/escena/Escena.h"
#include "funshi/escena/Prefab.h"

using namespace funshi::mcp;
using pruebas::json;
namespace fs = std::filesystem;

namespace {

json estructurado(Servidor& s, const std::string& nombre, json args) {
    const json r = pruebas::herramienta(s, nombre, std::move(args));
    if (r.value("isError", false)) {
        pruebas::fallo(__FILE__, __LINE__, nombre + " fallo: " + r["content"][0]["text"].get<std::string>());
    }
    return r["structuredContent"];
}

std::string textoError(Servidor& s, const std::string& nombre, json args) {
    const json r = pruebas::herramienta(s, nombre, std::move(args));
    if (!r.value("isError", false)) pruebas::fallo(__FILE__, __LINE__, nombre + " debia fallar: " + r.dump());
    return r["content"][0]["text"];
}

bool contiene(const std::string& texto, const std::string& parte) { return texto.find(parte) != std::string::npos; }

fs::path memoria(Servidor& s, const std::string& proyecto) {
    return fs::u8path(estructurado(s, "project_info", {{"proyecto", proyecto}})["rutaMemory"].get<std::string>());
}

std::string leerBinario(const fs::path& ruta) {
    std::ifstream f(ruta, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// Proyecto con escena y un modelo en src.
void preparar(Servidor& s, const std::string& nombre) {
    estructurado(s, "project_create", {{"nombre", nombre}});
    estructurado(s, "asset_mesh_create", {{"proyecto", nombre}, {"ruta", "modelos/caja.obj"},
                                          {"partes", {{{"primitiva", "box"}}}}});
    estructurado(s, "scene_create", {{"proyecto", nombre}});
}

}  // namespace

PRUEBA(escena_crear_y_leer) {
    Servidor s;
    estructurado(s, "project_create", {{"nombre", "Escena1"}});
    json r = estructurado(s, "scene_read", {{"proyecto", "Escena1"}});
    VERIFICAR(!r["existe"].get<bool>());
    VERIFICAR(contiene(textoError(s, "scene_object_get", {{"proyecto", "Escena1"}, {"id", 0}}), "scene_create"));
    VERIFICAR(!estructurado(s, "project_info", {{"proyecto", "Escena1"}})["escena"]["existe"].get<bool>());

    estructurado(s, "scene_create", {{"proyecto", "Escena1"}});
    r = estructurado(s, "scene_read", {{"proyecto", "Escena1"}});
    VERIFICAR(r["existe"].get<bool>());
    VERIFICAR_IGUAL(r["total"].get<int>(), 1);
    VERIFICAR_IGUAL(r["objetos"][0]["name"].get<std::string>(), std::string("Scene"));
    VERIFICAR(estructurado(s, "project_info", {{"proyecto", "Escena1"}})["escena"]["existe"].get<bool>());

    // Ya hay escena: no se pisa sin reemplazar.
    VERIFICAR(contiene(textoError(s, "scene_create", {{"proyecto", "Escena1"}}), "reemplazar"));
    estructurado(s, "scene_object_create", {{"proyecto", "Escena1"}, {"objetos", {{{"nombre", "Viejo"}}}}});
    json c = estructurado(s, "scene_create", {{"proyecto", "Escena1"}, {"reemplazar", true}});
    VERIFICAR(c["reemplazada"].get<bool>());
    VERIFICAR(c["papeleraId"].get<int>() >= 1);
    VERIFICAR_IGUAL(estructurado(s, "scene_read", {{"proyecto", "Escena1"}})["total"].get<int>(), 1);
}

PRUEBA(escena_objetos_crear_editar_y_mover) {
    Servidor s;
    preparar(s, "Escena2");
    json c = estructurado(s, "scene_object_create",
                          {{"proyecto", "Escena2"},
                           {"objetos",
                            {{{"nombre", "Jugador"}, {"tag", "Player"}, {"transform", {{"position", {1, 2, 3}}}},
                              {"componentes", {{{"type", "Model"}, {"modelPath", "modelos/caja.obj"}}}}},
                             {{"nombre", "Arma"}, {"padreIndice", 0}},
                             {{"nombre", "Luz"}, {"activo", false}, {"componentes", {{{"type", "Light"}}}}}}}});
    VERIFICAR_IGUAL(c["ids"].size(), static_cast<std::size_t>(3));
    const int jugador = c["ids"][0], arma = c["ids"][1], luz = c["ids"][2];

    json r = estructurado(s, "scene_read", {{"proyecto", "Escena2"}});
    VERIFICAR_IGUAL(r["total"].get<int>(), 4);
    VERIFICAR_IGUAL(r["objetos"][1]["id"].get<int>(), jugador);
    VERIFICAR_IGUAL(r["objetos"][2]["id"].get<int>(), arma);  // preorden: el hijo despues del padre
    VERIFICAR_IGUAL(r["objetos"][2]["parentId"].get<int>(), jugador);
    VERIFICAR_IGUAL(r["objetos"][1]["transform"]["position"][2].get<double>(), 3.0);

    // Filtros.
    VERIFICAR_IGUAL(estructurado(s, "scene_read", {{"proyecto", "Escena2"}, {"tag", "Player"}})["total"].get<int>(), 1);
    VERIFICAR_IGUAL(estructurado(s, "scene_read", {{"proyecto", "Escena2"}, {"nombre", "ARM"}})["objetos"][0]["id"].get<int>(), arma);
    VERIFICAR_IGUAL(estructurado(s, "scene_read", {{"proyecto", "Escena2"}, {"profundidad", 1}})["total"].get<int>(), 3);
    json limitado = estructurado(s, "scene_read", {{"proyecto", "Escena2"}, {"limite", 2}});
    VERIFICAR(limitado["truncado"].get<bool>());

    // Detalle: la ruta sale relativa a src.
    json g = estructurado(s, "scene_object_get", {{"proyecto", "Escena2"}, {"id", jugador}});
    VERIFICAR_IGUAL(g["objeto"]["name"].get<std::string>(), std::string("Jugador"));
    bool modelo = false;
    for (const auto& comp : g["objeto"]["components"])
        if (comp["type"] == "Model") modelo = comp["modelPath"] == "modelos/caja.obj";
    VERIFICAR(modelo);
    VERIFICAR(g["esquemas"].contains("Light"));

    // En el .db la ruta queda relativa a src, como la guarda el motor.
    const fs::path db = memoria(s, "Escena2") / "Binarios" / "Scene" / ("ObjectN" + std::to_string(jugador) + ".db");
    const std::string bytes = leerBinario(db);
    VERIFICAR(contiene(bytes, "modelos/caja.obj"));
    VERIFICAR(!contiene(bytes, "srcEscena2"));

    // Editar: nombre, transform parcial, padre.
    estructurado(s, "scene_object_update", {{"proyecto", "Escena2"},
                                            {"objetos", {{{"id", jugador}, {"nombre", "Heroe"}, {"transform", {{"scale", {2, 2, 2}}}}},
                                                         {{"id", arma}, {"padreId", 0}}}}});
    g = estructurado(s, "scene_object_get", {{"proyecto", "Escena2"}, {"id", jugador}});
    VERIFICAR_IGUAL(g["objeto"]["name"].get<std::string>(), std::string("Heroe"));
    VERIFICAR(g["children"].empty());
    r = estructurado(s, "scene_read", {{"proyecto", "Escena2"}, {"nombre", "Heroe"}});
    VERIFICAR_IGUAL(r["objetos"][0]["transform"]["position"][0].get<double>(), 1.0);  // no cambio
    VERIFICAR_IGUAL(r["objetos"][0]["transform"]["scale"][0].get<double>(), 2.0);

    // Ciclos y errores: no se guarda nada.
    estructurado(s, "scene_object_update", {{"proyecto", "Escena2"}, {"objetos", {{{"id", luz}, {"padreId", jugador}}}}});
    textoError(s, "scene_object_update", {{"proyecto", "Escena2"}, {"objetos", {{{"id", jugador}, {"padreId", luz}}}}});
    textoError(s, "scene_object_update", {{"proyecto", "Escena2"}, {"objetos", {{{"id", 999}, {"nombre", "x"}}}}});
    VERIFICAR(contiene(textoError(s, "scene_object_create", {{"proyecto", "Escena2"},
                                                             {"objetos", {{{"nombre", "Bien"}}, {{"nombre", "Mal"}, {"padreId", 999}}}}}),
                       "No se guardo nada"));
    VERIFICAR_IGUAL(estructurado(s, "scene_read", {{"proyecto", "Escena2"}, {"nombre", "Bien"}})["total"].get<int>(), 0);
    // Nombre de 25 bytes: el motor guarda hasta 24.
    textoError(s, "scene_object_create", {{"proyecto", "Escena2"}, {"objetos", {{{"nombre", std::string(25, 'a')}}}}});
}

PRUEBA(escena_componentes_y_rutas) {
    Servidor s;
    preparar(s, "Escena3");
    const int id = estructurado(s, "scene_object_create", {{"proyecto", "Escena3"}, {"objetos", {{{"nombre", "Caja"}}}}})["ids"][0];

    json r = estructurado(s, "scene_component_set",
                          {{"proyecto", "Escena3"},
                           {"cambios", {{{"id", id}, {"componente", {{"type", "Model"}, {"modelPath", "modelos/caja.obj"}}}},
                                        {{"id", id}, {"componente", {{"type", "Color"}, {"color", {1, 0, 0}}}}}}}});
    VERIFICAR_IGUAL(r["resultados"][0]["accion"].get<std::string>(), std::string("agregado"));
    VERIFICAR_IGUAL(r["resultados"][0]["componente"]["modelPath"].get<std::string>(), std::string("modelos/caja.obj"));

    // Cambiar un campo de un componente que ya esta.
    r = estructurado(s, "scene_component_set",
                     {{"proyecto", "Escena3"}, {"cambios", {{{"id", id}, {"componente", {{"type", "Color"}, {"color", {0, 1, 0}}}}}}}});
    VERIFICAR_IGUAL(r["resultados"][0]["accion"].get<std::string>(), std::string("cambiado"));
    VERIFICAR_IGUAL(r["resultados"][0]["componente"]["color"][1].get<double>(), 1.0);

    // Rutas fuera de src o que no existen, tipos y campos desconocidos.
    textoError(s, "scene_component_set", {{"proyecto", "Escena3"}, {"cambios", {{{"id", id}, {"componente", {{"type", "Model"}, {"modelPath", "../Escena3.fnep"}}}}}}});
    VERIFICAR(contiene(textoError(s, "scene_component_set", {{"proyecto", "Escena3"}, {"cambios", {{{"id", id}, {"componente", {{"type", "Model"}, {"modelPath", "modelos/nada.obj"}}}}}}}),
                       "No existe"));
    textoError(s, "scene_component_set", {{"proyecto", "Escena3"}, {"cambios", {{{"id", id}, {"componente", {{"type", "Tilemap"}}}}}}});
    textoError(s, "scene_component_set", {{"proyecto", "Escena3"}, {"cambios", {{{"id", id}, {"componente", {{"type", "Color"}, {"inventado", 1}}}}}}});

    // Quitar.
    r = estructurado(s, "scene_component_remove", {{"proyecto", "Escena3"}, {"cambios", {{{"id", id}, {"tipos", {"Color"}}}}}});
    VERIFICAR_IGUAL(r["resultados"][0]["quitados"][0].get<std::string>(), std::string("Color"));
    textoError(s, "scene_component_remove", {{"proyecto", "Escena3"}, {"cambios", {{{"id", id}, {"tipos", {"Color"}}}}}});
    textoError(s, "scene_component_remove", {{"proyecto", "Escena3"}, {"cambios", {{{"id", id}, {"tipos", {"Transform"}}}}}});
    json g = estructurado(s, "scene_object_get", {{"proyecto", "Escena3"}, {"id", id}});
    VERIFICAR_IGUAL(g["objeto"]["components"].size(), static_cast<std::size_t>(2));  // Transform y Model

    // La biblioteca lee lo que escribio el MCP, con la ruta absoluta en memoria.
    const fs::path mem = memoria(s, "Escena3");
    const std::string src = estructurado(s, "project_info", {{"proyecto", "Escena3"}})["rutaSrc"];
    auto escena = funshi::escena::Escena::cargar(funshi::escena::RutasEscena::desdeMemoria(mem.generic_string()), {src});
    VERIFICAR(escena.ok());
    VERIFICAR(escena->avisos().empty());
    const auto* modelo = escena->buscar(id)->objeto.datos<funshi::escena::Model>();
    VERIFICAR(modelo != nullptr && modelo->ruta == src + "/modelos/caja.obj");
}

PRUEBA(escena_borrar_va_a_la_papelera) {
    Servidor s;
    preparar(s, "Escena4");
    json c = estructurado(s, "scene_object_create", {{"proyecto", "Escena4"},
                                                     {"objetos", {{{"nombre", "Padre"}}, {{"nombre", "Hijo"}, {"padreIndice", 0}}, {{"nombre", "Otro"}}}}});
    const int padre = c["ids"][0], hijo = c["ids"][1];
    textoError(s, "scene_object_delete", {{"proyecto", "Escena4"}, {"ids", {0}}});
    json d = estructurado(s, "scene_object_delete", {{"proyecto", "Escena4"}, {"ids", {padre, hijo}}});
    VERIFICAR_IGUAL(d["borrados"].size(), static_cast<std::size_t>(1));
    VERIFICAR_IGUAL(d["borrados"][0]["objetosBorrados"].get<int>(), 2);
    VERIFICAR(d["borrados"][0]["papeleraId"].get<int>() >= 1);
    VERIFICAR_IGUAL(estructurado(s, "scene_read", {{"proyecto", "Escena4"}})["total"].get<int>(), 2);

    const fs::path mem = memoria(s, "Escena4");
    VERIFICAR(!fs::exists(mem / "Binarios" / "Scene" / ("ObjectN" + std::to_string(hijo) + ".db")));
    std::ifstream f(mem / "papelera" / "indice.json");
    const json indice = json::parse(f);
    const json& e = indice["entradas"].back();
    VERIFICAR_IGUAL(e["kind"].get<std::string>(), std::string("objeto"));
    VERIFICAR_IGUAL(e["name"].get<std::string>(), std::string("Padre"));
    VERIFICAR_IGUAL(e["objectId"].get<int>(), padre);
    VERIFICAR_IGUAL(e["parentId"].get<int>(), 0);
    VERIFICAR(fs::exists(fs::u8path(e["prefab"].get<std::string>())));
    const std::string prefab = leerBinario(fs::u8path(e["prefab"].get<std::string>()));
    auto nodo = funshi::escena::leerPrefab(funshi::escena::Bytes(prefab.begin(), prefab.end()));
    VERIFICAR(nodo.ok());
    VERIFICAR_IGUAL(nodo->objeto.nombre(), std::string("Padre"));
    VERIFICAR_IGUAL(nodo->hijos.size(), static_cast<std::size_t>(1));
}

PRUEBA(escena_no_escribe_con_el_editor_abierto) {
    Servidor s;
    preparar(s, "Escena5");
    const fs::path bandera = memoria(s, "Escena5") / ".editor_dirty";
    {
        std::ofstream f(bandera);
        f << "pid=" << getpid();
    }
    VERIFICAR(contiene(textoError(s, "scene_object_create", {{"proyecto", "Escena5"}, {"objetos", {{{"nombre", "A"}}}}}),
                       "sin guardar"));
    // Leer si se puede.
    VERIFICAR_IGUAL(estructurado(s, "scene_read", {{"proyecto", "Escena5"}})["total"].get<int>(), 1);
    fs::remove(bandera);
    estructurado(s, "scene_object_create", {{"proyecto", "Escena5"}, {"objetos", {{{"nombre", "A"}}}}});
}

PRUEBA(escena_solo_lectura_y_recurso) {
    OpcionesServidor o;
    o.soloLectura = true;
    Servidor lector(o);
    std::set<std::string> nombres;
    const json lista = pruebas::moderna(lector, "tools/list");
    for (const auto& h : lista["result"]["tools"]) nombres.insert(h["name"].get<std::string>());
    VERIFICAR(nombres.count("scene_read") == 1 && nombres.count("scene_object_get") == 1);
    VERIFICAR(nombres.count("scene_object_create") == 0 && nombres.count("scene_create") == 0);

    Servidor s;
    preparar(s, "Escena6");
    json r = pruebas::moderna(s, "resources/read", {{"uri", "funshi://proyecto/Escena6/escena"}})["result"];
    VERIFICAR_IGUAL(json::parse(r["contents"][0]["text"].get<std::string>())["total"].get<int>(), 1);
}

PRUEBA(escena_varias_por_proyecto) {
    Servidor s;
    preparar(s, "Escenas1");

    // Sin indice: una sola escena, la principal, que ya tiene la raiz.
    json l = estructurado(s, "scene_list", {{"proyecto", "Escenas1"}});
    VERIFICAR_IGUAL(l["escenas"].size(), static_cast<std::size_t>(1));
    VERIFICAR_IGUAL(l["inicial"].get<std::string>(), std::string("principal"));
    VERIFICAR(l["escenas"][0]["existe"].get<bool>());

    // Indice con una segunda escena, inicial, todavia sin guardar (como la deja el editor).
    {
        std::ofstream f(memoria(s, "Escenas1") / "Escenas.json");
        f << json{{"version", 1},
                  {"inicial", "3f9a1c"},
                  {"escenas",
                   {{{"id", "principal"}, {"nombre", "Principal"}, {"prefijo", "Binarios/Scene"}},
                    {{"id", "3f9a1c"}, {"nombre", "Nivel 1"}, {"prefijo", "Binarios/Escenas/3f9a1c/Scene"}}}}}
                 .dump();
    }
    l = estructurado(s, "scene_list", {{"proyecto", "Escenas1"}});
    VERIFICAR_IGUAL(l["escenas"].size(), static_cast<std::size_t>(2));
    VERIFICAR_IGUAL(l["inicial"].get<std::string>(), std::string("3f9a1c"));
    VERIFICAR(l["escenas"][1]["inicial"].get<bool>());
    VERIFICAR(!l["escenas"][1]["existe"].get<bool>());

    // Sin 'escena' se usa la inicial, que todavia no existe.
    json r = estructurado(s, "scene_read", {{"proyecto", "Escenas1"}});
    VERIFICAR(!r["existe"].get<bool>());
    VERIFICAR_IGUAL(r["escena"]["id"].get<std::string>(), std::string("3f9a1c"));
    VERIFICAR(contiene(textoError(s, "scene_object_get", {{"proyecto", "Escenas1"}, {"id", 0}}), "Nivel 1"));

    // Por nombre (sin distinguir mayusculas) y por id.
    estructurado(s, "scene_create", {{"proyecto", "Escenas1"}, {"escena", "nivel 1"}});
    estructurado(s, "scene_object_create", {{"proyecto", "Escenas1"}, {"escena", "3f9a1c"},
                                            {"objetos", {{{"nombre", "Enemigo"}}}}});
    VERIFICAR_IGUAL(estructurado(s, "scene_read", {{"proyecto", "Escenas1"}})["total"].get<int>(), 2);
    VERIFICAR(fs::exists(memoria(s, "Escenas1") / "Binarios" / "Escenas" / "3f9a1c" / "Scene"));

    // La principal no cambio.
    r = estructurado(s, "scene_read", {{"proyecto", "Escenas1"}, {"escena", "Principal"}});
    VERIFICAR_IGUAL(r["total"].get<int>(), 1);
    VERIFICAR_IGUAL(r["escena"]["id"].get<std::string>(), std::string("principal"));

    // Las propiedades de la escena van en la raiz de la escena elegida.
    json p = estructurado(s, "scene_component_set",
                          {{"proyecto", "Escenas1"},
                           {"cambios", {{{"id", 0}, {"componente", {{"type", "PropiedadesEscena"}, {"fogEnabled", true}, {"fogEnd", 30.0}}}}}}});
    VERIFICAR(p["resultados"][0]["componente"]["fogEnabled"].get<bool>());
    VERIFICAR(contiene(textoError(s, "scene_component_set",
                                  {{"proyecto", "Escenas1"},
                                   {"cambios", {{{"id", 1}, {"componente", {{"type", "PropiedadesEscena"}}}}}}}),
                       "raiz"));
    VERIFICAR(estructurado(s, "scene_object_get", {{"proyecto", "Escenas1"}, {"id", 0}})["objeto"].dump().find("PropiedadesEscena") != std::string::npos);
    VERIFICAR(estructurado(s, "scene_object_get", {{"proyecto", "Escenas1"}, {"escena", "principal"}, {"id", 0}})["objeto"].dump().find("PropiedadesEscena") == std::string::npos);

    // Escena que no esta en el indice.
    VERIFICAR(contiene(textoError(s, "scene_read", {{"proyecto", "Escenas1"}, {"escena", "Nivel 9"}}), "scene_list"));
}
