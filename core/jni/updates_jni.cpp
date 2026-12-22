// Updates of the desktop app through Velopack's C library (linked in: ../CMakeLists.txt). Kotlin's side:
// com.eschouten.agrigate.app.DesktopUpdates, that downloads and verifies the signed feed and the package and
// gives Velopack a folder with only those: it applies them once the app is gone, and starts the new version.
#include <string>
#include <vector>

#include "Velopack.h"
#include "text.h"

namespace {

std::string lastError(const char* what) {
  char buf[512] = {0};
  vpkc_get_last_error(buf, sizeof buf);
  return std::string(what) + (buf[0] ? std::string(": ") + buf : std::string());
}

}  // namespace

#define JNI_FN(type, name) extern "C" JNIEXPORT type JNICALL Java_com_eschouten_agrigate_app_DesktopUpdates_##name

// First thing in main: Velopack's install, update and uninstall hooks run here and exit.
JNI_FN(void, runHooks)(JNIEnv* e, jobject, jobjectArray args) {
  std::vector<std::string> keep;
  const jsize n = e->GetArrayLength(args);
  for (jsize i = 0; i < n; i++) keep.push_back(text(e, (jbyteArray)e->GetObjectArrayElement(args, i)));
  std::vector<char*> ptrs;
  for (auto& s : keep) ptrs.push_back(&s[0]);
  vpkc_app_set_args(ptrs.empty() ? nullptr : ptrs.data(), ptrs.size());
  vpkc_app_run(nullptr);
}

// The installed version ("" when not installed by Velopack, e.g. run from a build).
JNI_FN(jbyteArray, installed)(JNIEnv* e, jobject) {
  vpkc_update_manager_t* m = nullptr;
  std::string v;
  // a manager needs a source; this one is never read, only the installed copy is looked at
  if (vpkc_new_update_manager("https://localhost/none", nullptr, nullptr, &m)) {
    char buf[64] = {0};
    vpkc_get_current_version(m, buf, sizeof buf);
    v = buf;
    vpkc_free_update_manager(m);
  }
  return bytes(e, v);
}

// dir: a folder with a verified feed (releases.<channel>.json) and its package. Prepares the
// update to be applied once this process exits, then restarts the app. "" on success, else why.
JNI_FN(jbyteArray, applyFrom)(JNIEnv* e, jobject, jbyteArray dir) {
  const std::string path = text(e, dir);
  std::string err;
  vpkc_update_source_t* src = vpkc_new_source_file(path.c_str());
  vpkc_update_manager_t* m = nullptr;
  vpkc_update_info_t* info = nullptr;
  if (!src || !vpkc_new_update_manager_with_source(src, nullptr, nullptr, &m)) {
    err = lastError("not an installed copy");
  } else if (vpkc_check_for_updates(m, &info) != UPDATE_AVAILABLE || !info) {
    err = lastError("no newer version in the feed");
  } else if (!vpkc_download_updates(m, info, nullptr, nullptr)) {
    err = lastError("package not taken");
  } else if (!vpkc_wait_exit_then_apply_updates(m, info->TargetFullRelease, false, true, nullptr, 0)) {
    err = lastError("update not started");
  }
  if (info) vpkc_free_update_info(info);
  if (m) vpkc_free_update_manager(m);
  if (src) vpkc_free_source(src);
  return bytes(e, err);
}
