#include "tools/CliToolCatalog.h"

#include "util/JsonUtil.h"

#include <algorithm>
#include <cctype>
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

} // namespace

void registerCliBridgeTools(ToolRegistry& registry, const config::McpConfig& cfg, bridge::CliBridge& bridge) {
    const auto names = allCliCommandNames();
    for (const auto& name : names) {
        ToolDef def;
        def.name = name;
        def.description = std::string("Comando CLI FunshiEngine con el mismo nombre: ") + name +
                          ". Los argumentos se pasan como objeto JSON en 'arguments' segun el contrato de la CLI.";
        if (isMutatingCommand(name)) {
            def.description += " Operacion potencialmente mutante.";
        }
        def.inputSchemaJson = "{\"type\":\"object\",\"additionalProperties\":true,\"description\":\"Argumentos del comando CLI (objeto JSON). Consultar documentacion de FunshiEngineCLI para campos requeridos.\"}";
        registry.add(def, [&bridge, name](const std::string& argumentsJsonObject) -> std::string {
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
        });
    }

    ToolDef cap;
    cap.name = "funshi.capabilities";
    cap.description = "Devuelve informacion basica del servidor MCP y configuracion (sin secretos).";
    cap.inputSchemaJson = "{\"type\":\"object\",\"properties\":{}}";
    registry.add(cap, [cfg](const std::string&) -> std::string {
        std::string cli = cfg.cliPath.empty() ? "(auto: FunshiCLI/FunshiCLI.exe en PATH o ruta relativa)" : cfg.cliPath;
        std::string txt = "FunshiEngineMCP (C++). Bridge a FunshiCLI. cliPath=" + cli +
                          ", readOnly=" + (cfg.readOnly ? "true" : "false") +
                          ", httpPort=" + std::to_string(cfg.httpPort);
        std::string out = "{\"content\":[{\"type\":\"text\",\"text\":\"" + util::jsonEscape(txt) + "\"}]}";
        return out;
    });
}

} // namespace funshi::mcp::tools