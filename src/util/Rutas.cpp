#include "util/Rutas.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <system_error>

#include "util/Texto.h"

namespace funshi::mcp::rutas {

fs::path desdeUtf8(const std::string& texto) {
#if defined(_WIN32)
    return fs::u8path(texto);
#else
    return fs::path(texto);
#endif
}

std::string aUtf8(const fs::path& ruta) {
#if defined(_WIN32)
    return ruta.generic_u8string();
#else
    return ruta.generic_string();
#endif
}

bool resolverDentro(const fs::path& raiz, const std::string& relativaTexto, fs::path& salida,
                    std::string& error, bool permitirVacia) {
    if (relativaTexto.find('\0') != std::string::npos) {
        error = "La ruta contiene un caracter nulo";
        return false;
    }
    std::string normal = relativaTexto;
    std::replace(normal.begin(), normal.end(), '\\', '/');
    while (!normal.empty() && normal.back() == '/') normal.pop_back();
    if (normal.empty() || normal == ".") {
        if (!permitirVacia) {
            error = "Falta la ruta del archivo (relativa a la carpeta del proyecto)";
            return false;
        }
        salida = raiz;
        return true;
    }
    if (normal.front() == '/') {
        error = "La ruta '" + relativaTexto + "' debe ser relativa a la carpeta del proyecto";
        return false;
    }
    const fs::path rel = desdeUtf8(normal);
    if (rel.is_absolute() || rel.has_root_name() || rel.has_root_directory()) {
        error = "La ruta '" + relativaTexto + "' debe ser relativa a la carpeta del proyecto";
        return false;
    }
    for (const auto& parte : rel) {
        const std::string p = aUtf8(parte);
        if (p == "..") {
            error = "La ruta '" + relativaTexto + "' no puede subir con '..' fuera del proyecto";
            return false;
        }
        if (p.find(':') != std::string::npos) {
            error = "La ruta '" + relativaTexto + "' no puede contener ':'";
            return false;
        }
    }

    const fs::path completa = (raiz / rel).lexically_normal();
    // Un enlace simbolico dentro del proyecto podria apuntar afuera:
    // weakly_canonical sigue los enlaces de la parte que ya existe.
    std::error_code ec;
    const fs::path raizReal = fs::weakly_canonical(raiz, ec);
    if (ec) {
        error = "No se pudo resolver la carpeta del proyecto: " + ec.message();
        return false;
    }
    const fs::path completaReal = fs::weakly_canonical(completa, ec);
    if (ec) {
        error = "No se pudo resolver la ruta '" + relativaTexto + "': " + ec.message();
        return false;
    }
    const fs::path dentro = completaReal.lexically_relative(raizReal);
    if (dentro.empty() || *dentro.begin() == "..") {
        error = "La ruta '" + relativaTexto + "' sale de la carpeta del proyecto";
        return false;
    }
    salida = completa;
    return true;
}

std::string relativa(const fs::path& raiz, const fs::path& ruta) {
    const fs::path r = ruta.lexically_normal().lexically_relative(raiz.lexically_normal());
    const std::string s = aUtf8(r);
    return s == "." ? std::string() : s;
}

std::string mimePorExtension(const fs::path& ruta) {
    static const std::map<std::string, std::string> kMimes = {
        {".png", "image/png"},        {".jpg", "image/jpeg"},
        {".jpeg", "image/jpeg"},      {".bmp", "image/bmp"},
        {".tga", "image/x-tga"},      {".gif", "image/gif"},
        {".wav", "audio/wav"},        {".ogg", "audio/ogg"},
        {".mp3", "audio/mpeg"},       {".obj", "model/obj"},
        {".mtl", "text/plain"},       {".gltf", "model/gltf+json"},
        {".glb", "model/gltf-binary"}, {".fbx", "application/octet-stream"},
        {".json", "application/json"}, {".fnep", "application/json"},
        {".txt", "text/plain"},       {".md", "text/markdown"},
        {".lua", "text/x-lua"},       {".py", "text/x-python"},
        {".js", "text/javascript"},   {".ts", "text/x-typescript"},
        {".java", "text/x-java"},     {".kt", "text/x-kotlin"},
        {".rs", "text/x-rust"},       {".cpp", "text/x-c++"},
        {".h", "text/x-c"},           {".hpp", "text/x-c++"},
        {".c", "text/x-c"},           {".cs", "text/x-csharp"},
        {".glsl", "text/plain"},      {".vert", "text/plain"},
        {".frag", "text/plain"},      {".html", "text/html"},
        {".css", "text/css"},         {".xml", "application/xml"},
        {".csv", "text/csv"},         {".ini", "text/plain"},
        {".yaml", "text/yaml"},       {".yml", "text/yaml"},
        {".ftern", "application/octet-stream"}, {".db", "application/octet-stream"},
        {".zip", "application/zip"},  {".fmod", "application/zip"},
    };
    const auto it = kMimes.find(texto::minusculas(aUtf8(ruta.extension())));
    return it == kMimes.end() ? std::string("application/octet-stream") : it->second;
}

bool pareceBinario(const std::string& bytes) {
    if (bytes.find('\0') != std::string::npos) return true;
    return !texto::esUtf8Valido(bytes);
}

bool leerArchivo(const fs::path& ruta, std::string& datos, std::uintmax_t limite,
                 std::string& error) {
    std::error_code ec;
    if (!fs::is_regular_file(ruta, ec)) {
        error = "No existe el archivo '" + aUtf8(ruta.filename()) + "'";
        return false;
    }
    const auto tam = fs::file_size(ruta, ec);
    if (ec) {
        error = "No se pudo leer el tamano de '" + aUtf8(ruta.filename()) + "': " + ec.message();
        return false;
    }
    if (tam > limite) {
        error = "El archivo '" + aUtf8(ruta.filename()) + "' pesa " + std::to_string(tam) +
                " bytes, mas que el limite de " + std::to_string(limite);
        return false;
    }
    std::ifstream entrada(ruta, std::ios::binary);
    if (!entrada) {
        error = "No se pudo abrir '" + aUtf8(ruta.filename()) + "'";
        return false;
    }
    datos.assign(static_cast<std::size_t>(tam), '\0');
    if (tam > 0) entrada.read(&datos[0], static_cast<std::streamsize>(tam));
    if (!entrada) {
        error = "No se pudo leer '" + aUtf8(ruta.filename()) + "'";
        return false;
    }
    return true;
}

bool escribirAtomico(const fs::path& ruta, const std::string& datos, std::string& error) {
    std::error_code ec;
    if (ruta.has_parent_path()) fs::create_directories(ruta.parent_path(), ec);
    if (ec) {
        error = "No se pudo crear la carpeta: " + ec.message();
        return false;
    }
    fs::path temporal = ruta;
    temporal += ".tmp-mcp";
    {
        std::ofstream salida(temporal, std::ios::binary | std::ios::trunc);
        if (!salida) {
            error = "No se pudo abrir '" + aUtf8(ruta.filename()) + "' para escribir";
            return false;
        }
        salida.write(datos.data(), static_cast<std::streamsize>(datos.size()));
        if (!salida) {
            error = "No se pudo escribir '" + aUtf8(ruta.filename()) + "'";
            salida.close();
            fs::remove(temporal, ec);
            return false;
        }
    }
    fs::rename(temporal, ruta, ec);
    if (ec) {
        // En Windows rename falla si el destino existe en algunos sistemas de
        // archivos: se reintenta borrando el destino.
        std::error_code ec2;
        fs::remove(ruta, ec2);
        ec.clear();
        fs::rename(temporal, ruta, ec);
    }
    if (ec) {
        error = "No se pudo reemplazar '" + aUtf8(ruta.filename()) + "': " + ec.message();
        fs::remove(temporal, ec);
        return false;
    }
    return true;
}

}  // namespace funshi::mcp::rutas
