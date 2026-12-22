package com.eschouten.agrigate.host

/** Android: libagrigate_jni.so is built by the app's NDK build (androidApp, core/CMakeLists.txt). */
internal fun loadCoreLibrary() = System.loadLibrary("agrigate_jni")
