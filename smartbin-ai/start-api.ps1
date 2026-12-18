param(
    [int]$Port = 8000,
    # 127.0.0.1 keeps the API on this machine. Plan B (the camera board posts JPEG
    # over Wi-Fi) needs 0.0.0.0 and a firewall rule for the chosen port.
    [string]$BindHost = '127.0.0.1',
    [switch]$CheckOnly
)
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot
$exe = Join-Path $PSScriptRoot '.venvs\smartbin-api\Scripts\python.exe'
function Invoke-SmartBinPython {
    & $exe @args
    if ($LASTEXITCODE -ne 0) { throw "Python failed: $LASTEXITCODE" }
}
if (!(Test-Path -LiteralPath $exe)) {
    py -3.12 -m venv .venvs\smartbin-api
    if ($LASTEXITCODE -ne 0) { throw 'Install Python 3.12 x64 first' }
}
$marker = '.venvs\smartbin-api\deps.sha256'
$digest = (Get-FileHash requirements.txt).Hash
if (!(Test-Path $marker) -or (Get-Content $marker) -ne $digest) {
    Invoke-SmartBinPython -m pip install torch==2.10.0 torchvision==0.25.0 --index-url https://download.pytorch.org/whl/cpu
    Invoke-SmartBinPython -m pip install -r requirements.txt
    Invoke-SmartBinPython -m pip check
    $digest | Set-Content $marker
}
$env:SMARTBIN_CHECKPOINT = Join-Path $PSScriptRoot 'models\best.pt'
Invoke-SmartBinPython -m smartbin.check_bundle
if (!$CheckOnly) {
    Invoke-SmartBinPython -m uvicorn smartbin.service:app_from_env --factory --host $BindHost --port $Port
}
