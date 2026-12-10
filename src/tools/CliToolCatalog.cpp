#include "tools/CliToolCatalog.h"

#include "util/JsonUtil.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <unordered_set>
#include <vector>

namespace funshi::mcp::tools {

namespace {

bool isMutatingCommand(const std::string& name) {
    static const std::vector<std::string> prefixes = {
        "project.create", "project.src.create", "project.src.write", "project.src.write_batch",
        "project.src.patch", "project.src.delete", "project.src.rename", "project.dir.import",
        "project.fs.create", "file.create", "scene.save", "scene.object.", "scene.objects.",
        "scene.material.", "scene.tilemap.", "scene.ui.", "asset.import", "asset.create",
        "asset.material.create", "asset.skybox.create", "asset.mesh.create", "asset.music.create",
        "asset.pixel.render", "asset.pixel.quantize", "asset.pixel.tileset", "asset.pixel.generate",
        "asset.terrain.generate", "asset.terrain.resize",
        "assets.create", "batch", "prefab.create", "prefabs.create", "prefab.instantiate",
        "project.export", "script.delete", "trash.restore", "trash.empty", "asset.delete",
        "asset.sprite.slice", "script.compile", "scene.script.", "scene.undo", "scene.redo",
        "scene.autosave", "diagnostics.clear", "data.copy", "project.config.set",
        "scene.camera.setActive", "engine.launch", "cli.config.set", "agente.procesar",
        "input.action.", "input.binding.", "input.preset.", "toolchain.install",
        "android.deploy", "android.logcat", "android.screenshot", "export.inspect"
    };
    for (const auto& p : prefixes) {
        if (name.rfind(p, 0) == 0) {
            return true;
        }
    }
    return false;
}

std::vector<std::string> allCliCommandNames() {
    return {
        "help", "version",
        "project.create", "project.list", "project.config.get", "project.config.set",
        "project.src.create", "project.src.list", "project.src.read", "project.src.write",
        "project.src.write_batch", "scripts.create", "project.src.patch", "project.src.delete",
        "project.src.rename", "project.save.get", "project.save.set", "project.save.clear",
        "project.dir.import", "project.fs.create", "file.create",
        "scene.list", "scene.objects", "scene.object.get", "scene.object.getglobalpos",
        "scene.object.settransform", "scene.object.setcomponent", "scene.hierarchy",
        "scene.save", "scene.object.setparent", "scene.object.addcomponent", "scene.object.create",
        "scene.objects.create", "scene.object.addcomponents", "scene.object.removecomponents",
        "scene.object.clone", "scene.object.removecomponent", "scene.object.unparent",
        "scene.object.settag", "scene.object.setactive", "scene.object.components",
        "scene.object.findbytag", "scene.object.findbyname", "scene.object.getglobaltransform",
        "scene.viewport", "scene.bounds", "scene.bounds3d", "scene.render", "scene.render3d",
        "scene.simulate", "scene.material.apply",
        "scene.tilemap.info", "scene.tilemap.layer.add", "scene.tilemap.layer.remove",
        "scene.tilemap.layer.set", "scene.tilemap.paint", "scene.tilemap.tile.get",
        "scene.ui.list", "scene.ui.widget.set", "scene.ui.widget.remove", "scene.ui.group.set",
        "scene.ui.layout", "scene.ui.layer.add", "scene.ui.layer.set", "scene.ui.layer.remove",
        "asset.import", "asset.list", "asset.delete", "asset.info", "asset.audio.info",
        "asset.create", "asset.material.create", "asset.skybox.create", "asset.mesh.create",
        "asset.mesh.info", "asset.mesh.optimize", "asset.mesh.export", "asset.thumbnail",
        "asset.orphans", "asset.music.create", "assets.create", "batch",
        "asset.pixel.render", "asset.pixel.quantize", "asset.pixel.palette", "asset.pixel.tileset",
        "asset.terrain.generate", "asset.terrain.info", "asset.terrain.resize",
        "prefab.create", "prefabs.create", "prefab.instantiate", "prefab.list",
        "project.export", "script.delete", "scene.object.delete", "scene.objects.delete",
        "trash.list", "trash.restore", "trash.empty",
        "asset.validar", "asset.extensions", "asset.sprite.slice", "asset.tileset.validate",
        "script.list", "script.compile", "scene.script.compile", "scene.script.reload",
        "scene.undo", "scene.redo", "scene.autosave", "scene.object.setfield",
        "diagnostics.list", "diagnostics.clear", "data.paths", "data.list", "data.copy",
        "component.schema", "command.schema", "scene.camera.setActive", "engine.launch",
        "diagnostics.tail", "cli.config.get", "cli.config.set", "cli.models.list",
        "agente.procesar",
        "input.actions.list", "input.action.set", "input.action.remove",
        "input.binding.add", "input.binding.remove", "input.preset.apply",
        "toolchain.status", "toolchain.install",
        "android.devices", "android.deploy", "android.logcat", "android.screenshot",
        "export.inspect"
    };
}

nlohmann::json mapArgTypeToSchema(const std::string& tipoRaw) {
    std::string t = tipoRaw;
    std::transform(t.begin(), t.end(), t.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (t.find("bool") != std::string::npos) {
        return {{"type", "boolean"}};
    }
    if (t == "entero" || t == "int" || t == "integer") {
        return {{"type", "integer"}};
    }
    if (t.find("num") != std::string::npos || t == "float" || t == "double") {
        return {{"type", "number"}};
    }
    if (!t.empty() && t.front() == '[') {
        return {{"type", "array"}};
    }
    if (t.find("objeto") != std::string::npos || t == "object" || t == "json") {
        return {{"type", "object"}};
    }
    return {{"type", "string"}};
}

ToolHandler makeCliToolHandler(bridge::CliBridge& bridge, std::string name) {
    return [&bridge, name = std::move(name)](const std::string& argumentsJsonObject) -> std::string {
        bridge::BridgeResult br = bridge.runCommandJson(name, argumentsJsonObject);
        std::string text;
        if (!br.stdoutText.empty()) {
            text = br.stdoutText;
        } else if (!br.errorMessage.empty()) {
            text = br.errorMessage;
        } else {
            text = "Sin salida del CLI.";
        }
        std::string out = "{\"content\":[{\"type\":\"text\",\"text\":\"" + util::jsonEscape(text) + "\"}]";
        if (!br.ok) {
            out = "{\"isError\":true,\"content\":[{\"type\":\"text\",\"text\":\"" + util::jsonEscape(text) + "\"}]";
        }
        out += "}";
        return out;
    };
}

bool tryRegisterDynamicSchema(ToolRegistry& registry, const config::McpConfig& cfg, bridge::CliBridge& bridge) {
    const bridge::BridgeResult res = bridge.runCommandJson("command.schema", "{}");
    if (!res.ok || res.stdoutText.empty()) {
        return false;
    }
    const auto parsed = nlohmann::json::parse(res.stdoutText, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object() || !parsed.value("ok", false)) {
        return false;
    }
    if (!parsed.contains("result") || !parsed["result"].contains("commands") ||
        !parsed["result"]["commands"].is_array()) {
        return false;
    }

    std::unordered_set<std::string> seen;
    int registered = 0;
    for (const auto& cmdObj : parsed["result"]["commands"]) {
        if (!cmdObj.is_object()) {
            continue;
        }
        const std::string name = cmdObj.value("command", std::string());
        if (name.empty() || !seen.insert(name).second) {
            continue;
        }
        if (cfg.readOnly && isMutatingCommand(name)) {
            continue;
        }
        ToolDef def;
        def.name = name;
        def.description = cmdObj.value("description", "Comando CLI FunshiEngine: " + name);
        if (isMutatingCommand(name)) {
            def.description += " Operacion potencialmente mutante.";
        }

        nlohmann::json properties = nlohmann::json::object();
        nlohmann::json required = nlohmann::json::array();
        if (cmdObj.value("usesProject", false)) {
            properties["project"] = {{"type", "string"}, {"description", "Nombre del proyecto FunshiEngine"}};
        }
        if (cmdObj.contains("args") && cmdObj["args"].is_array()) {
            for (const auto& arg : cmdObj["args"]) {
                if (!arg.is_object()) {
                    continue;
                }
                const std::string argName = arg.value("name", std::string());
                if (argName.empty()) {
                    continue;
                }
                nlohmann::json prop = mapArgTypeToSchema(arg.value("type", std::string("string")));
                const std::string desc = arg.value("description", std::string());
                if (!desc.empty()) {
                    prop["description"] = desc;
                }
                properties[argName] = std::move(prop);
                if (arg.value("required", false)) {
                    required.push_back(argName);
                }
            }
        }
        nlohmann::json schema = {
            {"type", "object"},
            {"properties", std::move(properties)},
            {"additionalProperties", true},
        };
        if (!required.empty()) {
            schema["required"] = std::move(required);
        }
        def.inputSchemaJson = schema.dump();

        registry.add(std::move(def), makeCliToolHandler(bridge, name));
        ++registered;
    }
    return registered > 0;
}

} // namespace

void registerCliBridgeTools(ToolRegistry& registry, const config::McpConfig& cfg, bridge::CliBridge& bridge) {
    if (!tryRegisterDynamicSchema(registry, cfg, bridge)) {
        const auto names = allCliCommandNames();
        for (const auto& name : names) {
            if (cfg.readOnly && isMutatingCommand(name)) {
                continue;
            }
            ToolDef def;
            def.name = name;
            def.description = std::string("Comando CLI FunshiEngine con el mismo nombre: ") + name +
                              ". Los argumentos se pasan como objeto JSON en 'arguments' segun el contrato de la CLI.";
            if (isMutatingCommand(name)) {
                def.description += " Operacion potencialmente mutante.";
            }
            def.inputSchemaJson = "{\"type\":\"object\",\"additionalProperties\":true,\"description\":\"Argumentos del comando CLI (objeto JSON). Consultar documentacion de FunshiEngineCLI para campos requeridos.\"}";
            registry.add(std::move(def), makeCliToolHandler(bridge, name));
        }
    }

    ToolDef cap;
    cap.name = "funshi.capabilities";
    cap.description = "Devuelve informacion basica del servidor MCP y configuracion (sin secretos).";
    cap.inputSchemaJson = "{\"type\":\"object\",\"properties\":{}}";
    registry.add(cap, [cfg](const std::string&) -> std::string {
        std::string cli = cfg.cliPath.empty() ? "(auto: registry/cli.json o FunshiCLI en PATH)" : cfg.cliPath;
        std::string txt = "FunshiEngineMCP (C++20). Bridge persistente --serve-jsonl a FunshiCLI. cliPath=" + cli +
                          ", readOnly=" + (cfg.readOnly ? "true" : "false") +
                          ", httpPort=" + std::to_string(cfg.httpPort);
        return "{\"content\":[{\"type\":\"text\",\"text\":\"" + util::jsonEscape(txt) + "\"}]}";
    });
}

} // namespace funshi::mcp::tools
