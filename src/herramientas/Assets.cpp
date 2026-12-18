// Herramientas de assets: generan y describen archivos con FunshiEngineAssets,
// la misma biblioteca que usan la CLI y el motor. Lo generado queda dentro de
// src<Nombre> y el editor lo ve como cualquier otro asset del proyecto.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <system_error>
#include <vector>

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

struct InfoWavMcp {
    std::string formato;
    std::uint16_t canales = 0;
    std::uint32_t sampleRate = 0;
    std::uint16_t bitsPorMuestra = 0;
    std::size_t frames = 0;
    double duracion = 0.0;
    double pico = 0.0;
    double picoDbfs = -120.0;
    double rmsDbfs = -120.0;
    bool clipping = false;
    std::size_t bytes = 0;
};

bool analizarWavMcp(const std::vector<std::uint8_t>& bytes, InfoWavMcp& out, std::string& error) {
    out = {};
    out.bytes = bytes.size();
    auto u16 = [&](std::size_t off) -> std::uint16_t {
        return static_cast<std::uint16_t>(bytes[off]) |
               static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[off + 1]) << 8);
    };
    auto u32 = [&](std::size_t off) -> std::uint32_t {
        return static_cast<std::uint32_t>(bytes[off]) |
               (static_cast<std::uint32_t>(bytes[off + 1]) << 8) |
               (static_cast<std::uint32_t>(bytes[off + 2]) << 16) |
               (static_cast<std::uint32_t>(bytes[off + 3]) << 24);
    };
    if (bytes.size() < 44 || std::memcmp(bytes.data(), "RIFF", 4) != 0 ||
        std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
        error = "Cabecera RIFF/WAVE ausente o invalida";
        return false;
    }
    bool tieneFmt = false;
    bool tieneData = false;
    std::uint16_t audioFormat = 0;
    std::size_t dataOffset = 0;
    std::size_t dataSize = 0;
    std::size_t pos = 12;
    while (pos + 8 <= bytes.size()) {
        const std::uint32_t chunkSize = u32(pos + 4);
        const std::size_t body = pos + 8;
        if (std::memcmp(bytes.data() + pos, "fmt ", 4) == 0 && body + 16 <= bytes.size()) {
            audioFormat = u16(body);
            out.canales = u16(body + 2);
            out.sampleRate = u32(body + 4);
            out.bitsPorMuestra = u16(body + 14);
            tieneFmt = true;
        } else if (std::memcmp(bytes.data() + pos, "data", 4) == 0) {
            dataOffset = body;
            dataSize = (std::min)(static_cast<std::size_t>(chunkSize), bytes.size() - body);
            tieneData = true;
        }
        const std::size_t salto = static_cast<std::size_t>(chunkSize) + (chunkSize & 1u);
        if (salto > bytes.size() - body) break;
        pos = body + salto;
    }
    if (!tieneFmt || !tieneData || out.canales == 0 || out.sampleRate == 0 ||
        out.bitsPorMuestra == 0) {
        error = "Cabecera WAV incompleta o invalida";
        return false;
    }

    const std::size_t bytesPorMuestra = out.bitsPorMuestra / 8;
    const std::size_t bytesPorFrame = bytesPorMuestra * out.canales;
    out.frames = (bytesPorFrame > 0) ? (dataSize / bytesPorFrame) : 0;
    out.duracion = static_cast<double>(out.frames) / static_cast<double>(out.sampleRate);

    double sumaCuadrados = 0.0;
    std::size_t muestras = 0;
    if ((audioFormat == 1 && (out.bitsPorMuestra == 8 || out.bitsPorMuestra == 16 ||
                              out.bitsPorMuestra == 24 || out.bitsPorMuestra == 32)) ||
        (audioFormat == 3 && out.bitsPorMuestra == 32)) {
        const std::size_t total = (bytesPorMuestra > 0) ? (dataSize / bytesPorMuestra) : 0;
        for (std::size_t i = 0; i < total; ++i) {
            const std::size_t off = dataOffset + i * bytesPorMuestra;
            if (off + bytesPorMuestra > bytes.size()) break;
            double v = 0.0;
            if (audioFormat == 3 && out.bitsPorMuestra == 32) {
                float f = 0.0f;
                std::memcpy(&f, bytes.data() + off, 4);
                v = static_cast<double>(f);
            } else if (out.bitsPorMuestra == 8) {
                v = (static_cast<int>(bytes[off]) - 128) / 128.0;
            } else if (out.bitsPorMuestra == 16) {
                v = static_cast<double>(static_cast<std::int16_t>(u16(off))) / 32768.0;
            } else if (out.bitsPorMuestra == 24) {
                std::int32_t s = static_cast<std::int32_t>(bytes[off]) |
                                 (static_cast<std::int32_t>(bytes[off + 1]) << 8) |
                                 (static_cast<std::int32_t>(bytes[off + 2]) << 16);
                if (s & 0x800000) s |= ~0xFFFFFF;
                v = static_cast<double>(s) / 8388608.0;
            } else if (out.bitsPorMuestra == 32) {
                v = static_cast<double>(static_cast<std::int32_t>(u32(off))) / 2147483648.0;
            }
            const double av = std::fabs(v);
            if (av > out.pico) out.pico = av;
            if (av >= 0.999) out.clipping = true;
            sumaCuadrados += v * v;
            ++muestras;
        }
    }
    const double rms = (muestras > 0) ? std::sqrt(sumaCuadrados / static_cast<double>(muestras)) : 0.0;
    out.picoDbfs = (out.pico > 1e-9) ? (20.0 * std::log10(out.pico)) : -120.0;
    out.rmsDbfs = (rms > 1e-9) ? (20.0 * std::log10(rms)) : -120.0;
    out.formato = (audioFormat == 3) ? "IEEE_FLOAT" : (audioFormat == 1 ? "PCM" : "OTHER");
    return true;
}

bool validarCabeceraAudioComprimido(const std::string& ext, const std::vector<std::uint8_t>& bytes,
                                    std::string& formatoOut, std::uint32_t& sampleRateOut,
                                    std::uint16_t& canalesOut) {
    sampleRateOut = 0;
    canalesOut = 0;
    if (bytes.size() < 4) return false;
    if (ext == ".ogg") {
        formatoOut = "OGG";
        if (std::memcmp(bytes.data(), "OggS", 4) != 0) return false;
        for (std::size_t i = 0;
             i + 16 < (std::min)(bytes.size(), static_cast<std::size_t>(128)); ++i) {
            if (bytes[i] == 1 && std::memcmp(bytes.data() + i + 1, "vorbis", 6) == 0 &&
                i + 16 <= bytes.size()) {
                canalesOut = bytes[i + 11];
                sampleRateOut = static_cast<std::uint32_t>(bytes[i + 12]) |
                                (static_cast<std::uint32_t>(bytes[i + 13]) << 8) |
                                (static_cast<std::uint32_t>(bytes[i + 14]) << 16) |
                                (static_cast<std::uint32_t>(bytes[i + 15]) << 24);
                break;
            }
        }
        return true;
    }
    if (ext == ".flac") {
        formatoOut = "FLAC";
        if (std::memcmp(bytes.data(), "fLaC", 4) != 0) return false;
        if (bytes.size() >= 26 && (bytes[4] & 0x7Fu) == 0) {
            const std::uint32_t packed = (static_cast<std::uint32_t>(bytes[18]) << 16) |
                                         (static_cast<std::uint32_t>(bytes[19]) << 8) |
                                         static_cast<std::uint32_t>(bytes[20]);
            sampleRateOut = (packed >> 4) & 0xFFFFFu;
            canalesOut = static_cast<std::uint16_t>(((packed >> 1) & 0x7u) + 1u);
        }
        return true;
    }
    if (ext == ".mp3") {
        formatoOut = "MP3";
        if (std::memcmp(bytes.data(), "ID3", 3) == 0) return true;
        return bytes[0] == 0xFF && (bytes[1] & 0xE0u) == 0xE0u;
    }
    return false;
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

    c.agregar({
        "asset_audio_audit",
        "Auditar audios del proyecto",
        "Escanea en lote todos los archivos de audio (.wav, .ogg, .mp3, .flac) en src<Nombre>/ "
        "(o una subcarpeta opcional), calculando duracion, sample rate, canales, pico dBFS, RMS "
        "dBFS y clipping en WAV y validando cabeceras en formatos comprimidos. No modifica nada.",
        esquemaObjeto(
            {{"proyecto", propiedadProyecto()},
             {"carpeta", {{"type", "string"}, {"description", "Subcarpeta opcional dentro de src<Nombre>."}}},
             {"duracionMinima", {{"type", "number"}, {"minimum", 0}, {"description", "Duracion minima en segundos (0.05 por defecto)."}}},
             {"picoMaximoDbfs", {{"type", "number"}, {"description", "Umbral superior de pico en dBFS (-0.1 por defecto)."}}},
             {"silencioDbfs", {{"type", "number"}, {"description", "Umbral RMS en dBFS para audio casi mudo (-60 por defecto)."}}}},
            {"proyecto"}),
        esquemaSalida({{"proyecto", {{"type", "string"}}},
                       {"escaneados", {{"type", "integer"}}},
                       {"valido", {{"type", "boolean"}}},
                       {"errores", {{"type", "integer"}}},
                       {"avisos", {{"type", "integer"}}},
                       {"archivos", {{"type", "array"}, {"items", {{"type", "object"}}}}},
                       {"problemas", {{"type", "array"}, {"items", {{"type", "object"}}}}}},
                      {"proyecto", "escaneados", "valido", "errores", "avisos", "archivos",
                       "problemas"}),
        true, false, true,
        [](const json& a) {
            const Proyecto p = requerirProyecto(a["proyecto"].get<std::string>());
            const double minDur = a.value("duracionMinima", 0.05);
            const double maxPico = a.value("picoMaximoDbfs", -0.1);
            const double silencio = a.value("silencioDbfs", -60.0);

            const fs::path srcDir = carpetaSrc(p);
            fs::path raiz = srcDir;
            if (a.contains("carpeta") && !a["carpeta"].get<std::string>().empty()) {
                std::string err;
                if (!rutas::resolverDentro(srcDir, a["carpeta"].get<std::string>(), raiz, err)) {
                    throw ErrorHerramienta("carpeta invalida: " + err);
                }
            }

            std::vector<fs::path> audios;
            std::error_code ec;
            if (fs::is_directory(raiz, ec) && !ec) {
                for (const auto& entry : fs::recursive_directory_iterator(raiz, ec)) {
                    if (ec) break;
                    if (!entry.is_regular_file(ec)) continue;
                    const std::string ext = texto::minusculas(entry.path().extension().string());
                    if (ext == ".wav" || ext == ".ogg" || ext == ".mp3" || ext == ".flac") {
                        audios.push_back(entry.path());
                    }
                }
            }
            std::sort(audios.begin(), audios.end());

            json archivos = json::array();
            json problemas = json::array();
            int errores = 0;
            int avisos = 0;

            auto emitir = [&](const std::string& sev, const std::string& cod,
                              const std::string& rel, const std::string& msg) {
                if (sev == "error") ++errores;
                else ++avisos;
                problemas.push_back({
                    {"severidad", sev},
                    {"codigo", cod},
                    {"ruta", rel},
                    {"mensaje", msg},
                });
            };

            for (const fs::path& abs : audios) {
                const std::string rel = rutas::relativa(srcDir, abs);
                const std::string ext = texto::minusculas(abs.extension().string());
                std::ifstream in(abs, std::ios::binary);
                if (!in) {
                    emitir("error", "read_failed", rel, "No se pudo abrir el archivo de audio");
                    archivos.push_back({{"ruta", rel}, {"valido", false}, {"error", "read_failed"}});
                    continue;
                }
                const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                                                      std::istreambuf_iterator<char>());
                if (ext == ".wav") {
                    InfoWavMcp info;
                    std::string errWav;
                    if (!analizarWavMcp(bytes, info, errWav)) {
                        emitir("error", "invalid_wav", rel, errWav);
                        archivos.push_back({{"ruta", rel},
                                            {"formato", "WAV"},
                                            {"bytes", bytes.size()},
                                            {"valido", false},
                                            {"error", errWav}});
                        continue;
                    }
                    json fileWarns = json::array();
                    if (info.clipping || info.picoDbfs > maxPico) {
                        emitir("warning", "clipping", rel,
                               "El audio satura o supera picoMaximoDbfs");
                        fileWarns.push_back("clipping");
                    }
                    if (info.duracion < minDur) {
                        emitir("warning", "too_short", rel,
                               "Duracion inferior a duracionMinima");
                        fileWarns.push_back("too_short");
                    }
                    if (info.rmsDbfs <= silencio) {
                        emitir("warning", "near_silent", rel,
                               "Nivel RMS inferior a silencioDbfs");
                        fileWarns.push_back("near_silent");
                    }
                    archivos.push_back({
                        {"ruta", rel},
                        {"formato", info.formato},
                        {"canales", info.canales},
                        {"sampleRate", info.sampleRate},
                        {"bitsPorMuestra", info.bitsPorMuestra},
                        {"duracionSegundos", info.duracion},
                        {"picoDbfs", info.picoDbfs},
                        {"rmsDbfs", info.rmsDbfs},
                        {"clipping", info.clipping},
                        {"bytes", info.bytes},
                        {"valido", true},
                        {"avisos", std::move(fileWarns)},
                    });
                } else {
                    std::string fmt;
                    std::uint32_t sr = 0;
                    std::uint16_t ch = 0;
                    const bool okHdr = validarCabeceraAudioComprimido(ext, bytes, fmt, sr, ch);
                    if (!okHdr) {
                        emitir("error", "corrupt_audio", rel,
                               "Cabecera de audio comprimido invalida o archivo vacio");
                    }
                    json item = {{"ruta", rel},
                                 {"formato", fmt},
                                 {"bytes", bytes.size()},
                                 {"cabeceraValida", okHdr},
                                 {"valido", okHdr}};
                    if (sr > 0) item["sampleRate"] = sr;
                    if (ch > 0) item["canales"] = ch;
                    archivos.push_back(std::move(item));
                }
            }

            return ResultadoHerramienta{
                {{"proyecto", p.nombre},
                 {"escaneados", audios.size()},
                 {"valido", errores == 0},
                 {"errores", errores},
                 {"avisos", avisos},
                 {"archivos", std::move(archivos)},
                 {"problemas", std::move(problemas)}},
                {}};
        },
    });
}

}  // namespace funshi::mcp
