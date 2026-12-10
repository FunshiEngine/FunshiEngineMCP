#pragma once

#include <functional>
#include <string>
#include <vector>

namespace funshi::mcp::tools {

struct ToolDef {
    std::string name;
    std::string description;
    std::string inputSchemaJson;
};

using ToolHandler = std::function<std::string(const std::string& argumentsJsonObject)>;

struct RegisteredTool {
    ToolDef def;
    ToolHandler handler;
};

class ToolRegistry {
public:
    void add(ToolDef def, ToolHandler handler);
    std::string listToolsJson() const;
    std::string callTool(const std::string& name, const std::string& argumentsJsonObject) const;

private:
    std::vector<RegisteredTool> tools_;
};

} // namespace funshi::mcp::tools