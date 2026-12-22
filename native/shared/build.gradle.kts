// Everything of the apps but the drawing: the farm (the C++ core through JNI on Android and the
// desktop, cinterop on iOS), the settings, the logbook, the texts and what is on each screen.
plugins {
  id("org.jetbrains.kotlin.multiplatform")
  id("org.jetbrains.kotlin.plugin.serialization")
}

val hasAndroid = findProject(":androidApp") != null   // settings.gradle.kts: an Android SDK is there
// The drivers (drivers/<name>/src), built with the core
val driversDir = rootDir.resolve("../drivers")
val driverSources = fileTree(driversDir) { include("*/src/*") }
val coreDir = rootDir.resolve("../core")
val secretsFile = rootDir.resolve("../drivers/secrets.h") // tools/secrets.py; optional

// --- the app's version as a constant (AppVersion), the same for every app ---
val appVersion = rootProject.extra["appVersion"] as String   // 2.0.280 (build.gradle.kts)
val appBuild = rootProject.extra["appBuild"] as Int
val versionDir = layout.buildDirectory.dir("generated/version/kotlin")
val generateVersion by tasks.registering {
  inputs.property("version", appVersion)
  inputs.property("build", appBuild)
  outputs.dir(versionDir)
  doLast {
    val f = versionDir.get().asFile.resolve("com/eschouten/agrigate/AppVersion.kt")
    f.parentFile.mkdirs()
    f.writeText(
      "// Generated from gradle.properties (agrigate.version) + the build number. Do not edit.\n" +
        "package com.eschouten.agrigate\n\n" +
        "object AppVersion {\n  const val NAME = \"$appVersion\"\n  const val BUILD = $appBuild\n}\n",
    )
  }
}

/** What runs the core itself (deviceMain) speaks over Bluetooth LE and the network. */
fun org.jetbrains.kotlin.gradle.plugin.KotlinDependencyHandler.device() {
  implementation("com.juul.kable:kable-core:0.45.0")
  implementation("io.ktor:ktor-network:3.6.1")
}

kotlin {
  jvm {
    compilerOptions { jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17) }
  }
  // the web page (composeApp): the app in a browser, its farm that of the computer that serves it
  @OptIn(org.jetbrains.kotlin.gradle.ExperimentalWasmDsl::class)
  wasmJs { browser() }
  listOf(iosArm64(), iosSimulatorArm64()).forEach { t ->
    t.compilations.getByName("main").cinterops.create("core") {
      definitionFile.set(file("src/nativeInterop/cinterop/core.def"))
      includeDirs(coreDir)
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
      implementation("io.ktor:ktor-client-core:$ktor")
    }
    commonTest.dependencies {
      implementation(kotlin("test"))
      implementation("org.jetbrains.kotlinx:kotlinx-coroutines-test:1.11.0")
    }
    // deviceMain: what runs the core itself, so all but the web page. jniMain: the JVM's part of
    // it, for the desktop and Android (android.gradle)
    jvmMain {
      kotlin.srcDirs("src/deviceMain/kotlin", "src/jniMain/kotlin")
      dependencies {
        device()
        implementation("io.ktor:ktor-client-cio:$ktor")
        implementation("org.jmdns:jmdns:3.6.5")   // the desktop's web API as agrigate-1a2b.local
        implementation("com.hivemq:hivemq-mqtt-client:1.4.2")   // the farm in Home Assistant
        implementation("com.google.zxing:core:3.5.4")   // its QR code for a phone's camera
        runtimeOnly("org.slf4j:slf4j-nop:2.0.19")   // what the libraries say goes nowhere, also not in the app's log
      }
    }
    jvmTest.dependencies {   // stands in for Home Assistant's MQTT broker; bugsnag is not used by it, and looked for its newest version each time
      implementation("io.moquette:moquette-broker:0.17") { exclude(group = "com.bugsnag") }
    }
    iosMain {
      kotlin.srcDir("src/deviceMain/kotlin")
      dependencies {
        device()
        implementation("io.ktor:ktor-client-darwin:$ktor")
      }
    }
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
  inputs.dir(coreDir)
  inputs.files(secretsFile)
  outputs.dir(coreJniWork)
  doFirst { coreJniWork.get().asFile.run { deleteRecursively(); mkdirs() } } // a fresh CMake cache: the sources may have moved
  commandLine(
    "cmake", "-S", coreDir.path, "-B", coreJniWork.get().asFile.path, "-DCMAKE_BUILD_TYPE=Release",
    "-DCMAKE_LIBRARY_OUTPUT_DIRECTORY=$out", "-DCMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE=$out",   // the second: a .dll on Windows
  )
}
val buildCoreJni by tasks.registering(Exec::class) {
  description = "Builds the core and its drivers with the JNI side (core/CMakeLists.txt) for this machine."
  dependsOn(configureCoreJni)
  inputs.files(driverSources)
  inputs.dir(coreDir)
  inputs.files(secretsFile)
  outputs.dir(coreJniOut)
  doFirst { coreJniOut.get().asFile.resolve("native").mkdirs() } // Gradle empties a task's output folder before its first run
  commandLine("cmake", "--build", coreJniWork.get().asFile.path, "--config", "Release")
}
kotlin.sourceSets.getByName("jvmMain").resources.srcDir(buildCoreJni.map { coreJniOut.get().asFile })
// The release key, the buttons' own file: the desktop app's updates are signed with it (app/DesktopUpdates)
tasks.named<Copy>("jvmProcessResources") { from(rootDir.resolve("../firmware/src/ReleaseKey.h")) }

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
    inputs.dir(coreDir)
    inputs.files(secretsFile)
    outputs.dir(out)
    doFirst { out.mkdirs() }
    workingDir(out)
    val srcs = (driverSources.files + coreDir.resolve("src").listFiles()!!).filter { it.extension == "cpp" }.sorted().joinToString(" ") { "'$it'" }
    commandLine(
      "sh", "-c",
      "rm -f *.o libcore.a && xcrun --sdk $sdk clang++ -std=c++17 -O2 -target $triple -I'$coreDir' -I'$coreDir/src' -c $srcs && xcrun ar rcs libcore.a *.o",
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
