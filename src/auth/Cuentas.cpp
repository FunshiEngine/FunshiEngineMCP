#include "auth/Cuentas.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iostream>

#include <nlohmann/json.hpp>

#include "util/Argon2.h"
#include "util/Cifrado.h"
#include "util/Cripto.h"
#include "util/Entorno.h"
#include "util/Rutas.h"
#include "util/Texto.h"

namespace funshi::mcp::auth {

using json = nlohmann::json;

namespace {

const char* kArchivoDatos = "usuarios.dat";
const char* kArchivoLlave = "usuarios.llave";
const char* kContexto = "FunshiMCP usuarios v1";
constexpr int kVersionFormato = 1;
const char* kPrefijoToken = "fmcp_";

// Hash fijo para gastar el mismo tiempo cuando el correo no existe.
const std::string& hashSenuelo() {
    static const std::string h = argon2::hashear(cripto::token(16));
    return h;
}

std::string codigoNumerico(std::size_t digitos) {
    std::string s;
    while (s.size() < digitos) {
        for (unsigned char c : cripto::aleatorio(16)) {
            if (c >= 250) continue;  // 250 = 25 * 10: sin sesgo
            s.push_back(static_cast<char>('0' + c % 10));
            if (s.size() == digitos) break;
        }
    }
    return s;
}

// Lo que la persona copia puede venir con espacios o guiones de mas.
std::string limpiarCodigo(const std::string& codigo) {
    std::string s;
    for (char c : codigo) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        s.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return s;
}

}  // namespace

std::string Cuentas::sha(const std::string& texto) { return cripto::hex(cripto::sha256(texto)); }

std::string Cuentas::normalizarCorreo(const std::string& correo) {
    std::size_t i = 0, j = correo.size();
    while (i < j && std::isspace(static_cast<unsigned char>(correo[i]))) ++i;
    while (j > i && std::isspace(static_cast<unsigned char>(correo[j - 1]))) --j;
    return texto::minusculas(correo.substr(i, j - i));
}

bool Cuentas::correoValido(const std::string& correo) {
    if (correo.size() < 3 || correo.size() > 254 || !texto::esUtf8Valido(correo)) return false;
    const auto arroba = correo.find('@');
    if (arroba == std::string::npos || arroba == 0 || arroba != correo.rfind('@')) return false;
    const std::string dominio = correo.substr(arroba + 1);
    if (dominio.size() < 3 || dominio.find('.') == std::string::npos || dominio.front() == '.' || dominio.back() == '.') {
        return false;
    }
    for (unsigned char c : correo) {
        if (c <= 0x20 || c == '<' || c == '>' || c == '"' || c == ',' || c == ';' || c == '\\' || c == '(' || c == ')') {
            return false;
        }
    }
    return true;
}

std::string Cuentas::problemaDeClave(const std::string& clave, const std::string& correo) {
    if (clave.size() < kMinClave) return "La clave tiene que tener al menos " + std::to_string(kMinClave) + " caracteres.";
    if (clave.size() > kMaxClave) return "La clave es demasiado larga.";
    if (!texto::esUtf8Valido(clave)) return "La clave tiene caracteres inválidos.";
    const std::string minus = texto::minusculas(clave);
    if (minus == normalizarCorreo(correo)) return "La clave no puede ser tu correo.";
    if (std::all_of(clave.begin(), clave.end(), [&](char c) { return c == clave[0]; })) {
        return "La clave no puede ser un solo carácter repetido.";
    }
    for (const char* mala : {"funshiengine", "contrasena", "contraseña", "password", "123456789012", "qwertyuiopas"}) {
        if (minus.find(mala) != std::string::npos && clave.size() < 20) return "Esa clave es demasiado fácil de adivinar.";
    }
    return {};
}

fs::path Cuentas::carpetaPorDefecto() {
    const std::string propia = entorno::leer("FUNSHI_MCP_USUARIOS");
    if (!propia.empty()) return rutas::desdeUtf8(propia);
#ifdef _WIN32
    const std::string appdata = entorno::leer("APPDATA");
    if (!appdata.empty()) return rutas::desdeUtf8(appdata) / "FunshiEngine" / "mcp";
    return rutas::desdeUtf8(entorno::leer("USERPROFILE")) / "AppData" / "Roaming" / "FunshiEngine" / "mcp";
#else
    const std::string xdg = entorno::leer("XDG_CONFIG_HOME");
    if (!xdg.empty()) return fs::path(xdg) / "funshiengine" / "mcp";
    return fs::path(entorno::leer("HOME")) / ".config" / "funshiengine" / "mcp";
#endif
}

std::unique_ptr<Cuentas> Cuentas::enMemoria() {
    std::unique_ptr<Cuentas> c(new Cuentas());
    c->enMemoria_ = true;
    return c;
}

std::unique_ptr<Cuentas> Cuentas::abrir(const fs::path& carpeta, std::string& error) {
    std::unique_ptr<Cuentas> c(new Cuentas());
    c->carpeta_ = carpeta;
    const fs::path datos = carpeta / kArchivoDatos;
    std::error_code ec;
    const bool existe = fs::exists(datos, ec);
    if (!cifrado::obtenerLlave(carpeta / kArchivoLlave, c->llave_, error)) return nullptr;
    if (!existe) return c;
    std::string sobre;
    if (!rutas::leerArchivo(datos, sobre, 64u * 1024u * 1024u, error)) return nullptr;
    const auto plano = cifrado::abrir(c->llave_, sobre, kContexto);
    if (!plano) {
        error = "No se pudo descifrar " + rutas::aUtf8(datos) +
                ": la llave no corresponde o el archivo esta danado. No se modifico nada.";
        return nullptr;
    }
    std::string texto = *plano;
    const bool ok = c->cargar(texto, error);
    cifrado::limpiar(texto);
    if (!ok) return nullptr;
    c->anotarHuella(sobre);
    return c;
}

bool Cuentas::cargar(const std::string& datos, std::string& error) {
    json j;
    try {
        j = json::parse(datos);
    } catch (const std::exception& e) {
        error = std::string("El archivo de usuarios no es JSON valido: ") + e.what();
        return false;
    }
    if (!j.is_object() || j.value("version", 0) != kVersionFormato) {
        error = "Version desconocida del archivo de usuarios";
        return false;
    }
    try {
        for (const auto& x : j.value("cuentas", json::array())) {
            Cuenta c;
            c.id = x.at("id").get<std::string>();
            c.correo = x.at("correo").get<std::string>();
            c.phc = x.value("clave", std::string());
            c.soloLectura = x.value("soloLectura", false);
            c.creada = x.value("creada", std::int64_t{0});
            c.claveCambiada = x.value("claveCambiada", std::int64_t{0});
            c.generacion = x.value("generacion", 1u);
            c.invitacionSha = x.value("invitacionSha", std::string());
            c.invitacionVence = x.value("invitacionVence", std::int64_t{0});
            c.recuperacionSha = x.value("recuperacionSha", std::string());
            c.recuperacionVence = x.value("recuperacionVence", std::int64_t{0});
            c.recuperacionIntentos = x.value("recuperacionIntentos", 0);
            c.correosRecientes = x.value("correosRecientes", std::vector<std::int64_t>{});
            cuentas_.push_back(std::move(c));
        }
        for (const auto& x : j.value("tokens", json::array())) {
            tokens_.push_back({x.at("sha"), x.at("cuenta"), x.value("nombre", std::string()), x.value("creado", std::int64_t{0}),
                               x.value("generacion", 0u)});
        }
        for (const auto& x : j.value("clientes", json::array())) {
            ClienteOAuth c;
            c.id = x.at("id").get<std::string>();
            c.secretoSha = x.value("secretoSha", std::string());
            c.nombre = x.value("nombre", std::string());
            c.redirecciones = x.value("redirecciones", std::vector<std::string>{});
            c.creado = x.value("creado", std::int64_t{0});
            clientes_.push_back(std::move(c));
        }
        for (const auto& x : j.value("refrescos", json::array())) {
            Refresco r;
            r.sha = x.at("sha").get<std::string>();
            r.cuenta = x.at("cuenta").get<std::string>();
            r.cliente = x.value("cliente", std::string());
            r.recurso = x.value("recurso", std::string());
            r.familia = x.value("familia", std::string());
            r.generacion = x.value("generacion", 0u);
            r.vence = x.value("vence", std::int64_t{0});
            r.usado = x.value("usado", false);
            refrescos_.push_back(std::move(r));
        }
    } catch (const std::exception& e) {
        error = std::string("El archivo de usuarios tiene datos invalidos: ") + e.what();
        return false;
    }
    return true;
}

bool Cuentas::guardar(std::string& error) {
    if (enMemoria_) return true;
    json j = {{"version", kVersionFormato}};
    json cs = json::array();
    for (const auto& c : cuentas_) {
        cs.push_back({{"id", c.id},
                      {"correo", c.correo},
                      {"clave", c.phc},
                      {"soloLectura", c.soloLectura},
                      {"creada", c.creada},
                      {"claveCambiada", c.claveCambiada},
                      {"generacion", c.generacion},
                      {"invitacionSha", c.invitacionSha},
                      {"invitacionVence", c.invitacionVence},
                      {"recuperacionSha", c.recuperacionSha},
                      {"recuperacionVence", c.recuperacionVence},
                      {"recuperacionIntentos", c.recuperacionIntentos},
                      {"correosRecientes", c.correosRecientes}});
    }
    j["cuentas"] = cs;
    json ts = json::array();
    for (const auto& t : tokens_) {
        ts.push_back({{"sha", t.sha}, {"cuenta", t.cuenta}, {"nombre", t.nombre}, {"creado", t.creado}, {"generacion", t.generacion}});
    }
    j["tokens"] = ts;
    json cl = json::array();
    for (const auto& c : clientes_) {
        cl.push_back({{"id", c.id}, {"secretoSha", c.secretoSha}, {"nombre", c.nombre}, {"redirecciones", c.redirecciones},
                      {"creado", c.creado}});
    }
    j["clientes"] = cl;
    json rs = json::array();
    for (const auto& r : refrescos_) {
        rs.push_back({{"sha", r.sha}, {"cuenta", r.cuenta}, {"cliente", r.cliente}, {"recurso", r.recurso},
                      {"familia", r.familia}, {"generacion", r.generacion}, {"vence", r.vence}, {"usado", r.usado}});
    }
    j["refrescos"] = rs;

    std::string plano = j.dump(-1, ' ', false, json::error_handler_t::replace);
    const std::string sobre = cifrado::sellar(llave_, plano, kContexto);
    cifrado::limpiar(plano);
    std::error_code ec;
    fs::create_directories(carpeta_, ec);
    cifrado::restringir(carpeta_, true);
    const fs::path destino = carpeta_ / kArchivoDatos;
    if (!rutas::escribirAtomico(destino, sobre, error)) return false;
    cifrado::restringir(destino, false);
    anotarHuella(sobre);
    return true;
}

void Cuentas::anotarHuella(const std::string& sobre) {
    const fs::path datos = carpeta_ / kArchivoDatos;
    std::error_code ec;
    huella_ = sha(sobre);
    marca_ = fs::last_write_time(datos, ec);
    tamano_ = ec ? 0 : fs::file_size(datos, ec);
}

// La terminal (--agregar-usuario...) cambia el archivo mientras el servidor
// corre: antes de cada operacion se relee si cambio, para no pisar esos cambios.
void Cuentas::sincronizar() {
    if (enMemoria_) return;
    const fs::path datos = carpeta_ / kArchivoDatos;
    std::error_code ec;
    if (!fs::exists(datos, ec)) return;
    const auto marca = fs::last_write_time(datos, ec);
    if (ec) return;
    const auto tamano = fs::file_size(datos, ec);
    if (ec || (marca == marca_ && tamano == tamano_)) return;
    std::string sobre, error;
    if (!rutas::leerArchivo(datos, sobre, 64u * 1024u * 1024u, error)) return;
    marca_ = marca;
    tamano_ = tamano;
    const std::string h = sha(sobre);
    if (h == huella_) return;
    const auto plano = cifrado::abrir(llave_, sobre, kContexto);
    if (!plano) {
        std::cerr << "[FunshiMCP] el archivo de usuarios cambio pero no se pudo descifrar; sigo con lo que tenia\n";
        return;
    }
    auto cuentas = std::move(cuentas_);
    auto tokens = std::move(tokens_);
    auto clientes = std::move(clientes_);
    auto refrescos = std::move(refrescos_);
    cuentas_.clear();
    tokens_.clear();
    clientes_.clear();
    refrescos_.clear();
    std::string texto = *plano;
    const bool ok = cargar(texto, error);
    cifrado::limpiar(texto);
    if (!ok) {
        cuentas_ = std::move(cuentas);
        tokens_ = std::move(tokens);
        clientes_ = std::move(clientes);
        refrescos_ = std::move(refrescos);
        std::cerr << "[FunshiMCP] " << error << "; sigo con lo que tenia\n";
        return;
    }
    huella_ = h;
}

bool Cuentas::guardar() {
    std::string error;
    return guardar(error);
}

Cuenta* Cuentas::buscar(const std::string& correo) {
    const std::string n = normalizarCorreo(correo);
    for (auto& c : cuentas_) {
        if (c.correo == n) return &c;
    }
    return nullptr;
}

Cuenta* Cuentas::buscarId(const std::string& id) {
    for (auto& c : cuentas_) {
        if (c.id == id) return &c;
    }
    return nullptr;
}

Identidad Cuentas::identidadDe(const Cuenta& c) { return {c.id, c.correo, c.soloLectura, c.generacion}; }

void Cuentas::revocarDe(const std::string& cuenta) {
    refrescos_.erase(std::remove_if(refrescos_.begin(), refrescos_.end(), [&](const Refresco& r) { return r.cuenta == cuenta; }),
                     refrescos_.end());
}

void Cuentas::podar(std::int64_t ahora) {
    refrescos_.erase(std::remove_if(refrescos_.begin(), refrescos_.end(), [&](const Refresco& r) { return r.vence <= ahora; }),
                     refrescos_.end());
    while (refrescos_.size() > kMaxRefrescos) refrescos_.erase(refrescos_.begin());
    while (clientes_.size() > kMaxClientes) {
        auto viejo = std::min_element(clientes_.begin(), clientes_.end(),
                                      [](const ClienteOAuth& a, const ClienteOAuth& b) { return a.creado < b.creado; });
        clientes_.erase(viejo);
    }
}

bool Cuentas::hayCuentas() {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    return !cuentas_.empty();
}

std::vector<Cuenta> Cuentas::listar() {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    return cuentas_;
}

bool Cuentas::invitar(const std::string& correo, bool soloLectura, std::int64_t ahora, std::string& codigo,
                      std::string& error) {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    const std::string n = normalizarCorreo(correo);
    if (!correoValido(n)) {
        error = "Correo invalido: " + correo;
        return false;
    }
    Cuenta* c = buscar(n);
    if (c && c->activa()) {
        error = n + " ya tiene cuenta. Para darle un codigo nuevo usa --restablecer-usuario.";
        return false;
    }
    if (!c) {
        if (cuentas_.size() >= kMaxCuentas) {
            error = "Se alcanzo el maximo de cuentas";
            return false;
        }
        Cuenta nueva;
        nueva.id = "u_" + cripto::token(12);
        nueva.correo = n;
        nueva.creada = ahora;
        cuentas_.push_back(nueva);
        c = &cuentas_.back();
    }
    c->soloLectura = soloLectura;
    codigo = cripto::claveLegible();
    c->invitacionSha = sha(limpiarCodigo(codigo));
    c->invitacionVence = ahora + kVidaInvitacion;
    return guardar(error);
}

bool Cuentas::restablecer(const std::string& correo, std::int64_t ahora, std::string& codigo, std::string& error) {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    Cuenta* c = buscar(correo);
    if (!c) {
        error = "No hay ninguna cuenta con el correo " + normalizarCorreo(correo);
        return false;
    }
    c->phc.clear();
    c->generacion++;
    c->recuperacionSha.clear();
    codigo = cripto::claveLegible();
    c->invitacionSha = sha(limpiarCodigo(codigo));
    c->invitacionVence = ahora + kVidaInvitacion;
    revocarDe(c->id);
    return guardar(error);
}

bool Cuentas::quitar(const std::string& correo, std::string& error) {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    Cuenta* c = buscar(correo);
    if (!c) {
        error = "No hay ninguna cuenta con el correo " + normalizarCorreo(correo);
        return false;
    }
    const std::string id = c->id;
    revocarDe(id);
    tokens_.erase(std::remove_if(tokens_.begin(), tokens_.end(), [&](const TokenPersonal& t) { return t.cuenta == id; }),
                  tokens_.end());
    cuentas_.erase(std::remove_if(cuentas_.begin(), cuentas_.end(), [&](const Cuenta& x) { return x.id == id; }), cuentas_.end());
    return guardar(error);
}

int Cuentas::cerrarSesiones(const std::string& correo) {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    int cambiadas = 0;
    if (correo.empty()) {
        for (auto& c : cuentas_) {
            c.generacion++;
            ++cambiadas;
        }
        refrescos_.clear();
    } else {
        Cuenta* c = buscar(correo);
        if (!c) return -1;
        c->generacion++;
        revocarDe(c->id);
        cambiadas = 1;
    }
    guardar();
    return cambiadas;
}

bool Cuentas::crearTokenPersonal(const std::string& correo, const std::string& nombre, std::int64_t ahora,
                                 std::string& token, std::string& error) {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    Cuenta* c = buscar(correo);
    if (!c) {
        error = "No hay ninguna cuenta con el correo " + normalizarCorreo(correo);
        return false;
    }
    token = std::string(kPrefijoToken) + cripto::token(32);
    tokens_.push_back({sha(token), c->id, nombre.substr(0, 100), ahora, c->generacion});
    return guardar(error);
}

std::optional<Identidad> Cuentas::entrar(const std::string& correo, const std::string& clave) {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    if (clave.size() > kMaxClave) return std::nullopt;
    Cuenta* c = buscar(correo);
    if (!c || !c->activa()) {
        argon2::verificar(clave, hashSenuelo());
        return std::nullopt;
    }
    if (!argon2::verificar(clave, c->phc)) return std::nullopt;
    if (argon2::necesitaRehash(c->phc)) {
        c->phc = argon2::hashear(clave);
        guardar();
    }
    return identidadDe(*c);
}

bool Cuentas::completarInvitacion(const std::string& correo, const std::string& codigo, const std::string& clave,
                                  std::int64_t ahora, Identidad& identidad, std::string& error) {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    Cuenta* c = buscar(correo);
    const std::string esperado = c ? c->invitacionSha : std::string(64, '0');
    const bool coincide = cripto::iguales(sha(limpiarCodigo(codigo)), esperado);
    if (!c || c->activa() || c->invitacionSha.empty() || !coincide || c->invitacionVence <= ahora) {
        error = "El correo o el código de invitación no son correctos, o la invitación venció.";
        return false;
    }
    const std::string problema = problemaDeClave(clave, c->correo);
    if (!problema.empty()) {
        error = problema;
        return false;
    }
    c->phc = argon2::hashear(clave);
    c->claveCambiada = ahora;
    c->invitacionSha.clear();
    c->invitacionVence = 0;
    if (!guardar(error)) return false;
    identidad = identidadDe(*c);
    return true;
}

bool Cuentas::puedeRecibirCorreo(const std::string& correo, std::int64_t ahora) {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    Cuenta* c = buscar(correo);
    if (!c) return false;
    auto& v = c->correosRecientes;
    v.erase(std::remove_if(v.begin(), v.end(), [&](std::int64_t t) { return t <= ahora - 3600; }), v.end());
    if (v.size() >= kCorreosPorHora) return false;
    v.push_back(ahora);
    guardar();
    return true;
}

std::optional<std::string> Cuentas::pedirRecuperacion(const std::string& correo, std::int64_t ahora) {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    Cuenta* c = buscar(correo);
    if (!c || !c->activa()) return std::nullopt;
    auto& v = c->correosRecientes;
    v.erase(std::remove_if(v.begin(), v.end(), [&](std::int64_t t) { return t <= ahora - 3600; }), v.end());
    if (v.size() >= kCorreosPorHora) return std::nullopt;
    v.push_back(ahora);
    const std::string codigo = codigoNumerico(8);
    c->recuperacionSha = sha(codigo);
    c->recuperacionVence = ahora + kVidaRecuperacion;
    c->recuperacionIntentos = 0;
    if (!guardar()) return std::nullopt;
    return codigo;
}

bool Cuentas::recuperar(const std::string& correo, const std::string& codigo, const std::string& claveNueva,
                        std::int64_t ahora, std::string& error) {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    const std::string generico = "El código no es correcto o venció. Pedí uno nuevo si hace falta.";
    Cuenta* c = buscar(correo);
    if (!c || c->recuperacionSha.empty() || c->recuperacionVence <= ahora) {
        error = generico;
        return false;
    }
    if (!cripto::iguales(sha(limpiarCodigo(codigo)), c->recuperacionSha)) {
        if (++c->recuperacionIntentos >= kIntentosRecuperacion) {
            c->recuperacionSha.clear();
            c->recuperacionVence = 0;
        }
        guardar();
        error = generico;
        return false;
    }
    const std::string problema = problemaDeClave(claveNueva, c->correo);
    if (!problema.empty()) {
        error = problema;
        return false;
    }
    c->phc = argon2::hashear(claveNueva);
    c->claveCambiada = ahora;
    c->generacion++;
    c->recuperacionSha.clear();
    c->recuperacionVence = 0;
    c->recuperacionIntentos = 0;
    revocarDe(c->id);
    return guardar(error);
}

std::optional<Identidad> Cuentas::identidad(const std::string& cuenta, std::uint32_t generacion) {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    Cuenta* c = buscarId(cuenta);
    if (!c || !c->activa() || c->generacion != generacion) return std::nullopt;
    return identidadDe(*c);
}

std::optional<Identidad> Cuentas::identidadDeTokenPersonal(const std::string& token) {
    if (token.rfind(kPrefijoToken, 0) != 0 || token.size() > 200) return std::nullopt;
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    const std::string h = sha(token);
    for (const auto& t : tokens_) {
        if (!cripto::iguales(t.sha, h)) continue;
        Cuenta* c = buscarId(t.cuenta);
        if (!c || !c->activa() || c->generacion != t.generacion) return std::nullopt;
        return identidadDe(*c);
    }
    return std::nullopt;
}

std::optional<ClienteOAuth> Cuentas::cliente(const std::string& id) {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    for (const auto& c : clientes_) {
        if (c.id == id) return c;
    }
    return std::nullopt;
}

void Cuentas::guardarCliente(const ClienteOAuth& c) {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    clientes_.push_back(c);
    while (clientes_.size() > kMaxClientes) {
        auto viejo = std::min_element(clientes_.begin(), clientes_.end(),
                                      [](const ClienteOAuth& a, const ClienteOAuth& x) { return a.creado < x.creado; });
        clientes_.erase(viejo);
    }
    guardar();
}

void Cuentas::guardarRefresco(const Refresco& r, std::int64_t ahora) {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    podar(ahora);
    refrescos_.push_back(r);
    podar(ahora);
    guardar();
}

UsoRefresco Cuentas::usarRefresco(const std::string& token, const std::string& cliente, std::int64_t ahora, Refresco& r) {
    std::lock_guard<std::mutex> b(mutex_);
    sincronizar();
    const std::string h = sha(token);
    for (auto& x : refrescos_) {
        if (!cripto::iguales(x.sha, h)) continue;
        if (x.vence <= ahora || x.cliente != cliente) return UsoRefresco::Invalido;
        if (x.usado) {
            const std::string familia = x.familia;
            refrescos_.erase(std::remove_if(refrescos_.begin(), refrescos_.end(),
                                            [&](const Refresco& y) { return y.familia == familia; }),
                             refrescos_.end());
            guardar();
            return UsoRefresco::Reusado;
        }
        Cuenta* c = buscarId(x.cuenta);
        if (!c || !c->activa() || c->generacion != x.generacion) return UsoRefresco::Invalido;
        x.usado = true;
        r = x;
        guardar();
        return UsoRefresco::Ok;
    }
    return UsoRefresco::Invalido;
}

}  // namespace funshi::mcp::auth
