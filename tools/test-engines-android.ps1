[CmdletBinding()]
param([Parameter(Mandatory)][string]$Serial)
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    $sdk = $env:ANDROID_HOME
    if (!$sdk) { throw 'Set ANDROID_HOME' }
    $ndk = if ($env:ANDROID_NDK_HOME) { $env:ANDROID_NDK_HOME } else { "$sdk/ndk/28.2.13676358" }
    $bin = "$ndk/toolchains/llvm/prebuilt/windows-x86_64/bin"
    $adb = "$sdk/platform-tools/adb.exe"
    $modules = @(python -B -c "from tools.engine_pack import CATALOG; print('\n'.join('build/plugins/'+k+'.so' for k in CATALOG))")
    if ($LASTEXITCODE -or $modules.Count -lt 40) { throw 'Missing engine catalog' }
    $vorbis = 'build/host_libs/arm64-v8a/libvorbis.so'
    foreach ($file in ($modules + $vorbis)) {
        if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing $file - run tools/package.ps1 first" }
    }
    New-Item -ItemType Directory -Path build/check-arm -Force | Out-Null
    & "$bin/clang++.exe" --target=aarch64-linux-android34 -O2 -std=c++20 -static-libstdc++ -I sdk/include -I native tests/engine_matrix.cpp native/engine.cpp native/elf_loader.cpp -o build/check-arm/engines -lmediandk -landroid -lEGL -lGLESv3 -laaudio -ldl -llog
    if ($LASTEXITCODE) { throw 'ARM64 compilation failed' }
    python -B -c "from pathlib import Path; from tools.charsets import generate_cp932; generate_cp932(Path('build/check-arm'))"
    if ($LASTEXITCODE) { throw 'Failed to generate the scenario character map' }
    & "$bin/clang.exe" --target=aarch64-linux-android34 -O2 -c plugins/shared/puff/puff.c -o build/check-arm/puff.o
    if ($LASTEXITCODE) { throw 'Failed to compile puff' }
    & "$bin/clang++.exe" --target=aarch64-linux-android34 -O1 -std=c++20 -static-libstdc++ -fno-exceptions -fno-rtti -I build/check-arm -I sdk/include -I plugins/shared -I third_party/vorbis tests/story_pixels.cpp build/check-arm/puff.o -o build/check-arm/story_pixels -lEGL -lGLESv3 -ljnigraphics -landroid -laaudio
    if ($LASTEXITCODE) { throw 'Failed to compile the GLES scenario tests' }
    $remote = '/data/local/tmp/ocha-families-' + [Guid]::NewGuid().ToString('N')
    & $adb -s $Serial shell mkdir $remote
    if ($LASTEXITCODE) { throw 'Device unavailable' }
    try {
        & $adb -s $Serial push build/check-arm/engines build/check-arm/story_pixels @modules $vorbis "$remote/"
        if ($LASTEXITCODE) { throw 'Push failed' }
        & $adb -s $Serial shell chmod 700 "$remote/engines" "$remote/story_pixels"
        if ($LASTEXITCODE) { throw 'Failed to set executable bit' }
        & $adb -s $Serial shell "$remote/story_pixels"
        if ($LASTEXITCODE) { throw 'Android scenario routes or GLES pixels failed' }
        & $adb -s $Serial shell "$remote/engines" $remote "$remote/tests" $modules.Count
        if ($LASTEXITCODE) { throw 'Android engine matrix failed' }
    } finally {
        if ($remote -match '^/data/local/tmp/ocha-families-[0-9a-f]{32}$') {
            & $adb -s $Serial shell rm -r $remote
        }
    }
} finally { Pop-Location }
