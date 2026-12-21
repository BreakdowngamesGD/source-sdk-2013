param(
    [switch]$DirectOnly
)

$ErrorActionPreference = "Continue"

$spRoot = "D:\SourceWorkspace\ez2-sdk\sp"
$srcRoot = Join-Path $spRoot "src"
$outDir = Join-Path $srcRoot "lib\public\x64"
$objRoot = Join-Path $outDir "obj"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
New-Item -ItemType Directory -Force -Path $objRoot | Out-Null

# Load x64 MSVC toolset environment from vcvars64.bat
$vcvars = "D:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path $vcvars)) {
    Write-Error "vcvars64.bat not found at $vcvars"
    exit 1
}
$envLines = cmd /c "`"$vcvars`" >nul 2>&1 && set"
foreach ($line in $envLines) {
    if ($line -match "^([^=]+)=(.*)$") {
        [System.Environment]::SetEnvironmentVariable($matches[1], $matches[2], "Process")
    }
}

$msbuild = "D:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\amd64\MSBuild.exe"
$results = @()

function Build-DirectLib {
    param(
        [string]$Name,
        [string[]]$Files,
        [string[]]$Includes,
        [string[]]$Defines
    )
    $libObjDir = Join-Path $objRoot $Name
    New-Item -ItemType Directory -Force -Path $libObjDir | Out-Null
    $outLib = Join-Path $outDir "$Name.lib"
    $pdbPath = Join-Path $libObjDir "$Name.pdb"

    $clArgs = @(
        "/nologo", "/c", "/MT", "/O2", "/Ob2", "/Oi", "/Ot", "/Oy-", "/Gw", "/GF",
        "/fp:fast", "/EHs-c-", "/GR", "/Zi", "/FS", "/W3", "/wd4996", "/wd4244", "/wd4267", "/wd4305", "/wd4311", "/wd4302",
        "/Fd$pdbPath", "/Fo$libObjDir\"
    )
    foreach ($d in $Defines) { $clArgs += "/D$d" }
    foreach ($inc in $Includes) { $clArgs += "/I$inc" }
    $clArgs += $Files

    Write-Host "=== Compiling $Name (x64) ==="
    $clOut = & cl.exe @clArgs 2>&1
    $clCode = $LASTEXITCODE
    if ($clCode -ne 0) {
        $firstErr = ($clOut | Select-String -Pattern "error [A-Z0-9]+:" | Select-Object -First 1).Line
        if (-not $firstErr) { $firstErr = ($clOut | Select-Object -Last 3) -join " | " }
        Write-Host "FAILED $Name (cl exit $clCode): $firstErr"
        return [PSCustomObject]@{ Name="$Name.lib"; Status="FAILED"; Detail=$firstErr }
    }

    $objs = Get-ChildItem $libObjDir -Filter "*.obj" | Select-Object -ExpandProperty FullName
    $libOut = & lib.exe /nologo /MACHINE:X64 "/OUT:$outLib" @objs 2>&1
    $libCode = $LASTEXITCODE
    if ($libCode -ne 0) {
        $firstErr = ($libOut | Select-String -Pattern "error [A-Z0-9]+:" | Select-Object -First 1).Line
        if (-not $firstErr) { $firstErr = ($libOut | Select-Object -Last 3) -join " | " }
        Write-Host "FAILED $Name (lib exit $libCode): $firstErr"
        return [PSCustomObject]@{ Name="$Name.lib"; Status="FAILED"; Detail=$firstErr }
    }
    Write-Host "BUILT $outLib"
    return [PSCustomObject]@{ Name="$Name.lib"; Status="BUILT"; Detail=$outLib }
}

$commonDefines = @(
    "WIN32", "_WIN32", "NDEBUG", "_LIB",
    "_CRT_SECURE_NO_DEPRECATE", "_CRT_NONSTDC_NO_DEPRECATE",
    "_ALLOW_RUNTIME_LIBRARY_MISMATCH", "_ALLOW_ITERATOR_DEBUG_LEVEL_MISMATCH", "_ALLOW_MSC_VER_MISMATCH",
    "COMPILER_MSVC", "COMPILER_MSVC64", "PLATFORM_64BITS", "X64BITS", "_WIN64",
    "RAD_TELEMETRY_DISABLED", "MAPBASE", "SOURCE1=1", "VPCGAME=ez2"
)

# Priority 1: choreoobjects.lib (matching server_ez2.vpc / GAME_DLL x64 ABI)
$choreoDefines = $commonDefines + @("GAME_DLL", "HL2_DLL", "HL2_EPISODIC", "EZ", "EZ2", "USES_SAVERESTORE", "PROTECTED_THINGS_ENABLE")
$choreoIncludes = @(
    "$srcRoot\common",
    "$srcRoot\public",
    "$srcRoot\public\tier0",
    "$srcRoot\public\tier1",
    "$srcRoot\game\shared",
    "$srcRoot\utils\common"
)
$choreoFiles = @(
    "$srcRoot\game\shared\choreoactor.cpp",
    "$srcRoot\game\shared\choreochannel.cpp",
    "$srcRoot\game\shared\choreoevent.cpp",
    "$srcRoot\game\shared\choreoscene.cpp"
)
$results += Build-DirectLib -Name "choreoobjects" -Files $choreoFiles -Includes $choreoIncludes -Defines $choreoDefines

# Priority 2: fgdlib.lib (direct compile)
$fgdIncludes = @(
    "$srcRoot\common",
    "$srcRoot\public",
    "$srcRoot\public\tier0",
    "$srcRoot\public\tier1",
    "$srcRoot\utils\common",
    "$srcRoot\fgdlib"
)
$fgdFiles = Get-ChildItem "$srcRoot\fgdlib" -Filter "*.cpp" | Select-Object -ExpandProperty FullName
$results += Build-DirectLib -Name "fgdlib" -Files $fgdFiles -Includes $fgdIncludes -Defines $commonDefines

# Priority 2: MSBuild vcxproj static libs (Release|x64 -> src\lib\public\x64)
$vcxLibs = @(
    @{ Name="mathlib";       Proj="$srcRoot\mathlib\mathlib.vcxproj" },
    @{ Name="raytrace";      Proj="$srcRoot\raytrace\raytrace.vcxproj" },
    @{ Name="responserules"; Proj="$srcRoot\responserules\runtime\responserules.vcxproj" },
    @{ Name="vgui_controls"; Proj="$srcRoot\vgui2\vgui_controls\vgui_controls.vcxproj" },
    @{ Name="vscript";       Proj="$srcRoot\vscript\vscript.vcxproj" }
)

if (-not $DirectOnly) {
foreach ($item in $vcxLibs) {
    $n = $item.Name
    $p = $item.Proj
    Write-Host "=== MSBuild $n (Release|x64) ==="
    $out = & $msbuild $p /t:Rebuild /p:Configuration=Release /p:Platform=x64 /m /v:minimal 2>&1
    $code = $LASTEXITCODE
    $expectedLib = Join-Path $outDir "$n.lib"
    if ($code -eq 0 -and (Test-Path $expectedLib)) {
        Write-Host "BUILT $expectedLib"
        $results += [PSCustomObject]@{ Name="$n.lib"; Status="BUILT"; Detail=$expectedLib }
    } else {
        $firstErr = ($out | Select-String -Pattern "error [A-Z0-9]+:" | Select-Object -First 1).Line
        if (-not $firstErr) { $firstErr = ($out | Select-Object -Last 3) -join " | " }
        Write-Host "FAILED $n (msbuild exit $code): $firstErr"
        $results += [PSCustomObject]@{ Name="$n.lib"; Status="FAILED"; Detail=$firstErr }
    }
}
}

Write-Host "`n=== COFF Header Verification (lib\public\x64) ==="
foreach ($libFile in (Get-ChildItem $outDir -Filter "*.lib" | Sort-Object Name)) {
    $hdr = & dumpbin.exe /headers $libFile.FullName 2>&1 | Select-String -Pattern "machine \(x64\)|machine \(x86\)" | Select-Object -First 1
    $arch = if ($hdr) { $hdr.Line.Trim() } else { "UNKNOWN" }
    Write-Host ("{0,-22} {1,10} bytes  {2}  {3}" -f $libFile.Name, $libFile.Length, $libFile.LastWriteTime.ToString("yyyy-MM-dd HH:mm:ss"), $arch)
}

Write-Host "`n=== Build Results Summary ==="
$results | Format-Table -AutoSize
