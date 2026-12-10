# FunshiEngineMCP

Servidor MCP (Model Context Protocol) para trabajar con FunshiEngine, implementado en C++ (bridge a `FunshiCLI`).

## Estado

Implementacion inicial en este repositorio: transporte stdio y HTTP/SSE basico, registro de herramientas con nombres iguales a los comandos de la CLI, y bridge que invoca `FunshiCLI --request` (una ejecucion por llamada). El analisis y planes siguen en `.local/` (ignorados por git).

## Requisitos

- CMake 3.16+
- Compilador C++20 (o el estandar configurado en `CMakeLists.txt`)
- `FunshiCLI` accesible (variable `FUNSHI_CLI_PATH` o en PATH)

## Compilacion

```bash
cmake -S . -B build
cmake --build build
```

El ejecutable queda como `FunshiMCP` (Linux) o `FunshiMCP.exe` (Windows) segun el generador.

## Uso

### stdio (modo por defecto)

```bash
FUNSHI_CLI_PATH=/ruta/a/FunshiCLI ./build/FunshiMCP
```

### HTTP/SSE (experimental)

```bash
./build/FunshiMCP --http --host 127.0.0.1 --port 8787
```

Variables de entorno:

- `FUNSHI_CLI_PATH`: ruta al ejecutable `FunshiCLI`.
- `FUNSHI_MCP_READ_ONLY`: `1/true` para politicas futuras (no totalmente aplicada en este esqueleto).
- `FUNSHI_MCP_HTTP_HOST`, `FUNSHI_MCP_HTTP_PORT`: alternativos a argumentos.
- `FUNSHI_MCP_TIMEOUT_MS`: reservado (timeout de proceso aun no forzado en el bridge actual).

## Herramientas

Se registran herramientas con los mismos nombres de comandos de `FunshiEngineCLI` (ej. `project.list`, `scene.objects`, etc.) mas `funshi.capabilities`. Los argumentos de cada herramienta se pasan como objeto JSON al campo `arguments` del `tools/call` y se reenvian al CLI como `args`.

## Relacion con el ecosistema

- `FunshiEngineCLI`: fuente de verdad de operaciones (subproceso).
- `FunshiEngineOpenGL`: motor/editor; MCP no es obligatorio para ellos.
- Instalador de OpenGL: puede incluir un componente opcional que descargue este servidor en una etapa posterior (ver `.local/analysis/01_repo_opengl_instalador_mcp.md`).

## Licencia

Por definir en este repositorio.