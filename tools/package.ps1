[CmdletBinding()]
param([switch]$Offline, [switch]$HostOnly, [switch]$Preview, [switch]$BundlePlugins)
$ErrorActionPreference = 'Stop'
if ($Preview -and $env:OCHA_SIGNING_DIR) { throw 'Preview builds use a development signature. Unset OCHA_SIGNING_DIR.' }
$root = Split-Path -Parent $PSScriptRoot
Push-Location -LiteralPath $root
try {
    $env:FLUTTER_SUPPRESS_ANALYTICS = 'true'
    if (!$env:JAVA_HOME -or !$env:ANDROID_HOME) { throw 'Set JAVA_HOME and ANDROID_HOME' }
    $flutter = (Get-Command flutter.bat -ErrorAction Stop).Source
    $sdk = Split-Path -Parent (Split-Path -Parent $flutter)
    $version = Select-String -LiteralPath 'pubspec.yaml' -Pattern '^version:\s*([0-9.]+)\+([0-9]+)\s*$'
    if (!$version) { throw 'Missing version and build code in pubspec.yaml' }
    $properties = @()
    if (Test-Path -LiteralPath 'android/local.properties') {
        $properties += Get-Content 'android/local.properties' | Where-Object {
            $_ -notmatch '^(flutter\.(sdk|buildMode|versionName|versionCode)|sdk\.dir)\s*='
        }
    }
    $properties += @(
        'flutter.sdk=' + $sdk.Replace('\', '/')
        'sdk.dir=' + $env:ANDROID_HOME.Replace('\', '/')
        'flutter.buildMode=release'
        'flutter.versionName=' + $version.Matches[0].Groups[1].Value
        'flutter.versionCode=' + $version.Matches[0].Groups[2].Value
    )
    Set-Content -LiteralPath 'android/local.properties' -Value $properties -Encoding Ascii
    $flags = @()
    if ($Offline) { $flags += '--offline' }
    & $flutter pub get --enforce-lockfile @flags
    if ($LASTEXITCODE) { throw 'Flutter dependencies failed' }
    python -B tools/build.py
    if ($LASTEXITCODE) { throw 'Native build failed' }
    if ($BundlePlugins) {
        if ($Offline -and -not (Test-Path -LiteralPath 'build/builtin_plugins/builtin_plugins.zip')) {
            throw 'Offline bundle build requires build/builtin_plugins/builtin_plugins.zip'
        }
        if (-not $Offline) {
            python -B tools/fetch_builtin.py
            if ($LASTEXITCODE) { throw 'Failed to fetch builtin plugin bundle' }
        }
    }
    if ($Preview) {
        $define = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes('OCHA_PREVIEW=true'))
        $flags += @('-PochaPreview=true', "-Pdart-defines=$define")
    }
    Push-Location -LiteralPath android
    try {
        & .\gradlew.bat @flags :app:assembleRelease '-Ptarget-platform=android-arm64' '-Ptarget=lib/main.dart' '-Pshrink=false' --console=plain
        if ($LASTEXITCODE) { throw 'Gradle build failed' }
    } finally { Pop-Location }
    $apk = 'build/app/outputs/flutter-apk/app-release.apk'
    & "$env:JAVA_HOME/bin/java.exe" -jar "$env:ANDROID_HOME/build-tools/35.0.0/lib/apksigner.jar" verify --verbose $apk
    if ($LASTEXITCODE) { throw 'APK verification failed' }
    $output = if ($Preview) { 'dist/preview/Ocha-preview.apk' } else { 'dist/Ocha.apk' }
    New-Item -ItemType Directory -Path (Split-Path -Parent $output) -Force | Out-Null
    Copy-Item -LiteralPath $apk -Destination $output
    if ($HostOnly -or $Preview) {
        $checkArgs = @('--host-only', '--apk', $output)
        if ($BundlePlugins) { $checkArgs += '--expect-builtin' }
        python -B tools/check_pack.py @checkArgs
        if ($LASTEXITCODE) { throw 'ARM64 host verification failed' }
        Get-Item -LiteralPath $output | Select-Object FullName, Length
        return
    }

    $savedOffline = $env:OCHA_OFFLINE
    try {
        if ($Offline) { $env:OCHA_OFFLINE = '1' }
        python -B tools/build.py --plugin
    } finally { $env:OCHA_OFFLINE = $savedOffline }
    if ($LASTEXITCODE) { throw 'Plugin packaging failed' }
    python -B tools/build.py --distribute-engines
    if ($LASTEXITCODE) { throw 'Engine distribution failed' }
    Copy-Item -LiteralPath 'build/host_libs/arm64-v8a/liblzma.so' -Destination 'dist/liblzma.so'
    Copy-Item -LiteralPath 'build/host_libs/arm64-v8a/libvorbis.so' -Destination 'dist/libvorbis.so'
    python -B tools/check_pack.py
    if ($LASTEXITCODE) { throw 'ARM64 plugin verification failed' }
    Get-Item -LiteralPath 'dist/engines/plugins.csv' | Select-Object FullName, Length
    Get-Item -LiteralPath 'dist/Ocha.apk','dist/liblzma.so','dist/libvorbis.so' | Select-Object FullName, Length
} finally { Pop-Location }
