#include "config/McpConfig.h"

#include <nlohmann/json.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace funshi::mcp::config {

namespace fs = std::filesystem;

namespace {

std::string envStr(const char* name) {
    const char* v = std::getenv(name);
    if (v == nullptr) {
        return "";
    }
    return std::string(v);
}

bool envTruthy(const char* name) {
    const std::string v = envStr(name);
    return v == "1" || v == "true" || v == "TRUE" || v == "yes" || v == "YES";
}

int envInt(const char* name, int fallback) {
    const std::string v = envStr(name);
    if (v.empty()) {
        return fallback;
    }
    try {
        return std::stoi(v);
    } catch (...) {
        return fallback;
    }
}

} // namespace

fs::path resolveFunshiHome() {
    const std::string envHome = envStr("FUNSHI_HOME");
    if (!envHome.empty()) {
        std::error_code ec;
        fs::path p(envHome);
        if (!p.is_absolute()) {
            p = fs::absolute(p, ec);
        }
        return ec ? fs::path(envHome) : p.lexically_normal();
    }
#ifdef _WIN32
    const std::string localApp = envStr("LOCALAPPDATA");
    if (!localApp.empty()) {
        return (fs::path(localApp) / "FunshiEngine").lexically_normal();
    }
    const std::string appData = envStr("APPDATA");
    if (!appData.empty()) {
        return (fs::path(appData) / "FunshiEngine").lexically_normal();
    }
#else
    const std::string xdg = envStr("XDG_DATA_HOME");
    if (!xdg.empty()) {
        return (fs::path(xdg) / "FunshiEngine").lexically_normal();
    }
    const std::string home = envStr("HOME");
    if (!home.empty()) {
        return (fs::path(home) / ".local" / "share" / "FunshiEngine").lexically_normal();
    }
#endif
    return {};
}

std::string discoverCliFromRegistry(const fs::path& funshiHome) {
    if (funshiHome.empty()) {
        return "";
    }
    const fs::path regFile = funshiHome / "registry" / "cli.json";
    std::error_code ec;
    if (!fs::is_regular_file(regFile, ec)) {
        return "";
    }
    std::ifstream ifs(regFile, std::ios::binary);
    if (!ifs) {
        return "";
    }
    const auto j = nlohmann::json::parse(ifs, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        return "";
    }
    std::string exe = j.value("executable", std::string());
    if (exe.empty()) {
        exe = j.value("command", std::string());
    }
    if (exe.empty()) {
        return "";
    }
    const fs::path exePath(exe);
    if (!fs::is_regular_file(exePath, ec)) {
        return "";
    }
    return exePath.lexically_normal().string();
}

McpConfig loadFromEnvironment() {
    McpConfig cfg;
    cfg.cliPath = envStr("FUNSHI_CLI_PATH");
    if (cfg.cliPath.empty()) {
        cfg.cliPath = discoverCliFromRegistry(resolveFunshiHome());
    }
    cfg.readOnly = envTruthy("FUNSHI_MCP_READ_ONLY");
    cfg.httpPort = envInt("FUNSHI_MCP_HTTP_PORT", 0);
    const std::string host = envStr("FUNSHI_MCP_HTTP_HOST");
    if (!host.empty()) {
        cfg.httpHost = host;
    }
    cfg.processTimeoutMs = envInt("FUNSHI_MCP_TIMEOUT_MS", 120000);
    if (cfg.processTimeoutMs < 1000) {
        cfg.processTimeoutMs = 1000;
    }
    return cfg;
}

} // namespace funshi::mcp::config
