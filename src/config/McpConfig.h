#pragma once

#include <filesystem>
#include <string>

namespace funshi::mcp::config {

struct McpConfig {
    std::string cliPath;
    bool readOnly = false;
    int httpPort = 0;
    std::string httpHost = "127.0.0.1";
    int processTimeoutMs = 120000;
};

std::filesystem::path resolveFunshiHome();
std::string discoverCliFromRegistry(const std::filesystem::path& funshiHome);
McpConfig loadFromEnvironment();

} // namespace funshi::mcp::config
