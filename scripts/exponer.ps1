<#
Expone FunshiMCP en internet con un tunel gratuito para que Claude (claude.ai,
Desktop, movil), ChatGPT u otro cliente remoto se conecten.

  .\scripts\exponer.ps1 [-Ngrok] [-Puerto 8765] [-Bin RUTA] [-- opciones de FunshiMCP]

Por defecto usa un "quick tunnel" de Cloudflare (cloudflared, gratis y sin cuenta).
Con -Ngrok usa ngrok (gratis, pide cuenta y authtoken).
Siempre arranca el servidor con OAuth: nadie entra sin la clave de acceso.
Los argumentos que sobran se pasan a FunshiMCP (por ejemplo --read-only o --clave).
#>
param(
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

$salida = [System.IO.Path]::GetTempFileName()
$errores = [System.IO.Path]::GetTempFileName()
$tunel = $null
$url = $null
try {
    if (-not $Ngrok) {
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
    Write-Host 'Tunel listo. En Claude o ChatGPT agrega este servidor MCP:'
    Write-Host "  $url/mcp"
    Write-Host 'Cuando pida autorizar, escribi la clave de acceso que aparece abajo.'
    Write-Host 'Para cortar el acceso, cerra esto con Ctrl+C.'
    Write-Host ''

    & $Bin --http --oauth --port $Puerto --public-url $url @Extra
} finally {
    if ($tunel -and -not $tunel.HasExited) { Stop-Process -Id $tunel.Id -Force -ErrorAction SilentlyContinue }
    Remove-Item $salida, $errores -ErrorAction SilentlyContinue
}
