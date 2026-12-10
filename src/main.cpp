#include "bridge/CliBridge.h"
#include "config/McpConfig.h"
#include "mcp/McpServer.h"
#include "transport/HttpSseTransport.h"
#include "transport/StdioTransport.h"

#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    funshi::mcp::config::McpConfig cfg = funshi::mcp::config::loadFromEnvironment();

    bool useHttp = false;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--http") {
            useHttp = true;
        } else if (arg == "--port" && i + 1 < argc) {
            try {
                cfg.httpPort = std::stoi(argv[++i]);
            } catch (...) {
                std::cerr << "Puerto invalido\n";
                return 2;
            }
        } else if (arg == "--host" && i + 1 < argc) {
            cfg.httpHost = argv[++i];
        } else if (arg == "--cli" && i + 1 < argc) {
            cfg.cliPath = argv[++i];
        } else if (arg == "--help" || arg == "-h") {
            std::cout << "FunshiEngineMCP - Servidor MCP para FunshiEngine\n"
                      << "Uso: FunshiMCP [--http] [--host H] [--port P] [--cli RUTA]\n"
                      << "Variables: FUNSHI_CLI_PATH, FUNSHI_MCP_READ_ONLY, FUNSHI_MCP_HTTP_HOST, FUNSHI_MCP_HTTP_PORT, FUNSHI_MCP_TIMEOUT_MS\n";
            return 0;
        }
    }

    if (cfg.httpPort <= 0 && useHttp) {
        cfg.httpPort = 8787;
    }

    funshi::mcp::bridge::CliBridge bridge(cfg);
    funshi::mcp::mcp::McpServer server(cfg, bridge);
    server.initializeTools();

    if (useHttp || cfg.httpPort > 0) {
        int port = cfg.httpPort > 0 ? cfg.httpPort : 8787;
        return funshi::mcp::transport::runHttpSse(server, cfg.httpHost, port);
    }

    return funshi::mcp::transport::runStdio(server);
}
