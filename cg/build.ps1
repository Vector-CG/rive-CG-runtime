# Builds Rive from any PowerShell prompt, in any directory.
#
#   .\cg\build.ps1                      # debug build
#   .\cg\build.ps1 release              # release build
#   .\cg\build.ps1 release clean        # clean release build
#   .\cg\build.ps1 release '--' player  # one target (the quotes are required)
#
# Arguments go straight to build/build_rive.sh, which documents the full list.
# Output lands in tests/out/<config>.
#
# Use this instead of build/build_rive.ps1, which needs Git's sh.exe on PATH.
# The Visual Studio environment is loaded in the child bash process only, so
# the calling shell is left unchanged.

$ErrorActionPreference = 'Stop'

$git = (Get-Command git.exe -ErrorAction SilentlyContinue | Select-Object -First 1).Source
$bash = if ($git) { Join-Path (Split-Path (Split-Path $git)) 'bin\bash.exe' }
if (-not $bash -or -not (Test-Path $bash)) {
    $bash = "$env:ProgramFiles\Git\bin\bash.exe"
}
if (-not (Test-Path $bash)) {
    throw 'Git for Windows was not found. Install it from https://git-scm.com.'
}

Push-Location (Join-Path $PSScriptRoot '..\tests')
try {
    & $bash -c 'source ../build/setup_windows_dev.sh && ../build/build_rive.sh "$@"' build @args
}
finally {
    Pop-Location
}
exit $LASTEXITCODE
