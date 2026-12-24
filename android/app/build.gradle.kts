plugins {
    id("com.android.application")
    id("dev.flutter.flutter-gradle-plugin")
}
val preview = providers.gradleProperty("ochaPreview").isPresent
val signingDir = System.getenv("OCHA_SIGNING_DIR")?.let { file(it) }
require(!preview || signingDir == null) { "Preview builds use a development signature" }

val playerSources = file("../../plugins").listFiles().orEmpty()
    .map { it.resolve("android") }.filter { it.isDirectory }.sortedBy { it.path }
// Only the repository's build-time plugins supply Android code and runtime assets.
val runtimeDirs = playerSources.map { it.resolve("runtimes") }.filter { it.isFile }
    .flatMap { it.readLines() }.map { it.trim() }.filter { it.isNotEmpty() }
    .map { name ->
        require(name.matches(Regex("[a-z0-9_-]+"))) { "Invalid runtime directory: $name" }
        file("../../build/$name")
    }.distinct()
val generatedPlayers = file("../../build/android-players")
val generatePlayers by tasks.registering(Exec::class) {
    val generator = file("../../tools/android_players.py")
    inputs.files(generator, file("src/main/AndroidManifest.xml"))
    inputs.files(playerSources.map { it.resolve("player.xml") }.filter { it.isFile })
    outputs.dir(generatedPlayers)
    commandLine("python", "-B", generator.absolutePath)
}
tasks.named("preBuild") { dependsOn(generatePlayers) }

android {
    namespace = "dev.ocha"
    compileSdk = flutter.compileSdkVersion
    ndkVersion = "28.2.13676358"
    defaultConfig {
        applicationId = if (preview) "dev.ocha.preview" else "dev.ocha"
        manifestPlaceholders["ochaLabel"] = if (preview) "Ocha 预览" else "Ocha Chan"
        minSdk = 34
        targetSdk = 35
        versionCode = flutter.versionCode
        versionName = flutter.versionName
        if (preview) versionNameSuffix = "-preview"
        ndk { abiFilters.clear(); abiFilters.add("arm64-v8a") }
    }
    sourceSets["main"].apply {
        manifest.srcFile(generatedPlayers.resolve("AndroidManifest.xml"))
        java.srcDir(generatedPlayers.resolve("java"))
        playerSources.forEach { java.srcDir(it.resolve("java")) }
        jniLibs.srcDir("../../build/host_libs")
        runtimeDirs.forEach { runtime ->
            jniLibs.srcDir(runtime.resolve("lib"))
            java.srcDir(runtime.resolve("java"))
            assets.srcDir(runtime.resolve("assets"))
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    signingConfigs.create("ochaRelease") {
        storeFile = signingDir?.resolve("android.p12") ?: file("../../build/debug.p12")
        storePassword = signingDir?.resolve("android.pass")?.readText()?.trim() ?: "android"
        keyAlias = if (signingDir != null) "ocha" else "debug"
        keyPassword = storePassword
    }
    buildTypes.getByName("release") {
        isMinifyEnabled = false
        isShrinkResources = false
        signingConfig = signingConfigs.getByName("ochaRelease")
    }
    packaging {
        jniLibs {
            useLegacyPackaging = true
        }
    }
}
dependencies {
    runtimeDirs.forEach { runtime ->
        val archive = runtime.resolve("${runtime.name}.aar")
        if (archive.isFile) implementation(files(archive))
    }
    implementation("androidx.fragment:fragment:1.7.1")
}
flutter { source = "../.." }
