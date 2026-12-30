# Looks inside the finished .asi, read only: everything it takes from ViceHook.dll must be in the ViceHook.dll of this PC
# (a bridge with an older interface than the SDK: one missing name and the mod wouldn't load), Kerosene's entries must be
# there, and none of the game functions DATA.md forbids. Ends with 1 if something is wrong.
param(
    [Parameter(Mandatory)][string]$Asi,
    [string]$ViceHook = (Join-Path $env:LOCALAPPDATA 'VODKA\ViceHook.dll')
)
$ErrorActionPreference = 'Stop'
$roots = @(${env:ProgramFiles(x86)}, $env:ProgramFiles) | Where-Object { $_ }
$dumpbin = $roots | ForEach-Object { Get-ChildItem "$_\Microsoft Visual Studio\2022\*\VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe" -ErrorAction SilentlyContinue } |
    Select-Object -Last 1 -ExpandProperty FullName
if (-not $dumpbin) { Write-Host "FAIL: dumpbin.exe (Visual Studio 2022 C++ tools) not found"; exit 1 }

function Get-Exports([string]$file) {
    & $dumpbin /nologo /exports $file | ForEach-Object { if ($_ -match '^\s+\d+\s+[0-9A-F]+\s+(?:[0-9A-F]{8}\s+)?(\w+)') { $Matches[1] } }
}
$dll = $null
$imports = @{}
foreach ($line in & $dumpbin /nologo /imports $Asi) {
    if ($line -match '^\s{4}(\S+\.(dll|exe|asi))\s*$') { $dll = $Matches[1]; $imports[$dll] = @() }
    elseif ($dll -and $line -match '^\s{10,}[0-9A-F]+ (\w+)\s*$') { $imports[$dll] += $Matches[1] }
}
$bad = 0

$needed = @($imports['ViceHook.dll'])
if (-not $needed) { Write-Host 'FAIL: no imports from ViceHook.dll were read'; exit 1 }
if (Test-Path $ViceHook) {
    $offered = @(Get-Exports $ViceHook)
    if ($offered.Count -lt 50) { Write-Host "FAIL: only $($offered.Count) exports were read from $ViceHook"; exit 1 }
    $missing = @($needed | Where-Object { $offered -cnotcontains $_ })
    if ($missing) { Write-Host "FAIL: not in this PC's ViceHook.dll: $($missing -join ', ')"; $bad = 1 }
    else { Write-Host "  imports: all $($needed.Count) from ViceHook.dll are among its $($offered.Count) exports ($($needed -join ', '))" }
} else {
    Write-Host "  imports: NOT CHECKED against the real file, $ViceHook isn't there (the list in missing-exports.txt was)"
}

$others = @($imports.Keys | Where-Object { $_ -notin 'ViceHook.dll', 'KERNEL32.dll', 'USER32.dll', 'GDI32.dll', 'd2d1.dll', 'DWrite.dll', 'HID.DLL', 'SETUPAPI.dll', 'bcrypt.dll' })  # Windows' own drawing and controllers
if ($others) { Write-Host "FAIL: needs other libraries: $($others -join ', ')"; $bad = 1 }
else { Write-Host "  libraries: $(($imports.Keys | Sort-Object) -join ', ')" }

$entries = @(Get-Exports $Asi)
foreach ($e in 'kerosene_addon_info', 'kerosene_addon_init', 'kerosene_addon_shutdown', 'kerosene_addon_manifest') {
    if ($entries -cnotcontains $e) { Write-Host "FAIL: $e isn't exported"; $bad = 1 }
}

# A native's id is in the code as 8 bytes.
$latin = [Text.Encoding]::GetEncoding(28591)
$code = $latin.GetString([IO.File]::ReadAllBytes((Resolve-Path $Asi)))
$find = { param([string]$hex) $code.IndexOf($latin.GetString([BitConverter]::GetBytes([Convert]::ToUInt64($hex, 16))), [StringComparison]::Ordinal) -ge 0 }
if (-not (& $find '6471F11FF69D8A77')) { Write-Host "FAIL: PLAYER_PED_ID's id wasn't found, so this search doesn't work"; $bad = 1 }
foreach ($id in 'F8608BD96BB7A1E7', '20040CD6E8318D64', '9399B76927E69743', 'AD1695F626AD9EE8', '27306B56B7FA2D4E') {
    if (& $find $id) { Write-Host "FAIL: forbidden native 0x$id is in the mod"; $bad = 1 }
}
if (-not $bad) { Write-Host '  Kerosene entries: all 4. Forbidden natives: none' }
exit $bad
