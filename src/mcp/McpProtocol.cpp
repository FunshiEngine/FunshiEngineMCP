#include "mcp/McpProtocol.h"

#include "util/JsonUtil.h"

namespace funshi::mcp::mcp {

bool parseJsonRpcRequest(const std::string& line, JsonRpcRequest& outReq) {
    outReq.jsonrpc = funshi::mcp::util::jsonGetStringField(line, "jsonrpc");
    outReq.method = funshi::mcp::util::jsonGetStringField(line, "method");
    if (outReq.method.empty()) {
        return false;
    }
    outReq.idRaw.clear();
    outReq.hasId = false;
    const std::string idKey = "\"id\"";
    size_t p = line.find(idKey);
    if (p != std::string::npos) {
        size_t q = p + idKey.size();
        while (q < line.size() && (line[q] == ' ' || line[q] == '\t' || line[q] == '\n' || line[q] == '\r')) {
            q++;
        }
        if (q < line.size() && line[q] == ':') {
            q++;
            while (q < line.size() && (line[q] == ' ' || line[q] == '\t')) {
                q++;
            }
            if (q < line.size()) {
                if (line[q] == '"') {
                    outReq.hasId = true;
                    std::string tmp = "{\"id\":\"";
                    size_t r = q + 1;
                    std::string val;
                    while (r < line.size()) {
                        if (line[r] == '\\' && r + 1 < line.size()) {
                            val += line[r];
                            val += line[r + 1];
                            r += 2;
                            continue;
                        }
                        if (line[r] == '"') {
                            break;
                        }
                        val += line[r++];
                    }
                    outReq.idRaw = '"' + val + '"';
                } else if ((line[q] >= '0' && line[q] <= '9') || line[q] == '-') {
                    outReq.hasId = true;
                    size_t r = q;
                    while (r < line.size() && (line[r] >= '0' && line[r] <= '9')) {
                        r++;
                    }
                    outReq.idRaw = line.substr(q, r - q);
                }
            }
        }
    }
    outReq.paramsRaw.clear();
    if (funshi::mcp::util::jsonExtractObjectByKey(line, "params", outReq.paramsRaw)) {
    } else {
        outReq.paramsRaw = "{}";
    }
    return true;
}

std::string makeResultResponse(const std::string& idRaw, const std::string& resultJsonObject) {
    std::string idPart = idRaw.empty() ? "null" : idRaw;
    return "{\"jsonrpc\":\"2.0\",\"id\":" + idPart + ",\"result\":" + resultJsonObject + "}";
}

std::string makeErrorResponse(const std::string& idRaw, int code, const std::string& message) {
    std::string idPart = idRaw.empty() ? "null" : idRaw;
    return "{\"jsonrpc\":\"2.0\",\"id\":" + idPart + ",\"error\":{\"code\":" + std::to_string(code) +
           ",\"message\":\"" + funshi::mcp::util::jsonEscape(message) + "\"}}";
}

std::string makeNotification(const std::string& method, const std::string& paramsJsonObject) {
    return "{\"jsonrpc\":\"2.0\",\"method\":\"" + funshi::mcp::util::jsonEscape(method) +
           "\",\"params\":" + paramsJsonObject + "}";
}

} // namespace funshi::mcp::mcp