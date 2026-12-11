# Contrato del Ecosistema FunshiEngine (`FUNSHI_HOME` v1)

Especificación compartida por `FunshiEngineOpenGL`, `FunshiEngineCLI`, `FunshiEngineAssets`, `FunshiEngineAI` y `FunshiEngineMCP`.

---

## 1. Resolución de `FUNSHI_HOME`

Todas las herramientas resuelven la raíz compartida en este orden exacto:

1. Bandera explícita de proceso (`--data-dir` en CLI, `-Dfunshi.home` / `-Dapp.home` en AI).
2. Variable de entorno `FUNSHI_HOME` (respaldo legacy en motor/CLI: `FUNSHI_DATA_DIR`).
3. Raíz por usuario del sistema operativo:
   - **Linux / macOS**: `$XDG_DATA_HOME/FunshiEngine` → respaldo `~/.local/share/FunshiEngine`
   - **Windows**: `%LOCALAPPDATA%\FunshiEngine` → respaldo `%APPDATA%\FunshiEngine`

> Modo portable: solo si existe el archivo marcador `.funshi-portable` junto al ejecutable nativo, el motor/CLI pueden usar `<exeDir>/FunshiEngine-DATA`.

---

## 2. Estructura de carpetas

```text
<FUNSHI_HOME>/
├── FunshiEngine-DATA/        # Motor & CLI: Proyects/, Configuraciones/, Exportaciones/, Mods/, logs/, cache/
├── registry/                 # 1 JSON atómico (.tmp -> rename) por herramienta
│   ├── engine.json
│   ├── cli.json
│   ├── assets.json
│   ├── ai.json
│   └── mcp.json
├── config/
│   ├── credentials.json      # Claves API compartidas (permisos 600, formato v1)
│   ├── llm-config.json       # Configuración global CLI
│   ├── app-config.json       # Configuración FunshiEngineAI
│   ├── chats.json
│   └── system_prompt.md
├── models/                   # texto/ (GGUF compartido AI/CLI), embeddings/, voz/, voces/, imagen/ (SDXL + LoRA)
├── bin/                      # Binarios gestionados compartidos (llama-server, whisper-cli, sherpa-onnx, sd)
└── runtime/                  # Archivos efímeros de instancias activas
```

---

## 3. Esquema `registry/<tool>.json` (v1)

Cada herramienta escribe su propio archivo con escritura atómica (`.tmp` + `rename`) para evitar contención entre procesos:

```json
{
  "schemaVersion": 1,
  "tool": "mcp",
  "version": "0.1.0",
  "executable": "/ruta/a/FunshiEngineMCP/FunshiMCP",
  "command": "/ruta/a/FunshiEngineMCP/FunshiMCP",
  "args": [],
  "transport": "stdio",
  "dataDir": "/home/usuario/.local/share/FunshiEngine/FunshiEngine-DATA"
}
```

### Cómo descubre `FunshiEngineMCP` al resto del ecosistema
- **CLI (`FunshiCLI`)**: lee `<FUNSHI_HOME>/registry/cli.json` (`executable`) y lanza una sesión persistente:
  ```bash
  FunshiCLI --serve-jsonl
  ```
  Envía una solicitud JSON por línea en `stdin` (`{"id":1,"command":"project.list","args":{}}`) y lee una respuesta JSON por línea en `stdout`.
- **Editor (`FunshiEngineGL`)**: lee `<FUNSHI_HOME>/registry/engine.json` (`executable`, `dataDir`), con respaldo a `ubicacion-motor.json`.
- **Assets (`FunshiAssets`)**: publica `<FUNSHI_HOME>/registry/assets.json` (`command`, `args: ["--serve-jsonl"]`, `transport: "jsonl-stdio"`, `capabilities`). `FunshiEngineAI` lo autodescubre para el estudio de Pixel Art sin depender de un proyecto abierto.
- **Autodescubrimiento por `FunshiEngineAI`**: al arrancar, `FunshiEngineAI` publica `<FUNSHI_HOME>/registry/ai.json` (anunciando `args: ["--asset-worker"]`, `transport: "jsonl-stdio"`, `capabilities: ["pixel.agent", "pixel.diffusion", "pixel.hybrid"]`) y lee `<FUNSHI_HOME>/registry/mcp.json`; si el binario existe y `transport == "stdio"`, registra automáticamente el servidor `funshi-engine` (sin pisar configuraciones manuales).
- **`FunshiEngineMCP` nativo**: no lanza la CLI. Enlaza las mismas bibliotecas headless que usa el motor (`funshi_project_core`, `funshi_diagnostics_core`) y `funshi_assets`, así resuelve `FUNSHI_HOME`, `FunshiEngine-DATA` y los proyectos exactamente como el motor. `FunshiMCP --register` escribe `registry/mcp.json` con el mismo esquema que el instalador.

---

## 4. Contrato de empaquetado para los instaladores de `FunshiEngineOpenGL`

Los instaladores de `FunshiEngineOpenGL` (Windows Inno Setup `FunshiEngineGL_setup.iss` y Linux Qt IFW `com.funshi.mcp`) descargan los artefactos desde `https://github.com/FunshiEngine/FunshiEngineMCP/releases/latest/download/`:

| Plataforma | Nombre exacto del artefacto | Estructura interna requerida |
|---|---|---|
| **Windows x64** | `FunshiEngineMCP-windows-x64.zip` | `FunshiEngineMCP/FunshiMCP.exe` (+ DLLs requeridas en la misma carpeta) |
| **Linux x64** | `FunshiEngineMCP-linux-x64.tar.gz` | `FunshiEngineMCP/FunshiMCP` (con bit ejecutable `+x`) |

Al instalar el componente `mcp`:
- **Windows**: extrae en `{app}\FunshiEngineMCP`, agrega la carpeta al `PATH` del usuario y escribe `%LOCALAPPDATA%\FunshiEngine\registry\mcp.json`.
- **Linux**: extrae en `<TargetDir>/FunshiEngineMCP`, crea el enlace `~/.local/bin/FunshiMCP` y escribe `~/.local/share/FunshiEngine/registry/mcp.json`.
- **Desinstalación**: borra `{app}/FunshiEngineMCP`, quita `PATH`/enlace y borra `registry/mcp.json`, dejando intactos los datos del usuario en `FUNSHI_HOME`.
