$ErrorActionPreference = "Stop"

Set-Location -LiteralPath $PSScriptRoot

$python = Join-Path $PSScriptRoot ".venv\Scripts\python.exe"
if (-not (Test-Path -LiteralPath $python)) {
    [Console]::Error.WriteLine("Set up the Studio environment first:")
    [Console]::Error.WriteLine("  py -m venv .venv")
    [Console]::Error.WriteLine("  .venv\Scripts\pip install -r web\requirements.txt")
    exit 1
}

$serverArgs = @($args)
$webhookFile = Join-Path $PSScriptRoot ".local\ha-webhook-url"
if ($serverArgs.Count -eq 0 -and (Test-Path -LiteralPath $webhookFile)) {
    $serverArgs = @("--ha-webhook-file", ".local\ha-webhook-url")
}

& $python "web\server.py" @serverArgs
exit $LASTEXITCODE
