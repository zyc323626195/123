<#
.SYNOPSIS
    Boot the firmware under QEMU (equivalent of `make run` on Windows).

.EXAMPLE
    tools\run.ps1                 # interactive, leave with Ctrl-A X
    tools\run.ps1 -Capture 5      # run 5 s, save the console to build\console.log
#>
[CmdletBinding()]
param(
    [int]$Capture = 0
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

$elf = Join-Path $root "build\firmware.elf"
if (-not (Test-Path $elf)) {
    Write-Host "  (firmware.elf missing, building first)"
    & (Join-Path $PSScriptRoot "build.ps1")
}

$qemu = if (Test-Path (Join-Path $root ".tools\qemu\qemu-system-arm.exe")) {
    Join-Path $root ".tools\qemu\qemu-system-arm.exe"
} elseif (Get-Command qemu-system-arm -ErrorAction SilentlyContinue) {
    "qemu-system-arm"
} else {
    throw "qemu-system-arm not found. Run tools\setup-toolchain.cmd first."
}

$common = @(
    "-M", "mps2-an385",
    "-cpu", "cortex-m3",
    "-nographic",
    "-semihosting-config", "enable=off",
    "-no-reboot",
    "-kernel", $elf
)

if ($Capture -gt 0) {
    $log = Join-Path $root "build\console.log"
    Write-Host "  capturing $Capture s of console output to build\console.log"
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $qemu
    $psi.Arguments = ($common -join " ")
    $psi.RedirectStandardOutput = $true
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $proc = [System.Diagnostics.Process]::Start($psi)
    $sb = New-Object System.Text.StringBuilder
    $deadline = (Get-Date).AddSeconds($Capture)
    while ((Get-Date) -lt $deadline -and -not $proc.HasExited) {
        if (-not $proc.StandardOutput.EndOfStream) {
            $sb.Append($proc.StandardOutput.ReadToEnd()) | Out-Null
        }
        Start-Sleep -Milliseconds 100
    }
    if (-not $proc.HasExited) { $proc.Kill() }
    $sb.ToString() | Set-Content -Path $log -Encoding utf8
    Get-Content $log
    Write-Host ""
    Write-Host ("  saved {0}" -f $log)
} else {
    & $qemu @common
}
