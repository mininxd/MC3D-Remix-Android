// The options menu's update check and native Android input dialogs
#include <atomic>
#include <cctype>
#include <chrono>
#include <mutex>
#include <string>

#include <jni.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_system.h>

#include "game/mod_sdk.h"
#include "host.h"

namespace host {

// a method of the activity; any thread, SDL attaches it to the VM. a missing method leaves an exception pending,
// which aborts the app at the next JNI call unless cleared
template <typename F>
static void WithActivity(const char* name, const char* sig, F&& call) {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return;
    jclass cls = env->GetObjectClass(activity);
    jmethodID m = env->GetMethodID(cls, name, sig);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (m) call(env, activity, m);
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
}

void CheckForUpdates() {
    WithActivity("checkForUpdates", "()V", [](JNIEnv* env, jobject a, jmethodID m) { env->CallVoidMethod(a, m); });
}

// asked once, then kept here: the menu reads it every frame
static std::atomic<int> g_startup{-1};

bool StartupCheck() {
    int v = g_startup.load();
    if (v < 0) {
        v = 1;
        WithActivity("isStartupCheckEnabled", "()Z",
                     [&](JNIEnv* env, jobject a, jmethodID m) { v = env->CallBooleanMethod(a, m) ? 1 : 0; });
        g_startup = v;
    }
    return v != 0;
}

void SetStartupCheck(bool on) {
    g_startup = on ? 1 : 0;
    WithActivity("setStartupCheckEnabled", "(Z)V",
                 [&](JNIEnv* env, jobject a, jmethodID m) { env->CallVoidMethod(a, m, jboolean(on)); });
}

namespace {

std::mutex g_online_edit_mutex;
std::atomic<bool> g_online_edit_dirty{false};
bool g_has_pending_nickname = false;
bool g_has_pending_server = false;
bool g_has_pending_room = false;
std::string g_pending_nickname;
std::string g_pending_server;
std::string g_pending_room;

std::string TrimAscii(const std::string& raw) {
    size_t a = 0;
    while (a < raw.size() && std::isspace(static_cast<unsigned char>(raw[a]))) ++a;
    size_t b = raw.size();
    while (b > a && std::isspace(static_cast<unsigned char>(raw[b - 1]))) --b;
    return raw.substr(a, b - a);
}

void PromptOnlineField(int field, const char* title, const std::string& current, const char* hint, int max_len) {
    WithActivity("promptOnlineField", "(ILjava/lang/String;Ljava/lang/String;Ljava/lang/String;I)V",
                 [&](JNIEnv* env, jobject a, jmethodID m) {
                     jstring jtitle = env->NewStringUTF(title);
                     jstring jcur = env->NewStringUTF(current.c_str());
                     jstring jhint = env->NewStringUTF(hint);
                     env->CallVoidMethod(a, m, jint(field), jtitle, jcur, jhint, jint(max_len));
                     env->DeleteLocalRef(jtitle);
                     env->DeleteLocalRef(jcur);
                     env->DeleteLocalRef(jhint);
                 });
}

}  // namespace

void PromptOnlineNickname(const std::string& current) {
    PromptOnlineField(0, "Set Username", current, "Player", 24);
}

void PromptOnlineServer(const std::string& current) {
    PromptOnlineField(1, "Set Custom Server", current, "Leave empty for Default", 128);
}

void PromptOnlineRoom(const std::string& current) {
    PromptOnlineField(2, "Set Room Name", current, "Leave empty for Public", 24);
}

bool ConsumeOnlineSettingsChanged(std::string* out_nickname, bool* has_nickname,
                                  std::string* out_server, bool* has_server,
                                  std::string* out_room, bool* has_room) {
    if (!g_online_edit_dirty.exchange(false, std::memory_order_acq_rel)) return false;
    std::lock_guard<std::mutex> lock(g_online_edit_mutex);
    if (has_nickname) *has_nickname = g_has_pending_nickname;
    if (out_nickname && g_has_pending_nickname) *out_nickname = g_pending_nickname;
    if (has_server) *has_server = g_has_pending_server;
    if (out_server && g_has_pending_server) *out_server = g_pending_server;
    if (has_room) *has_room = g_has_pending_room;
    if (out_room && g_has_pending_room) *out_room = g_pending_room;
    g_has_pending_nickname = false;
    g_has_pending_server = false;
    g_has_pending_room = false;
    return true;
}

namespace {
std::mutex g_verify_mutex;
VerifyStatusSnapshot g_verify_status{};
std::atomic<bool> g_verify_screen_open{false};
}  // namespace

void StartVerifyFiles() {
    WithActivity("verifyGameFiles", "()V", [](JNIEnv* env, jobject a, jmethodID m) { env->CallVoidMethod(a, m); });
}

void CancelVerifyFiles() {
    WithActivity("cancelVerifyGameFiles", "()V", [](JNIEnv* env, jobject a, jmethodID m) { env->CallVoidMethod(a, m); });
}

bool DownloadMissingGameFile(const std::string& rel_path) {
    if (rel_path.empty()) return false;
    bool ok = false;
    WithActivity("downloadMissingGameFile", "(Ljava/lang/String;)Z",
                 [&](JNIEnv* env, jobject a, jmethodID m) {
                     jstring jp = env->NewStringUTF(rel_path.c_str());
                     if (!jp) return;
                     ok = env->CallBooleanMethod(a, m, jp) != JNI_FALSE;
                     env->DeleteLocalRef(jp);
                 });
    return ok;
}

void SetVerifyScreenOpen(bool open) {
    g_verify_screen_open.store(open, std::memory_order_relaxed);
}

bool IsVerifyScreenOpen() {
    return g_verify_screen_open.load(std::memory_order_relaxed);
}

VerifyStatusSnapshot GetVerifyStatus() {
    std::lock_guard<std::mutex> lock(g_verify_mutex);
    VerifyStatusSnapshot snap = g_verify_status;
    snap.screen_open = g_verify_screen_open.load(std::memory_order_relaxed);
    return snap;
}

void OpenAdvancedOptionsActivity() {
    WithActivity("openAdvancedOptions", "()V", [](JNIEnv* env, jobject a, jmethodID m) { env->CallVoidMethod(a, m); });
}

void PickCustomDriverZip() {
    WithActivity("pickCustomDriverZip", "()V", [](JNIEnv* env, jobject a, jmethodID m) { env->CallVoidMethod(a, m); });
}

void RestartAppForDriver() {
    WithActivity("restartAppForDriver", "()V", [](JNIEnv* env, jobject a, jmethodID m) { env->CallVoidMethod(a, m); });
}

void ShowModMessageDialog(const std::string& title, const std::string& message) {
    WithActivity("showModDialog", "(Ljava/lang/String;Ljava/lang/String;)V",
                 [&](JNIEnv* env, jobject a, jmethodID m) {
                     jstring jt = env->NewStringUTF(title.c_str());
                     jstring jm = env->NewStringUTF(message.c_str());
                     env->CallVoidMethod(a, m, jt, jm);
                     if (jt) env->DeleteLocalRef(jt);
                     if (jm) env->DeleteLocalRef(jm);
                 });
}

void ShowModToast(const std::string& message) {
    WithActivity("showModToast", "(Ljava/lang/String;)V",
                 [&](JNIEnv* env, jobject a, jmethodID m) {
                     jstring jm = env->NewStringUTF(message.c_str());
                     env->CallVoidMethod(a, m, jm);
                     if (jm) env->DeleteLocalRef(jm);
                 });
}

}  // namespace host

extern "C" JNIEXPORT jstring JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeGetModsJson(JNIEnv* env, jclass) {
    return env->NewStringUTF(game::mods::GetModsJson().c_str());
}

extern "C" JNIEXPORT jboolean JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeSetModEnabled(
    JNIEnv* env, jclass, jstring jfolder, jboolean enabled) {
    if (!jfolder) return JNI_FALSE;
    const char* chars = env->GetStringUTFChars(jfolder, nullptr);
    if (!chars) return JNI_FALSE;
    const std::string folder(chars);
    env->ReleaseStringUTFChars(jfolder, chars);
    return game::mods::SetModEnabled(folder, enabled != JNI_FALSE) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeReloadMods(JNIEnv*, jclass) {
    game::mods::Reload();
}

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeMarkModsPendingRestart(JNIEnv*, jclass) {
    game::mods::MarkPendingRestart();
}

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeOnVerifyProgress(
    JNIEnv* env, jclass,
    jint state, jint checked_files, jint total_files,
    jint missing_files, jint repaired_files,
    jlong bytes_done, jlong bytes_total, jfloat speed_mbps,
    jboolean configured, jstring current_file, jstring message) {
    auto to_utf8 = [env](jstring js) -> std::string {
        if (!js) return {};
        const char* chars = env->GetStringUTFChars(js, nullptr);
        if (!chars) return {};
        std::string out(chars);
        env->ReleaseStringUTFChars(js, chars);
        return out;
    };
    const std::string cur = to_utf8(current_file);
    const std::string msg = to_utf8(message);
    std::lock_guard<std::mutex> lock(host::g_verify_mutex);
    host::g_verify_status.state = static_cast<int>(state);
    host::g_verify_status.checked_files = static_cast<int>(checked_files);
    host::g_verify_status.total_files = static_cast<int>(total_files);
    host::g_verify_status.missing_files = static_cast<int>(missing_files);
    host::g_verify_status.repaired_files = static_cast<int>(repaired_files);
    host::g_verify_status.bytes_done = bytes_done > 0 ? static_cast<uint64_t>(bytes_done) : 0ull;
    host::g_verify_status.bytes_total = bytes_total > 0 ? static_cast<uint64_t>(bytes_total) : 0ull;
    host::g_verify_status.speed_mbps = static_cast<float>(speed_mbps);
    host::g_verify_status.configured = (configured != JNI_FALSE);
    host::g_verify_status.current_file = cur;
    host::g_verify_status.message = msg;
    const auto since = std::chrono::steady_clock::now().time_since_epoch();
    host::g_verify_status.updated_ms =
        static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(since).count()) + 1ull;
}

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeOnOnlineFieldEdited(
    JNIEnv* env, jclass, jint field, jstring value) {
    std::string text;
    if (value) {
        const char* chars = env->GetStringUTFChars(value, nullptr);
        if (chars) {
            text = host::TrimAscii(chars);
            env->ReleaseStringUTFChars(value, chars);
        }
    }
    {
        std::lock_guard<std::mutex> lock(host::g_online_edit_mutex);
        if (field == 0) {
            host::g_pending_nickname = text.empty() ? "Player" : text;
            host::g_has_pending_nickname = true;
        } else if (field == 1) {
            host::g_pending_server = text;
            host::g_has_pending_server = true;
        } else if (field == 2) {
            host::g_pending_room = text;
            host::g_has_pending_room = true;
        }
    }
    host::g_online_edit_dirty.store(true, std::memory_order_release);
}

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeOnAdvancedOptionsClosed(
    JNIEnv*, jclass) {
    host::CloseAdvancedOptions();
}
