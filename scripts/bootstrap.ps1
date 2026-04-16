param(
    [ValidateSet("Release", "Debug")]
    [string]$BuildType = "Release",

    # Pull wxWidgets through Conan and build the GUI executable.
    [switch]$WithWx,

    [switch]$RunTests,

    # Wipe build-conan/ before configuring. Otherwise we do an incremental build.
    [switch]$Clean
)

$ErrorActionPreference = "Continue"
# Conan and CMake write diagnostics to stderr; PowerShell 7.3+ would otherwise
# turn those into terminating errors under "Stop". We check $LASTEXITCODE
# ourselves in Invoke-Step instead.
if ($PSVersionTable.PSVersion.Major -ge 7 -and $PSVersionTable.PSVersion.Minor -ge 3) {
    $PSNativeCommandUseErrorActionPreference = $false
}

$repoRoot = Split-Path -Parent $PSScriptRoot

# Some Conan recipes misbehave if the cache path contains spaces. Pin the cache
# to a repo-local directory unless the user has set CONAN_HOME already.
if (-not $env:CONAN_HOME) {
    $safeConanHome = Join-Path $repoRoot ".conan2"
    $env:CONAN_HOME = $safeConanHome
    Write-Host "==> Using CONAN_HOME=$safeConanHome"
}

function Invoke-Step {
    param(
        [Parameter(Mandatory = $true)][string]$Message,
        [Parameter(Mandatory = $true)][scriptblock]$Action
    )
    Write-Host "==> $Message"
    & $Action
    if ($LASTEXITCODE -ne 0) {
        throw "Step failed: $Message (exit code: $LASTEXITCODE)"
    }
}

Invoke-Step -Message "Conan profile detect" -Action { conan profile detect --force }

$wxOption = "&:with_wx=False"
if ($WithWx) {
    $wxOption = "&:with_wx=True"
}

Invoke-Step -Message "Conan install (BuildType=$BuildType, $wxOption)" -Action {
    conan install . --output-folder=build/conan --build=missing -s "build_type=$BuildType" -o "$wxOption"
}

# Keep an incremental build dir so re-runs are fast. Pass -Clean to wipe it.
if ($Clean -and (Test-Path "build-conan")) {
    try {
        Remove-Item "build-conan" -Recurse -Force -ErrorAction Stop
    } catch {
        Write-Warning ("Could not wipe build-conan (likely a process is holding an .exe). " +
                       "Stop running ticket_vending_server.exe / *_app.exe and retry, or skip -Clean.")
        throw
    }
}

$guiFlag = "OFF"
if ($WithWx) { $guiFlag = "ON" }

$cmakeArgs = @(
    "-S", ".",
    "-B", "build-conan",
    "-DCMAKE_TOOLCHAIN_FILE=build/conan/conan_toolchain.cmake",
    "-DCMAKE_BUILD_TYPE=$BuildType",
    "-DTICKET_VENDING_BUILD_TESTS=ON",
    "-DBLUEPRINT_AUTO_LAYOUT_BUILD_TESTS=ON",
    "-DBLUEPRINT_AUTO_LAYOUT_BUILD_GUI=$guiFlag",
    "-DLOG_ANALYZER_BUILD_TESTS=ON"
)

Invoke-Step -Message "CMake configure" -Action {
    cmake @cmakeArgs
}

Invoke-Step -Message "CMake build" -Action {
    cmake --build build-conan --config $BuildType
}

if ($RunTests) {
    Invoke-Step -Message "Running tests" -Action {
        ctest --test-dir build-conan --output-on-failure -C $BuildType
    }
}

Write-Host ""
Write-Host "Build completed."
Write-Host "Apps:"
Write-Host "  .\build-conan\task1_ticket_vending\ticket_vending_server.exe   # TCP server"
Write-Host "  .\build-conan\task1_ticket_vending\ticket_vending_client.exe   # TCP client"
Write-Host "  .\build-conan\task2_blueprint_autolayout\blueprint_autolayout_app.exe   # CLI + SVG"
Write-Host "  .\build-conan\task3_log_analyzer\log_analyzer_app.exe"
if ($guiFlag -eq "ON") {
    Write-Host "  .\build-conan\task2_blueprint_autolayout\blueprint_autolayout_gui.exe   # wxWidgets GUI"
}
