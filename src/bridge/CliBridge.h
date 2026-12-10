#pragma once

#include "config/McpConfig.h"

#include <cstdint>
#include <memory>
#include <mutex>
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
    ~CliBridge();

    CliBridge(const CliBridge&) = default;
    CliBridge& operator=(const CliBridge&) = default;
    CliBridge(CliBridge&&) noexcept = default;
    CliBridge& operator=(CliBridge&&) noexcept = default;

    BridgeResult runCommandJson(const std::string& commandName, const std::string& argsJsonObject) const;

private:
    struct PersistentSession;
    struct SharedState;

    config::McpConfig cfg_;
    std::shared_ptr<SharedState> state_;

    std::string resolveCliExecutable() const;
    bool ensurePersistentSessionLocked() const;
    void closePersistentSessionLocked() const;
    bool runPersistentLocked(const std::string& commandName,
                             const std::string& argsJsonObject,
                             BridgeResult& out) const;
    BridgeResult runFallbackRequestFile(const std::string& commandName,
                                        const std::string& argsJsonObject) const;
};

} // namespace funshi::mcp::bridge
