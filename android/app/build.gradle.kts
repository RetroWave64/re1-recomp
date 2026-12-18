plugins {
    id("com.android.application")
}

// The native libraries (libSDL2.so, libre1.so) are built by tools/build_android.sh into
// build/jniLibs: libre1.so holds the lifted game, so it is never committed or shared.
android {
    namespace = "com.re1thor.game"
    compileSdk = 36

    defaultConfig {
        applicationId = "com.re1thor.game"
        resValue("string", "app_name", "RE1 (recomp)")
        minSdk = 30
        targetSdk = 36
        versionCode = 1
        versionName = "0.0.1"
        ndk { abiFilters += listOf("arm64-v8a") }
        // A collection app (several games in one) builds this game with its own subfolder.
        buildConfigField("String", "GAME_SUBDIR", "\"\"")
    }

    lint { checkReleaseBuilds = false }

    sourceSets {
        getByName("main") {
            jniLibs.directories.add(rootProject.file("../build/jniLibs").path)
        }
    }

    buildFeatures { buildConfig = true; resValues = true }

    packaging { jniLibs { useLegacyPackaging = true } }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}
