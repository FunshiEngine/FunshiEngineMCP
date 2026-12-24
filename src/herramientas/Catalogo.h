// Catalogo de herramientas MCP.
//
// Cada herramienta declara su esquema de entrada y de salida, sus anotaciones
// de comportamiento (solo lectura, destructiva, idempotente) y un manejador
// nativo que llama directo al codigo del motor o de FunshiEngineAssets.
#ifndef FUNSHI_MCP_HERRAMIENTAS_CATALOGO_H
#define FUNSHI_MCP_HERRAMIENTAS_CATALOGO_H

#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#include "protocolo/Protocolo.h"

namespace funshi::mcp {

// Lo que necesita saber una herramienta sobre la solicitud.
struct Contexto {
    bool moderno = false;
    std::string version;  // version de protocolo de esta solicitud
    // structuredContent y outputSchema existen desde 2025-06-18.
    bool salidaEstructurada() const { return version != "2025-03-26"; }
};

// Fallo que el modelo puede corregir (argumento que no sirve, archivo que no
// existe...). Se devuelve como resultado con isError: true.
struct ErrorHerramienta : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct ResultadoHerramienta {
    json estructurado = json::object();
    // Bloques de contenido adicionales (por ejemplo resource_link al archivo
    // creado). El JSON estructurado siempre va tambien como texto.
    std::vector<json> extras;
};

using Manejador = std::function<ResultadoHerramienta(const json& argumentos)>;

struct Herramienta {
    std::string nombre;
    std::string titulo;
    std::string descripcion;
    json esquemaEntrada;
    json esquemaSalida;  // null: sin outputSchema
    bool soloLectura = false;
    bool destructiva = false;
    bool idempotente = false;
    Manejador manejar;
};

class Catalogo {
public:
    explicit Catalogo(bool soloLectura = false) : soloLectura_(soloLectura) {}

    void agregar(Herramienta herramienta);
    // Herramientas visibles (en modo solo lectura, solo las de lectura), en
    // orden fijo: la especificacion pide un orden determinista.
    std::vector<const Herramienta*> visibles() const;
    const Herramienta* buscar(const std::string& nombre) const;

    json definicion(const Herramienta& h, const Contexto& ctx) const;
    // Resultado de tools/call. Lanza ErrorRpc si la herramienta no existe.
    json llamar(const std::string& nombre, const json& argumentos, const Contexto& ctx) const;

private:
    bool soloLectura_;
    std::vector<Herramienta> herramientas_;
};

// Registro de los grupos de herramientas (cada uno en su .cpp).
void registrarEcosistemaYProyectos(Catalogo& catalogo);
void registrarArchivos(Catalogo& catalogo);
void registrarDiagnosticos(Catalogo& catalogo);
void registrarAssets(Catalogo& catalogo);
void registrarEscenas(Catalogo& catalogo);
void registrarGuardado(Catalogo& catalogo);

// Escena guardada de un proyecto, como scene_read sin filtros (para el recurso
// funshi://proyecto/{nombre}/escena).
json leerEscenaCompleta(const std::string& proyecto);

// Catalogo completo de este servidor.
Catalogo crearCatalogo(bool soloLectura);

}  // namespace funshi::mcp

#endif
