#include "tools/ToolRegistry.h"

#include "util/JsonUtil.h"

namespace funshi::mcp::tools {

void ToolRegistry::add(ToolDef def, ToolHandler handler) {
    RegisteredTool rt;
    rt.def = std::move(def);
    rt.handler = std::move(handler);
    tools_.push_back(std::move(rt));
}

std::string ToolRegistry::listToolsJson() const {
    std::string out = "{\"tools\":[";
    for (size_t i = 0; i < tools_.size(); ++i) {
        if (i > 0) {
            out += ",";
        }
        const ToolDef& t = tools_[i].def;
        out += "{\"name\":\"" + util::jsonEscape(t.name) + "\",";
        out += "\"description\":\"" + util::jsonEscape(t.description) + "\",";
        out += "\"inputSchema\":" + t.inputSchemaJson + "}";
    }
    out += "]}";
    return out;
}

std::string ToolRegistry::callTool(const std::string& name, const std::string& argumentsJsonObject) const {
    for (const auto& rt : tools_) {
        if (rt.def.name == name && rt.handler) {
            return rt.handler(argumentsJsonObject);
        }
    }
    return "{\"isError\":true,\"content\":[{\"type\":\"text\",\"text\":\"Herramienta no encontrada: " +
           util::jsonEscape(name) + "\"}]}";
}

} // namespace funshi::mcp::tools