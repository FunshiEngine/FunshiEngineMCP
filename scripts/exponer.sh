#!/usr/bin/env bash
# Expone FunshiMCP en internet con un tunel gratuito para que Claude (claude.ai,
# Desktop, movil), ChatGPT u otro cliente remoto se conecten.
#
#   scripts/exponer.sh [--ngrok] [--port N] [--bin RUTA] [--] [opciones de FunshiMCP]
#
# Por defecto usa un "quick tunnel" de Cloudflare (cloudflared, gratis y sin cuenta).
# Con --ngrok usa ngrok (gratis, pide cuenta y authtoken).
# Siempre arranca el servidor con OAuth: nadie entra sin la clave de acceso.
# Todo lo que va despues de -- se pasa a FunshiMCP (por ejemplo --read-only o --clave).
set -euo pipefail

puerto=8765
tunel=cloudflare
bin="${FUNSHI_MCP_BIN:-}"
extra=()

while [ $# -gt 0 ]; do
  case "$1" in
    --ngrok) tunel=ngrok ;;
    --cloudflare) tunel=cloudflare ;;
    --port) puerto="$2"; shift ;;
    --bin) bin="$2"; shift ;;
    -h|--help) sed -n '2,11p' "$0"; exit 0 ;;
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

registro="$(mktemp -t funshi-tunel.XXXXXX)"
pid_tunel=""
limpiar() {
  if [ -n "$pid_tunel" ]; then kill "$pid_tunel" 2>/dev/null || true; fi
  rm -f "$registro"
}
trap limpiar EXIT INT TERM

url=""
if [ "$tunel" = cloudflare ]; then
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
echo "Tunel listo. En Claude o ChatGPT agrega este servidor MCP:"
echo "  $url/mcp"
echo "Cuando pida autorizar, escribi la clave de acceso que aparece abajo."
echo "Para cortar el acceso, cerra esto con Ctrl+C."
echo

"$bin" --http --oauth --port "$puerto" --public-url "$url" "${extra[@]+"${extra[@]}"}"
