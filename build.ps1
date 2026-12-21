[CmdletBinding()]
param([switch]$Tests, [switch]$PreviewTools, [switch]$Stage)

$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    foreach ($tool in 'g++.exe','windres.exe') {
        if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
            throw "$tool is missing. Use x64 MinGW-w64 UCRT on Windows 10 or later."
        }
    }
    $target = (& g++.exe -dumpmachine)
    if ($target -notmatch '^x86_64-w64-mingw32') { throw "Expected x64 MinGW-w64, found $target." }
    New-Item -ItemType Directory -Force -Path 'build' | Out-Null
    # GCC 16 adds its own default-manifest.o. Prefer our PerMonitorV2 manifest only.
    '' | & g++.exe -x c++ -c - -o build/default-manifest.o
    if ($LASTEXITCODE) {throw 'Failed to prepare manifest override.'}
    & windres.exe -I assets -O coff -i assets/Pulse.rc -o build/Pulse.res.o
    if ($LASTEXITCODE) {throw 'Failed to build Win32 resources.'}

    $flags = @('-Bbuild/','-std=c++20','-DUNICODE','-D_UNICODE','-D_WIN32_WINNT=0x0A00',
        '-finput-charset=UTF-8','-Os','-Wall','-Wextra','-Werror','-static','-s',
        '-fno-exceptions','-fno-rtti','-ffunction-sections','-fdata-sections',
        '-Wl,--gc-sections,--dynamicbase,--high-entropy-va,--nxcompat,--no-insert-timestamp')
    $libs = @('-ld2d1','-ldwrite','-lpdh','-liphlpapi','-lws2_32','-lgdi32','-ladvapi32',
        '-lshell32','-lole32','-luuid','-luser32','-lwtsapi32','-lshcore')
    function Invoke-PulseCompile {
        param([string[]]$Items)
        & g++.exe @flags @Items @libs
        if ($LASTEXITCODE) {throw "Compile failed for $Items"}
    }
    foreach ($unit in 'renderer','sensors') {
        & g++.exe @flags -c "src/$unit.cpp" -o "build/$unit.o"
        if ($LASTEXITCODE) {throw "Compile failed for $unit"}
    }
    Invoke-PulseCompile @('-municode','-mwindows','src/main.cpp','build/renderer.o',
        'build/sensors.o','build/Pulse.res.o','-o','build/Pulse.exe')

    if ($Tests) {
        Invoke-PulseCompile @('tests/core.cpp','build/renderer.o','build/sensors.o','-o','build/core.exe')
        & .\build\core.exe
        if ($LASTEXITCODE) {throw 'Core tests failed.'}
        Invoke-PulseCompile @('-DPULSE_QA','-DPULSE_UI_TEST','tests/window.cpp','build/renderer.o',
            'build/sensors.o','build/Pulse.res.o','-o','build/window.exe')
        & .\build\window.exe
        if ($LASTEXITCODE) {throw 'Window tests failed.'}
        Invoke-PulseCompile @('tests/readings.cpp','build/sensors.o','-o','build/readings.exe')
        & .\build\readings.exe 4
        if ($LASTEXITCODE) {throw 'Hardware sampler did not respond.'}
    }
    if ($PreviewTools) {
        Invoke-PulseCompile @('tests/collect.cpp','build/sensors.o','-o','build/collect.exe')
        Invoke-PulseCompile @('-municode','tests/preview.cpp','build/renderer.o','-lwindowscodecs',
            '-o','build/preview.exe')
    }
    $targetExe = 'build/Pulse.exe'
    if (-not $Stage) {
        Copy-Item -LiteralPath 'build/Pulse.exe' -Destination 'Pulse.exe' -Force
        $targetExe = 'Pulse.exe'
    }
    if ($Tests) {
        $check = Start-Process -FilePath (Resolve-Path -LiteralPath $targetExe).Path -ArgumentList '--check' -WindowStyle Hidden -Wait -PassThru
        if ($check.ExitCode) {throw "Headless check failed: $($check.ExitCode)"}
        Write-Output 'Pulse.exe --check: OK'
    }
    Get-Item -LiteralPath $targetExe | Select-Object Name,Length,LastWriteTime
} finally {
    Pop-Location
}
