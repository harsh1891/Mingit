$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $PSScriptRoot
$Exe = Join-Path $Root "build\Release\minigit.exe"
if (-not (Test-Path $Exe)) {
    $Exe = Join-Path $Root "build\minigit.exe"
}
if (-not (Test-Path $Exe)) {
    $Exe = Join-Path $Root "minigit.exe"
}
if (-not (Test-Path $Exe)) {
    throw "minigit executable not found. Build first with: cmake -S . -B build; cmake --build build --config Release"
}

$Sandbox = Join-Path $PSScriptRoot "sandbox"
if (Test-Path $Sandbox) {
    Remove-Item -Recurse -Force $Sandbox
}
New-Item -ItemType Directory -Path $Sandbox | Out-Null
Push-Location $Sandbox
try {
    function Invoke-MiniGit {
        & $Exe @args
        if ($LASTEXITCODE -ne 0) {
            throw "Command failed: minigit $args"
        }
    }

    Invoke-MiniGit init
    "hello" | Set-Content -NoNewline notes.txt
    Invoke-MiniGit add notes.txt
    Invoke-MiniGit commit -m "initial notes"
    "hello`nworld" | Set-Content -NoNewline notes.txt
    Invoke-MiniGit status
    Invoke-MiniGit diff notes.txt
    Invoke-MiniGit add notes.txt
    Invoke-MiniGit commit -m "expand notes"
    Invoke-MiniGit branch experiment
    "main file" | Set-Content -NoNewline main.txt
    Invoke-MiniGit add main.txt
    Invoke-MiniGit commit -m "main file"
    Invoke-MiniGit checkout-branch experiment
    "branch file" | Set-Content -NoNewline branch.txt
    Invoke-MiniGit add branch.txt
    Invoke-MiniGit commit -m "branch file"
    Invoke-MiniGit checkout-branch main
    Invoke-MiniGit merge experiment
    Invoke-MiniGit log
    Invoke-MiniGit recent
}
finally {
    Pop-Location
}

Write-Host "Smoke test completed."
