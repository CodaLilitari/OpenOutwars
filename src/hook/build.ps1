# Build the hook DLL (and optionally its parity test) with Open Watcom.
#   powershell -File src\hook\build.ps1 [-Test] [-Watcom <path>] [-Out <dir>]
# Needs WATCOM set, or -Watcom: the Open Watcom 2.0 install root (binnt64).
# Output defaults to build\hook (gitignored). Nothing under src\ is written
# except build products in the output directory.
param(
    [switch]$Test,
    [string]$Watcom = $env:WATCOM,
    [string]$Out = ""
)
$ErrorActionPreference = "Stop"
if (-not $Watcom) { throw "Set -Watcom or the WATCOM environment variable (Open Watcom 2.0 root)" }
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = Split-Path -Parent (Split-Path -Parent $here)
if (-not $Out) { $Out = Join-Path $root "build\hook" }
New-Item -ItemType Directory -Force $Out | Out-Null
$env:WATCOM = $Watcom
$env:INCLUDE = "$Watcom\h;$Watcom\h\nt"
$env:LIB = "$Watcom\lib386;$Watcom\lib386\nt"
$bin = "$Watcom\binnt64"
$env:PATH = "$bin;$env:PATH"

& "$bin\wasm.exe" -zq -3 -mf "-fo=$Out\thunks.obj" "$here\thunks.asm"
if ($LASTEXITCODE) { throw "wasm failed" }
foreach ($src in "cd_find.c", "angles.c", "mat3.c", "vec.c", "motion.c", "ff.c", "spt.c", "crt.c", "tpc.c", "world.c", "heightfield.c", "walk.c", "dpc.c", "model.c", "envcb.c", "parts.c", "mission.c", "render.c", "dinput_proxy.c") {
    $obj = Join-Path $Out ([IO.Path]::GetFileNameWithoutExtension($src) + ".obj")
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$obj" (Join-Path $here $src)
    if ($LASTEXITCODE) { throw "wcc386 failed on $src" }
}
$lnk = Join-Path $Out "owhook_link.lnk"
@"
system nt_dll
option quiet
name $Out\dinput.dll
file $Out\dinput_proxy.obj
file $Out\cd_find.obj
file $Out\angles.obj
file $Out\mat3.obj
file $Out\vec.obj
file $Out\motion.obj
file $Out\ff.obj
file $Out\spt.obj
file $Out\crt.obj
file $Out\tpc.obj
file $Out\world.obj
file $Out\heightfield.obj
file $Out\walk.obj
file $Out\dpc.obj
file $Out\model.obj
file $Out\envcb.obj
file $Out\parts.obj
file $Out\mission.obj
file $Out\render.obj
file $Out\thunks.obj
export DirectInputCreateA='_DirectInputCreateA@16'
"@ | Set-Content -Encoding ascii $lnk
Push-Location $bin
try { & "$bin\wlink.exe" "@$lnk" } finally { Pop-Location }
if ($LASTEXITCODE) { throw "wlink failed" }
Write-Host "built $Out\dinput.dll"

if ($Test) {
    $tobj = Join-Path $Out "test_cd_find.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$tobj" (Join-Path $here "test_cd_find.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_cd_find.exe" $tobj (Join-Path $Out "cd_find.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test" }
    & "$Out\test_cd_find.exe"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $atobj = Join-Path $Out "test_angles.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$atobj" (Join-Path $here "test_angles.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_angles" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_angles.exe" $atobj (Join-Path $Out "angles.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_angles" }
    $sintab = Join-Path (Split-Path -Parent $root) "OpenOutwars-work\outwars-gog\sintab.dat"
    if (Test-Path $sintab) {
        & "$Out\test_angles.exe" $sintab
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
    }
    else { Write-Host "test_angles built; run it with a sintab.dat path to verify (none found at $sintab)" }
    $mobj = Join-Path $Out "test_mat3.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$mobj" (Join-Path $here "test_mat3.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_mat3" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_mat3.exe" $mobj (Join-Path $Out "mat3.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_mat3" }
    & "$Out\test_mat3.exe"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $vobj = Join-Path $Out "test_vec.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$vobj" (Join-Path $here "test_vec.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_vec" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_vec.exe" $vobj (Join-Path $Out "vec.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_vec" }
    & "$Out\test_vec.exe"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $oobj = Join-Path $Out "test_motion.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$oobj" (Join-Path $here "test_motion.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_motion" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_motion.exe" $oobj (Join-Path $Out "motion.obj") (Join-Path $Out "angles.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_motion" }
    & "$Out\test_motion.exe"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $fobj = Join-Path $Out "test_ff.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$fobj" (Join-Path $here "test_ff.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_ff" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_ff.exe" $fobj (Join-Path $Out "ff.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_ff" }
    & "$Out\test_ff.exe"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $sobj = Join-Path $Out "test_spt.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$sobj" (Join-Path $here "test_spt.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_spt" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_spt.exe" $sobj (Join-Path $Out "spt.obj") (Join-Path $Out "crt.obj") (Join-Path $Out "ff.obj") (Join-Path $Out "mission.obj") (Join-Path $Out "mat3.obj") (Join-Path $Out "vec.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_spt" }
    & "$Out\test_spt.exe"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $cobj = Join-Path $Out "test_crt.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$cobj" (Join-Path $here "test_crt.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_crt" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_crt.exe" $cobj (Join-Path $Out "crt.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_crt" }
    & "$Out\test_crt.exe"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $tobj = Join-Path $Out "test_tpc.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$tobj" (Join-Path $here "test_tpc.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_tpc" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_tpc.exe" $tobj (Join-Path $Out "tpc.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_tpc" }
    & "$Out\test_tpc.exe"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $wobj = Join-Path $Out "test_world.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$wobj" (Join-Path $here "test_world.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_world" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_world.exe" $wobj (Join-Path $Out "world.obj") (Join-Path $Out "ff.obj") (Join-Path $Out "vec.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_world" }
    & "$Out\test_world.exe"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $hobj = Join-Path $Out "test_heightfield.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$hobj" (Join-Path $here "test_heightfield.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_heightfield" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_heightfield.exe" $hobj (Join-Path $Out "heightfield.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_heightfield" }
    & "$Out\test_heightfield.exe"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $kobj = Join-Path $Out "test_walk.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$kobj" (Join-Path $here "test_walk.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_walk" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_walk.exe" $kobj (Join-Path $Out "walk.obj") (Join-Path $Out "mat3.obj") (Join-Path $Out "vec.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_walk" }
    & "$Out\test_walk.exe"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $dobj = Join-Path $Out "test_dpc.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$dobj" (Join-Path $here "test_dpc.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_dpc" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_dpc.exe" $dobj (Join-Path $Out "dpc.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_dpc" }
    & "$Out\test_dpc.exe"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $mobj = Join-Path $Out "test_model.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$mobj" (Join-Path $here "test_model.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_model" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_model.exe" $mobj (Join-Path $Out "model.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_model" }
    & "$Out\test_model.exe"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $eobj = Join-Path $Out "test_envcb.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$eobj" (Join-Path $here "test_envcb.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_envcb" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_envcb.exe" $eobj (Join-Path $Out "envcb.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_envcb" }
    & "$Out\test_envcb.exe"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $pobj = Join-Path $Out "test_parts.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$pobj" (Join-Path $here "test_parts.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_parts" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_parts.exe" $pobj (Join-Path $Out "parts.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_parts" }
    & "$Out\test_parts.exe"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $iobj = Join-Path $Out "test_mission.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$iobj" (Join-Path $here "test_mission.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_mission" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_mission.exe" $iobj (Join-Path $Out "mission.obj") (Join-Path $Out "crt.obj") (Join-Path $Out "ff.obj") (Join-Path $Out "mat3.obj") (Join-Path $Out "vec.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_mission" }
    & "$Out\test_mission.exe"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $robj = Join-Path $Out "test_render.obj"
    & "$bin\wcc386.exe" -zq -bt=nt -3r -ox -s "-fo=$robj" (Join-Path $here "test_render.c")
    if ($LASTEXITCODE) { throw "wcc386 failed on test_render" }
    & "$bin\wcl386.exe" -zq -bt=nt -3r -s "-fe=$Out\test_render.exe" $robj (Join-Path $Out "render.obj") (Join-Path $Out "cd_find.obj")
    if ($LASTEXITCODE) { throw "wcl386 link failed on test_render" }
    & "$Out\test_render.exe"
    exit $LASTEXITCODE
}
