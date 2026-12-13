<#
.SYNOPSIS
    Downloads the Arm bare-metal toolchain, QEMU and a portable Git into
    <repo>\.tools and verifies that they run.

.DESCRIPTION
    Only fetch tools; never touches the firmware sources.  Everything lands in
    .tools\, which .gitignore excludes, so nothing large is committed.

    Output is also written to .tools\bootstrap.log so that failures can be
    diagnosed without copying text out of a console window.
#>
[CmdletBinding()]
param(
    [switch]$SkipGit,
    [switch]$Force
)

$ErrorActionPreference = "Stop"
$ProgressPreference    = "SilentlyContinue"

$repoRoot = Split-Path -Parent $PSScriptRoot
$toolsDir = Join-Path $repoRoot ".tools"
New-Item -ItemType Directory -Force -Path $toolsDir | Out-Null
$script:logFile = Join-Path $toolsDir "bootstrap.log"

function Log([string]$msg) {
    Write-Host $msg
    Add-Content -Path $script:logFile -Value $msg -Encoding utf8
}

function Get-Download([string]$Url, [string]$OutFile) {
    if ((Test-Path $OutFile) -and -not $Force -and ((Get-Item $OutFile).Length -gt 0)) {
        Log ("  [skip] {0} already present ({1:N1} MB)" -f (Split-Path -Leaf $OutFile), ((Get-Item $OutFile).Length / 1MB))
        return
    }
    Log ("  [get ] {0}" -f $Url)
    $curl = Get-Command curl.exe -ErrorAction SilentlyContinue
    if ($curl) {
        & $curl.Source -L --fail --retry 3 --retry-delay 2 -# -o $OutFile $Url 2>&1 | Out-Null
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path $OutFile)) { throw "curl failed ($LASTEXITCODE) for $Url" }
    } else {
        Invoke-WebRequest -Uri $Url -OutFile $OutFile -UseBasicParsing
    }
    Log ("         saved {0:N1} MB" -f ((Get-Item $OutFile).Length / 1MB))
}

function Expand-Zip([string]$Zip, [string]$Dest) {
    New-Item -ItemType Directory -Force -Path $Dest | Out-Null
    $tar = Get-Command tar.exe -ErrorAction SilentlyContinue
    if ($tar) {
        # bsdtar on Windows 10+ reads zip archives and is much faster than
        # Expand-Archive for big files.
        & $tar.Source -xf $Zip -C $Dest
        if ($LASTEXITCODE -ne 0) { throw "tar failed to extract $Zip" }
    } else {
        Expand-Archive -Path $Zip -DestinationPath $Dest -Force
    }
}

Set-Content -Path $script:logFile -Value ("bootstrap started " + (Get-Date -Format s)) -Encoding utf8
Log ("repo : " + $repoRoot)
Log ("tools: " + $toolsDir)

try {
    # -----------------------------------------------------------------
    # 1. GNU Arm Embedded toolchain (xPack, zip, no installer)
    # -----------------------------------------------------------------
    $gccZip = Join-Path $toolsDir "xpack-arm-none-eabi-gcc-win32-x64.zip"
    $gccDir = Join-Path $toolsDir "gcc"
    if (-not (Test-Path (Join-Path $gccDir "bin\arm-none-eabi-gcc.exe"))) {
        Log "[1/4] Arm GNU toolchain"
        Get-Download "https://github.com/xpack-dev-tools/arm-none-eabi-gcc-xpack/releases/download/v15.2.1-1.1/xpack-arm-none-eabi-gcc-15.2.1-1.1-win32-x64.zip" $gccZip
        Log "  [unz] extracting (about 1.2 GB on disk, this takes a few minutes)..."
        Expand-Zip $gccZip $gccDir
        $inner = Get-ChildItem $gccDir -Directory | Select-Object -First 1
        if ($inner -and -not (Test-Path (Join-Path $gccDir "bin"))) {
            Get-ChildItem $inner.FullName -Force | Move-Item -Destination $gccDir -Force
            Remove-Item $inner.FullName -Recurse -Force
        }
    } else {
        Log "[1/4] Arm GNU toolchain  [skip] already installed"
    }

    # -----------------------------------------------------------------
    # 2. QEMU for Windows (NSIS installer, silent, into .tools\qemu)
    # -----------------------------------------------------------------
    $qemuExe = Join-Path $toolsDir "qemu-w64-setup.exe"
    $qemuDir = Join-Path $toolsDir "qemu"
    if (-not (Test-Path (Join-Path $qemuDir "qemu-system-arm.exe"))) {
        Log "[2/4] QEMU"
        Get-Download "https://qemu.weilnetz.de/w64/qemu-w64-setup-20261211.exe" $qemuExe
        Log "  [inst] silent install into .tools\qemu ..."
        New-Item -ItemType Directory -Force -Path $qemuDir | Out-Null
        # NSIS: /S silent; /D=<dir> must be last and must not be quoted
        Start-Process -FilePath $qemuExe -ArgumentList '/S', "/D=$qemuDir" -Wait
    } else {
        Log "[2/4] QEMU  [skip] already installed"
    }

    # -----------------------------------------------------------------
    # 3. Portable Git (MinGit)
    # -----------------------------------------------------------------
    if (-not $SkipGit) {
        $gitZip = Join-Path $toolsDir "MinGit.zip"
        $gitDir = Join-Path $toolsDir "git"
        if (-not (Test-Path (Join-Path $gitDir "cmd\git.exe"))) {
            Log "[3/4] MinGit"
            Get-Download "https://github.com/git-for-windows/git/releases/download/v2.52.0.windows.1/MinGit-2.52.0-64-bit.zip" $gitZip
            Log "  [unz] extracting..."
            Expand-Zip $gitZip $gitDir
        } else {
            Log "[3/4] MinGit  [skip] already installed"
        }
    }

    # -----------------------------------------------------------------
    # 4. Verify
    # -----------------------------------------------------------------
    Log "[4/4] verification"
    $gcc  = Join-Path $gccDir  "bin\arm-none-eabi-gcc.exe"
    $qemu = Join-Path $qemuDir "qemu-system-arm.exe"
    $git  = Join-Path $gitDir  "cmd\git.exe"

    if (Test-Path $gcc)  { Log ("  gcc  : " + (& $gcc --version | Select-Object -First 1)) }  else { Log "  [WARN] gcc not found" }
    if (Test-Path $qemu) { Log ("  qemu : " + (& $qemu --version | Select-Object -First 1)) }  else { Log "  [WARN] qemu not found" }
    if (Test-Path $git)  { Log ("  git  : " + (& $git --version)) }

    Log ""
    Log "DONE - toolchain ready."
    exit 0
}
catch {
    Log ""
    Log ("FAILED: " + $_.Exception.Message)
    Log ($_.ScriptStackTrace)
    exit 1
}
