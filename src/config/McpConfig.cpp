#include "config/McpConfig.h"

#include <cstdlib>
#include <string>

namespace funshi::mcp::config {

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

McpConfig loadFromEnvironment() {
    McpConfig cfg;
    cfg.cliPath = envStr("FUNSHI_CLI_PATH");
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