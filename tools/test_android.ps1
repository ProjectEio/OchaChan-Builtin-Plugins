$ErrorActionPreference = 'Stop'
$androidJar = "$env:ANDROID_HOME/platforms/android-36/android.jar"
$src = 'android/app/src/main/java/dev/ocha'
& "$env:JAVA_HOME/bin/javac.exe" -encoding UTF-8 --release 17 -cp $androidJar -d build/java `
    "$src/GameFiles.java" "$src/WebFile.java" "$src/LocalGameBrowser.java" "$src/WebKeys.java" `
    tests/android/WebFileTest.java tests/android/WebKeysTest.java
if ($LASTEXITCODE) { throw 'Android test compilation failed' }
foreach ($suite in 'WebKeysTest', 'WebFileTest') {
    & "$env:JAVA_HOME/bin/java.exe" -ea -cp "build/java;$androidJar" "dev.ocha.$suite"
    if ($LASTEXITCODE) { throw "$suite failed" }
}
