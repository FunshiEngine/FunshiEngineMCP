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
        codigo headless del motor (v0.6.31)  FunshiEngineAssets
        ProjectManager, ProjectPaths,        imagenes, texturas, sonidos,
        UbicacionMotor, RegistroDiagnosticos musica, mallas, terrenos
```

| Carpeta | Contenido |
|---|---|
| `src/protocolo` | JSON-RPC, despacho por metodo, negociacion de version y validador de JSON Schema (subconjunto 2020-12) |
| `src/transporte` | stdio (un JSON por linea) y Streamable HTTP |
| `src/herramientas` | catalogo de herramientas: proyectos, archivos, diagnosticos, assets y escenas |
| `src/recursos` | recursos `funshi://` y prompts |
| `src/util` | texto (base64, URI, UTF-8), rutas seguras, sockets, entorno |
| `cmake/Dependencias.cmake` | descarga el motor, Assets y FunshiEngineSceneSerialization en versiones fijas |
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
- **Pocas herramientas, cada una completa**: 26 herramientas de granularidad media, con nombres
  `grupo_accion`, descripciones que dicen que devuelven y cuando usarlas, `inputSchema` cerrado
  (`additionalProperties: false`) y `outputSchema` con `structuredContent`. Los errores que el modelo puede
  corregir vuelven como resultado con `isError: true` y un mensaje que dice como arreglarlo (por ejemplo, los
  nombres de proyecto disponibles).
- **Seguridad**: ninguna ruta sale de `src<Nombre>` (se rechazan `..`, rutas absolutas y enlaces que escapan);
  `file_delete` y `scene_object_delete` mueven a la papelera del proyecto en el mismo formato que la CLI; las
  herramientas de escena no escriben si el editor tiene cambios sin guardar; HTTP escucha en `127.0.0.1`,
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
| `scene_list` | Escenas del proyecto: id, nombre, cual es la inicial y si ya tiene algo guardado | `scene.list` |
| `scene_read` | Arbol de objetos de la escena, con filtros por nombre, tag y profundidad | `scene.hierarchy` |
| `scene_object_get` | Un objeto con todos sus componentes y el esquema de cada uno | `scene.object.get` |
| `scene_create` | Escena vacia (o reemplaza la actual, que va a la papelera) | `scene.crear` |
| `scene_object_create` | Crea uno o varios objetos con transform y componentes (todo o nada) | `scene.objects.create` |
| `scene_object_update` | Cambia nombre, tag, activo, transform o padre | `scene.object.settag`, `setactive`, `settransform`, `setparent` |
| `scene_object_delete` | Borra un objeto y sus hijos a la papelera como prefab | `scene.object.delete` |
| `scene_component_set` | Agrega un componente o cambia sus campos | `scene.object.addcomponent`, `setcomponent` |
| `scene_component_remove` | Quita un componente (el Transform no se puede quitar) | `scene.object.removecomponent` |

Las herramientas `scene_*` leen y escriben las escenas guardadas del proyecto con la biblioteca
FunshiEngineSceneSerialization, en el mismo formato que el motor. Un proyecto puede tener varias escenas,
listadas en `Memory/Escenas.json`: todas las herramientas aceptan `escena` (id o nombre, como los da
`scene_list`) y sin ella usan la escena inicial. Un proyecto sin ese indice tiene una sola escena,
`Principal`, en `Memory/Binarios/Scene`. Las propiedades de la escena (luz ambiente, niebla, gravedad y
fondo 2D) son el componente `PropiedadesEscena` del objeto raiz (id 0) y se cambian con
`scene_component_set`. Las rutas de assets de los componentes van
relativas a `src<Nombre>` y se validan como las de `file_*`. Los componentes que la biblioteca no conoce se
conservan tal cual, pero no se pueden editar ni guardar como prefab.

Lo que queda para FunshiCLI: todo lo que necesita el motor corriendo (simulacion, render, scripts, tilemaps,
UI, Android y exportacion), materiales PBR, skyboxes, terrenos, pixel art y la configuracion de proyecto.
`file_delete` no limpia las referencias que una escena tenga al archivo (la CLI si).

### Recursos y prompts

| URI | Contenido |
|---|---|
| `funshi://ecosistema` | Lo mismo que `ecosystem_info` |
| `funshi://proyectos` | Lo mismo que `project_list` |
| `funshi://proyecto/{nombre}` | Detalle del proyecto |
| `funshi://proyecto/{nombre}/configuracion` | `ConfiguracionProyecto.json` |
| `funshi://proyecto/{nombre}/diagnosticos` | Ultimos 200 eventos |
| `funshi://proyecto/{nombre}/escena` | Lo mismo que `scene_read` sin filtros |
| `funshi://proyecto/{nombre}/archivo/{+ruta}` | Un archivo (texto, o base64 si es binario) |

Los nombres y rutas van codificados con porcentaje (`Mi%20Juego`). Las herramientas que crean archivos
devuelven un `resource_link` a esta URI.

Prompts: `crear_juego` (argumentos `nombre` e `idea`) y `revisar_errores` (argumento `proyecto`, adjunta
los diagnosticos).

## Compilar

Requisitos: CMake 3.16 o mas nuevo, un compilador C++17 (GCC, Clang o MSVC) y `git` (CMake descarga el motor
en el tag `v0.6.31`, FunshiEngineSceneSerialization en el commit de su version 0.0.02, y FunshiEngineAssets y Monocypher en commits fijos). Para mandar correos por SMTP usa
libcurl si esta (en Debian/Ubuntu, `libcurl4-openssl-dev`); en Windows la compila sola. Sin libcurl compila
igual (`-DFUNSHI_MCP_CORREO=OFF`).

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
FunshiMCP [--stdio | --http] [--host H] [--port P] [--allow-origin O]
          [--oauth] [--public-url U] [--usuarios D]
          [--data-dir D] [--funshi-home H] [--read-only] [--register] [--version]
FunshiMCP --agregar-usuario CORREO | --agregar-lector CORREO | --restablecer-usuario CORREO
          | --quitar-usuario CORREO | --listar-usuarios | --cerrar-sesiones CORREO|todos
          | --token-personal CORREO | --probar-correo CORREO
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
fuera de `127.0.0.1` hace falta `--oauth` (cuentas, ver abajo).

Sin `--oauth` el servidor rechaza con 403 todo lo que llegue a traves de un proxy o tunel (encabezados
`X-Forwarded-*`, `Forwarded`, `CF-Connecting-IP` o un `Host` que no sea local), asi un tunel abierto por error
no deja el servidor sin proteccion.

## Cuentas

Con `--oauth` cada persona entra con su correo y su clave. No hay una clave compartida: quien corre FunshiMCP
(el administrador) invita a cada persona desde la terminal.

```bash
FunshiMCP --agregar-usuario ana@ejemplo.com    # muestra un codigo de invitacion (vence en 7 dias)
FunshiMCP --agregar-lector beto@ejemplo.com    # igual, pero la cuenta solo puede leer
FunshiMCP --listar-usuarios
FunshiMCP --restablecer-usuario ana@ejemplo.com  # borra su clave, cierra sus sesiones y da otro codigo
FunshiMCP --cerrar-sesiones todos              # o un correo: los clientes tienen que autorizar de nuevo
FunshiMCP --quitar-usuario beto@ejemplo.com
```

La primera vez que esa persona conecta un cliente se abre la pagina de FunshiMCP: elige **Es mi primera vez**,
escribe su correo, el codigo de invitacion y la clave que quiera (al menos 12 caracteres; una frase sirve).
Despues entra con correo y clave. El codigo pasaselo por un canal privado, o deja que FunshiMCP lo mande por
correo (ver abajo). Estos comandos se pueden usar con el servidor andando: lo toma en la proxima solicitud.

Si alguien se olvida la clave, en la pagina elige **Me olvide la clave**: le llega un codigo de 8 digitos que
vence en 15 minutos, elige una clave nueva y se cierran todas sus sesiones. La pagina responde lo mismo exista
o no la cuenta, manda como maximo 3 correos por hora a cada direccion y nunca entra sola despues del cambio.
Sin correo configurado, la pagina le dice que te pida a vos un `--restablecer-usuario`.

Para un cliente sin OAuth, `--token-personal CORREO` imprime un token `fmcp_...` para mandar como
`Authorization: Bearer <token>`. Deja de servir si esa persona cambia la clave o con `--cerrar-sesiones`.

Las claves se guardan con Argon2id (19 MiB, 2 pasadas, los parametros que recomienda OWASP); los codigos y
tokens, como SHA-256. Despues de 5 intentos fallidos desde una misma IP o para un mismo correo hay que esperar
30 segundos, el doble en cada fallo siguiente, hasta 15 minutos; nunca bloquea para siempre.

### Donde se guardan

En `%APPDATA%\FunshiEngine\mcp` (Windows) o `~/.config/funshiengine/mcp` (resto), o en la carpeta de
`--usuarios` / `FUNSHI_MCP_USUARIOS`:

- `usuarios.dat`: cuentas, clientes registrados y tokens de refresco, todo cifrado con XChaCha20-Poly1305
  ([Monocypher](https://monocypher.org)). Asi un reinicio no obliga a autorizar de nuevo.
- `usuarios.llave`: la llave de ese cifrado. En Windows va protegida con DPAPI (solo tu usuario de Windows la
  puede leer); en Linux y macOS es un archivo con permisos `0600`. Con `FUNSHI_MCP_LLAVE` (32 bytes en
  base64url) la llave sale de la variable de entorno y no se escribe a disco.

Si `usuarios.dat` no se puede descifrar (otra llave, archivo danado) FunshiMCP no arranca y no lo pisa.

### Correo para invitaciones y recuperacion (opcional)

Por SMTP, con una contrasena de aplicacion (no la clave real de tu correo). Con Gmail: activa la verificacion
en dos pasos, crea una contrasena de aplicacion en tu cuenta de Google y usa:

```bash
export FUNSHI_MCP_SMTP_URL=smtps://smtp.gmail.com:465
export FUNSHI_MCP_SMTP_USUARIO=tu.cuenta@gmail.com
export FUNSHI_MCP_SMTP_CLAVE='la contrasena de aplicacion'
export FUNSHI_MCP_SMTP_DE='FunshiMCP <tu.cuenta@gmail.com>'   # opcional
FunshiMCP --probar-correo tu.cuenta@gmail.com
```

`smtp://host:587` tambien sirve: exige STARTTLS y verifica el certificado, nunca manda en claro. Las
credenciales solo viven en esas variables: no van al repositorio ni al archivo de usuarios. SMTP necesita que
FunshiMCP se compile con libcurl (`-DFUNSHI_MCP_CORREO=AUTO`, el valor por defecto: usa la del sistema y en
Windows compila una con el TLS de Windows; el binario de Linux de las releases viene sin libcurl para no
depender de ella). Sin libcurl, `FUNSHI_MCP_COMANDO_CORREO` (por ejemplo
`msmtp -t` o `sendmail -t`) recibe el mensaje por stdin, con `FUNSHI_MCP_CORREO_DE` como remitente.

## Conectarlo desde Claude, ChatGPT y otros por internet

Claude (claude.ai, Desktop y la app del celular, cuando usan un *conector personalizado*) y ChatGPT llaman al
servidor MCP desde sus propios servidores, no desde tu computadora. Por eso necesitan una URL publica con
HTTPS y piden OAuth. FunshiMCP trae las dos partes:

- `--oauth` activa un servidor OAuth 2.1 propio: metadatos (RFC 9728 y RFC 8414), registro dinamico de
  clientes (RFC 7591), codigo de autorizacion con PKCE `S256`, tokens atados a este servidor (RFC 8707) y
  tokens de refresco que rotan (si alguien reusa uno viejo, se cierra esa sesion). Para autorizar a un
  cliente, la persona entra con su cuenta en una pagina del propio servidor.
- `scripts/exponer.sh` (Linux y macOS) y `scripts/exponer.ps1` (Windows) abren un tunel gratuito y arrancan
  el servidor con `--oauth` apuntando a esa URL. Si todavia no hay cuentas, piden tu correo y crean la
  primera. Los scripts no instalan nada: si falta la herramienta dicen como instalarla.
  - `--tailscale` / `-Tailscale` (por defecto si Tailscale esta instalado):
    [Tailscale Funnel](https://tailscale.com/kb/1223/funnel), gratis con cuenta. Hay que tener MagicDNS y
    HTTPS activados en el tailnet y permitir Funnel; la primera vez Tailscale muestra el enlace para hacerlo.
  - `--cloudflare` / `-Cloudflare`: un
    [quick tunnel de Cloudflare](https://developers.cloudflare.com/cloudflare-one/connections/connect-networks/do-more-with-tunnels/trycloudflare/)
    (`cloudflared`, gratis y sin cuenta).
  - `--ngrok` / `-Ngrok`: [ngrok](https://ngrok.com) (gratis con cuenta y authtoken).

```bash
scripts/exponer.sh                  # Tailscale si esta, si no Cloudflare
scripts/exponer.sh --tailscale -- --read-only   # lo que va despues de -- llega a FunshiMCP
scripts/exponer.sh --cloudflare
```

```powershell
.\scripts\exponer.ps1
.\scripts\exponer.ps1 -Tailscale --read-only
```

El script imprime la URL del servidor (`https://<tu-pc>.<tailnet>.ts.net/mcp` con Tailscale). Con otro tunel
o un proxy propio: arranca el tunel hacia `http://127.0.0.1:8765` y despues
`FunshiMCP --http --oauth --public-url https://<tu-url>`.

### claude.ai, Claude Desktop y la app del celular

1. En claude.ai: **Settings → Connectors → Add custom connector** (en una organizacion, lo agrega un admin).
2. Pega la URL terminada en `/mcp`. Deja vacios *OAuth Client ID* y *Secret*: Claude se registra solo.
3. Se abre la pagina de FunshiMCP: entra con tu correo y tu clave (la primera vez, con el codigo de
   invitacion).

El conector queda en la cuenta, asi que tambien aparece en Claude Desktop y en el celular. Claude corta
cada resultado de herramienta en unos 150.000 caracteres y cada llamada en 4 minutos.

### ChatGPT

Hace falta el modo desarrollador de ChatGPT en la web (segun el plan de la cuenta).

1. Abri [chatgpt.com/plugins](https://chatgpt.com/plugins), toca **+** y elegi **Add custom MCP server**.
2. Pone un nombre, pega en *Server URL* la URL terminada en `/mcp` y elegi **OAuth** como autenticacion.
3. Acepta el aviso de riesgo y toca **Create as a plugin**. Despues instala el plugin.
4. Cuando se abra la pagina de FunshiMCP, entra con tu correo y tu clave.

ChatGPT pide confirmacion antes de cada herramienta que escribe; las que solo leen estan marcadas con
`readOnlyHint`.

### Claude Code y otros clientes

En la misma maquina conviene stdio (ver arriba). Para uno remoto:

```bash
claude mcp add --transport http funshi-engine https://<tu-url>/mcp
```

Claude Code abre el navegador para entrar. Cualquier cliente con OAuth para MCP funciona igual; uno sin OAuth
puede usar un `--token-personal`.

### Que esta cifrado y que no

- **Entre el cliente y tu computadora.** Con Tailscale Funnel el HTTPS se descifra en tu computadora: los
  servidores de Tailscale solo pasan bytes cifrados y no ven el contenido. Con Cloudflare o ngrok el HTTPS se
  descifra en sus servidores, que si pueden verlo; por eso Tailscale es el recomendado.
- **No es cifrado de extremo a extremo entre vos y el modelo.** Claude y ChatGPT tienen que leer las
  llamadas a herramientas y sus resultados para usarlos, asi que esos datos se descifran en los servidores de
  Anthropic u OpenAI (sus politicas de datos aplican como a cualquier conversacion). Ningun servidor MCP puede
  evitarlo.
- **En tu disco.** Las cuentas, clientes y tokens de refresco van cifrados (ver arriba). Los proyectos del
  motor son tus archivos de siempre y no se cifran.
- **Por cuenta.** Cada persona tiene su clave y sus tokens; cerrar las sesiones de una no afecta a las demas.

### Que queda expuesto y que riesgos tiene

- **Todas las herramientas**: listar, crear y editar proyectos, escribir y borrar archivos en `src<Nombre>`,
  leer diagnosticos y generar assets, en las carpetas de datos de tu usuario. Cada cuenta que invites puede
  hacer todo eso; las de `--agregar-lector` (o todas, con `--read-only`) solo usan las herramientas que leen.
- **La URL es publica.** Cualquiera que la conozca llega a la pagina para entrar. Sin una cuenta no pasa.
- **Lo que autorizas sigue entrando** mientras el servidor este prendido: el token de acceso dura una hora y
  el de refresco 30 dias, y ahora sobreviven a un reinicio. Para cortar, `--cerrar-sesiones`.
- **El tunel corre mientras el script este abierto.** Cerralo con Ctrl+C cuando termines.
- El quick tunnel de Cloudflare cambia de URL en cada arranque (hay que editar el conector), no garantiza
  disponibilidad y es para pruebas. La URL de Tailscale Funnel es fija para cada computadora.
- ngrok gratis muestra una pagina de aviso la primera vez que se abre la URL en el navegador; hay que tocar
  *Visit Site* para llegar a la pagina para entrar.

## Pruebas

- `funshi-mcp-tests`: protocolo en las dos eras, errores JSON-RPC, validador de esquemas, rutas que intentan
  salir del proyecto, cada herramienta (verificando que `structuredContent` cumpla su `outputSchema`),
  recursos, prompts, reglas del endpoint HTTP, el flujo OAuth completo (metadatos, registro, PKCE,
  refresco, vencimiento y recurso), las cuentas (primera vez con invitacion, entrar, olvide la clave,
  espera tras fallos, reuso de refresco, cuentas de solo lectura, tokens personales), Argon2id contra los
  vectores de RFC 9106, el archivo cifrado, el rechazo de tuneles sin autenticacion y una vuelta real por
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
