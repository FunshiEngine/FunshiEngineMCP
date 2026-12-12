#include "recursos/Prompts.h"

#include "herramientas/Comun.h"

namespace funshi::mcp::prompts {

namespace {

std::string argumento(const json& args, const char* clave, bool requerido) {
    if (args.contains(clave) && args[clave].is_string() && !args[clave].get<std::string>().empty()) {
        return args[clave].get<std::string>();
    }
    if (requerido) {
        throw ErrorRpc(codigos::kParametrosInvalidos, std::string("Falta el argumento requerido '") + clave + "'");
    }
    return {};
}

json mensajeUsuario(const std::string& texto) {
    return {{"role", "user"}, {"content", {{"type", "text"}, {"text", texto}}}};
}

}  // namespace

json listar() {
    return json::array({
        {{"name", "crear_juego"},
         {"title", "Crear un juego nuevo"},
         {"description", "Crea un proyecto y le arma los primeros assets y scripts a partir de una idea."},
         {"arguments",
          json::array({{{"name", "nombre"}, {"description", "Nombre del proyecto nuevo."}, {"required", true}},
                       {{"name", "idea"}, {"description", "De que se trata el juego, en pocas palabras."}, {"required", false}}})}},
        {{"name", "revisar_errores"},
         {"title", "Revisar errores de un proyecto"},
         {"description", "Lee los diagnosticos del motor de un proyecto y propone como arreglar cada error."},
         {"arguments",
          json::array({{{"name", "proyecto"}, {"description", "Nombre del proyecto."}, {"required", true}}})}},
    });
}

json obtener(const std::string& nombre, const json& args) {
    if (nombre == "crear_juego") {
        const std::string proyecto = argumento(args, "nombre", true);
        std::string idea = argumento(args, "idea", false);
        if (idea.empty()) idea = "un juego simple para probar el motor";
        return {{"description", "Crear el proyecto " + proyecto},
                {"messages",
                 json::array({mensajeUsuario(
                     "Quiero crear en FunshiEngine un juego llamado \"" + proyecto + "\": " + idea + ".\n\n"
                     "1. Revisa con project_list que no exista y crealo con project_create.\n"
                     "2. Genera los assets basicos con las herramientas asset_* (sprites o modelos, una textura, "
                     "un par de efectos de sonido y una musica corta) dentro de carpetas como sprites/, "
                     "sonidos/ y musica/.\n"
                     "3. Escribi los scripts iniciales con file_write.\n"
                     "4. Arma la escena con scene_create y scene_object_create (camara, luz y los objetos con "
                     "sus modelos, sprites, sonidos y scripts).\n"
                     "5. Al final resumime que archivos y objetos creaste y que falta hacer en el editor o con "
                     "FunshiCLI.")})}};
    }
    if (nombre == "revisar_errores") {
        const std::string proyecto = argumento(args, "proyecto", true);
        const auto p = comun::buscarProyecto(proyecto);
        if (!p) throw ErrorRpc(codigos::kParametrosInvalidos, "No existe el proyecto '" + proyecto + "'");
        const std::string uri = comun::uriProyecto(p->nombre) + "/diagnosticos";
        comun::FiltroDiagnosticos filtro;
        filtro.limite = 100;
        filtro.nivelMinimo = "warning";
        const json diagnosticos = comun::leerDiagnosticos(p->nombre, filtro);
        return {{"description", "Revisar los errores de " + p->nombre},
                {"messages",
                 json::array({
                     mensajeUsuario("Estos son los avisos y errores que registro FunshiEngine para el proyecto \"" +
                                    p->nombre + "\". Agrupalos por causa, busca en los scripts con file_list y "
                                    "file_read donde se originan y propone un arreglo concreto para cada uno. "
                                    "No cambies archivos hasta que te confirme."),
                     {{"role", "user"},
                      {"content",
                       {{"type", "resource"},
                        {"resource",
                         {{"uri", uri},
                          {"mimeType", "application/json"},
                          {"text", diagnosticos.dump(2, ' ', false, json::error_handler_t::replace)}}}}}},
                 })}};
    }
    throw ErrorRpc(codigos::kParametrosInvalidos, "Prompt desconocido: " + nombre);
}

}  // namespace funshi::mcp::prompts
