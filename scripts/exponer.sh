#!/usr/bin/env bash
# Expone FunshiMCP en internet con un tunel gratuito para que Claude (claude.ai,
# Desktop, movil), ChatGPT u otro cliente remoto se conecten.
#
#   scripts/exponer.sh [--tailscale|--cloudflare|--ngrok] [--port N] [--bin RUTA] [--] [opciones de FunshiMCP]
#
# --tailscale: Tailscale Funnel (gratis, pide cuenta). El HTTPS se descifra en
#   esta computadora: el tunel solo pasa bytes cifrados. Es el que se usa por
#   defecto si tailscale esta instalado.
# --cloudflare: "quick tunnel" de Cloudflare (gratis y sin cuenta). Cloudflare
#   descifra el HTTPS en sus servidores y puede ver el trafico.
# --ngrok: ngrok (gratis, pide cuenta y authtoken). Tambien descifra en sus servidores.
# Siempre arranca el servidor con cuentas: cada persona entra con su correo y su
# clave. Si todavia no hay ninguna, pide tu correo y crea la primera.
# Todo lo que va despues de -- se pasa a FunshiMCP (por ejemplo --read-only o --usuarios).
set -euo pipefail

puerto=8765
tunel=
bin="${FUNSHI_MCP_BIN:-}"
extra=()

while [ $# -gt 0 ]; do
  case "$1" in
    --ngrok) tunel=ngrok ;;
    --cloudflare) tunel=cloudflare ;;
    --tailscale) tunel=tailscale ;;
    --port) puerto="$2"; shift ;;
    --bin) bin="$2"; shift ;;
    -h|--help) sed -n '2,17p' "$0"; exit 0 ;;
    --) shift; extra+=("$@"); break ;;
    *) extra+=("$1") ;;
  esac
  shift
done

if [ -z "$bin" ]; then
  aqui="$(cd "$(dirname "$0")" && pwd)"
  for candidato in "$aqui/../build/FunshiMCP" "$aqui/../build/Release/FunshiMCP" "$aqui/FunshiMCP" "$(command -v FunshiMCP || true)"; do
    if [ -n "$candidato" ] && [ -x "$candidato" ]; then bin="$candidato"; break; fi
  done
fi
if [ -z "$bin" ] || [ ! -x "$bin" ]; then
  echo "No encuentro FunshiMCP. Compilalo o pasa la ruta con --bin o FUNSHI_MCP_BIN." >&2
  exit 1
fi

if [ -z "$tunel" ]; then
  if command -v tailscale >/dev/null 2>&1; then tunel=tailscale; else tunel=cloudflare; fi
fi

# La primera cuenta: sin ninguna el servidor no arranca.
if ! "$bin" --hay-usuarios "${extra[@]+"${extra[@]}"}" >/dev/null 2>&1; then
  echo "Todavia no hay cuentas. Vamos a crear la tuya."
  read -r -p "Tu correo: " correo
  "$bin" --agregar-usuario "$correo" "${extra[@]+"${extra[@]}"}"
  echo
  read -r -p "Anota el codigo y apreta Enter para seguir. " _
fi

registro="$(mktemp -t funshi-tunel.XXXXXX)"
pid_tunel=""
limpiar() {
  if [ -n "$pid_tunel" ]; then kill "$pid_tunel" 2>/dev/null || true; fi
  rm -f "$registro"
}
trap limpiar EXIT INT TERM

url=""
if [ "$tunel" = tailscale ]; then
  if ! command -v tailscale >/dev/null 2>&1; then
    echo "Falta Tailscale. Instalalo desde https://tailscale.com/download y entra con 'tailscale up'." >&2
    exit 1
  fi
  estado="$(tailscale status --json 2>/dev/null || true)"
  if ! printf '%s' "$estado" | grep -q '"BackendState": *"Running"'; then
    echo "Tailscale no esta conectado. Entra con: tailscale up" >&2
    exit 1
  fi
  # El primer DNSName del JSON es el de esta maquina (Self va antes que Peer).
  nombre="$(printf '%s' "$estado" | grep -Eo '"DNSName": *"[^"]+"' | head -1 | sed -E 's/.*"([^"]+)"$/\1/; s/\.$//')"
  if [ -z "$nombre" ]; then
    echo "No pude leer el nombre de esta maquina en Tailscale. Revisa que MagicDNS este activado." >&2
    exit 1
  fi
  # En primer plano: la configuracion de Funnel se borra sola al cortarlo.
  tailscale funnel "http://127.0.0.1:$puerto" >"$registro" 2>&1 &
  pid_tunel=$!
  for _ in $(seq 1 60); do
    if tailscale funnel status 2>/dev/null | grep -q "https://$nombre"; then url="https://$nombre"; break; fi
    if ! kill -0 "$pid_tunel" 2>/dev/null; then break; fi
    sleep 0.5
  done
  if [ -z "$url" ]; then
    echo "Funnel no arranco. Puede faltar activarlo en tu tailnet (HTTPS y el permiso 'funnel');" >&2
    echo "Tailscale suele mostrar el enlace para hacerlo. En Linux quizas haga falta" >&2
    echo "  sudo tailscale set --operator=\$USER" >&2
  fi
elif [ "$tunel" = cloudflare ]; then
  if ! command -v cloudflared >/dev/null 2>&1; then
    echo "Falta cloudflared. Instalalo desde" >&2
    echo "  https://developers.cloudflare.com/cloudflare-one/connections/connect-networks/downloads/" >&2
    echo "(macOS: brew install cloudflared; Windows: winget install --id Cloudflare.cloudflared)" >&2
    exit 1
  fi
  cloudflared tunnel --no-autoupdate --url "http://127.0.0.1:$puerto" >"$registro" 2>&1 &
  pid_tunel=$!
  for _ in $(seq 1 60); do
    url="$(grep -Eo 'https://[a-z0-9-]+\.trycloudflare\.com' "$registro" | head -1 || true)"
    [ -n "$url" ] && break
    if ! kill -0 "$pid_tunel" 2>/dev/null; then break; fi
    sleep 0.5
  done
else
  if ! command -v ngrok >/dev/null 2>&1; then
    echo "Falta ngrok. Instalalo desde https://ngrok.com/download y configura tu authtoken:" >&2
    echo "  ngrok config add-authtoken <TU_TOKEN>" >&2
    exit 1
  fi
  ngrok http "$puerto" --log stdout >"$registro" 2>&1 &
  pid_tunel=$!
  for _ in $(seq 1 60); do
    url="$(curl -s http://127.0.0.1:4040/api/tunnels 2>/dev/null | grep -Eo '"public_url":"https://[^"]+"' | head -1 | cut -d'"' -f4 || true)"
    [ -n "$url" ] && break
    if ! kill -0 "$pid_tunel" 2>/dev/null; then break; fi
    sleep 0.5
  done
fi

if [ -z "$url" ]; then
  echo "No pude obtener la URL publica del tunel. Esto dijo:" >&2
  cat "$registro" >&2
  exit 1
fi

echo
echo "Tunel listo ($tunel). En Claude o ChatGPT agrega este servidor MCP:"
echo "  $url/mcp"
echo "Cuando pida autorizar, entra con tu correo y tu clave (la primera vez, con el codigo de invitacion)."
if [ "$tunel" != tailscale ]; then
  echo "Ojo: con $tunel el HTTPS se descifra en sus servidores. Para que solo tu computadora"
  echo "lo descifre, usa --tailscale."
fi
echo "Para cortar el acceso, cerra esto con Ctrl+C."
echo

"$bin" --http --oauth --port "$puerto" --public-url "$url" "${extra[@]+"${extra[@]}"}"
