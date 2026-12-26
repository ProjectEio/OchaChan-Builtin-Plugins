[CmdletBinding()]
param([switch]$Offline, [switch]$HostOnly, [switch]$Preview, [switch]$BundlePlugins)
$ErrorActionPreference = 'Stop'
if ($Preview -and $env:OCHA_SIGNING_DIR) { throw 'Preview builds use a development signature. Unset OCHA_SIGNING_DIR.' }
$root = Split-Path -Parent $PSScriptRoot
Push-Location -LiteralPath $root
try {
    $env:PYTHONDONTWRITEBYTECODE = '1'
    if (!$env:JAVA_HOME -or !$env:ANDROID_HOME) { throw 'Set JAVA_HOME and ANDROID_HOME' }
    $properties = @()
    if (Test-Path -LiteralPath 'android/local.properties') {
        $properties += Get-Content 'android/local.properties' | Where-Object {
            $_ -notmatch '^sdk\.dir\s*='
        }
    }
    $properties += 'sdk.dir=' + $env:ANDROID_HOME.Replace('\', '/')
    Set-Content -LiteralPath 'android/local.properties' -Value $properties -Encoding Ascii

    if ($BundlePlugins) {
        if ($Offline -and -not (Test-Path -LiteralPath 'build/builtin_plugins/builtin_plugins.zip')) {
            throw 'Offline bundle build requires build/builtin_plugins/builtin_plugins.zip'
        }
        if (-not $Offline) {
            python -B tools/fetch_builtin.py
            if ($LASTEXITCODE) { throw 'Failed to fetch builtin plugin bundle' }
        }
    }

    $flags = @()
    if ($Offline) { $flags += '--offline' }
    if ($Preview) { $flags += '-PochaPreview=true' }

    Push-Location -LiteralPath android
    try {
        & .\gradlew.bat @flags :app:assembleRelease --console=plain
        if ($LASTEXITCODE) { throw 'Gradle build failed' }
    } finally { Pop-Location }

    $apk = 'build/app/outputs/apk/release/app-release.apk'
    & "$env:JAVA_HOME/bin/java.exe" -jar "$env:ANDROID_HOME/build-tools/35.0.0/lib/apksigner.jar" verify --verbose $apk
    if ($LASTEXITCODE) { throw 'APK verification failed' }
    $output = if ($Preview) { 'dist/preview/Ocha-preview.apk' } else { 'dist/Ocha.apk' }
    New-Item -ItemType Directory -Path (Split-Path -Parent $output) -Force | Out-Null
    Copy-Item -LiteralPath $apk -Destination $output -Force
    Get-Item -LiteralPath $output | Select-Object FullName, Length
} finally { Pop-Location }
