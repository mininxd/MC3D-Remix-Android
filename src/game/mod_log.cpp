#include "game/mod_log.h"

#include <atomic>
#include <cerrno>
#include <filesystem>
#include <mutex>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace game::mods {
namespace {

constexpr size_t kMaxLogBytes = 1u << 20;
constexpr size_t kMaxMessageBytes = 8192;
std::mutex g_log_mu;

bool Append(const std::filesystem::path& path, const std::string& line) {
    std::lock_guard<std::mutex> lock(g_log_mu);
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
    if (fd < 0) return false;
    struct stat st{};
    bool ok = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_nlink == 1;
    if (ok && st.st_size > static_cast<off_t>(kMaxLogBytes - line.size())) ok = ftruncate(fd, 0) == 0;
    size_t sent = 0;
    while (ok && sent < line.size()) {
        const ssize_t count = write(fd, line.data() + sent, line.size() - sent);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        sent += static_cast<size_t>(count);
    }
    return close(fd) == 0 && sent == line.size();
}

}  // namespace

void WriteModLog(const std::string& dir, logx::Level level, const std::string& message) {
    const std::filesystem::path path(dir);
    const std::string folder = path.filename().string();
    if (folder.empty()) {
        logx::Write(level, "mod_world: %s", message.c_str());
        return;
    }
    const char* tag = level == logx::Level::Error ? "ERROR" : level == logx::Level::Warn ? "WARN" : "INFO";
    std::string text = message.substr(0, kMaxMessageBytes);
    if (text.size() < message.size()) text += " [truncated]";
    logx::Write(level, "[MOD:%s] %s", folder.c_str(), text.c_str());
    const auto file = path.parent_path() / (folder + ".log");
    if (!Append(file, std::string("[") + tag + "] " + text + '\n')) {
        static std::atomic_flag warned = ATOMIC_FLAG_INIT;
        if (!warned.test_and_set()) LOGW("[WARN] mods: cannot write %s; using native logging", file.c_str());
    }
}

}  // namespace game::mods
