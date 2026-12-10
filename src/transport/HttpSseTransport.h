#pragma once

#include "mcp/McpServer.h"

#include <string>

namespace funshi::mcp::transport {

int runHttpSse(mcp::McpServer& server, const std::string& host, int port);

} // namespace funshi::mcp::transport