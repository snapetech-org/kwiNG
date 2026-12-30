// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
plugins {
    id("com.android.application")
}

android {
    namespace = "io.github.snapetech_org.kwing"
    compileSdk = 35

    defaultConfig {
        applicationId = "io.github.snapetech_org.kwing"
        minSdk = 26
        targetSdk = 35
        versionCode = 1
        versionName = "0.1.0"
        ndk {
            abiFilters += setOf("arm64-v8a", "x86_64")
        }
    }
}

dependencies {
    testImplementation("junit:junit:4.13.2")
}

val buildRust by tasks.registering(Exec::class) {
    workingDir = rootProject.projectDir.parentFile
    commandLine(
        "cargo", "ndk", "-t", "arm64-v8a", "-t", "x86_64", "--platform", "26",
        "-o", "android/app/src/main/jniLibs", "build", "--release", "--lib",
    )
}

tasks.configureEach {
    if (name == "mergeDebugNativeLibs" || name == "mergeReleaseNativeLibs") {
        dependsOn(buildRust)
    }
}
