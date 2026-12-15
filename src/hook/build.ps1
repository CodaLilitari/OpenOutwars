# Build the hook DLL and optionally its parity tests with Open Watcom 2.0.
#   powershell -File src\hook\build.ps1 [-Test] [-Watcom <path>] [-Out <dir>] [-SinTable <file>]
# Output defaults to build\hook. Pass -Out to keep all products outside the checkout.
# -SinTable supplies the owner's sintab.dat for the optional angle parity test.
param(
    [switch]$Test,
    [string]$Watcom = $env:WATCOM,
    [string]$Out = "",
    [string]$SinTable
)
$ErrorActionPreference = "Stop"
if (-not $Watcom) { throw "Set -Watcom or the WATCOM environment variable (Open Watcom 2.0 root)" }
$here = $PSScriptRoot
$root = Split-Path -Parent (Split-Path -Parent $here)

# Resolve caller-relative paths before building in the output directory.
$Watcom = (Get-Item -LiteralPath $Watcom).FullName
if ($PSBoundParameters.ContainsKey("SinTable")) {
    if (-not $SinTable -or -not (Test-Path -LiteralPath $SinTable -PathType Leaf)) {
        throw "Cannot find the requested -SinTable file: $SinTable"
    }
    $SinTable = (Get-Item -LiteralPath $SinTable).FullName
} else {
    $SinTable = Join-Path (Split-Path -Parent $root) "OpenOutwars-work\outwars-gog\sintab.dat"
}
if (-not $Out) { $Out = Join-Path $root "build\hook" }
$Out = (New-Item -ItemType Directory -Force -Path $Out).FullName

$env:WATCOM = $Watcom
$env:INCLUDE = "$Watcom\h;$Watcom\h\nt"
$env:LIB = "$Watcom\lib386;$Watcom\lib386\nt"
$bin = "$Watcom\binnt64"
$env:PATH = "$bin;$env:PATH"

$modules = @(
    "cd_find", "angles", "mat3", "vec", "motion", "ff", "spt", "crt", "tpc", "world",
    "heightfield", "walk", "dpc", "model", "envcb", "parts", "mission", "phase3_bridge",
    "trace", "render", "dinput_proxy"
)
$testModules = [ordered]@{
    regs        = @("regs")
    cd_find     = @("cd_find")
    angles      = @("angles")
    mat3        = @("mat3")
    vec         = @("vec")
    motion      = @("motion", "angles", "crt")
    ff          = @("ff")
    spt         = @("spt", "crt", "ff", "mission", "mat3", "vec", "angles", "world", "render", "cd_find")
    crt         = @("crt")
    tpc         = @("tpc")
    world       = @("world", "ff", "vec")
    heightfield = @("heightfield")
    walk        = @("walk", "mat3", "vec")
    dpc         = @("dpc")
    model       = @("model")
    envcb       = @("envcb")
    parts       = @("parts")
    mission       = @("mission", "crt", "ff", "mat3", "vec", "angles", "world", "render", "cd_find")
    render        = @("render", "cd_find", "angles", "mat3", "vec")
    phase3_bridge = @("phase3_bridge")
    trace         = @("trace")
}

function Compile-Source([string]$module) {
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$module.obj" (Join-Path $here "$module.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on $module.c" }
}

# Watcom's linker parses its own paths. Build here so response files and object
# names are relative to one directory, even when its absolute path has spaces.
Push-Location -LiteralPath $Out
try {
    foreach ($module in @("thunks", "regs")) {
        & "$bin\wasm.exe" -zq -3 -mf "-fo=$module.obj" (Join-Path $here "$module.asm")
        if ($LASTEXITCODE) { throw "wasm failed on $module.asm" }
    }
    foreach ($module in $modules) { Compile-Source $module }

    @(
        "system nt_dll"
        "option quiet"
        "name dinput.dll"
        foreach ($module in $modules) { "file $module.obj" }
        "file thunks.obj"
        "file regs.obj"
        "export DirectInputCreateA='_DirectInputCreateA@16'"
    ) | Set-Content -LiteralPath "owhook_link.lnk" -Encoding ascii
    & "$bin\wlink.exe" "@owhook_link.lnk"
    if ($LASTEXITCODE) { throw "wlink failed" }
    Write-Host "built $Out\dinput.dll"

    if ($Test) {
        foreach ($suite in $testModules.Keys) {
            $name = "test_$suite"
            Compile-Source $name
            [string[]]$objects = foreach ($module in $testModules[$suite]) { "$module.obj" }
            & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$name.exe" "$name.obj" @objects
            if ($LASTEXITCODE) { throw "wcl386 link failed on $name" }

            if ($suite -eq "angles") {
                if (-not (Test-Path -LiteralPath $SinTable -PathType Leaf)) {
                    Write-Host "SKIP test_angles (supply -SinTable to run it; no table at $SinTable)"
                    continue
                }
                & ".\$name.exe" $SinTable
            } else {
                & ".\$name.exe"
            }
            if ($LASTEXITCODE) { exit $LASTEXITCODE }
        }
        exit 0
    }
} finally {
    Pop-Location
}
