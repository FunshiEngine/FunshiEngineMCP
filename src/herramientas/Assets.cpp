// Herramientas de assets: generan y describen archivos con FunshiEngineAssets,
// la misma biblioteca que usan la CLI y el motor. Lo generado queda dentro de
// src<Nombre> y el editor lo ve como cualquier otro asset del proyecto.
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <system_error>

#include "funshi_assets/FunshiAssets.h"
#include "herramientas/Comun.h"
#include "util/Rutas.h"
#include "util/Texto.h"

namespace funshi::mcp {

using namespace comun;
namespace assets = funshi::assets;

namespace {

json propiedadSalida(const std::string& extension, const std::string& ejemplo) {
    return {{"type", "string"},
            {"minLength", 1},
            {"description", "Ruta del archivo a crear, relativa a src<Nombre>, por ejemplo '" + ejemplo +
                                "'. Si no tiene extension se agrega " + extension + "."}};
}

json propiedadSobrescribir() {
    return {{"type", "boolean"}, {"description", "Reemplazar el archivo si ya existe. Por defecto false."}};
}

json propiedadColor(const std::string& descripcion) {
    return {{"type", {"string", "array"}},
            {"items", {{"type", "number"}, {"minimum", 0}}},
            {"minItems", 3},
            {"maxItems", 4},
            {"description", descripcion +
                                " Nombre (rojo, verde, azul, amarillo, naranja, blanco, negro, gris, cian, "
                                "magenta, violeta, marron, transparente; tambien en ingles) o [r, g, b] / "
                                "[r, g, b, a] de 0 a 1 (o de 0 a 255)."}};
}

json salidaCreado() {
    return esquemaSalida({{"ruta", {{"type", "string"}}},
                          {"uri", {{"type", "string"}}},
                          {"bytes", {{"type", "integer"}}},
                          {"detalle", {{"type", {"object", "null"}}}}},
                         {"ruta", "uri", "bytes"});
}

// Ruta final del asset: agrega la extension si falta y rechaza otra extension.
fs::path destinoAsset(const Proyecto& p, const json& a, const std::string& extension) {
    std::string rel = a["ruta"].get<std::string>();
    const std::string ext = texto::minusculas(rutas::desdeUtf8(rel).extension().string());
    if (ext.empty()) {
        rel += extension;
    } else if (ext != extension) {
        throw ErrorHerramienta("La ruta '" + rel + "' tiene extension " + ext + ", pero este asset se guarda como " +
                               extension);
    }
    fs::path destino;
    std::string error;
    if (!rutas::resolverDentro(carpetaSrc(p), rel, destino, error)) throw ErrorHerramienta(error);
    std::error_code ec;
    if (fs::is_directory(destino, ec)) throw ErrorHerramienta("'" + rel + "' es una carpeta");
    if (fs::exists(destino, ec) && !a.value("sobrescribir", false)) {
        throw ErrorHerramienta("Ya existe '" + rel + "'. Usa sobrescribir=true para reemplazarlo.");
    }
    fs::create_directories(destino.parent_path(), ec);
    return destino;
}

assets::ColorRgba color(const json& a, const char* clave, assets::ColorRgba porDefecto) {
    if (!a.contains(clave)) return porDefecto;
    assets::ColorRgba c;
    if (!assets::colorDesdeJson(a[clave], c)) {
        throw ErrorHerramienta(std::string("El color '") + clave + "' no es valido: " + a[clave].dump());
    }
    return c;
}

ResultadoHerramienta creado(const Proyecto& p, const fs::path& destino, json detalle) {
    std::error_code ec;
    const std::string rel = rutas::relativa(carpetaSrc(p), destino);
    return ResultadoHerramienta{{{"ruta", rel},
                                 {"uri", uriArchivo(p.nombre, rel)},
                                 {"bytes", fs::file_size(destino, ec)},
                                 {"detalle", std::move(detalle)}},
                                {enlaceArchivo(p.nombre, carpetaSrc(p), destino)}};
}

json describirObj(const fs::path& ruta) {
    std::ifstream f(ruta);
    std::size_t vertices = 0, caras = 0, uvs = 0, normales = 0, grupos = 0;
    double minimo[3] = {std::numeric_limits<double>::max(), std::numeric_limits<double>::max(),
                        std::numeric_limits<double>::max()};
    double maximo[3] = {std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest(),
                        std::numeric_limits<double>::lowest()};
    std::string linea;
    while (std::getline(f, linea)) {
        if (texto::empiezaCon(linea, "v ")) {
            ++vertices;
            std::istringstream in(linea.substr(2));
            double v[3] = {0, 0, 0};
            in >> v[0] >> v[1] >> v[2];
            for (int i = 0; i < 3; ++i) {
                minimo[i] = std::min(minimo[i], v[i]);
                maximo[i] = std::max(maximo[i], v[i]);
            }
        } else if (texto::empiezaCon(linea, "vt ")) {
            ++uvs;
        } else if (texto::empiezaCon(linea, "vn ")) {
            ++normales;
        } else if (texto::empiezaCon(linea, "f ")) {
            ++caras;
        } else if (texto::empiezaCon(linea, "g ") || texto::empiezaCon(linea, "o ") ||
                   texto::empiezaCon(linea, "usemtl ")) {
            ++grupos;
        }
    }
    json d = {{"vertices", vertices}, {"caras", caras}, {"uvs", uvs}, {"normales", normales}, {"grupos", grupos}};
    if (vertices > 0) {
        d["caja"] = {{"min", {minimo[0], minimo[1], minimo[2]}},
                     {"max", {maximo[0], maximo[1], maximo[2]}},
                     {"tamano", {maximo[0] - minimo[0], maximo[1] - minimo[1], maximo[2] - minimo[2]}}};
    }
    return d;
}

}  // namespace

void registrarAssets(Catalogo& c) {
    c.agregar({
        "asset_image_create",
        "Crear imagen (sprite)",
        "Genera un PNG RGBA con una forma simple de un color sobre un fondo: rectangulo, circulo, "
        "triangulo, marco, pacman o anillo. Sirve para sprites de prueba, iconos, particulas o "
        "placeholders de UI. Devuelve la ruta creada y una descripcion de la imagen (tamano, colores, "
        "vista previa en texto).",
        esquemaObjeto(
            {{"proyecto", propiedadProyecto()},
             {"ruta", propiedadSalida(".png", "sprites/moneda.png")},
             {"forma",
              {{"type", "string"},
               {"enum", {"rect", "circle", "triangle", "frame", "pacman", "ring"}},
               {"description", "Forma a dibujar. Por defecto rect."}}},
             {"ancho", {{"type", "integer"}, {"minimum", 1}, {"maximum", 2048}, {"description", "Ancho en pixeles. Por defecto 32."}}},
             {"alto", {{"type", "integer"}, {"minimum", 1}, {"maximum", 2048}, {"description", "Alto en pixeles. Por defecto igual al ancho."}}},
             {"color", propiedadColor("Color de la forma. Por defecto blanco.")},
             {"fondo", propiedadColor("Color de fondo. Por defecto transparente.")},
             {"bordePx",
              {{"type", "integer"},
               {"minimum", 0},
               {"maximum", 1024},
               {"description", "Grosor del borde para frame y ring. 0: automatico."}}},
             {"sobrescribir", propiedadSobrescribir()}},
            {"proyecto", "ruta"}),
        salidaCreado(),
        false, true, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const fs::path destino = destinoAsset(p, a, ".png");
            assets::FormaImagen forma = assets::FormaImagen::Rectangulo;
            assets::formaDesdeTexto(a.value("forma", std::string("rect")), forma);
            const int ancho = a.value("ancho", 32);
            const int alto = a.value("alto", ancho);
            assets::OpcionesFormaImagen opciones;
            opciones.bordePx = a.value("bordePx", 0);
            std::string error;
            if (!assets::crearImagen(destino, ancho, alto, forma, color(a, "color", {1, 1, 1, 1}),
                                     color(a, "fondo", {0, 0, 0, 0}), error, opciones)) {
                throw ErrorHerramienta("No se pudo crear la imagen: " + error);
            }
            return creado(p, destino, assets::describirImagen(destino, error));
        },
    });

    c.agregar({
        "asset_texture_create",
        "Crear textura procedural",
        "Genera una textura difusa procedural en PNG (arenisca, ladrillo, caja de madera, concreto, "
        "metal, rejilla, camuflaje...) para usar como material de un modelo o del terreno. La misma "
        "semilla da siempre la misma textura. Devuelve la ruta creada y una descripcion de la imagen.",
        esquemaObjeto(
            {{"proyecto", propiedadProyecto()},
             {"ruta", propiedadSalida(".png", "texturas/ladrillo.png")},
             {"patron",
              {{"type", "string"},
               {"enum", {"sandstone", "brick", "wood_crate", "concrete", "metal", "bombsite_a", "bombsite_b", "grid", "camo"}},
               {"description", "Patron de la textura. Por defecto sandstone."}}},
             {"ancho", {{"type", "integer"}, {"minimum", 1}, {"maximum", 2048}, {"description", "Ancho en pixeles. Por defecto 256."}}},
             {"alto", {{"type", "integer"}, {"minimum", 1}, {"maximum", 2048}, {"description", "Alto en pixeles. Por defecto igual al ancho."}}},
             {"color", propiedadColor("Color base. Por defecto el del patron.")},
             {"colorAcento", propiedadColor("Color de detalles (juntas, vetas). Por defecto el base oscurecido.")},
             {"semilla", {{"type", "integer"}, {"minimum", 0}, {"maximum", 4294967295.0}, {"description", "Semilla del ruido. Por defecto 1337."}}},
             {"sobrescribir", propiedadSobrescribir()}},
            {"proyecto", "ruta"}),
        salidaCreado(),
        false, true, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const fs::path destino = destinoAsset(p, a, ".png");
            assets::PatronTextura patron = assets::PatronTextura::Arenisca;
            assets::patronDesdeTexto(a.value("patron", std::string("sandstone")), patron);
            const int ancho = a.value("ancho", 256);
            const int alto = a.value("alto", ancho);
            const auto base = color(a, "color", {0.76f, 0.67f, 0.52f, 1.0f});
            const auto acento = color(a, "colorAcento", {base.r * 0.65f, base.g * 0.65f, base.b * 0.65f, 1.0f});
            const auto semilla = static_cast<unsigned int>(a.value("semilla", 1337.0));
            std::string error;
            if (!assets::crearTexturaProcedural(destino, ancho, alto, patron, base, acento, error, semilla)) {
                throw ErrorHerramienta("No se pudo crear la textura: " + error);
            }
            json detalle = assets::describirImagen(destino, error);
            if (detalle.is_object()) detalle["patron"] = assets::nombrePatron(patron);
            return creado(p, destino, std::move(detalle));
        },
    });

    c.agregar({
        "asset_sound_create",
        "Crear efecto de sonido",
        "Sintetiza un efecto de sonido corto en WAV PCM de 16 bits: una onda (seno, cuadrada, "
        "triangular, sierra o ruido) con barrido opcional de frecuencia. Ejemplos: salto (square, "
        "300 a 900 Hz, 0.15 s), moneda (square, 900 a 1800 Hz, 0.1 s), explosion (noise, 0.6 s). "
        "Devuelve la ruta creada y la duracion y formato del audio.",
        esquemaObjeto(
            {{"proyecto", propiedadProyecto()},
             {"ruta", propiedadSalida(".wav", "sonidos/salto.wav")},
             {"onda",
              {{"type", "string"},
               {"enum", {"sine", "square", "triangle", "saw", "noise"}},
               {"description", "Forma de onda. Por defecto sine."}}},
             {"frecuencia", {{"type", "number"}, {"minimum", 20}, {"maximum", 20000}, {"description", "Frecuencia inicial en Hz. Por defecto 440."}}},
             {"frecuenciaFinal", {{"type", "number"}, {"minimum", 0}, {"maximum", 20000}, {"description", "Frecuencia final en Hz para un barrido. 0: sin barrido."}}},
             {"duracion", {{"type", "number"}, {"minimum", 0.01}, {"maximum", 30}, {"description", "Duracion en segundos. Por defecto 0.2."}}},
             {"volumen", {{"type", "number"}, {"minimum", 0}, {"maximum", 1}, {"description", "Volumen de 0 a 1. Por defecto 0.6."}}},
             {"muestrasPorSegundo", {{"type", "integer"}, {"minimum", 8000}, {"maximum", 96000}, {"description", "Frecuencia de muestreo. Por defecto 22050."}}},
             {"sobrescribir", propiedadSobrescribir()}},
            {"proyecto", "ruta"}),
        salidaCreado(),
        false, true, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const fs::path destino = destinoAsset(p, a, ".wav");
            assets::ParametrosSonido s;
            assets::ondaDesdeTexto(a.value("onda", std::string("sine")), s.onda);
            s.frecuencia = a.value("frecuencia", 440.0);
            s.frecuenciaFinal = a.value("frecuenciaFinal", 0.0);
            s.duracion = a.value("duracion", 0.2);
            s.volumen = a.value("volumen", 0.6);
            s.muestrasPorSegundo = a.value("muestrasPorSegundo", 22050);
            std::string error;
            if (!assets::crearSonido(destino, s, error)) throw ErrorHerramienta("No se pudo crear el sonido: " + error);
            return creado(p, destino, assets::describirSonido(destino, error));
        },
    });

    const json nota = {
        {"type", "object"},
        {"properties",
         {{"paso", {{"type", "integer"}, {"minimum", 0}, {"description", "Paso donde empieza (16 pasos por compas)."}}},
          {"nota", {{"type", {"string", "integer"}}, {"description", "Nota como 'C4', 'F#3', 'Bb2' o numero MIDI (60 = C4)."}}},
          {"duracion", {{"type", "number"}, {"minimum", 0.25}, {"description", "Duracion en pasos. Por defecto 2."}}},
          {"intensidad", {{"type", "number"}, {"minimum", 0.05}, {"maximum", 1.2}, {"description", "Intensidad. Por defecto 0.85."}}}}},
        {"required", {"paso", "nota"}},
        {"additionalProperties", false}};
    const json pista = {
        {"type", "object"},
        {"properties",
         {{"instrumento",
           {{"type", "string"},
            {"enum", {"kick", "snare", "hihat", "bass", "guitar", "synth_lead", "pad", "brass", "piano", "bell"}}}},
          {"volumen", {{"type", "number"}, {"minimum", 0}, {"maximum", 1.5}, {"description", "Volumen de la pista. Por defecto 0.55."}}},
          {"patron",
           {{"type", "string"},
            {"maxLength", 1024},
            {"description", "Ritmo paso a paso: 'x' golpe, 'X' golpe fuerte, '.' silencio. Se repite. Ej: 'x...x...x...x...'."}}},
          {"notas", {{"type", "array"}, {"maxItems", 2048}, {"items", nota}}},
          {"repetirCada", {{"type", "integer"}, {"minimum", 0}, {"description", "Repite las notas cada N pasos. 0: no repite."}}}}},
        {"required", {"instrumento"}},
        {"additionalProperties", false}};

    c.agregar({
        "asset_music_create",
        "Crear musica",
        "Compone y sintetiza una pista musical en WAV con un secuenciador por pasos (16 pasos por "
        "compas). Cada pista es un instrumento (kick, snare, hihat, bass, guitar, synth_lead, pad, "
        "brass, piano, bell) con un patron ritmico ('x...x...') y/o notas con paso, nota y duracion. "
        "Devuelve la ruta creada, la duracion en segundos y cuantas notas tiene.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"ruta", propiedadSalida(".wav", "musica/nivel1.wav")},
                       {"bpm", {{"type", "number"}, {"minimum", 40}, {"maximum", 240}, {"description", "Tempo. Por defecto 120."}}},
                       {"compases", {{"type", "integer"}, {"minimum", 1}, {"maximum", 64}, {"description", "Cantidad de compases. Por defecto lo que ocupen patrones y notas."}}},
                       {"pistas", {{"type", "array"}, {"minItems", 1}, {"maxItems", 16}, {"items", pista}}},
                       {"sobrescribir", propiedadSobrescribir()}},
                      {"proyecto", "ruta", "pistas"}),
        salidaCreado(),
        false, true, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const fs::path destino = destinoAsset(p, a, ".wav");
            json spec = {{"bpm", a.value("bpm", 120.0)}, {"tracks", json::array()}};
            if (a.contains("compases")) spec["bars"] = a["compases"];
            for (const auto& t : a["pistas"]) {
                json track = {{"instrument", t["instrumento"]}, {"volume", t.value("volumen", 0.55)}};
                if (t.contains("patron")) track["pattern"] = t["patron"];
                if (t.contains("repetirCada")) track["repeatSteps"] = t["repetirCada"];
                if (t.contains("notas")) {
                    json notas = json::array();
                    for (const auto& n : t["notas"]) {
                        notas.push_back({{"step", n["paso"]},
                                         {"note", n["nota"]},
                                         {"len", n.value("duracion", 2.0)},
                                         {"vel", n.value("intensidad", 0.85)}});
                    }
                    track["notes"] = std::move(notas);
                }
                spec["tracks"].push_back(std::move(track));
            }
            assets::ResumenMusicaGenerada resumen;
            std::string error;
            if (!assets::crearMusicaWav(destino, spec, resumen, error)) {
                throw ErrorHerramienta("No se pudo crear la musica: " + error);
            }
            return creado(p, destino,
                          {{"duracionSegundos", resumen.duracionSegundos},
                           {"muestrasPorSegundo", resumen.sampleRate},
                           {"pistas", resumen.pistas},
                           {"notas", resumen.notas}});
        },
    });

    const json vec3 = {{"type", "array"}, {"items", {{"type", "number"}}}, {"minItems", 3}, {"maxItems", 3}};
    auto vec3Con = [&](const std::string& descripcion) {
        json v = vec3;
        v["description"] = descripcion;
        return v;
    };
    const json parte = {
        {"type", "object"},
        {"properties",
         {{"primitiva",
           {{"type", "string"},
            {"enum", {"box", "tapered_box", "ramp", "cylinder", "frustum", "cone", "dome", "sphere", "capsule", "arch"}},
            {"description", "Forma de la parte."}}},
          {"posicion", vec3Con("Centro [x, y, z] en unidades del mundo. Por defecto [0, 0, 0].")},
          {"rotacion", vec3Con("Rotacion [x, y, z] en grados. Por defecto [0, 0, 0].")},
          {"tamano", vec3Con("Tamano [x, y, z] en unidades del mundo. Por defecto [1, 1, 1].")},
          {"segmentos", {{"type", "integer"}, {"minimum", 3}, {"maximum", 128}, {"description", "Segmentos de las formas redondas. Por defecto 16."}}},
          {"material", {{"type", "string"}, {"description", "Nombre de material (usemtl) para esta parte."}}}}},
        {"required", {"primitiva"}},
        {"additionalProperties", false}};

    c.agregar({
        "asset_mesh_create",
        "Crear modelo 3D",
        "Genera un modelo 3D .obj (con UVs y normales) a partir de una o mas partes primitivas "
        "(caja, rampa, cilindro, cono, cupula, esfera, capsula, arco...), cada una con posicion, "
        "rotacion y tamano. Juntando partes se arman objetos simples: una mesa, una casa, un arbol, "
        "un personaje de bloques. Devuelve la ruta creada y cuantos vertices y caras tiene.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"ruta", propiedadSalida(".obj", "modelos/mesa.obj")},
                       {"partes", {{"type", "array"}, {"minItems", 1}, {"maxItems", 64}, {"items", parte}}},
                       {"sobrescribir", propiedadSobrescribir()}},
                      {"proyecto", "ruta", "partes"}),
        salidaCreado(),
        false, true, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const fs::path destino = destinoAsset(p, a, ".obj");
            json spec = {{"parts", json::array()}};
            for (const auto& parteIn : a["partes"]) {
                json pieza = {{"primitive", parteIn["primitiva"]}};
                if (parteIn.contains("posicion")) pieza["pos"] = parteIn["posicion"];
                if (parteIn.contains("rotacion")) pieza["rot"] = parteIn["rotacion"];
                if (parteIn.contains("tamano")) pieza["size"] = parteIn["tamano"];
                if (parteIn.contains("segmentos")) pieza["segments"] = parteIn["segmentos"];
                if (parteIn.contains("material")) pieza["material"] = parteIn["material"];
                spec["parts"].push_back(std::move(pieza));
            }
            assets::ResumenMallaGenerada resumen;
            std::string error;
            if (!assets::crearMallaObj(destino, spec, resumen, error)) {
                throw ErrorHerramienta("No se pudo crear el modelo: " + error);
            }
            return creado(p, destino, describirObj(destino));
        },
    });

    c.agregar({
        "asset_info",
        "Describir asset",
        "Describe un asset del proyecto segun su tipo: imagenes (tamano, canales, colores "
        "dominantes, zona opaca y una vista previa en texto), audio WAV (duracion, canales, "
        "muestreo), modelos .obj (vertices, caras, caja envolvente) y terrenos .ftern "
        "(resolucion, alturas, capas). Para otros archivos devuelve tamano y tipo. No modifica nada.",
        esquemaObjeto({{"proyecto", propiedadProyecto()},
                       {"ruta", {{"type", "string"}, {"minLength", 1}, {"description", "Ruta relativa a src<Nombre>."}}}},
                      {"proyecto", "ruta"}),
        esquemaSalida({{"ruta", {{"type", "string"}}},
                       {"tipo", {{"type", "string"}}},
                       {"mime", {{"type", "string"}}},
                       {"bytes", {{"type", "integer"}}},
                       {"detalle", {{"type", {"object", "null"}}}}},
                      {"ruta", "tipo", "mime", "bytes"}),
        true, false, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const std::string rel = a["ruta"].get<std::string>();
            fs::path ruta;
            std::string error;
            if (!rutas::resolverDentro(carpetaSrc(p), rel, ruta, error)) throw ErrorHerramienta(error);
            std::error_code ec;
            if (!fs::is_regular_file(ruta, ec)) throw ErrorHerramienta("No existe el archivo '" + rel + "'");
            const std::string ext = texto::minusculas(ruta.extension().string());
            json detalle = nullptr;
            if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga") {
                detalle = assets::describirImagen(ruta, error);
            } else if (ext == ".wav") {
                detalle = assets::describirSonido(ruta, error);
            } else if (ext == ".obj") {
                detalle = describirObj(ruta);
            } else if (ext == ".ftern") {
                detalle = assets::describirTerreno(ruta, error);
            }
            if (detalle.is_null() && !error.empty()) throw ErrorHerramienta("No se pudo leer '" + rel + "': " + error);
            return ResultadoHerramienta{{{"ruta", rutas::relativa(carpetaSrc(p), ruta)},
                                         {"tipo", tipoAsset(ruta)},
                                         {"mime", rutas::mimePorExtension(ruta)},
                                         {"bytes", fs::file_size(ruta, ec)},
                                         {"detalle", std::move(detalle)}},
                                        {}};
        },
    });
}

}  // namespace funshi::mcp
