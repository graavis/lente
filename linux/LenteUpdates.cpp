#include "../vst3/LenteUpdates.h"
#include "../src/Version.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace lente::updates {
namespace {

// What is remembered lives in small files in ~/.config/lente, so every Lente in every app agrees.
std::string folder() {
    const char *x = std::getenv("XDG_CONFIG_HOME"), *h = std::getenv("HOME"); if (x && *x == '/') return std::string(x) + "/lente"; return h && *h == '/' ? std::string(h) + "/.config/lente" : std::string();
}
std::string read(const char* name) {
    const std::string d = folder(); FILE* f = d.empty() ? nullptr : std::fopen((d + "/" + name).c_str(), "re"); if (!f) return {};
    char c[4096]; const size_t n = std::fread(c, 1, sizeof c, f); std::fclose(f); return std::string(c, n);
}
bool write(const char* name, const std::string& v) {
    const std::string d = folder(); if (d.empty()) return false;
    mkdir(d.substr(0, d.rfind('/')).c_str(), 0700); mkdir(d.c_str(), 0700); FILE* f = std::fopen((d + "/" + name).c_str(), "we"); if (!f) return false;
    const bool good = std::fwrite(v.data(), 1, v.size(), f) == v.size(); return std::fclose(f) == 0 && good;
}

struct Version { int part[4] = {}; int count = 0; };
bool parse(const char* s, Version& v, size_t* length = nullptr) { // 2 to 4 numbers of up to three digits
    const char* p = s; v = {};
    for (;;) { int n = 0, digits = 0; while (*p >= '0' && *p <= '9' && digits < 4) { n = n * 10 + *p++ - '0'; ++digits; } if (digits < 1 || digits > 3) return false; v.part[v.count++] = n; if (*p != '.' || v.count == 4) break; ++p; }
    if (length) *length = size_t(p - s); return v.count >= 2;
}
bool later(const std::string& a, const char* b) { Version x, y; if (!parse(a.c_str(), x) || !parse(b, y)) return false; for (int i = 0; i < 4; ++i) if (x.part[i] != y.part[i]) return x.part[i] > y.part[i]; return false; }
std::string latest() { // the version number in the copy of Version.h that was fetched last
    const std::string text = read("latest"); static const char tag[] = "LENTE_VERSION \""; const size_t at = text.find(tag); if (at == std::string::npos) return {};
    const char* p = text.c_str() + at + sizeof tag - 1; Version v; size_t length = 0; return parse(p, v, &length) && p[length] == '"' ? std::string(p, length) : std::string();
}

// Runs a line of shell that puts its work in the background and returns at once. A program of its own, so that nothing of Lente is
// left running if the app closes the plug-in, and no copy of the app's open files (such as the sound card) goes along.
void run(const char* line, const std::string& argument) {
    posix_spawn_file_actions_t files; posix_spawnattr_t how; posix_spawn_file_actions_init(&files); posix_spawnattr_init(&how);
    for (int i = 0; i < 3; ++i) posix_spawn_file_actions_addopen(&files, i, "/dev/null", O_RDWR, 0);
    if (DIR* d = opendir("/proc/self/fd")) { while (auto* e = readdir(d)) { const int n = std::atoi(e->d_name); if (n > 2 && n != dirfd(d)) posix_spawn_file_actions_addclose(&files, n); } closedir(d); }
    sigset_t none, all; sigemptyset(&none); sigfillset(&all); posix_spawnattr_setsigmask(&how, &none); posix_spawnattr_setsigdefault(&how, &all); posix_spawnattr_setflags(&how, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    const char* args[] = {"sh", "-c", line, "lente", argument.c_str(), nullptr}; pid_t p = 0;
    if (!posix_spawn(&p, "/bin/sh", &files, &how, const_cast<char**>(args), environ)) while (waitpid(p, nullptr, 0) < 0 && errno == EINTR) {}
    posix_spawn_file_actions_destroy(&files); posix_spawnattr_destroy(&how);
}

} // namespace

bool on() { return read("checksOff").empty(); }
void setOn(bool yes) {
    if (!yes) { write("checksOff", "1"); return; }
    for (auto* n : {"checksOff", "skipped", "lastCheck"}) unlink((folder() + "/" + n).c_str());
    look();
}
std::string newer() {
    if (!on()) return {};
    const char* test = std::getenv("LENTE_TEST_LATEST"); // for the test host
    const std::string v = test ? std::string(test) : latest(); return later(v, LENTE_VERSION) && v != read("skipped") ? v : std::string();
}
void skip() { const std::string v = newer(); if (!v.empty()) write("skipped", v); }
void look() {
    if (!on() || std::getenv("LENTE_TEST_LATEST")) return;
    const long long now = std::time(nullptr); const std::string last = read("lastCheck"); long long at = 0; if (std::sscanf(last.c_str(), "%lld", &at) == 1 && at <= now && now - at < 86400) return;
    if (!write("lastCheck", std::to_string(now))) return; // nowhere to remember it, so do not ask again and again
    run("(u=https://raw.githubusercontent.com/graavis/lente/main/src/Version.h; t=\"$1.$$\"; { curl -fsm 20 -A Lente \"$u\" || wget -qT 20 -t 1 -U Lente -O - \"$u\"; } | head -c 4096 > \"$t\"; if [ -s \"$t\" ]; then mv -f \"$t\" \"$1\"; else rm -f \"$t\"; fi) &", folder() + "/latest");
}
void openDownload() { run("xdg-open \"$1\" &", "https://github.com/graavis/lente#install"); }

} // namespace lente::updates
