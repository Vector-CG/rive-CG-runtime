# Builds Rive from any PowerShell prompt, in any directory.
#
# The libraries Rive-CG links (MSVC, dynamic runtime, external audio, scripting),
# into renderer/out/<config>:
#
#   .\cg\build.ps1 engine               # debug and release
#   .\cg\build.ps1 engine debug         # one configuration
#   .\cg\build.ps1 engine clean         # from scratch
#
# Rive's own tools (player, gms, goldens, bench), into tests/out/<config>:
#
#   .\cg\build.ps1                      # debug build
#   .\cg\build.ps1 release              # release build
#   .\cg\build.ps1 release clean        # clean release build
#   .\cg\build.ps1 release '--' player  # one target (the quotes are required)
#
# Without "engine", arguments go straight to build/build_rive.sh, which documents
# the full list.
#
# Use this instead of build/build_rive.ps1, which needs Git's sh.exe on PATH.
# The Visual Studio environment is loaded in the child bash process only, so
# the calling shell is left unchanged.

$ErrorActionPreference = 'Stop'

# Keep these two in step with "Rive runtime" in Rive-CG's README.md, and with
# RIVE_LIBRARY_NAMES in its CMakeLists.txt. Rive's headers change shape with the
# audio and scripting options, so a mismatch breaks the engine.
$engineOptions = @(
    '--toolset=msc'
    '--windows_runtime=dynamic'
    '--with_rive_audio=external'
    '--with_rive_scripting'
)
$engineLibraries = @(
    'rive', 'rive_pls_renderer', 'rive_decoders', 'rive_harfbuzz', 'rive_sheenbidi', 'rive_yoga'
    'libpng', 'zlib', 'libjpeg', 'libwebp', 'miniaudio', 'luau_vm'
)

$git = (Get-Command git.exe -ErrorAction SilentlyContinue | Select-Object -First 1).Source
$bash = if ($git) { Join-Path (Split-Path (Split-Path $git)) 'bin\bash.exe' }
if (-not $bash -or -not (Test-Path $bash)) {
    $bash = "$env:ProgramFiles\Git\bin\bash.exe"
}
if (-not (Test-Path $bash)) {
    throw 'Git for Windows was not found. Install it from https://git-scm.com.'
}

# Runs build_rive.sh in $Folder, which must hold a premake5.lua.
function Invoke-RiveBuild([string]$Folder, [string[]]$BuildArgs) {
    Push-Location (Join-Path $PSScriptRoot "..\$Folder")
    try {
        & $bash -c 'source ../build/setup_windows_dev.sh && ../build/build_rive.sh "$@"' build @BuildArgs
    }
    finally {
        Pop-Location
    }
}

if ($args.Count -eq 0 -or $args[0] -ne 'engine') {
    Invoke-RiveBuild 'tests' $args
    exit $LASTEXITCODE
}

$engineArgs = @($args | Select-Object -Skip 1)
$unknown = @($engineArgs | Where-Object { $_ -notin 'debug', 'release', 'clean' })
if ($unknown) {
    throw "Unknown engine build argument: $($unknown -join ', '). Use debug, release or clean."
}
$configs = @($engineArgs | Where-Object { $_ -in 'debug', 'release' } | Select-Object -Unique)
if (-not $configs) {
    $configs = @('debug', 'release')
}
$clean = @($engineArgs | Where-Object { $_ -eq 'clean' } | Select-Object -Unique)

foreach ($config in $configs) {
    Invoke-RiveBuild 'renderer' ($clean + $config + $engineOptions + '--' + $engineLibraries)
    if ($LASTEXITCODE -ne 0) {
        Write-Host "Engine $config build failed." -ForegroundColor Red
        exit $LASTEXITCODE
    }
    $out = Join-Path $PSScriptRoot "..\renderer\out\$config"
    $missing = @($engineLibraries | Where-Object { -not (Test-Path "$out\$_.lib") })
    if ($missing) {
        Write-Host "Engine $config build did not produce: $($missing -join ', ')" -ForegroundColor Red
        exit 1
    }
    Write-Host "Engine $config libraries are in $((Resolve-Path $out).Path)" -ForegroundColor Green
}
exit 0
