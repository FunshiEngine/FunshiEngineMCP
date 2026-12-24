// Herramientas, recursos y prompts contra una carpeta de datos temporal.
#include "Pruebas.h"

#include <fstream>

#include "util/Texto.h"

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

void crear(Servidor& s, const std::string& nombre) { estructurado(s, "project_create", {{"nombre", nombre}}); }

}  // namespace

PRUEBA(proyectos_crear_listar_y_detalle) {
    Servidor s;
    crear(s, "Plataformas");
    json lista = estructurado(s, "project_list", json::object());
    bool encontrado = false;
    for (const auto& p : lista["proyectos"]) encontrado |= p["nombre"] == "Plataformas";
    VERIFICAR(encontrado);

    json d = estructurado(s, "project_info", {{"proyecto", "Plataformas"}});
    VERIFICAR(d["valido"].get<bool>());
    VERIFICAR(fs::is_directory(fs::u8path(d["rutaSrc"].get<std::string>())));
    VERIFICAR(d["archivoProyecto"].is_object());

    VERIFICAR(textoError(s, "project_create", {{"nombre", "Plataformas"}}).find("Ya existe") != std::string::npos);
    textoError(s, "project_create", {{"nombre", "../fuera"}});
    textoError(s, "project_create", {{"nombre", " espacio"}});
    // Proyecto inexistente: el error nombra los disponibles.
    VERIFICAR(textoError(s, "project_info", {{"proyecto", "NoExiste"}}).find("Plataformas") != std::string::npos);
}

#ifdef FUNSHI_MCP_TIENE_REGISTRO_PROYECTOS
PRUEBA(proyectos_ubicacion_externa_y_vincular) {
    Servidor s;
    const json eco = estructurado(s, "ecosystem_info", json::object());
    const fs::path baseTmp = fs::u8path(eco["funshiHome"].get<std::string>()) / "externos";
    const fs::path carpetaCrear = baseTmp / "workspace";
    const fs::path carpetaCopia = baseTmp / "copiados";
    fs::create_directories(carpetaCrear);
    fs::create_directories(carpetaCopia);

    // Crear en una ubicacion externa y operar archivos sobre el.
    const json creado = estructurado(
        s, "project_create",
        {{"nombre", "ExternoMCP"}, {"ubicacion", carpetaCrear.u8string()}});
    VERIFICAR(creado["valido"].get<bool>());
    VERIFICAR(fs::is_directory(carpetaCrear / "ExternoMCP" / "srcExternoMCP"));
    estructurado(s, "file_write",
                 {{"proyecto", "ExternoMCP"}, {"ruta", "notas.txt"}, {"contenido", "ok"}});
    VERIFICAR(fs::is_regular_file(carpetaCrear / "ExternoMCP" / "srcExternoMCP" / "notas.txt"));

    // Proyecto preexistente externo: vincular en sitio y copiar a otra ubicacion.
    const fs::path externoManual = baseTmp / "DeOtroLado" / "RetroMCP";
    fs::create_directories(externoManual / "Memory");
    fs::create_directories(externoManual / "srcRetroMCP");
    {
        std::ofstream f(externoManual / "RetroMCP.fnep");
        f << R"({"formato":"fnep","version":1,"nombre":"RetroMCP","motor":"0.6.31"})";
    }

    const json vinculado = estructurado(
        s, "project_import",
        {{"origen", externoManual.u8string()}, {"vincular", true}});
    VERIFICAR_IGUAL(vinculado["nombre"].get<std::string>(), std::string("RetroMCP"));
    VERIFICAR(fs::equivalent(fs::u8path(vinculado["ruta"].get<std::string>()), externoManual));

    // Otra copia externa importada en ubicacion destino personalizada.
    const fs::path otroExterno = baseTmp / "USB" / "OtroMCP";
    fs::create_directories(otroExterno / "Memory");
    fs::create_directories(otroExterno / "srcOtroMCP");
    {
        std::ofstream f(otroExterno / "OtroMCP.fnep");
        f << R"({"formato":"fnep","version":1,"nombre":"OtroMCP","motor":"0.6.31"})";
    }
    const json copiado = estructurado(
        s, "project_import",
        {{"origen", otroExterno.u8string()},
         {"nombre", "OtroCopiaMCP"},
         {"vincular", false},
         {"ubicacion", carpetaCopia.u8string()}});
    VERIFICAR_IGUAL(copiado["nombre"].get<std::string>(), std::string("OtroCopiaMCP"));
    VERIFICAR(fs::equivalent(fs::u8path(copiado["ruta"].get<std::string>()),
                             carpetaCopia / "OtroCopiaMCP"));
}
#endif

PRUEBA(ecosistema_informa_carpetas) {
    Servidor s;
    json e = estructurado(s, "ecosystem_info", json::object());
    VERIFICAR(e["carpetaDatos"].get<std::string>().find("FunshiEngine-DATA") != std::string::npos);
    VERIFICAR(e["herramientas"].contains("mcp"));
}

PRUEBA(archivos_escribir_leer_editar_listar_y_borrar) {
    Servidor s;
    crear(s, "Archivos");
    json w = estructurado(s, "file_write", {{"proyecto", "Archivos"}, {"ruta", "scripts/jugador.lua"},
                                            {"contenido", "local vida = 3\nlocal velocidad = 5\n"}});
    VERIFICAR_IGUAL(w["ruta"].get<std::string>(), std::string("scripts/jugador.lua"));
    VERIFICAR(!w["reemplazado"].get<bool>());
    VERIFICAR(texto::empiezaCon(w["uri"].get<std::string>(), "funshi://proyecto/Archivos/archivo/"));

    // No pisa sin sobrescribir=true.
    textoError(s, "file_write", {{"proyecto", "Archivos"}, {"ruta", "scripts/jugador.lua"}, {"contenido", "x"}});

    json r = estructurado(s, "file_read", {{"proyecto", "Archivos"}, {"ruta", "scripts/jugador.lua"}});
    VERIFICAR_IGUAL(r["lineasTotales"].get<int>(), 2);
    VERIFICAR(r["contenido"].get<std::string>().find("vida = 3") != std::string::npos);

    r = estructurado(s, "file_read", {{"proyecto", "Archivos"}, {"ruta", "scripts/jugador.lua"}, {"desdeLinea", 2}, {"lineas", 1}});
    VERIFICAR(r["contenido"].get<std::string>().find("velocidad") != std::string::npos);
    VERIFICAR(r["contenido"].get<std::string>().find("vida") == std::string::npos);

    json ed = estructurado(s, "file_edit", {{"proyecto", "Archivos"}, {"ruta", "scripts/jugador.lua"},
                                            {"buscar", "vida = 3"}, {"reemplazo", "vida = 5"}});
    VERIFICAR_IGUAL(ed["reemplazos"].get<int>(), 1);
    // Texto ambiguo sin todas=true: falla y no cambia nada.
    textoError(s, "file_edit", {{"proyecto", "Archivos"}, {"ruta", "scripts/jugador.lua"}, {"buscar", "local"}, {"reemplazo", "x"}});
    ed = estructurado(s, "file_edit", {{"proyecto", "Archivos"}, {"ruta", "scripts/jugador.lua"},
                                       {"buscar", "local"}, {"reemplazo", "global"}, {"todas", true}});
    VERIFICAR_IGUAL(ed["reemplazos"].get<int>(), 2);

    json l = estructurado(s, "file_list", {{"proyecto", "Archivos"}});
    bool vista = false;
    for (const auto& e : l["entradas"]) vista |= e["ruta"] == "scripts/jugador.lua" && e["tipo"] == "script";
    VERIFICAR(vista);

    // Fuera de la carpeta del proyecto: siempre error.
    textoError(s, "file_read", {{"proyecto", "Archivos"}, {"ruta", "../Archivos.fnep"}});
    textoError(s, "file_write", {{"proyecto", "Archivos"}, {"ruta", "../../escape.txt"}, {"contenido", "x"}});

    json del = estructurado(s, "file_delete", {{"proyecto", "Archivos"}, {"ruta", "scripts/jugador.lua"}});
    VERIFICAR(del["papeleraId"].get<int>() >= 1);
    const json d = estructurado(s, "project_info", {{"proyecto", "Archivos"}});
    const fs::path indice = fs::u8path(d["rutaMemory"].get<std::string>()) / "papelera" / "indice.json";
    std::ifstream f(indice);
    const json idx = json::parse(f);
    VERIFICAR_IGUAL(idx["entradas"][0]["path"].get<std::string>(), std::string("scripts/jugador.lua"));
    VERIFICAR_IGUAL(idx["entradas"][0]["kind"].get<std::string>(), std::string("archivo"));
    VERIFICAR(fs::exists(fs::u8path(d["rutaMemory"].get<std::string>()) / "papelera" /
                         fs::u8path(idx["entradas"][0]["stored"].get<std::string>())));
    textoError(s, "file_read", {{"proyecto", "Archivos"}, {"ruta", "scripts/jugador.lua"}});
}

PRUEBA(assets_generan_y_describen) {
    Servidor s;
    crear(s, "Assets");
    const json base = {{"proyecto", "Assets"}};
    auto con = [&](json extra) {
        json a = base;
        a.update(extra);
        return a;
    };
    json img = estructurado(s, "asset_image_create", con({{"ruta", "sprites/moneda"}, {"forma", "circle"}, {"color", "amarillo"}, {"ancho", 16}}));
    VERIFICAR_IGUAL(img["ruta"].get<std::string>(), std::string("sprites/moneda.png"));
    VERIFICAR_IGUAL(img["detalle"]["width"].get<int>(), 16);
    textoError(s, "asset_image_create", con({{"ruta", "sprites/moneda.png"}}));  // ya existe
    textoError(s, "asset_image_create", con({{"ruta", "sprites/otra.jpg"}}));    // extension equivocada
    textoError(s, "asset_image_create", con({{"ruta", "sprites/x.png"}, {"color", "colorinventado"}}));

    json tex = estructurado(s, "asset_texture_create", con({{"ruta", "texturas/ladrillo.png"}, {"patron", "brick"}, {"ancho", 64}}));
    VERIFICAR_IGUAL(tex["detalle"]["patron"].get<std::string>(), std::string("brick"));

    json snd = estructurado(s, "asset_sound_create", con({{"ruta", "sonidos/salto.wav"}, {"onda", "square"}, {"frecuencia", 300}, {"frecuenciaFinal", 900}, {"duracion", 0.15}}));
    VERIFICAR(snd["detalle"]["durationSeconds"].get<double>() > 0.1);

    json mus = estructurado(s, "asset_music_create",
                            con({{"ruta", "musica/tema"}, {"bpm", 120}, {"compases", 1},
                                 {"pistas", {{{"instrumento", "kick"}, {"patron", "x...x...x...x..."}},
                                             {{"instrumento", "bass"}, {"notas", {{{"paso", 0}, {"nota", "C2"}, {"duracion", 4}}, {{"paso", 8}, {"nota", 43}}}}}}}}));
    VERIFICAR(mus["detalle"]["duracionSegundos"].get<double>() > 1.5);
    VERIFICAR_IGUAL(mus["detalle"]["pistas"].get<int>(), 2);

    json obj = estructurado(s, "asset_mesh_create",
                            con({{"ruta", "modelos/mesa.obj"},
                                 {"partes", {{{"primitiva", "box"}, {"posicion", {0, 1, 0}}, {"tamano", {2, 0.1, 1}}},
                                             {{"primitiva", "cylinder"}, {"posicion", {0.9, 0.5, 0.4}}, {"tamano", {0.1, 1, 0.1}}}}}}));
    VERIFICAR(obj["detalle"]["vertices"].get<int>() > 8);
    VERIFICAR(obj["detalle"]["caras"].get<int>() > 0);

    json info = estructurado(s, "asset_info", con({{"ruta", "sonidos/salto.wav"}}));
    VERIFICAR_IGUAL(info["tipo"].get<std::string>(), std::string("audio"));
    info = estructurado(s, "asset_info", con({{"ruta", "modelos/mesa.obj"}}));
    VERIFICAR_IGUAL(info["tipo"].get<std::string>(), std::string("modelo"));

    // Los assets creados devuelven un resource_link que se puede leer.
    const json r = pruebas::herramienta(s, "asset_image_create", con({{"ruta", "sprites/b.png"}, {"ancho", 8}}));
    VERIFICAR(r["content"].size() == 2 && r["content"][1]["type"] == "resource_link");
    const json leido = pruebas::moderna(s, "resources/read", {{"uri", r["content"][1]["uri"]}});
    VERIFICAR_IGUAL(leido["result"]["contents"][0]["mimeType"].get<std::string>(), std::string("image/png"));
    VERIFICAR(texto::base64Decodificar(leido["result"]["contents"][0]["blob"].get<std::string>())->substr(1, 3) == "PNG");
}

PRUEBA(diagnosticos_vacios_y_filtros) {
    Servidor s;
    crear(s, "Diag");
    json d = estructurado(s, "diagnostics_read", {{"proyecto", "Diag"}, {"nivelMinimo", "error"}});
    VERIFICAR_IGUAL(d["total"].get<int>(), 0);
    VERIFICAR(d["eventos"].empty());
    textoError(s, "diagnostics_read", {{"proyecto", "Diag"}, {"nivelMinimo", "grave"}});
    json c = estructurado(s, "diagnostics_clear", {{"proyecto", "Diag"}});
    VERIFICAR(c.contains("borrados"));
}

PRUEBA(recursos_listar_leer_y_no_encontrado) {
    Servidor s;
    crear(s, "Con Espacio");
    json lista = pruebas::moderna(s, "resources/list")["result"];
    VERIFICAR_IGUAL(lista["cacheScope"].get<std::string>(), std::string("private"));
    bool visto = false;
    for (const auto& r : lista["resources"]) visto |= r["uri"] == "funshi://proyecto/Con%20Espacio";
    VERIFICAR(visto);

    json p = pruebas::moderna(s, "resources/read", {{"uri", "funshi://proyecto/Con%20Espacio"}})["result"];
    VERIFICAR_IGUAL(json::parse(p["contents"][0]["text"].get<std::string>())["nombre"].get<std::string>(),
                    std::string("Con Espacio"));
    VERIFICAR(p.contains("ttlMs"));

    json t = pruebas::moderna(s, "resources/templates/list")["result"]["resourceTemplates"];
    VERIFICAR(t.size() == 5);

    estructurado(s, "file_write", {{"proyecto", "Con Espacio"}, {"ruta", "a b/hola.txt"}, {"contenido", "hola"}});
    json a = pruebas::moderna(s, "resources/read", {{"uri", "funshi://proyecto/Con%20Espacio/archivo/a%20b/hola.txt"}})["result"];
    VERIFICAR_IGUAL(a["contents"][0]["text"].get<std::string>(), std::string("hola"));

    // No encontrado: -32602 en la era moderna, -32002 con initialize.
    json e = pruebas::moderna(s, "resources/read", {{"uri", "funshi://proyecto/Nada"}});
    VERIFICAR_IGUAL(e["error"]["code"].get<int>(), codigos::kParametrosInvalidos);
    VERIFICAR_IGUAL(e["error"]["data"]["uri"].get<std::string>(), std::string("funshi://proyecto/Nada"));
    EstadoConexion legacy;
    pruebas::solicitud(s, legacy, "initialize", {{"protocolVersion", "2025-11-25"}});
    e = pruebas::solicitud(s, legacy, "resources/read", {{"uri", "funshi://proyecto/Nada"}});
    VERIFICAR_IGUAL(e["error"]["code"].get<int>(), codigos::kRecursoNoEncontradoLegacy);
    // Recorrido de carpetas por URI.
    e = pruebas::moderna(s, "resources/read", {{"uri", "funshi://proyecto/Con%20Espacio/archivo/..%2F..%2Fx"}});
    VERIFICAR(e.contains("error"));
}

PRUEBA(prompts_listar_y_obtener) {
    Servidor s;
    crear(s, "PromptJuego");
    json l = pruebas::moderna(s, "prompts/list")["result"]["prompts"];
    VERIFICAR_IGUAL(l.size(), static_cast<std::size_t>(2));
    json g = pruebas::moderna(s, "prompts/get", {{"name", "crear_juego"}, {"arguments", {{"nombre", "Naves"}, {"idea", "naves en el espacio"}}}});
    VERIFICAR(g["result"]["messages"][0]["content"]["text"].get<std::string>().find("Naves") != std::string::npos);
    g = pruebas::moderna(s, "prompts/get", {{"name", "revisar_errores"}, {"arguments", {{"proyecto", "PromptJuego"}}}});
    VERIFICAR(g["result"]["messages"][1]["content"]["type"] == "resource");
    VERIFICAR_IGUAL(pruebas::moderna(s, "prompts/get", {{"name", "crear_juego"}})["error"]["code"].get<int>(),
                    codigos::kParametrosInvalidos);
    VERIFICAR_IGUAL(pruebas::moderna(s, "prompts/get", {{"name", "nada"}})["error"]["code"].get<int>(),
                    codigos::kParametrosInvalidos);
}

PRUEBA(logs_tail_filtra_por_modulo) {
    Servidor s;
    const json eco = estructurado(s, "ecosystem_info", json::object());
    const fs::path logsDir = fs::u8path(eco["carpetaDatos"].get<std::string>()) / "logs";
    fs::create_directories(logsDir);
    const fs::path logFile = logsDir / "FunshiEngineGL_2026-12-18_000001.log";
    {
        std::ofstream f(logFile);
        f << "[Audio] listo\n";
        f << "[escena] escena cargada\n";
        f << "[script] compilado ok\n";
        f << "[escena] escena guardada\n";
    }
    const json r = estructurado(s, "logs_tail", {{"lineas", 10}, {"modulo", "escena"}});
    VERIFICAR(r["existe"].get<bool>());
    VERIFICAR_IGUAL(r["total"].get<int>(), 2);
    fs::remove(logFile);
}

PRUEBA(project_save_user_memory_y_solo_lectura) {
    Servidor s;
    crear(s, "JuegoGuardado");

    // 1. Por defecto ambito = "user" (respeta FUNSHI_SAVE_DIR fijado en pruebas).
    const json wUser = estructurado(
        s, "project_save_set",
        {{"proyecto", "JuegoGuardado"},
         {"archivo", "progreso.json"},
         {"contenido", {{"puntos", 420}, {"nivel", 3}}}});
    VERIFICAR_IGUAL(wUser["ambito"].get<std::string>(), std::string("user"));
    VERIFICAR(wUser["bytes"].get<int>() > 0);

    const json gUser = estructurado(
        s, "project_save_get",
        {{"proyecto", "JuegoGuardado"}, {"archivo", "progreso.json"}});
    VERIFICAR(gUser["existe"].get<bool>());
    VERIFICAR_IGUAL(gUser["json"]["puntos"].get<int>(), 420);
    VERIFICAR_IGUAL(gUser["ambito"].get<std::string>(), std::string("user"));

    const json lUser = estructurado(s, "project_save_get", {{"proyecto", "JuegoGuardado"}});
    VERIFICAR(lUser["existe"].get<bool>());
    VERIFICAR_IGUAL(lUser["archivos"].size(), static_cast<std::size_t>(1));
    VERIFICAR_IGUAL(lUser["archivos"][0].get<std::string>(), std::string("progreso.json"));

    // 2. Ambito "memory" queda aislado en Memory/Saves y no ve archivos de "user".
    const json gMemVacio = estructurado(
        s, "project_save_get",
        {{"proyecto", "JuegoGuardado"}, {"ambito", "memory"}, {"archivo", "progreso.json"}});
    VERIFICAR(!gMemVacio["existe"].get<bool>());
    VERIFICAR_IGUAL(gMemVacio["ambito"].get<std::string>(), std::string("memory"));

    estructurado(s, "project_save_set",
                 {{"proyecto", "JuegoGuardado"},
                  {"ambito", "memory"},
                  {"archivo", "legacy.txt"},
                  {"contenido", "hola=1\n"}});
    const json gMem = estructurado(
        s, "project_save_get",
        {{"proyecto", "JuegoGuardado"}, {"ambito", "memory"}, {"archivo", "legacy.txt"}});
    VERIFICAR(gMem["existe"].get<bool>());
    VERIFICAR_IGUAL(gMem["contenido"].get<std::string>(), std::string("hola=1\n"));
    VERIFICAR(gMem["json"].is_null());

    // 3. Path traversal rechazado.
    textoError(s, "project_save_get",
               {{"proyecto", "JuegoGuardado"}, {"archivo", "../escape.json"}});
    textoError(s, "project_save_set",
               {{"proyecto", "JuegoGuardado"}, {"archivo", "../escape.json"}, {"contenido", "x"}});

    // 4. Clear idempotente.
    const json c1 = estructurado(
        s, "project_save_clear",
        {{"proyecto", "JuegoGuardado"}, {"archivo", "progreso.json"}});
    VERIFICAR_IGUAL(c1["eliminados"].get<int>(), 1);
    const json c2 = estructurado(
        s, "project_save_clear",
        {{"proyecto", "JuegoGuardado"}, {"archivo", "progreso.json"}});
    VERIFICAR_IGUAL(c2["eliminados"].get<int>(), 0);

    // 5. En modo solo lectura solo project_save_get es visible.
    Servidor lector(OpcionesServidor{true});
    const json tools = pruebas::moderna(lector, "tools/list")["result"]["tools"];
    bool vioGet = false, vioSet = false, vioClear = false;
    for (const auto& t : tools) {
        const std::string n = t["name"].get<std::string>();
        if (n == "project_save_get") vioGet = true;
        if (n == "project_save_set") vioSet = true;
        if (n == "project_save_clear") vioClear = true;
    }
    VERIFICAR(vioGet && !vioSet && !vioClear);
}
