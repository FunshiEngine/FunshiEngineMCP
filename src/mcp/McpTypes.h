#pragma once

#include <string>

namespace funshi::mcp::mcp {

struct JsonRpcRequest {
    std::string jsonrpc;
    std::string idRaw;
    bool hasId = false;
    std::string method;
    std::string paramsRaw;
};

} // namespace funshi::mcp::mcp