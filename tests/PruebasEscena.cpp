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
    // Nombres largos (>24 bytes) persisten via FOB2+NAM1; 256 bytes excede el limite.
    const std::string nombreLargo = "btn_opc_musica_partida_acento";
    const json creadoLargo = estructurado(
        s, "scene_object_create", {{"proyecto", "Escena2"}, {"objetos", {{{"nombre", nombreLargo}}}}});
    const int idLargo = creadoLargo["ids"][0].get<int>();
    VERIFICAR_IGUAL(estructurado(s, "scene_object_get", {{"proyecto", "Escena2"}, {"id", idLargo}})["objeto"]["name"]
                        .get<std::string>(),
                    nombreLargo);
    textoError(s, "scene_object_create", {{"proyecto", "Escena2"}, {"objetos", {{{"nombre", std::string(256, 'a')}}}}});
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

PRUEBA(multiescena_canvas_y_validacion) {
    Servidor s;
    preparar(s, "MultiPong");

    const json l0 = estructurado(s, "scenes_list", {{"proyecto", "MultiPong"}});
    VERIFICAR_IGUAL(l0["total"].get<int>(), 1);

    const json cMenu = estructurado(s, "scenes_create", {{"proyecto", "MultiPong"}, {"nombre", "Menu"}});
    const std::string menuId = cMenu["escena"]["id"].get<std::string>();
    const json cJuego =
        estructurado(s, "scenes_create", {{"proyecto", "MultiPong"}, {"nombre", "Juego"}, {"esInicial", true}});
    VERIFICAR_IGUAL(cJuego["inicial"].get<std::string>(), cJuego["escena"]["id"].get<std::string>());

    const json ren = estructurado(s, "scenes_rename",
                                  {{"proyecto", "MultiPong"}, {"escena", menuId}, {"nuevoNombre", "MenuPrincipal"}});
    VERIFICAR_IGUAL(ren["escena"]["nombre"].get<std::string>(), std::string("MenuPrincipal"));
    estructurado(s, "scenes_set_initial", {{"proyecto", "MultiPong"}, {"escena", "MenuPrincipal"}});

    // Crear objeto solo en la escena Juego.
    estructurado(s, "scene_object_create",
                 {{"proyecto", "MultiPong"}, {"escena", "Juego"}, {"objetos", {{{"nombre", "Pelota"}}}}});
    VERIFICAR_IGUAL(estructurado(s, "scene_read", {{"proyecto", "MultiPong"}, {"escena", "Juego"}})["total"].get<int>(),
                    2);
    VERIFICAR_IGUAL(estructurado(s, "scene_read", {{"proyecto", "MultiPong"}})["total"].get<int>(), 1);

    // Canvas UI sobre la escena MenuPrincipal.
    estructurado(s, "scene_canvas_element_add",
                 {{"proyecto", "MultiPong"},
                  {"escena", "MenuPrincipal"},
                  {"tipo", "canvas"},
                  {"nombre", "CanvasMenu"},
                  {"referencia", {1280, 720}}});
    estructurado(s, "scene_canvas_element_add",
                 {{"proyecto", "MultiPong"},
                  {"escena", "MenuPrincipal"},
                  {"tipo", "button"},
                  {"nombre", "btn_jugar_2p_modo_local_menu"},
                  {"texto", "Jugar 2P"},
                  {"posicion", {0, 40}},
                  {"tamano", {260, 64}}});
    estructurado(s, "scene_canvas_element_set",
                 {{"proyecto", "MultiPong"},
                  {"escena", "MenuPrincipal"},
                  {"nombre", "btn_jugar_2p_modo_local_menu"},
                  {"interactivo", true},
                  {"posicion", {16, 48}}});
    const json tree = estructurado(s, "scene_canvas_tree", {{"proyecto", "MultiPong"}, {"escena", "MenuPrincipal"}});
    VERIFICAR_IGUAL(tree["total"].get<int>(), 1);
    VERIFICAR_IGUAL(tree["canvases"][0]["hijos"].size(), static_cast<std::size_t>(1));
    VERIFICAR_IGUAL(tree["canvases"][0]["hijos"][0]["nombre"].get<std::string>(),
                    std::string("btn_jugar_2p_modo_local_menu"));

    // scenes_validate limpio y con errores detectables.
    const json vOk = estructurado(s, "scenes_validate", {{"proyecto", "MultiPong"}});
    VERIFICAR(vOk["valido"].get<bool>());
    VERIFICAR_IGUAL(vOk["escenasRevisadas"].get<int>(), 3);

    const fs::path mem = memoria(s, "MultiPong");
    {
        std::ofstream h(mem / "Binarios" / "Scene" / "ObjectN999.db", std::ios::binary);
        h << "orphan";
    }
    {
        std::ofstream cfg(mem / "ConfiguracionProyecto.json");
        cfg << R"({"version":3,"camaraActivaId":777})";
    }
    const json vErr = estructurado(s, "scenes_validate", {{"proyecto", "MultiPong"}});
    VERIFICAR(!vErr["valido"].get<bool>());
    VERIFICAR(vErr["errores"].get<int>() >= 1);
    VERIFICAR(vErr["avisos"].get<int>() >= 1);

    const json del = estructurado(s, "scenes_delete", {{"proyecto", "MultiPong"}, {"escena", "Juego"}});
    VERIFICAR(del["eliminada"].get<bool>());
}

PRUEBA(escenas_duplicar_ui_audit_y_audio_audit) {
    Servidor s;
    preparar(s, "AuditPong");

    // M1: scenes_duplicate
    estructurado(s, "scenes_create", {{"proyecto", "AuditPong"}, {"nombre", "Nivel1"}});
    estructurado(s, "scene_object_create",
                 {{"proyecto", "AuditPong"}, {"escena", "Nivel1"}, {"objetos", {{{"nombre", "Jugador"}}}}});
    const json dup = estructurado(
        s, "scenes_duplicate",
        {{"proyecto", "AuditPong"}, {"escena", "Nivel1"}, {"nuevoNombre", "Nivel1Copia"}});
    VERIFICAR(dup["duplicada"].get<bool>());
    VERIFICAR_IGUAL(dup["escena"]["nombre"].get<std::string>(), std::string("Nivel1Copia"));
    const json leidoCopia =
        estructurado(s, "scene_read", {{"proyecto", "AuditPong"}, {"escena", "Nivel1Copia"}});
    VERIFICAR_IGUAL(leidoCopia["total"].get<int>(), 2);

    // M2: scene_ui_audit (overlap + out_of_bounds + missing_texture)
    estructurado(s, "scene_canvas_element_add",
                 {{"proyecto", "AuditPong"},
                  {"tipo", "canvas"},
                  {"nombre", "CanvasAudit"},
                  {"referencia", {1280, 720}}});
    estructurado(s, "scene_canvas_element_add",
                 {{"proyecto", "AuditPong"},
                  {"tipo", "button"},
                  {"nombre", "btn_a"},
                  {"anclaMin", {0.5, 0.5}},
                  {"anclaMax", {0.5, 0.5}},
                  {"pivote", {0.5, 0.5}},
                  {"posicion", {0, 0}},
                  {"tamano", {200, 60}}});
    estructurado(s, "scene_canvas_element_add",
                 {{"proyecto", "AuditPong"},
                  {"tipo", "button"},
                  {"nombre", "btn_b"},
                  {"anclaMin", {0.5, 0.5}},
                  {"anclaMax", {0.5, 0.5}},
                  {"pivote", {0.5, 0.5}},
                  {"posicion", {40, 0}},
                  {"tamano", {200, 60}}});
    estructurado(s, "scene_canvas_element_add",
                 {{"proyecto", "AuditPong"},
                  {"tipo", "panel"},
                  {"nombre", "panel_fuera"},
                  {"anclaMin", {1.0, 1.0}},
                  {"anclaMax", {1.0, 1.0}},
                  {"pivote", {0.0, 0.0}},
                  {"posicion", {50, 50}},
                  {"tamano", {100, 100}}});
    const json uiAudit = estructurado(
        s, "scene_ui_audit",
        {{"proyecto", "AuditPong"}, {"resoluciones", {{1920, 1080}, {1280, 720}}}});
    VERIFICAR(!uiAudit["valido"].get<bool>());
    bool vioOverlap = false;
    bool vioOob = false;
    for (const auto& prob : uiAudit["problemas"]) {
        if (prob["tipo"] == "overlap") vioOverlap = true;
        if (prob["tipo"] == "out_of_bounds") vioOob = true;
    }
    VERIFICAR(vioOverlap && vioOob);

    // M3: asset_audio_audit
    estructurado(s, "asset_sound_create",
                 {{"proyecto", "AuditPong"},
                  {"ruta", "sonidos/ok.wav"},
                  {"duracion", 0.25},
                  {"volumen", 0.5}});
    estructurado(s, "asset_sound_create",
                 {{"proyecto", "AuditPong"},
                  {"ruta", "sonidos/corto.wav"},
                  {"duracion", 0.02},
                  {"volumen", 1.0}});
    const fs::path srcDir =
        fs::u8path(estructurado(s, "project_info", {{"proyecto", "AuditPong"}})["rutaSrc"].get<std::string>());
    {
        std::ofstream badWav(srcDir / "sonidos" / "corrupto.wav", std::ios::binary);
        badWav << "INVALID";
        std::ofstream badOgg(srcDir / "sonidos" / "malo.ogg", std::ios::binary);
        badOgg << "NOPE";
    }
    const json audAudit = estructurado(s, "asset_audio_audit",
                                       {{"proyecto", "AuditPong"}, {"duracionMinima", 0.05}});
    VERIFICAR(!audAudit["valido"].get<bool>());
    VERIFICAR(audAudit["escaneados"].get<int>() >= 4);
    bool vioInvWav = false, vioCorrupt = false, vioShort = false;
    for (const auto& prob : audAudit["problemas"]) {
        const std::string cod = prob["codigo"].get<std::string>();
        if (cod == "invalid_wav") vioInvWav = true;
        if (cod == "corrupt_audio") vioCorrupt = true;
        if (cod == "too_short") vioShort = true;
    }
    VERIFICAR(vioInvWav && vioCorrupt && vioShort);
}

PRUEBA(escena_copiar_objeto_entre_escenas) {
    Servidor s;
    preparar(s, "CopiaEscenas");
    estructurado(s, "scenes_create", {{"proyecto", "CopiaEscenas"}, {"nombre", "Menu"}});
    estructurado(s, "scenes_create", {{"proyecto", "CopiaEscenas"}, {"nombre", "Partida"}});

    // Subarbol en Menu: padre con nombre largo (>24 bytes FOB2) + hijo con Transform personalizado.
    const std::string nombreLargo = "FondoMapaCompartido_Escenario_01";
    const json creados = estructurado(
        s, "scene_object_create",
        {{"proyecto", "CopiaEscenas"},
         {"escena", "Menu"},
         {"objetos",
          {{{"nombre", nombreLargo},
            {"tag", "Escenario"},
            {"transform", {{"position", {3.0, 4.0, 0.0}}}}},
           {{"nombre", "BrilloIzq"},
            {"padreIndice", 0},
            {"transform", {{"position", {-2.0, 1.0, 0.0}}}}}}}});
    const int idPadre = creados["ids"][0].get<int>();
    const int idHijo = creados["ids"][1].get<int>();

    // 1. Copiar subarbol completo de Menu -> Partida.
    const json cop1 = estructurado(
        s, "scene_object_copy_to_scene",
        {{"proyecto", "CopiaEscenas"},
         {"escenaOrigen", "Menu"},
         {"escenaDestino", "Partida"},
         {"id", idPadre}});
    VERIFICAR_IGUAL(cop1["copiados"].get<int>(), 2);
    VERIFICAR_IGUAL(cop1["reemplazados"].get<int>(), 0);
    const int idNuevoPadre = cop1["idRaizNueva"].get<int>();
    VERIFICAR(idNuevoPadre > 0);
    VERIFICAR(cop1["mapaIds"].contains(std::to_string(idPadre)));
    VERIFICAR(cop1["mapaIds"].contains(std::to_string(idHijo)));

    const json leidoDest = estructurado(s, "scene_read", {{"proyecto", "CopiaEscenas"}, {"escena", "Partida"}});
    VERIFICAR_IGUAL(leidoDest["total"].get<int>(), 3);  // raiz + padre + hijo
    const json objDest = estructurado(
        s, "scene_object_get",
        {{"proyecto", "CopiaEscenas"}, {"escena", "Partida"}, {"id", idNuevoPadre}});
    VERIFICAR_IGUAL(objDest["objeto"]["name"].get<std::string>(), nombreLargo);
    VERIFICAR_IGUAL(objDest["objeto"]["tag"].get<std::string>(), std::string("Escenario"));

    // 2. Copiar con reemplazarPorNombre=true y sin hijos: sustituye el subarbol previo por solo 1 objeto.
    const json cop2 = estructurado(
        s, "scene_object_copy_to_scene",
        {{"proyecto", "CopiaEscenas"},
         {"escenaOrigen", "Menu"},
         {"escenaDestino", "Partida"},
         {"nombre", nombreLargo},
         {"incluirHijos", false},
         {"reemplazarPorNombre", true}});
    VERIFICAR_IGUAL(cop2["copiados"].get<int>(), 1);
    VERIFICAR_IGUAL(cop2["reemplazados"].get<int>(), 1);
    const json leidoDest2 = estructurado(s, "scene_read", {{"proyecto", "CopiaEscenas"}, {"escena", "Partida"}});
    VERIFICAR_IGUAL(leidoDest2["total"].get<int>(), 2);  // raiz + copia sin hijos

    // 3. Copiar dentro de la misma escena con nuevoNombre.
    const json copMisma = estructurado(
        s, "scene_object_copy_to_scene",
        {{"proyecto", "CopiaEscenas"},
         {"escenaOrigen", "Menu"},
         {"escenaDestino", "Menu"},
         {"id", idHijo},
         {"nuevoNombre", "BrilloDer"}});
    VERIFICAR_IGUAL(copMisma["copiados"].get<int>(), 1);
    VERIFICAR(copMisma["idRaizNueva"].get<int>() != idHijo);

    // 4. Validacion integral tras copias.
    const json val = estructurado(s, "scenes_validate", {{"proyecto", "CopiaEscenas"}});
    VERIFICAR(val["valido"].get<bool>());

    // 5. Errores: raiz (id 0), sin id ni nombre, escena destino inexistente.
    textoError(s, "scene_object_copy_to_scene",
               {{"proyecto", "CopiaEscenas"}, {"escenaOrigen", "Menu"}, {"escenaDestino", "Partida"}, {"id", 0}});
    textoError(s, "scene_object_copy_to_scene",
               {{"proyecto", "CopiaEscenas"}, {"escenaOrigen", "Menu"}, {"escenaDestino", "Partida"}});
    textoError(s, "scene_object_copy_to_scene",
               {{"proyecto", "CopiaEscenas"}, {"escenaOrigen", "Menu"}, {"escenaDestino", "NoExiste"}, {"id", idPadre}});
}
