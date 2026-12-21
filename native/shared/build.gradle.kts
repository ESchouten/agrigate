// Shared logic for every app: the robot controller, settings, logbook, texts and screen models,
// and the robot driver with its C++ core (through JNI on Android/desktop, cinterop on iOS).
plugins {
  id("org.jetbrains.kotlin.multiplatform")
  id("org.jetbrains.kotlin.plugin.serialization")
}

val hasAndroid = findProject(":androidApp") != null   // settings.gradle.kts: an Android SDK is there
// The drivers (drivers/<name>/src), built with the core
val driversDir = rootDir.resolve("../drivers")
val driverSources = fileTree(driversDir) { include("*/src/*") }
val apiDir = rootDir.resolve("../core")
val secretsFile = rootDir.resolve("../drivers/secrets.h") // tools/secrets.py; optional

// --- the app's version as a constant (AppVersion), the same for every app ---
val appVersion = rootProject.extra["appVersion"] as String   // 1.6.120 (build.gradle.kts)
val appBuild = rootProject.extra["appBuild"] as Int
val versionDir = layout.buildDirectory.dir("generated/version/kotlin")
val generateVersion by tasks.registering {
  inputs.property("version", appVersion)
  inputs.property("build", appBuild)
  outputs.dir(versionDir)
  doLast {
    val f = versionDir.get().asFile.resolve("com/eschouten/agrigate/clean/AppVersion.kt")
    f.parentFile.mkdirs()
    f.writeText(
      "// Generated from gradle.properties (agrigate.version) + the build number. Do not edit.\n" +
        "package com.eschouten.agrigate.clean\n\n" +
        "object AppVersion {\n  const val NAME = \"$appVersion\"\n  const val BUILD = $appBuild\n}\n",
    )
  }
}

kotlin {
  jvm {
    compilerOptions { jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17) }
  }
  // the web page (composeApp): the app in a browser, its robot through the device that serves
  // it (api/ApiSession); no core and no Bluetooth there (wasmJsMain)
  @OptIn(org.jetbrains.kotlin.gradle.ExperimentalWasmDsl::class)
  wasmJs { browser() }
  listOf(iosArm64(), iosSimulatorArm64()).forEach { t ->
    t.compilations.getByName("main").cinterops.create("core") {
      definitionFile.set(file("src/nativeInterop/cinterop/core.def"))
      includeDirs(apiDir, driversDir.resolve("discovery/src"))
      // libcore.a per target, built by buildCoreIos (macOS only)
      extraOpts("-libraryPath", layout.buildDirectory.dir("core-ios/${t.name}").get().asFile.path)
    }
    t.binaries.framework {
      baseName = "Shared"
      isStatic = true
      linkerOpts("-lc++")
    }
  }

  val ktor = "3.6.1"
  sourceSets {
    commonMain { kotlin.srcDir(generateVersion.map { versionDir.get().asFile }) }
    commonMain.dependencies {
      implementation("org.jetbrains.kotlinx:kotlinx-coroutines-core:1.11.0")
      implementation("org.jetbrains.kotlinx:kotlinx-serialization-json:1.12.0")
      implementation("org.jetbrains.kotlinx:kotlinx-datetime:0.7.1")
      api("com.juul.kable:kable-core:0.45.0")
      implementation("io.ktor:ktor-client-core:$ktor")   // the web API's client (api/ApiSession)
    }
    commonTest.dependencies {
      implementation(kotlin("test"))
      implementation("org.jetbrains.kotlinx:kotlinx-coroutines-test:1.11.0")
    }
    // the same JVM code for Android and desktop: the JNI bridge, the stream link
    jvmMain {
      kotlin.srcDir("src/jniMain/kotlin")
      dependencies {
        implementation("io.ktor:ktor-client-cio:$ktor")
        implementation("org.jmdns:jmdns:3.6.5")   // the desktop's web API as agrigate-clean-1a2b.local
        implementation("com.google.zxing:core:3.5.4")   // its QR code for a phone's camera
      }
    }
    iosMain.dependencies { implementation("io.ktor:ktor-client-darwin:$ktor") }
    wasmJsMain.dependencies {
      implementation("io.ktor:ktor-client-js:$ktor")
      implementation("org.jetbrains.kotlinx:kotlinx-browser:0.5.0")
    }
  }
}

// --- the core as a JNI library for this desktop (Linux .so, macOS .dylib, Windows .dll) ---
val coreJniOut = layout.buildDirectory.dir("core-jni")
val coreJniWork = layout.buildDirectory.dir("core-jni-cmake")
val configureCoreJni by tasks.registering(Exec::class) {
  val out = coreJniOut.get().asFile.resolve("native").invariantSeparatorsPath
  inputs.files(driverSources)
  inputs.dir(apiDir)
  inputs.files(secretsFile)
  outputs.dir(coreJniWork)
  doFirst { coreJniWork.get().asFile.run { deleteRecursively(); mkdirs() } } // a fresh CMake cache: the sources may have moved
  commandLine(
    "cmake", "-S", apiDir.path, "-B", coreJniWork.get().asFile.path, "-DCMAKE_BUILD_TYPE=Release",
    "-DCMAKE_LIBRARY_OUTPUT_DIRECTORY=$out", "-DCMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE=$out",   // the second: a .dll on Windows
  )
}
val buildCoreJni by tasks.registering(Exec::class) {
  description = "Builds the robot driver with the JNI bridge (core/CMakeLists.txt) for this machine."
  dependsOn(configureCoreJni)
  inputs.files(driverSources)
  inputs.dir(apiDir)
  inputs.files(secretsFile)
  outputs.dir(coreJniOut)
  doFirst { coreJniOut.get().asFile.resolve("native").mkdirs() } // Gradle empties a task's output folder before its first run
  commandLine("cmake", "--build", coreJniWork.get().asFile.path, "--config", "Release")
}
kotlin.sourceSets.getByName("jvmMain").resources.srcDir(buildCoreJni.map { coreJniOut.get().asFile })

// --- the core as a static library per iOS target (macOS with Xcode only) ---
val iosTargets = mapOf(
  "iosArm64" to listOf("iphoneos", "arm64-apple-ios15.0"),
  "iosSimulatorArm64" to listOf("iphonesimulator", "arm64-apple-ios15.0-simulator"),
)
iosTargets.forEach { (target, sdkAndTriple) ->
  val (sdk, triple) = sdkAndTriple
  val task = tasks.register<Exec>("buildCoreIos${target.replaceFirstChar { it.uppercase() }}") {
    val out = layout.buildDirectory.dir("core-ios/$target").get().asFile
    onlyIf { System.getProperty("os.name").startsWith("Mac") }
    inputs.files(driverSources)
    inputs.dir(apiDir)
    inputs.files(secretsFile)
    outputs.dir(out)
    doFirst { out.mkdirs() }
    workingDir(out)
    val srcs = (driverSources.files + listOf("src", "session").flatMap { apiDir.resolve(it).listFiles()!!.toList() }).filter { it.extension == "cpp" }.sorted().joinToString(" ") { "'$it'" }
    commandLine(
      "sh", "-c",
      "rm -f *.o libcore.a && xcrun --sdk $sdk clang++ -std=c++17 -O2 -target $triple -I'$apiDir' -I'$apiDir/src' -I'$apiDir/session' " +
        "-I'$driversDir/discovery/src' -c $srcs && xcrun ar rcs libcore.a *.o",
    )
  }
  tasks.matching { it.name == "cinteropCore${target.replaceFirstChar { c -> c.uppercase() }}" }
    .configureEach { dependsOn(task) }
}

tasks.withType<Test>().configureEach {
  // the simulated robot (python3) for the tests
  environment("SIMULATOR_SCRIPT", driversDir.resolve("discovery/tests/fake_robot_server.py").path)
  testLogging { events("passed", "failed"); exceptionFormat = org.gradle.api.tasks.testing.logging.TestExceptionFormat.FULL }
}

if (hasAndroid) apply(from = "android.gradle")
