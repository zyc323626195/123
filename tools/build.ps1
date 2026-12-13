<#
.SYNOPSIS
    Windows build helper for the MPS2 AN385 firmware.

.DESCRIPTION
    Runs exactly the same compiler command lines as the Makefile, for machines
    that do not have GNU make installed (the Makefile stays the canonical build
    definition - see `make -n` for the one to one mapping).

    Toolchain lookup order:
        1. $env:TOOLCHAIN (a path prefix that ends with '-')
        2. .tools\gcc\bin\ (installed by tools\bootstrap-toolchain.ps1)
        3. arm-none-eabi- from PATH

.EXAMPLE
    tools\build.ps1
    tools\build.ps1 -Clean
#>
[CmdletBinding()]
param(
    [switch]$Clean
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

$buildDir = Join-Path $root "build"
$srcDir   = Join-Path $root "src"
$ldScript = Join-Path $root "linker\mps2_an385.ld"
$target   = "firmware"

if ($Clean -and (Test-Path $buildDir)) { Remove-Item $buildDir -Recurse -Force }

# ---- toolchain -------------------------------------------------------------
$prefix = $env:TOOLCHAIN
if (-not $prefix) {
    if (Test-Path (Join-Path $root ".tools\gcc\bin\arm-none-eabi-gcc.exe")) {
        $prefix = (Join-Path $root ".tools\gcc\bin\arm-none-eabi-")
    } else {
        $prefix = "arm-none-eabi-"
    }
}
$cc      = $prefix + "gcc"
$objcopy = $prefix + "objcopy"
$objdump = $prefix + "objdump"
$size    = $prefix + "size"

if (-not (Get-Command $cc -ErrorAction SilentlyContinue)) {
    Write-Error "arm gcc not found ('$cc'). Run tools\setup-toolchain.cmd first."
}

New-Item -ItemType Directory -Force -Path $buildDir | Out-Null

# ---- flags (kept identical to the Makefile) --------------------------------
$cpu = @("-mcpu=cortex-m3", "-mthumb", "-mfloat-abi=soft")
$cflags = $cpu + @(
    "-Os", "-g3",
    "-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Wdouble-promotion",
    "-ffreestanding", "-fno-builtin", "-fno-common",
    "-fstack-usage",
    "-I$srcDir", "-MMD", "-MP"
)
$asflags = $cpu + @("-g3", "-x", "assembler-with-cpp", "-I$srcDir")
$ldflags = $cpu + @(
    "-nostdlib", "-nostartfiles",
    "-T$ldScript",
    "-Wl,--build-id=none",
    "-Wl,-Map=$(Join-Path $buildDir "$target.map")",
    "-Wl,--gc-sections",
    "-Wl,--print-memory-usage"
)

# ---- compile ---------------------------------------------------------------
$objects = @()

foreach ($src in Get-ChildItem $srcDir -Filter *.c) {
    $obj = Join-Path $buildDir ($src.BaseName + ".o")
    Write-Host ("  CC      {0}" -f $src.Name)
    & $cc -c @cflags $src.FullName -o $obj
    if ($LASTEXITCODE -ne 0) { throw "compile failed: $($src.Name)" }
    $objects += $obj
}

foreach ($src in Get-ChildItem $srcDir -Filter *.s) {
    $obj = Join-Path $buildDir ($src.BaseName + ".o")
    Write-Host ("  AS      {0}" -f $src.Name)
    & $cc -c @asflags $src.FullName -o $obj
    if ($LASTEXITCODE -ne 0) { throw "assemble failed: $($src.Name)" }
    $objects += $obj
}

# ---- link ------------------------------------------------------------------
$elf = Join-Path $buildDir "$target.elf"
Write-Host ("  LD      {0}" -f $elf)
& $cc @objects @ldflags -lgcc -o $elf
if ($LASTEXITCODE -ne 0) { throw "link failed" }

# ---- artefacts -------------------------------------------------------------
& $objcopy -O binary $elf (Join-Path $buildDir "$target.bin")
& $objcopy -O ihex   $elf (Join-Path $buildDir "$target.hex")
& $objdump -d -S $elf | Out-File -Encoding utf8 (Join-Path $buildDir "$target.dis")

Write-Host ""
& $size $elf
Write-Host ""
Write-Host ("  built   {0}" -f $elf)
