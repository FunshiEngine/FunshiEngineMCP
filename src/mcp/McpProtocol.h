#pragma once

#include "mcp/McpTypes.h"

#include <string>

namespace funshi::mcp::mcp {

bool parseJsonRpcRequest(const std::string& line, JsonRpcRequest& outReq);

std::string makeResultResponse(const std::string& idRaw, const std::string& resultJsonObject);

std::string makeErrorResponse(const std::string& idRaw, int code, const std::string& message);

std::string makeNotification(const std::string& method, const std::string& paramsJsonObject);

} // namespace funshi::mcp::mcp