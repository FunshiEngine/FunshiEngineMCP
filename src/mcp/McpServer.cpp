#include "mcp/McpServer.h"

#include "mcp/McpProtocol.h"
#include "tools/CliToolCatalog.h"
#include "util/JsonUtil.h"

namespace funshi::mcp::mcp {

McpServer::McpServer(config::McpConfig cfg, bridge::CliBridge bridge)
    : cfg_(std::move(cfg)), bridge_(std::move(bridge)) {}

void McpServer::initializeTools() {
    registry_ = tools::ToolRegistry();
    tools::registerCliBridgeTools(registry_, cfg_, bridge_);
}

std::string McpServer::handleInitialize(const JsonRpcRequest& req) const {
    if (!req.hasId) {
        return "";
    }
    std::string result =
        "{\"protocolVersion\":\"2024-11-05\","
        "\"capabilities\":{\"tools\":{}},"
        "\"serverInfo\":{\"name\":\"FunshiEngineMCP\",\"version\":\"0.1.0\"}}";
    return makeResultResponse(req.idRaw, result);
}

std::string McpServer::handleToolsList(const JsonRpcRequest& req) const {
    if (!req.hasId) {
        return "";
    }
    std::string result = registry_.listToolsJson();
    return makeResultResponse(req.idRaw, result);
}

std::string McpServer::handleToolsCall(const JsonRpcRequest& req) const {
    if (!req.hasId) {
        return "";
    }
    std::string name;
    std::string argsObj = "{}";
    const std::string params = req.paramsRaw.empty() ? "{}" : req.paramsRaw;
    name = util::jsonGetStringField(params, "name");
    if (name.empty()) {
        return makeErrorResponse(req.idRaw, -32602, "Falta el parametro 'name'.");
    }
    std::string extracted;
    if (util::jsonExtractObjectByKey(params, "arguments", extracted)) {
        argsObj = extracted;
    }
    std::string toolResultJson = registry_.callTool(name, argsObj);
    return makeResultResponse(req.idRaw, toolResultJson);
}

std::string McpServer::handleMessage(const std::string& rawJsonLine) const {
    JsonRpcRequest req;
    if (!parseJsonRpcRequest(rawJsonLine, req)) {
        return makeErrorResponse("", -32700, "Solicitud JSON-RPC invalida.");
    }
    if (req.method == "initialize") {
        return handleInitialize(req);
    }
    if (req.method == "notifications/initialized") {
        return "";
    }
    if (req.method == "tools/list") {
        return handleToolsList(req);
    }
    if (req.method == "tools/call") {
        return handleToolsCall(req);
    }
    if (req.method == "ping") {
        if (!req.hasId) {
            return "";
        }
        return makeResultResponse(req.idRaw, "{}");
    }
    if (req.hasId) {
        return makeErrorResponse(req.idRaw, -32601, "Metodo no soportado: " + req.method);
    }
    return "";
}

} // namespace funshi::mcp::mcp