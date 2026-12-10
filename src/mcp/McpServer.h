#pragma once

#include "bridge/CliBridge.h"
#include "config/McpConfig.h"
#include "mcp/McpTypes.h"
#include "tools/ToolRegistry.h"

#include <string>

namespace funshi::mcp::mcp {

class McpServer {
public:
    McpServer(config::McpConfig cfg, bridge::CliBridge bridge);

    void initializeTools();

    std::string handleMessage(const std::string& rawJsonLine) const;

private:
    config::McpConfig cfg_;
    bridge::CliBridge bridge_;
    mutable tools::ToolRegistry registry_;

    std::string handleInitialize(const JsonRpcRequest& req) const;
    std::string handleToolsList(const JsonRpcRequest& req) const;
    std::string handleToolsCall(const JsonRpcRequest& req) const;
};

} // namespace funshi::mcp::mcp