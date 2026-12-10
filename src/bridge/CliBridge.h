#pragma once

#include "config/McpConfig.h"

#include <string>

namespace funshi::mcp::bridge {

struct BridgeResult {
    bool ok = false;
    int exitCode = 0;
    std::string stdoutText;
    std::string stderrText;
    std::string errorMessage;
};

class CliBridge {
public:
    explicit CliBridge(config::McpConfig cfg);

    BridgeResult runCommandJson(const std::string& commandName, const std::string& argsJsonObject) const;

private:
    config::McpConfig cfg_;
    std::string resolveCliExecutable() const;
};

} // namespace funshi::mcp::bridge