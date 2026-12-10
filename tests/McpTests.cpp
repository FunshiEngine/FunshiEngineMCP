#include "bridge/CliBridge.h"
#include "config/McpConfig.h"
#include "tools/CliToolCatalog.h"
#include "tools/ToolRegistry.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#ifndef _WIN32
#include <sys/stat.h>
#endif

namespace {

namespace fs = std::filesystem;

int gFallos = 0;

void check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FALLO] " << msg << "\n";
        ++gFallos;
    }
}

struct TempDir {
    fs::path path;
    explicit TempDir(const std::string& prefix) {
        const auto t = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / (prefix + "_" + std::to_string(t));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void testRegistryDiscovery() {
    TempDir tmp("funshi_mcp_reg");
    const fs::path fakeCli = tmp.path / "FunshiCLI";
    {
        std::ofstream f(fakeCli);
        f << "#!/bin/sh\nexit 0\n";
    }
    const fs::path regDir = tmp.path / "registry";
    fs::create_directories(regDir);
    {
        std::ofstream f(regDir / "cli.json");
        nlohmann::json reg = {
            {"schemaVersion", 1},
            {"tool", "cli"},
            {"executable", fakeCli.string()},
        };
        f << reg.dump(2);
    }
    const std::string found = funshi::mcp::config::discoverCliFromRegistry(tmp.path);
    check(found == fakeCli.lexically_normal().string(),
          "discoverCliFromRegistry lee executable desde FUNSHI_HOME/registry/cli.json");
}

#ifndef _WIN32
void testPersistentJsonlAndDynamicSchema() {
    TempDir tmp("funshi_mcp_jsonl");
    const fs::path mockCli = tmp.path / "mock_cli.sh";
    {
        std::ofstream f(mockCli);
        f << "#!/bin/sh\n"
          << "if [ \"$1\" = \"--serve-jsonl\" ]; then\n"
          << "  while IFS= read -r line; do\n"
          << "    case \"$line\" in\n"
          << "      *'\"command\":\"command.schema\"'*)\n"
          << "        echo '{\"id\":1,\"ok\":true,\"result\":{\"count\":2,\"commands\":[{\"command\":\"asset.pixel.render\",\"description\":\"Render pixel art\",\"usesProject\":true,\"args\":[{\"name\":\"path\",\"type\":\"ruta\",\"required\":true,\"description\":\"Ruta PNG\"},{\"name\":\"width\",\"type\":\"entero\",\"required\":false,\"description\":\"Ancho\"}]},{\"command\":\"asset.pixel.palette\",\"description\":\"Extraer paleta\",\"usesProject\":false,\"args\":[{\"name\":\"preset\",\"type\":\"texto\",\"required\":false,\"description\":\"Preset\"}]}]}}'\n"
          << "        ;;\n"
          << "      *'\"command\":\"asset.pixel.palette\"'*)\n"
          << "        echo '{\"id\":2,\"ok\":true,\"result\":{\"preset\":\"gb4\",\"count\":4}}'\n"
          << "        ;;\n"
          << "      *)\n"
          << "        echo '{\"ok\":false,\"error\":{\"code\":\"unknown\",\"message\":\"nope\"}}'\n"
          << "        ;;\n"
          << "    esac\n"
          << "  done\n"
          << "fi\n";
    }
    chmod(mockCli.c_str(), 0755);

    funshi::mcp::config::McpConfig cfg;
    cfg.cliPath = mockCli.string();
    funshi::mcp::bridge::CliBridge bridge(cfg);
    funshi::mcp::tools::ToolRegistry registry;
    funshi::mcp::tools::registerCliBridgeTools(registry, cfg, bridge);

    const std::string listJson = registry.listToolsJson();
    const auto parsedList = nlohmann::json::parse(listJson, nullptr, false);
    const auto& toolsArr = (parsedList.is_object() && parsedList.contains("tools")) ? parsedList["tools"] : parsedList;
    check(!parsedList.is_discarded() && toolsArr.is_array() && toolsArr.size() == 3,
          "registerCliBridgeTools descubre comandos dinamicamente desde command.schema (+ funshi.capabilities)");

    bool foundPixelRender = false;
    if (toolsArr.is_array()) {
        for (const auto& t : toolsArr) {
            if (t.is_object() && t.value("name", "") == "asset.pixel.render") {
                foundPixelRender = t["inputSchema"]["properties"].contains("path") &&
                                   t["inputSchema"]["properties"]["width"].value("type", "") == "integer" &&
                                   t["inputSchema"]["properties"].contains("project");
            }
        }
    }
    check(foundPixelRender, "esquema dinamico preserva properties, tipos y project");

    const std::string callResp = registry.callTool("asset.pixel.palette", "{\"preset\":\"gb4\"}");
    check(callResp.find("gb4") != std::string::npos && callResp.find("\"isError\":true") == std::string::npos,
          "callTool ejecuta sobre la sesion persistente --serve-jsonl");
}
#endif

} // namespace

int main() {
    testRegistryDiscovery();
#ifndef _WIN32
    testPersistentJsonlAndDynamicSchema();
#endif
    if (gFallos > 0) {
        std::cerr << gFallos << " pruebas fallaron.\n";
        return 1;
    }
    std::cout << "Todas las pruebas de FunshiEngineMCP pasaron.\n";
    return 0;
}
