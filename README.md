# FunshiEngineMCP

Servidor [Model Context Protocol](https://modelcontextprotocol.io) del ecosistema FunshiEngine. Le da a un
asistente (Claude Desktop, Claude Code, FunshiEngineAI o cualquier cliente MCP) acceso a los proyectos del
motor sin abrir el editor: listar y crear proyectos, leer y editar los archivos de `src<Nombre>`, leer los
diagnosticos que deja el motor y generar assets (sprites, texturas, efectos de sonido, musica y modelos `.obj`).

Es una alternativa a [FunshiCLI](https://github.com/FunshiEngine/FunshiEngineCLI), no un envoltorio: no lanza
la CLI ni el motor. Enlaza directamente el mismo codigo headless del motor (rutas, proyectos, registro del
ecosistema, diagnosticos) y la biblioteca [FunshiEngineAssets](https://github.com/FunshiEngine/FunshiEngineAssets),
asi encuentra los proyectos exactamente donde los busca el editor.

## Arquitectura

```
cliente MCP ──stdio / HTTP──▶ transporte ──▶ Servidor (dos eras del protocolo)
                                               │
                         ┌─────────────────────┼──────────────────────┐
                    herramientas            recursos               prompts
                         │                     │
        codigo headless del motor (v0.6.3)   FunshiEngineAssets
        ProjectManager, ProjectPaths,        imagenes, texturas, sonidos,
        UbicacionMotor, RegistroDiagnosticos musica, mallas, terrenos
```

| Carpeta | Contenido |
|---|---|
| `src/protocolo` | JSON-RPC, despacho por metodo, negociacion de version y validador de JSON Schema (subconjunto 2020-12) |
| `src/transporte` | stdio (un JSON por linea) y Streamable HTTP |
| `src/herramientas` | catalogo de herramientas: proyectos, archivos, diagnosticos y assets |
| `src/recursos` | recursos `funshi://` y prompts |
| `src/util` | texto (base64, URI, UTF-8), rutas seguras, sockets, entorno |
| `cmake/Dependencias.cmake` | descarga el motor y Assets en versiones fijas |
| `tests` | pruebas en proceso y de punta a punta |

Decisiones:

- **C++17 y CMake**, como el motor, la CLI y Assets. Un solo ejecutable sin dependencias en tiempo de
  ejecucion (en Windows con el runtime de MSVC estatico).
- **stdio por defecto**: es lo que esperan Claude Desktop, Claude Code y el autodescubrimiento de
  FunshiEngineAI (`registry/mcp.json` con `args: []`). HTTP queda como opcion para clientes que no lanzan
  procesos.
- **Doble era del protocolo**: entiende la revision `2026-07-28` (sin handshake; cada solicitud trae la version
  en `_meta`, con `server/discover`) y las versiones que se negocian con `initialize` (`2025-11-25`,
  `2025-06-18`, `2025-03-26`), porque la mayoria de los clientes todavia usan estas.
- **Pocas herramientas, cada una completa**: 18 herramientas de granularidad media, con nombres
  `grupo_accion`, descripciones que dicen que devuelven y cuando usarlas, `inputSchema` cerrado
  (`additionalProperties: false`) y `outputSchema` con `structuredContent`. Los errores que el modelo puede
  corregir vuelven como resultado con `isError: true` y un mensaje que dice como arreglarlo (por ejemplo, los
  nombres de proyecto disponibles).
- **Seguridad**: ninguna ruta sale de `src<Nombre>` (se rechazan `..`, rutas absolutas y enlaces que escapan);
  `file_delete` mueve a la papelera del proyecto en el mismo formato que la CLI; HTTP escucha en `127.0.0.1`,
  valida `Origin` y puede exigir un token; `--read-only` deja solo las herramientas que no escriben.

## Herramientas

| Herramienta | Que hace | Equivalente en FunshiCLI |
|---|---|---|
| `ecosystem_info` | Carpetas de datos y herramientas registradas | `data.paths` |
| `project_list` | Proyectos con sus rutas | `project.list` |
| `project_info` | `.fnep`, configuracion, conteo de archivos, escena y diagnosticos | `project.config.get` + `project.src.list` |
| `project_create` | Proyecto vacio con la estructura del editor | `project.create` |
| `project_import` | Importa una carpeta como proyecto | `project.dir.import` |
| `file_list` | Lista archivos de `src<Nombre>` con su tipo | `project.src.list` |
| `file_read` | Lee un archivo de texto, por rango de lineas | `project.src.read` |
| `file_write` | Crea o reemplaza un archivo de texto | `project.src.write` |
| `file_edit` | Reemplazo exacto de texto (falla si es ambiguo) | `project.src.patch` |
| `file_delete` | Mueve a la papelera (`trash.restore` lo recupera) | `project.src.delete` |
| `diagnostics_read` | Eventos del motor con filtros por nivel, modulo y texto | `diagnostics.list` |
| `diagnostics_clear` | Vacia los diagnosticos | `diagnostics.clear` |
| `asset_image_create` | PNG con una forma (sprite, icono, placeholder) | `asset.create` |
| `asset_texture_create` | Textura procedural (ladrillo, madera, metal...) | `asset.create` |
| `asset_sound_create` | Efecto de sonido WAV sintetizado | `asset.create` |
| `asset_music_create` | Musica WAV con secuenciador por pasos | `asset.music.create` |
| `asset_mesh_create` | Modelo `.obj` armado con primitivas | `asset.mesh.create` |
| `asset_info` | Describe imagenes, WAV, `.obj` y terrenos | `asset.info`, `asset.audio.info`, `asset.mesh.info` |

Lo que queda para FunshiCLI: todo lo que necesita el motor corriendo (escenas, objetos, componentes,
simulacion, render, scripts, tilemaps, UI, Android y exportacion), materiales PBR, skyboxes, terrenos, pixel art y la
configuracion de proyecto. `file_delete` no limpia las referencias que una escena tenga al archivo (la CLI si,
porque carga la escena).

### Recursos y prompts

| URI | Contenido |
|---|---|
| `funshi://ecosistema` | Lo mismo que `ecosystem_info` |
| `funshi://proyectos` | Lo mismo que `project_list` |
| `funshi://proyecto/{nombre}` | Detalle del proyecto |
| `funshi://proyecto/{nombre}/configuracion` | `ConfiguracionProyecto.json` |
| `funshi://proyecto/{nombre}/diagnosticos` | Ultimos 200 eventos |
| `funshi://proyecto/{nombre}/archivo/{+ruta}` | Un archivo (texto, o base64 si es binario) |

Los nombres y rutas van codificados con porcentaje (`Mi%20Juego`). Las herramientas que crean archivos
devuelven un `resource_link` a esta URI.

Prompts: `crear_juego` (argumentos `nombre` e `idea`) y `revisar_errores` (argumento `proyecto`, adjunta
los diagnosticos).

## Compilar

Requisitos: CMake 3.16 o mas nuevo, un compilador C++17 (GCC, Clang o MSVC) y `git` (CMake descarga el motor
en el tag `v0.6.3` y FunshiEngineAssets en un commit fijo).

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Para compilar contra copias locales en vez de descargar:

```bash
cmake -S . -B build -DFUNSHI_ENGINE_SOURCE_DIR=../FunshiEngineOpenGL -DFUNSHI_ASSETS_SOURCE_DIR=../FunshiEngineAssets
```

El ejecutable queda en `build/FunshiMCP` (Linux) o `build/Release/FunshiMCP.exe` (Windows).

## Usar

```
FunshiMCP [--stdio | --http] [--host H] [--port P] [--token T] [--allow-origin O]
          [--oauth] [--clave C] [--public-url U]
          [--data-dir D] [--funshi-home H] [--read-only] [--register] [--version]
```

- Sin argumentos atiende por stdio. Los avisos van a stderr; stdout es solo del protocolo.
- `--data-dir` y `--funshi-home` hacen lo mismo que `FUNSHI_DATA_DIR` y `FUNSHI_HOME`. Sin ellos usa las
  mismas carpetas que el editor.
- `--register` escribe `<FUNSHI_HOME>/registry/mcp.json` (lo que hace el instalador), para que FunshiEngineAI
  lo descubra solo.

### Claude Code

```bash
claude mcp add funshi-engine -- /ruta/a/FunshiMCP
```

### Claude Desktop

En `claude_desktop_config.json`:

```json
{
  "mcpServers": {
    "funshi-engine": { "command": "/ruta/a/FunshiMCP", "args": [] }
  }
}
```

En Windows la ruta es `C:\\ruta\\a\\FunshiMCP.exe`. Si el instalador agrego la carpeta al `PATH`, alcanza con
`"command": "FunshiMCP"`.

### HTTP

```bash
FunshiMCP --http --port 8765
# endpoint: http://127.0.0.1:8765/mcp
```

Un solo endpoint `POST /mcp` que responde `application/json`; `GET` y `DELETE` devuelven 405 porque no hay
sesiones ni stream del servidor. Solicitudes de la era `2026-07-28` necesitan los encabezados
`MCP-Protocol-Version`, `Mcp-Method` y, en `tools/call`, `resources/read` y `prompts/get`, `Mcp-Name`. Un
`Origin` que no sea `localhost`/`127.0.0.1` (o uno agregado con `--allow-origin`) recibe 403. Para escuchar
fuera de `127.0.0.1` hace falta `--token` (o `FUNSHI_MCP_TOKEN`), y el cliente manda
`Authorization: Bearer <token>`.

Sin `--token` ni `--oauth` el servidor rechaza con 403 todo lo que llegue a traves de un proxy o tunel
(encabezados `X-Forwarded-*`, `Forwarded`, `CF-Connecting-IP` o un `Host` que no sea local), asi un tunel
abierto por error no deja el servidor sin proteccion.

## Conectarlo desde Claude, ChatGPT y otros por internet

Claude (claude.ai, Desktop y la app del celular, cuando usan un *conector personalizado*) y ChatGPT llaman al
servidor MCP desde sus propios servidores, no desde tu computadora. Por eso necesitan una URL publica con
HTTPS y piden OAuth. FunshiMCP trae las dos partes:

- `--oauth` activa un servidor OAuth 2.1 propio y minimo: metadatos (RFC 9728 y RFC 8414), registro dinamico
  de clientes (RFC 7591), codigo de autorizacion con PKCE `S256` y tokens de refresco que rotan. Para
  autorizar a un cliente hay que escribir la **clave de acceso** en una pagina del propio servidor. La clave
  sale por stderr al arrancar; se genera una nueva cada vez, salvo que la fijes con `--clave` o
  `FUNSHI_MCP_CLAVE` (minimo 12 caracteres). Cinco claves equivocadas bloquean la pagina un minuto.
- `scripts/exponer.sh` (Linux y macOS) y `scripts/exponer.ps1` (Windows) abren un tunel gratuito y arrancan
  el servidor con `--oauth` apuntando a esa URL. Por defecto usan un
  [quick tunnel de Cloudflare](https://developers.cloudflare.com/cloudflare-one/connections/connect-networks/do-more-with-tunnels/trycloudflare/)
  (`cloudflared`, gratis y sin cuenta). Con `--ngrok` / `-Ngrok` usan [ngrok](https://ngrok.com) (gratis con
  cuenta y authtoken). Los scripts no instalan nada: si falta la herramienta dicen como instalarla.

```bash
scripts/exponer.sh                  # Cloudflare
scripts/exponer.sh -- --read-only   # lo que va despues de -- llega a FunshiMCP
scripts/exponer.sh --ngrok
```

```powershell
.\scripts\exponer.ps1
.\scripts\exponer.ps1 -Ngrok --read-only
```

El script imprime la URL del servidor (`https://<algo>.trycloudflare.com/mcp`) y la clave de acceso. Con
otro tunel o un proxy propio: arranca el tunel hacia `http://127.0.0.1:8765` y despues
`FunshiMCP --http --oauth --public-url https://<tu-url>`.

### claude.ai, Claude Desktop y la app del celular

1. En claude.ai: **Settings → Connectors → Add custom connector** (en una organizacion, lo agrega un admin).
2. Pega la URL terminada en `/mcp`. Deja vacios *OAuth Client ID* y *Secret*: Claude se registra solo.
3. Se abre la pagina de FunshiMCP: escribe la clave de acceso y toca **Permitir**.

El conector queda en la cuenta, asi que tambien aparece en Claude Desktop y en el celular. Claude corta
cada resultado de herramienta en unos 150.000 caracteres y cada llamada en 4 minutos.

### ChatGPT

Hace falta el modo desarrollador de ChatGPT en la web (segun el plan de la cuenta).

1. Abri [chatgpt.com/plugins](https://chatgpt.com/plugins), toca **+** y elegi **Add custom MCP server**.
2. Pone un nombre, pega en *Server URL* la URL terminada en `/mcp` y elegi **OAuth** como autenticacion.
3. Acepta el aviso de riesgo y toca **Create as a plugin**. Despues instala el plugin.
4. Cuando se abra la pagina de FunshiMCP, escribe la clave y toca **Permitir**.

ChatGPT pide confirmacion antes de cada herramienta que escribe; las que solo leen estan marcadas con
`readOnlyHint`.

### Claude Code y otros clientes

En la misma maquina conviene stdio (ver arriba). Para uno remoto:

```bash
claude mcp add --transport http funshi-engine https://<algo>.trycloudflare.com/mcp
```

Claude Code abre el navegador para escribir la clave. Cualquier cliente con OAuth para MCP funciona igual; uno
sin OAuth puede usar `--token` y mandar `Authorization: Bearer <token>`.

### Que queda expuesto y que riesgos tiene

- **Todas las herramientas**: listar, crear y editar proyectos, escribir y borrar archivos en `src<Nombre>`,
  leer diagnosticos y generar assets, en las carpetas de datos de tu usuario. Quien tenga la URL **y** la
  clave puede hacer todo eso. Con `--read-only` solo quedan las herramientas que leen.
- **La URL es publica.** Cualquiera que la conozca llega a la pagina de autorizacion. Sin la clave no entra,
  pero no compartas ninguna de las dos. Usa una clave larga si la fijas.
- **Lo que autorizas sigue entrando** mientras el servidor este prendido: el token de acceso dura una hora y
  el de refresco 30 dias. Se guardan solo en memoria: al cerrar FunshiMCP todos los clientes pierden acceso y
  hay que autorizarlos de nuevo.
- **El tunel corre mientras el script este abierto.** Cerralo con Ctrl+C cuando termines.
- El quick tunnel de Cloudflare cambia de URL en cada arranque (hay que editar el conector), no garantiza
  disponibilidad y es para pruebas. Para una URL fija, un tunel con nombre de Cloudflare (cuenta y dominio
  propios) o el dominio gratuito de ngrok.
- El trafico pasa por Cloudflare o ngrok, que terminan el HTTPS: ven el contenido de las solicitudes.
- ngrok gratis muestra una pagina de aviso la primera vez que se abre la URL en el navegador; hay que tocar
  *Visit Site* para llegar a la pagina de autorizacion.

## Pruebas

- `funshi-mcp-tests`: protocolo en las dos eras, errores JSON-RPC, validador de esquemas, rutas que intentan
  salir del proyecto, cada herramienta (verificando que `structuredContent` cumpla su `outputSchema`),
  recursos, prompts, reglas del endpoint HTTP, el flujo OAuth completo (metadatos, registro, clave,
  bloqueo, PKCE, refresco y vencimiento), el rechazo de tuneles sin autenticacion y una vuelta real por
  socket.
- `funshi-mcp-e2e`: lanza el binario por stdio como un cliente, crea un proyecto y un sonido, y prueba
  `--version` y `--register`.

El CI corre las dos en Linux (GCC) y Windows (MSVC).

## Fuentes

Especificacion:

- MCP, revision 2026-07-28: [versionado](https://modelcontextprotocol.io/specification/2026-07-28/basic/versioning),
  [ciclo de vida y `server/discover`](https://modelcontextprotocol.io/specification/2026-07-28/basic/lifecycle),
  [transportes](https://modelcontextprotocol.io/specification/2026-07-28/basic/transports),
  [herramientas](https://modelcontextprotocol.io/specification/2026-07-28/server/tools),
  [recursos](https://modelcontextprotocol.io/specification/2026-07-28/server/resources) y
  [prompts](https://modelcontextprotocol.io/specification/2026-07-28/server/prompts).
- [Autorizacion de MCP](https://modelcontextprotocol.io/specification/2025-06-18/basic/authorization),
  [OAuth 2.1](https://datatracker.ietf.org/doc/draft-ietf-oauth-v2-1/), RFC 9728, RFC 8414, RFC 7591 y
  RFC 7636; requisitos de [conectores de Claude](https://claude.com/docs/connectors/building) y del
  [modo desarrollador de ChatGPT](https://developers.openai.com/api/docs/guides/developer-mode).
- [MCP 2025-06-18](https://modelcontextprotocol.io/specification/2025-06-18) y
  [2025-03-26](https://modelcontextprotocol.io/specification/2025-03-26) para la compatibilidad con
  `initialize`.

Trabajos que guiaron el diseno de las herramientas:

- *Matched Capabilities, Different Behaviors* ([arXiv:2610.34298](https://arxiv.org/abs/2610.34298)): con las
  mismas capacidades, la interfaz (MCP o CLI) cambia el exito, el costo en tokens y la recuperacion de
  errores. Por eso el servidor es una alternativa a la CLI y cuida el tamano de las respuestas.
- Estudio de *description smells* en servidores MCP ([arXiv:2602.18914](https://arxiv.org/abs/2602.18914)):
  descripciones que repiten el nombre o no dicen que devuelven empeoran el uso. Las pruebas verifican que
  ninguna descripcion repita el nombre de su herramienta.
- MCP-GRANITE ([arXiv:2609.24161](https://arxiv.org/abs/2609.24161)): herramientas de granularidad media
  funcionan mejor que muchas primitivas o una sola herramienta grande.
- [arXiv:2505.18135](https://arxiv.org/abs/2505.18135): la eleccion de herramienta depende de la redaccion de
  la descripcion, asi que las descripciones dicen solo lo que la herramienta hace.
- MCP-RADAR ([arXiv:2505.16700](https://arxiv.org/abs/2505.16700)): evaluacion de herramientas MCP por
  precision y eficiencia.

## Licencia

Apache 2.0. Ver [LICENSE](LICENSE).
