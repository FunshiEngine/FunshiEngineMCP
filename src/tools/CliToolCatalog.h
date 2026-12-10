#pragma once

#include "bridge/CliBridge.h"
#include "config/McpConfig.h"
#include "tools/ToolRegistry.h"

namespace funshi::mcp::tools {

void registerCliBridgeTools(ToolRegistry& registry, const config::McpConfig& cfg, bridge::CliBridge& bridge);

} // namespace funshi::mcp::tools