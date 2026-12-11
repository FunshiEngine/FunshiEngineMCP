<#
Expone FunshiMCP en internet con un tunel gratuito para que Claude (claude.ai,
Desktop, movil), ChatGPT u otro cliente remoto se conecten.

  .\scripts\exponer.ps1 [-Tailscale|-Cloudflare|-Ngrok] [-Puerto 8765] [-Bin RUTA] [-- opciones de FunshiMCP]

-Tailscale: Tailscale Funnel (gratis, pide cuenta). El HTTPS se descifra en esta
  computadora: el tunel solo pasa bytes cifrados. Es el que se usa por defecto si
  Tailscale esta instalado.
-Cloudflare: "quick tunnel" de Cloudflare (gratis y sin cuenta). Cloudflare
  descifra el HTTPS en sus servidores y puede ver el trafico.
-Ngrok: ngrok (gratis, pide cuenta y authtoken). Tambien descifra en sus servidores.
Siempre arranca el servidor con cuentas: cada persona entra con su correo y su
clave. Si todavia no hay ninguna, pide tu correo y crea la primera.
Los argumentos que sobran se pasan a FunshiMCP (por ejemplo --read-only o --usuarios).
#>
param(
    [switch]$Tailscale,
    [switch]$Cloudflare,
    [switch]$Ngrok,
    [int]$Puerto = 8765,
    [string]$Bin = $env:FUNSHI_MCP_BIN,
    [Parameter(ValueFromRemainingArguments = $true)][string[]]$Extra = @()
)
$ErrorActionPreference = 'Stop'

if (-not $Bin) {
    $aqui = Split-Path -Parent $MyInvocation.MyCommand.Path
    $candidatos = @(
        (Join-Path $aqui '..\build\Release\FunshiMCP.exe'),
        (Join-Path $aqui '..\build\FunshiMCP.exe'),
        (Join-Path $aqui 'FunshiMCP.exe')
    )
    $enPath = Get-Command FunshiMCP -ErrorAction SilentlyContinue
    if ($enPath) { $candidatos += $enPath.Source }
    $Bin = $candidatos | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
}
if (-not $Bin -or -not (Test-Path $Bin)) {
    Write-Error 'No encuentro FunshiMCP.exe. Compilalo o pasa la ruta con -Bin o FUNSHI_MCP_BIN.'
}

$modo = 'cloudflare'
if ($Tailscale) { $modo = 'tailscale' }
elseif ($Cloudflare) { $modo = 'cloudflare' }
elseif ($Ngrok) { $modo = 'ngrok' }
elseif (Get-Command tailscale -ErrorAction SilentlyContinue) { $modo = 'tailscale' }

# La primera cuenta: sin ninguna el servidor no arranca.
$hay = $false
try { & $Bin --hay-usuarios @Extra *> $null; $hay = ($LASTEXITCODE -eq 0) } catch { }
if (-not $hay) {
    Write-Host 'Todavia no hay cuentas. Vamos a crear la tuya.'
    $correo = Read-Host 'Tu correo'
    & $Bin --agregar-usuario $correo @Extra
    Write-Host ''
    Read-Host 'Anota el codigo y apreta Enter para seguir' | Out-Null
}

$salida = [System.IO.Path]::GetTempFileName()
$errores = [System.IO.Path]::GetTempFileName()
$tunel = $null
$url = $null
try {
    if ($modo -eq 'tailscale') {
        if (-not (Get-Command tailscale -ErrorAction SilentlyContinue)) {
            Write-Host 'Falta Tailscale. Instalalo con:  winget install --id Tailscale.Tailscale'
            Write-Host 'y entra con: tailscale up'
            exit 1
        }
        $estado = $null
        try { $estado = (& tailscale status --json) -join "`n" | ConvertFrom-Json } catch { }
        if (-not $estado -or $estado.BackendState -ne 'Running') {
            Write-Host 'Tailscale no esta conectado. Entra con: tailscale up'
            exit 1
        }
        $nombre = ([string]$estado.Self.DNSName).TrimEnd('.')
        if (-not $nombre) {
            Write-Host 'No pude leer el nombre de esta maquina en Tailscale. Revisa que MagicDNS este activado.'
            exit 1
        }
        # En primer plano: la configuracion de Funnel se borra sola al cortarlo.
        $tunel = Start-Process tailscale -ArgumentList @('funnel', "http://127.0.0.1:$Puerto") `
            -RedirectStandardOutput $salida -RedirectStandardError $errores -NoNewWindow -PassThru
        for ($i = 0; $i -lt 60 -and -not $url; $i++) {
            Start-Sleep -Milliseconds 500
            $estadoFunnel = ''
            try { $estadoFunnel = (& tailscale funnel status 2>$null) -join "`n" } catch { }
            if ($estadoFunnel -like "*https://$nombre*") { $url = "https://$nombre" }
            if ($tunel.HasExited) { break }
        }
        if (-not $url) {
            Write-Host 'Funnel no arranco. Puede faltar activarlo en tu tailnet (HTTPS y el permiso "funnel");'
            Write-Host 'Tailscale suele mostrar el enlace para hacerlo.'
        }
    } elseif ($modo -eq 'cloudflare') {
        if (-not (Get-Command cloudflared -ErrorAction SilentlyContinue)) {
            Write-Host 'Falta cloudflared. Instalalo con:  winget install --id Cloudflare.cloudflared'
            Write-Host 'o desde https://developers.cloudflare.com/cloudflare-one/connections/connect-networks/downloads/'
            exit 1
        }
        $tunel = Start-Process cloudflared -ArgumentList @('tunnel', '--no-autoupdate', '--url', "http://127.0.0.1:$Puerto") `
            -RedirectStandardOutput $salida -RedirectStandardError $errores -NoNewWindow -PassThru
        for ($i = 0; $i -lt 60 -and -not $url; $i++) {
            Start-Sleep -Milliseconds 500
            $texto = (Get-Content $salida, $errores -Raw -ErrorAction SilentlyContinue) -join "`n"
            $m = [regex]::Match($texto, 'https://[a-z0-9-]+\.trycloudflare\.com')
            if ($m.Success) { $url = $m.Value }
            if ($tunel.HasExited) { break }
        }
    } else {
        if (-not (Get-Command ngrok -ErrorAction SilentlyContinue)) {
            Write-Host 'Falta ngrok. Instalalo desde https://ngrok.com/download y configura tu authtoken:'
            Write-Host '  ngrok config add-authtoken <TU_TOKEN>'
            exit 1
        }
        $tunel = Start-Process ngrok -ArgumentList @('http', "$Puerto", '--log', 'stdout') `
            -RedirectStandardOutput $salida -RedirectStandardError $errores -NoNewWindow -PassThru
        for ($i = 0; $i -lt 60 -and -not $url; $i++) {
            Start-Sleep -Milliseconds 500
            try {
                $api = Invoke-RestMethod -Uri 'http://127.0.0.1:4040/api/tunnels' -TimeoutSec 2
                $url = ($api.tunnels | Where-Object { $_.public_url -like 'https://*' } | Select-Object -First 1).public_url
            } catch { }
            if ($tunel.HasExited) { break }
        }
    }

    if (-not $url) {
        Write-Host 'No pude obtener la URL publica del tunel. Esto dijo:'
        Get-Content $salida, $errores -ErrorAction SilentlyContinue | Write-Host
        exit 1
    }

    Write-Host ''
    Write-Host "Tunel listo ($modo). En Claude o ChatGPT agrega este servidor MCP:"
    Write-Host "  $url/mcp"
    Write-Host 'Cuando pida autorizar, entra con tu correo y tu clave (la primera vez, con el codigo de invitacion).'
    if ($modo -ne 'tailscale') {
        Write-Host "Ojo: con $modo el HTTPS se descifra en sus servidores. Para que solo tu computadora"
        Write-Host 'lo descifre, usa -Tailscale.'
    }
    Write-Host 'Para cortar el acceso, cerra esto con Ctrl+C.'
    Write-Host ''

    & $Bin --http --oauth --port $Puerto --public-url $url @Extra
} finally {
    if ($tunel -and -not $tunel.HasExited) { Stop-Process -Id $tunel.Id -Force -ErrorAction SilentlyContinue }
    Remove-Item $salida, $errores -ErrorAction SilentlyContinue
}
