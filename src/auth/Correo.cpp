#include "auth/Correo.h"

#include <cstdio>
#include <cstring>
#include <ctime>
#include <iostream>
#include <vector>

#ifdef FUNSHI_MCP_CON_CURL
#include <curl/curl.h>
#endif

#include "util/Cripto.h"
#include "util/Entorno.h"
#include "util/Texto.h"

namespace funshi::mcp::auth {

namespace {

// Nada de saltos de linea en encabezados (inyeccion de encabezados).
std::string sinSaltos(const std::string& s) {
    std::string r;
    for (char c : s) {
        if (c != '\r' && c != '\n') r.push_back(c);
    }
    return r;
}

std::string fechaRfc5322(std::int64_t ahora) {
    static const char* dias[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char* meses[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const std::time_t t = static_cast<std::time_t>(ahora);
    std::tm u{};
#ifdef _WIN32
    gmtime_s(&u, &t);
#else
    gmtime_r(&t, &u);
#endif
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%s, %02d %s %04d %02d:%02d:%02d +0000", dias[u.tm_wday % 7], u.tm_mday,
                  meses[u.tm_mon % 12], u.tm_year + 1900, u.tm_hour, u.tm_min, u.tm_sec);
    return buf;
}

std::string dominioDe(const std::string& correo) {
    const auto a = correo.find('@');
    return a == std::string::npos ? std::string("funshiengine.local") : correo.substr(a + 1);
}

// Solo la direccion de "Nombre <dir>".
std::string direccion(const std::string& s) {
    const auto a = s.find('<');
    const auto b = s.find('>');
    if (a != std::string::npos && b != std::string::npos && b > a) return s.substr(a + 1, b - a - 1);
    return s;
}

#ifdef FUNSHI_MCP_CON_CURL
struct Lectura {
    const std::string* datos;
    std::size_t pos = 0;
};

std::size_t leerCurl(char* destino, std::size_t tam, std::size_t n, void* usuario) {
    auto* l = static_cast<Lectura*>(usuario);
    const std::size_t max = tam * n;
    const std::size_t quedan = l->datos->size() - l->pos;
    const std::size_t k = quedan < max ? quedan : max;
    if (k) std::memcpy(destino, l->datos->data() + l->pos, k);
    l->pos += k;
    return k;
}

class EnviadorSmtp : public Enviador {
public:
    EnviadorSmtp(std::string url, std::string usuario, std::string clave, std::string de)
        : url_(std::move(url)), usuario_(std::move(usuario)), clave_(std::move(clave)), de_(std::move(de)) {
        curl_global_init(CURL_GLOBAL_DEFAULT);
    }
    std::string descripcion() const override { return "SMTP (" + url_ + ")"; }
    bool enviar(const Mensaje& m, std::string& error) override {
        CURL* c = curl_easy_init();
        if (!c) {
            error = "curl_easy_init fallo";
            return false;
        }
        const std::string texto = armarMensaje(de_, m, static_cast<std::int64_t>(std::time(nullptr)));
        Lectura lectura{&texto};
        const std::string desde = "<" + direccion(de_) + ">";
        const std::string para = "<" + sinSaltos(m.para) + ">";
        curl_slist* destinatarios = curl_slist_append(nullptr, para.c_str());
        curl_easy_setopt(c, CURLOPT_URL, url_.c_str());
        curl_easy_setopt(c, CURLOPT_USE_SSL, static_cast<long>(CURLUSESSL_ALL));
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
        if (!usuario_.empty()) curl_easy_setopt(c, CURLOPT_USERNAME, usuario_.c_str());
        if (!clave_.empty()) curl_easy_setopt(c, CURLOPT_PASSWORD, clave_.c_str());
        curl_easy_setopt(c, CURLOPT_MAIL_FROM, desde.c_str());
        curl_easy_setopt(c, CURLOPT_MAIL_RCPT, destinatarios);
        curl_easy_setopt(c, CURLOPT_READFUNCTION, leerCurl);
        curl_easy_setopt(c, CURLOPT_READDATA, &lectura);
        curl_easy_setopt(c, CURLOPT_UPLOAD, 1L);
        curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
        curl_easy_setopt(c, CURLOPT_TIMEOUT, 60L);
        curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "smtp,smtps");
        const CURLcode r = curl_easy_perform(c);
        curl_slist_free_all(destinatarios);
        curl_easy_cleanup(c);
        if (r != CURLE_OK) {
            error = std::string("SMTP: ") + curl_easy_strerror(r);
            return false;
        }
        return true;
    }

private:
    std::string url_, usuario_, clave_, de_;
};
#endif

class EnviadorComando : public Enviador {
public:
    EnviadorComando(std::string comando, std::string de) : comando_(std::move(comando)), de_(std::move(de)) {}
    std::string descripcion() const override { return "comando (" + comando_ + ")"; }
    bool enviar(const Mensaje& m, std::string& error) override {
        const std::string texto = armarMensaje(de_, m, static_cast<std::int64_t>(std::time(nullptr)));
#ifdef _WIN32
        FILE* p = _popen(comando_.c_str(), "wb");
#else
        FILE* p = popen(comando_.c_str(), "w");
#endif
        if (!p) {
            error = "No se pudo ejecutar " + comando_;
            return false;
        }
        const bool escrito = std::fwrite(texto.data(), 1, texto.size(), p) == texto.size();
#ifdef _WIN32
        const int estado = _pclose(p);
#else
        const int estado = pclose(p);
#endif
        if (!escrito || estado != 0) {
            error = comando_ + " termino con error (" + std::to_string(estado) + ")";
            return false;
        }
        return true;
    }

private:
    std::string comando_, de_;
};

}  // namespace

bool hayCurl() {
#ifdef FUNSHI_MCP_CON_CURL
    return true;
#else
    return false;
#endif
}

std::string armarMensaje(const std::string& de, const Mensaje& m, std::int64_t ahora) {
    const std::string remitente = sinSaltos(de);
    std::string cuerpo;
    // CRLF en todas las lineas; SMTP las exige.
    for (std::size_t i = 0; i < m.cuerpo.size(); ++i) {
        const char c = m.cuerpo[i];
        if (c == '\r') continue;
        if (c == '\n') {
            cuerpo += "\r\n";
        } else {
            cuerpo.push_back(c);
        }
    }
    std::string t;
    t += "Date: " + fechaRfc5322(ahora) + "\r\n";
    t += "From: " + remitente + "\r\n";
    t += "To: " + sinSaltos(m.para) + "\r\n";
    t += "Message-ID: <" + cripto::hex(cripto::aleatorio(12)) + "@" + dominioDe(direccion(remitente)) + ">\r\n";
    t += "Subject: =?UTF-8?B?" + texto::base64Codificar(sinSaltos(m.asunto)) + "?=\r\n";
    t += "MIME-Version: 1.0\r\n";
    t += "Content-Type: text/plain; charset=UTF-8\r\n";
    t += "Content-Transfer-Encoding: 8bit\r\n";
    t += "Auto-Submitted: auto-generated\r\n";
    t += "\r\n";
    t += cuerpo;
    if (t.size() < 2 || t.compare(t.size() - 2, 2, "\r\n") != 0) t += "\r\n";
    return t;
}

std::unique_ptr<Enviador> enviadorDesdeEntorno(std::string& error) {
    const std::string url = entorno::leer("FUNSHI_MCP_SMTP_URL");
    if (!url.empty()) {
        if (url.rfind("smtps://", 0) != 0 && url.rfind("smtp://", 0) != 0) {
            error = "FUNSHI_MCP_SMTP_URL debe empezar con smtps:// o smtp://";
            return nullptr;
        }
        const std::string usuario = entorno::leer("FUNSHI_MCP_SMTP_USUARIO");
        std::string de = entorno::leer("FUNSHI_MCP_SMTP_DE");
        if (de.empty()) de = usuario;
        if (de.empty()) {
            error = "Falta FUNSHI_MCP_SMTP_DE (o FUNSHI_MCP_SMTP_USUARIO)";
            return nullptr;
        }
#ifdef FUNSHI_MCP_CON_CURL
        return std::make_unique<EnviadorSmtp>(url, usuario, entorno::leer("FUNSHI_MCP_SMTP_CLAVE"), de);
#else
        error = "Este FunshiMCP se compilo sin libcurl: no puede usar SMTP. Usa FUNSHI_MCP_COMANDO_CORREO.";
        return nullptr;
#endif
    }
    const std::string comando = entorno::leer("FUNSHI_MCP_COMANDO_CORREO");
    if (!comando.empty()) {
        const std::string de = entorno::leer("FUNSHI_MCP_CORREO_DE");
        if (de.empty()) {
            error = "Falta FUNSHI_MCP_CORREO_DE (remitente)";
            return nullptr;
        }
        return std::make_unique<EnviadorComando>(comando, de);
    }
    return nullptr;
}

ColaCorreo::ColaCorreo(std::unique_ptr<Enviador> enviador) : enviador_(std::move(enviador)) {
    hilo_ = std::thread([this] { trabajar(); });
}

ColaCorreo::~ColaCorreo() {
    {
        std::lock_guard<std::mutex> b(mutex_);
        fin_ = true;
    }
    cv_.notify_all();
    if (hilo_.joinable()) hilo_.join();
}

void ColaCorreo::encolar(Mensaje m) {
    {
        std::lock_guard<std::mutex> b(mutex_);
        if (pendientes_.size() >= 50) return;
        pendientes_.push_back(std::move(m));
    }
    cv_.notify_one();
}

void ColaCorreo::trabajar() {
    while (true) {
        Mensaje m;
        {
            std::unique_lock<std::mutex> b(mutex_);
            cv_.wait(b, [&] { return fin_ || !pendientes_.empty(); });
            if (pendientes_.empty()) return;
            m = std::move(pendientes_.front());
            pendientes_.pop_front();
        }
        std::string error;
        if (!enviador_->enviar(m, error)) {
            // Sin el destinatario ni el contenido: puede llevar un codigo.
            std::cerr << "[FunshiMCP] no se pudo mandar un correo: " << error << "\n";
        }
    }
}

}  // namespace funshi::mcp::auth
