// Usuarios del modo remoto: cada persona tiene su cuenta (correo y clave).
//
// El administrador (quien corre FunshiMCP en su computadora) da de alta a cada
// persona desde la terminal; eso genera un codigo de invitacion de un solo uso.
// La primera vez que la persona conecta su cliente escribe correo, ese codigo y
// la clave que elige. Las claves se guardan como hash Argon2id; los codigos y
// tokens, como SHA-256. El archivo entero va cifrado (XChaCha20-Poly1305) con
// una llave que vive aparte (ver util/Cifrado.h).
//
// Tambien guarda lo que antes vivia solo en memoria: los clientes OAuth
// registrados y los tokens de refresco, para que un reinicio no obligue a
// autorizar de nuevo.
#ifndef FUNSHI_MCP_AUTH_CUENTAS_H
#define FUNSHI_MCP_AUTH_CUENTAS_H

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace funshi::mcp::auth {

namespace fs = std::filesystem;

struct Cuenta {
    std::string id;
    std::string correo;
    std::string phc;  // hash Argon2id; vacio: invitada, todavia no eligio clave
    bool soloLectura = false;
    std::int64_t creada = 0;
    std::int64_t claveCambiada = 0;
    std::uint32_t generacion = 1;  // sube al cambiar la clave o cerrar sesiones
    std::string invitacionSha;
    std::int64_t invitacionVence = 0;
    std::string recuperacionSha;
    std::int64_t recuperacionVence = 0;
    int recuperacionIntentos = 0;
    std::vector<std::int64_t> correosRecientes;  // para limitar cuantos correos se mandan
    bool activa() const { return !phc.empty(); }
};

struct TokenPersonal {
    std::string sha;
    std::string cuenta;
    std::string nombre;
    std::int64_t creado = 0;
    std::uint32_t generacion = 0;
};

struct ClienteOAuth {
    std::string id;
    std::string secretoSha;  // vacio: cliente publico
    std::string nombre;
    std::vector<std::string> redirecciones;
    std::int64_t creado = 0;
};

struct Refresco {
    std::string sha;
    std::string cuenta;
    std::string cliente;
    std::string recurso;
    std::string familia;
    std::uint32_t generacion = 0;
    std::int64_t vence = 0;
    bool usado = false;
};

// Quien hace una solicitud autenticada.
struct Identidad {
    std::string cuenta;
    std::string correo;
    bool soloLectura = false;
    std::uint32_t generacion = 0;
};

enum class UsoRefresco { Ok, Invalido, Reusado };

class Cuentas {
public:
    static constexpr std::int64_t kVidaInvitacion = 7 * 24 * 3600;
    static constexpr std::int64_t kVidaRecuperacion = 15 * 60;
    static constexpr int kIntentosRecuperacion = 5;
    static constexpr std::size_t kCorreosPorHora = 3;
    static constexpr std::size_t kMaxCuentas = 1000;
    static constexpr std::size_t kMaxClientes = 500;
    static constexpr std::size_t kMaxRefrescos = 5000;
    static constexpr std::size_t kMinClave = 12;
    static constexpr std::size_t kMaxClave = 256;

    // Carpeta por defecto: FUNSHI_MCP_USUARIOS, o %APPDATA%\FunshiEngine\mcp en
    // Windows, o $XDG_CONFIG_HOME/funshiengine/mcp (~/.config/...) en el resto.
    static fs::path carpetaPorDefecto();

    // Abre el almacen de `carpeta` (usuarios.dat y usuarios.llave), o lo deja
    // vacio si todavia no existe. nullptr y `error` si el archivo existe pero no
    // se puede descifrar (nunca se sobrescribe en ese caso).
    static std::unique_ptr<Cuentas> abrir(const fs::path& carpeta, std::string& error);
    // Sin disco (pruebas).
    static std::unique_ptr<Cuentas> enMemoria();

    // --- Administracion (terminal) -------------------------------------------
    bool hayCuentas();
    std::vector<Cuenta> listar();
    // Crea la cuenta invitada, o renueva la invitacion si todavia no eligio
    // clave. `codigo` es el codigo de invitacion en claro (solo se muestra una vez).
    bool invitar(const std::string& correo, bool soloLectura, std::int64_t ahora, std::string& codigo, std::string& error);
    // Borra la clave, cierra sesiones y genera una invitacion nueva.
    bool restablecer(const std::string& correo, std::int64_t ahora, std::string& codigo, std::string& error);
    bool quitar(const std::string& correo, std::string& error);
    // Cierra las sesiones de una cuenta (o de todas con correo vacio). Devuelve
    // cuantas cuentas cambiaron, o -1 si el correo no existe.
    int cerrarSesiones(const std::string& correo);
    bool crearTokenPersonal(const std::string& correo, const std::string& nombre, std::int64_t ahora, std::string& token,
                            std::string& error);

    // --- Pagina de autorizacion ----------------------------------------------
    std::optional<Identidad> entrar(const std::string& correo, const std::string& clave);
    bool completarInvitacion(const std::string& correo, const std::string& codigo, const std::string& clave,
                             std::int64_t ahora, Identidad& identidad, std::string& error);
    // Si la cuenta existe, esta activa y no paso el limite de correos, genera un
    // codigo de recuperacion. Sin valor en cualquier otro caso (la pagina
    // responde igual: no revela si el correo existe).
    std::optional<std::string> pedirRecuperacion(const std::string& correo, std::int64_t ahora);
    bool recuperar(const std::string& correo, const std::string& codigo, const std::string& claveNueva, std::int64_t ahora,
                   std::string& error);
    // Anota un correo enviado (invitacion por terminal) para el limite por hora.
    bool puedeRecibirCorreo(const std::string& correo, std::int64_t ahora);

    // --- Tokens ----------------------------------------------------------------
    std::optional<Identidad> identidad(const std::string& cuenta, std::uint32_t generacion);
    std::optional<Identidad> identidadDeTokenPersonal(const std::string& token);

    std::optional<ClienteOAuth> cliente(const std::string& id);
    void guardarCliente(const ClienteOAuth& c);

    void guardarRefresco(const Refresco& r, std::int64_t ahora);
    // Marca el refresco como usado. Reusado: ya se habia usado (posible robo):
    // se revoca toda la familia.
    UsoRefresco usarRefresco(const std::string& token, const std::string& cliente, std::int64_t ahora, Refresco& r);

    // --- Utilidades ------------------------------------------------------------
    static std::string normalizarCorreo(const std::string& correo);
    static bool correoValido(const std::string& correo);
    // Mensaje de error, o vacio si la clave sirve.
    static std::string problemaDeClave(const std::string& clave, const std::string& correo);
    static std::string sha(const std::string& texto);  // SHA-256 en hex

    fs::path carpeta() const { return carpeta_; }

private:
    Cuentas() = default;
    Cuenta* buscar(const std::string& correo);
    Cuenta* buscarId(const std::string& id);
    bool guardar(std::string& error);
    bool guardar();
    bool cargar(const std::string& datos, std::string& error);
    void podar(std::int64_t ahora);
    void sincronizar();
    void anotarHuella(const std::string& sobre);
    void revocarDe(const std::string& cuenta);
    static Identidad identidadDe(const Cuenta& c);

    std::mutex mutex_;
    bool enMemoria_ = false;
    fs::path carpeta_;
    std::string llave_;
    std::vector<Cuenta> cuentas_;
    std::vector<TokenPersonal> tokens_;
    std::vector<ClienteOAuth> clientes_;
    std::vector<Refresco> refrescos_;
    std::string huella_;  // SHA-256 del archivo tal como se leyo o escribio
    fs::file_time_type marca_{};
    std::uintmax_t tamano_ = 0;
};

}  // namespace funshi::mcp::auth

#endif
