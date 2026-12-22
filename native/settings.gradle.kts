// The Agrigate app: shared Kotlin logic + Compose (Android, desktop) + SwiftUI (iOS).
// Android parts are only configured when an Android SDK is present (ANDROID_HOME), so the
// shared module and the desktop app also build on a machine without one.
rootProject.name = "agrigate"

val hasAndroid = listOf("ANDROID_HOME", "ANDROID_SDK_ROOT").any { v ->
  System.getenv(v)?.let { File(it).isDirectory } == true
}
gradle.extra["hasAndroid"] = hasAndroid   // build.gradle.kts: the Android plugin only then

dependencyResolutionManagement {
  repositories {
    // Android, and Compose desktop too (its androidx artifacts live only on Google Maven).
    google { content { includeGroupByRegex("androidx\\..*|com\\.android.*|com\\.google\\.android.*|com\\.google\\.testing.*") } }
    maven("https://maven-central.storage-download.googleapis.com/maven2/")   // Google's copy of Maven Central, which often refuses GitHub's computers (429)
    mavenCentral()
  }
}

include(":shared", ":composeApp")
if (hasAndroid) include(":androidApp")
