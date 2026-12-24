#include "herramientas/Catalogo.h"

#include <exception>

#include "protocolo/Esquema.h"

namespace funshi::mcp {

void Catalogo::agregar(Herramienta herramienta) { herramientas_.push_back(std::move(herramienta)); }

std::vector<const Herramienta*> Catalogo::visibles() const {
    std::vector<const Herramienta*> lista;
    for (const auto& h : herramientas_) {
        if (!soloLectura_ || h.soloLectura) lista.push_back(&h);
    }
    return lista;
}

const Herramienta* Catalogo::buscar(const std::string& nombre) const {
    for (const auto* h : visibles()) {
        if (h->nombre == nombre) return h;
    }
    return nullptr;
}

json Catalogo::definicion(const Herramienta& h, const Contexto& ctx) const {
    json d = {{"name", h.nombre}, {"description", h.descripcion}, {"inputSchema", h.esquemaEntrada}};
    if (ctx.salidaEstructurada()) {
        d["title"] = h.titulo;
        if (!h.esquemaSalida.is_null()) d["outputSchema"] = h.esquemaSalida;
    }
    d["annotations"] = {{"title", h.titulo},
                        {"readOnlyHint", h.soloLectura},
                        {"destructiveHint", h.destructiva},
                        {"idempotentHint", h.idempotente},
                        // Todo pasa en la maquina local, nada sale a internet.
                        {"openWorldHint", false}};
    return d;
}

namespace {
json resultadoError(const std::string& mensaje) {
    return {{"content", json::array({{{"type", "text"}, {"text", mensaje}}})}, {"isError", true}};
}
}  // namespace

json Catalogo::llamar(const std::string& nombre, const json& argumentosIn, const Contexto& ctx) const {
    const Herramienta* h = buscar(nombre);
    if (h == nullptr) {
        // Herramienta desconocida: error de protocolo (no es algo que el modelo
        // arregle cambiando argumentos).
        throw ErrorRpc(codigos::kParametrosInvalidos, "Unknown tool: " + nombre, {{"tool", nombre}});
    }
    const json argumentos = argumentosIn.is_null() ? json::object() : argumentosIn;
    const auto problemas = esquema::validar(h->esquemaEntrada, argumentos);
    if (!problemas.empty()) {
        std::string texto = "Argumentos invalidos para " + nombre + ":";
        for (const auto& p : problemas) texto += "\n- " + p;
        return resultadoError(texto);
    }
    ResultadoHerramienta r;
    try {
        r = h->manejar(argumentos);
    } catch (const ErrorHerramienta& e) {
        return resultadoError(e.what());
    } catch (const std::exception& e) {
        return resultadoError(std::string("Error interno en ") + nombre + ": " + e.what());
    }
    json contenido = json::array();
    // El texto lleva el mismo JSON compacto: los clientes que no leen
    // structuredContent igual reciben el resultado completo.
    contenido.push_back(
        {{"type", "text"}, {"text", r.estructurado.dump(-1, ' ', false, json::error_handler_t::replace)}});
    for (auto& extra : r.extras) contenido.push_back(std::move(extra));
    json resultado = {{"content", std::move(contenido)}, {"isError", false}};
    if (ctx.salidaEstructurada() && !h->esquemaSalida.is_null()) {
        resultado["structuredContent"] = std::move(r.estructurado);
    }
    return resultado;
}

Catalogo crearCatalogo(bool soloLectura) {
    Catalogo c(soloLectura);
    registrarEcosistemaYProyectos(c);
    registrarArchivos(c);
    registrarDiagnosticos(c);
    registrarAssets(c);
    registrarEscenas(c);
    registrarGuardado(c);
    return c;
}

}  // namespace funshi::mcp
