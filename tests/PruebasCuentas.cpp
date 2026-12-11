// Cuentas del modo remoto: Argon2id, el archivo cifrado, los limites de
// intentos y el armado de correos.
#include "Pruebas.h"

#include <fstream>

#include "auth/Correo.h"
#include "auth/Cuentas.h"
#include "auth/Limites.h"
#include "transporte/OAuth.h"
#include "util/Argon2.h"
#include "util/Cifrado.h"
#include "util/Cripto.h"
#include "util/Rutas.h"

using namespace funshi::mcp;
namespace fs = std::filesystem;

namespace {

fs::path carpetaNueva(const std::string& nombre) {
    const fs::path p = pruebas::carpetaTemporal() / ("cuentas-" + nombre);
    std::error_code ec;
    fs::remove_all(p, ec);
    return p;
}

std::string leer(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}

}  // namespace

PRUEBA(argon2_vectores) {
    // RFC 9106, seccion 5.3 (Argon2id con secreto y datos asociados).
    const std::string tag = argon2::crudo(std::string(32, '\x01'), std::string(16, '\x02'), 32, 3, 4, 32,
                                          std::string(8, '\x03'), std::string(12, '\x04'));
    VERIFICAR_IGUAL(cripto::hex(tag), std::string("0d640df58d78766c08c037a34a8b53c9d01ef0452d75b65eb52520e96b01e659"));
    // Calculado con argon2-cffi: el formato PHC es compatible con otras bibliotecas.
    const std::string phc =
        "$argon2id$v=19$m=19456,t=2,p=1$c2FsdHNhbHRzYWx0c2FsdA$iPOQ5f2O21FsjnBvo1AiFcDuSXciCnKUrXFO+yfgNoM";
    VERIFICAR(argon2::verificar("correct horse battery", phc));
    VERIFICAR(!argon2::verificar("correct horse batterz", phc));
    VERIFICAR(!argon2::necesitaRehash(phc));
    VERIFICAR(argon2::necesitaRehash("$argon2id$v=19$m=4096,t=1,p=1$c2FsdHNhbHRzYWx0c2FsdA$iPOQ5f2O21FsjnBvo1AiFcDuSXciCnKUrXFO+yfgNoM"));
    // Ida y vuelta, con sal distinta cada vez.
    const std::string a = argon2::hashear("una clave cualquiera");
    const std::string b = argon2::hashear("una clave cualquiera");
    VERIFICAR(a != b);
    VERIFICAR(argon2::verificar("una clave cualquiera", a));
    VERIFICAR(!argon2::verificar("otra clave cualquiera", a));
    // Lo que no es un hash valido nunca verifica (ni explota).
    for (const char* malo : {"", "$argon2id$", "$argon2i$v=19$m=19456,t=2,p=1$c2FsdA$aGFzaA", "$argon2id$v=19$m=999999999,t=2,p=1$c2FsdA$aGFzaA",
                             "$argon2id$v=19$m=19456,t=2,p=1$$"}) {
        VERIFICAR(!argon2::verificar("x", malo));
    }
}

PRUEBA(cifrado_sellar_y_abrir) {
    const std::string llave = cripto::aleatorio(32);
    const std::string sobre = cifrado::sellar(llave, "datos secretos", "contexto");
    VERIFICAR(sobre.find("datos secretos") == std::string::npos);
    VERIFICAR(cifrado::abrir(llave, sobre, "contexto") == std::optional<std::string>("datos secretos"));
    VERIFICAR(!cifrado::abrir(cripto::aleatorio(32), sobre, "contexto"));
    VERIFICAR(!cifrado::abrir(llave, sobre, "otro contexto"));
    std::string tocado = sobre;
    tocado.back() = static_cast<char>(tocado.back() ^ 1);
    VERIFICAR(!cifrado::abrir(llave, tocado, "contexto"));
    VERIFICAR(!cifrado::abrir(llave, sobre.substr(0, 10), "contexto"));
    VERIFICAR(cifrado::sellar(llave, "x", "c") != cifrado::sellar(llave, "x", "c"));  // nonce aleatorio
}

PRUEBA(cuentas_archivo_cifrado) {
    const fs::path carpeta = carpetaNueva("disco");
    std::string error, codigo;
    {
        auto c = auth::Cuentas::abrir(carpeta, error);
        VERIFICAR(c != nullptr);
        VERIFICAR(!c->hayCuentas());
        VERIFICAR(c->invitar("carla@ejemplo.com", false, 1000, codigo, error));
        auth::Identidad id;
        VERIFICAR(c->completarInvitacion("carla@ejemplo.com", codigo, "la clave de carla 2026", 1000, id, error));
    }
    // En disco no se lee nada: ni el correo ni el hash.
    const std::string datos = leer(carpeta / "usuarios.dat");
    VERIFICAR(!datos.empty());
    VERIFICAR(datos.find("carla") == std::string::npos);
    VERIFICAR(datos.find("argon2id") == std::string::npos);
    // Al volver a abrir sigue todo.
    {
        auto c = auth::Cuentas::abrir(carpeta, error);
        VERIFICAR(c != nullptr);
        VERIFICAR(c->entrar("Carla@Ejemplo.com", "la clave de carla 2026").has_value());
        VERIFICAR(!c->entrar("carla@ejemplo.com", "otra clave cualquiera").has_value());
    }
    // Con otra llave no abre, y el archivo queda como estaba.
    fs::remove(carpeta / "usuarios.llave");
    VERIFICAR(auth::Cuentas::abrir(carpeta, error) == nullptr);
    VERIFICAR(error.find("descifrar") != std::string::npos);
    VERIFICAR(leer(carpeta / "usuarios.dat") == datos);
}

PRUEBA(cuentas_ve_cambios_de_la_terminal) {
    // El servidor tiene el archivo abierto y la terminal invita a alguien.
    const fs::path carpeta = carpetaNueva("sincronia");
    std::string error, codigo;
    auto servidor = auth::Cuentas::abrir(carpeta, error);
    VERIFICAR(servidor != nullptr);
    VERIFICAR(servidor->invitar("primera@ejemplo.com", false, 1000, codigo, error));
    auto terminal = auth::Cuentas::abrir(carpeta, error);
    VERIFICAR(terminal != nullptr);
    VERIFICAR(terminal->invitar("segunda@ejemplo.com", false, 1000, codigo, error));
    auth::Identidad id;
    VERIFICAR(servidor->completarInvitacion("segunda@ejemplo.com", codigo, "la clave de la segunda", 1000, id, error));
    // Y lo que escribio el servidor despues no borro a nadie.
    auto otra = auth::Cuentas::abrir(carpeta, error);
    VERIFICAR(otra != nullptr);
    VERIFICAR_IGUAL(otra->listar().size(), static_cast<std::size_t>(2));
}

PRUEBA(cuentas_reglas) {
    auto c = auth::Cuentas::enMemoria();
    std::string error, codigo;
    VERIFICAR(!c->invitar("no es un correo", false, 1000, codigo, error));
    VERIFICAR(c->invitar("dani@ejemplo.com", false, 1000, codigo, error));
    // La invitacion vence a los 7 dias.
    auth::Identidad id;
    VERIFICAR(!c->completarInvitacion("dani@ejemplo.com", codigo, "la clave de dani 2026", 1000 + auth::Cuentas::kVidaInvitacion + 1,
                                      id, error));
    // Renovarla da otro codigo; el viejo ya no sirve. Acepta el codigo con espacios.
    std::string nuevo;
    VERIFICAR(c->invitar("dani@ejemplo.com", false, 2000, nuevo, error));
    VERIFICAR(!c->completarInvitacion("dani@ejemplo.com", codigo, "la clave de dani 2026", 2000, id, error));
    VERIFICAR(c->completarInvitacion("dani@ejemplo.com", " " + nuevo + " ", "la clave de dani 2026", 2000, id, error));
    // Con cuenta activa no se puede volver a invitar: hay que restablecer.
    VERIFICAR(!c->invitar("dani@ejemplo.com", false, 2000, nuevo, error));
    VERIFICAR(c->restablecer("dani@ejemplo.com", 3000, nuevo, error));
    VERIFICAR(!c->entrar("dani@ejemplo.com", "la clave de dani 2026").has_value());
    // Claves que no sirven.
    VERIFICAR(!auth::Cuentas::problemaDeClave("corta", "a@b.co").empty());
    VERIFICAR(!auth::Cuentas::problemaDeClave("aaaaaaaaaaaaaaaa", "a@b.co").empty());
    VERIFICAR(!auth::Cuentas::problemaDeClave("dani@ejemplo.com", "dani@ejemplo.com").empty());
    VERIFICAR(!auth::Cuentas::problemaDeClave("password1234", "a@b.co").empty());
    VERIFICAR(auth::Cuentas::problemaDeClave("una frase que recuerdo bien", "a@b.co").empty());
    // Codigos de recuperacion: limite de correos por hora y de intentos.
    VERIFICAR(c->completarInvitacion("dani@ejemplo.com", nuevo, "la clave de dani 2027", 3000, id, error));
    int pedidos = 0;
    for (int i = 0; i < 5; ++i) pedidos += c->pedirRecuperacion("dani@ejemplo.com", 4000).has_value() ? 1 : 0;
    VERIFICAR_IGUAL(pedidos, static_cast<int>(auth::Cuentas::kCorreosPorHora));
    VERIFICAR(!c->pedirRecuperacion("nadie@ejemplo.com", 4000).has_value());
    const auto codigoRecuperacion = c->pedirRecuperacion("dani@ejemplo.com", 4000 + 3601);
    VERIFICAR(codigoRecuperacion.has_value());
    for (int i = 0; i < auth::Cuentas::kIntentosRecuperacion; ++i) {
        VERIFICAR(!c->recuperar("dani@ejemplo.com", "99999999x", "otra clave de dani 1", 7700, error));
    }
    // Despues de tantos intentos fallidos, ni el codigo bueno sirve.
    VERIFICAR(!c->recuperar("dani@ejemplo.com", *codigoRecuperacion, "otra clave de dani 1", 7700, error));
}

PRUEBA(limites_espera_creciente) {
    auth::Limites l;
    for (int i = 0; i < auth::Limites::kLibres - 1; ++i) l.fallo("x", 100);
    VERIFICAR_IGUAL(l.espera("x", 100), std::int64_t{0});
    l.fallo("x", 100);
    VERIFICAR_IGUAL(l.espera("x", 100), auth::Limites::kEsperaInicial);
    l.fallo("x", 100);
    VERIFICAR_IGUAL(l.espera("x", 100), 2 * auth::Limites::kEsperaInicial);
    for (int i = 0; i < 20; ++i) l.fallo("x", 100);
    VERIFICAR_IGUAL(l.espera("x", 100), auth::Limites::kEsperaMaxima);
    VERIFICAR_IGUAL(l.espera("otra", 100), std::int64_t{0});
    l.acierto("x");
    VERIFICAR_IGUAL(l.espera("x", 100), std::int64_t{0});
}

PRUEBA(correo_mensaje_sin_inyeccion) {
    auth::Mensaje m{"ana@ejemplo.com\r\nBcc: espia@ejemplo.com", "C\xc3\xb3" "digo\r\nBcc: espia@ejemplo.com", "Hola\nchau"};
    const std::string t = auth::armarMensaje("FunshiMCP <mcp@ejemplo.com>", m, 0);
    VERIFICAR(t.find("\r\nBcc:") == std::string::npos);
    VERIFICAR(t.find("Subject: =?UTF-8?B?") != std::string::npos);
    VERIFICAR(t.find("Date: Thu, 01 Jan 1970 00:00:00 +0000\r\n") != std::string::npos);
    VERIFICAR(t.find("\r\n\r\nHola\r\nchau\r\n") != std::string::npos);
    VERIFICAR(t.find("@ejemplo.com>\r\n") != std::string::npos);  // Message-ID con el dominio del remitente
}

PRUEBA(oauth_origen_de_solicitud) {
    transporte::SolicitudHttp s;
    VERIFICAR_IGUAL(transporte::origenDeSolicitud(s), std::string("local"));
    s.encabezados["x-forwarded-for"] = "1.2.3.4, 203.0.113.9";
    VERIFICAR_IGUAL(transporte::origenDeSolicitud(s), std::string("203.0.113.9"));
    s.encabezados["cf-connecting-ip"] = "198.51.100.2";
    VERIFICAR_IGUAL(transporte::origenDeSolicitud(s), std::string("198.51.100.2"));
    s.encabezados["cf-connecting-ip"] = "<script>";
    VERIFICAR_IGUAL(transporte::origenDeSolicitud(s), std::string("desconocido"));
    VERIFICAR(transporte::recursoDeEsteServidor("", "https://a.example"));
    VERIFICAR(transporte::recursoDeEsteServidor("https://A.example/mcp", "https://a.example"));
    VERIFICAR(transporte::recursoDeEsteServidor("https://a.example/", "https://a.example"));
    VERIFICAR(!transporte::recursoDeEsteServidor("https://a.example.atacante.com/mcp", "https://a.example"));
}
