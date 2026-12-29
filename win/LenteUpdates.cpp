#include "../vst3/LenteUpdates.h"
#include "../src/Version.h"
#include <cstdio>
#include <cstring>
#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>

namespace lente::updates {
namespace {

// What is remembered lives in the registry, so every Lente in every app agrees, and the background thread shares nothing with a window.
const wchar_t* const kKey = L"Software\\Lente";
std::string read(const wchar_t* name) {
    wchar_t w[64] = {}; DWORD size = sizeof w; if (RegGetValueW(HKEY_CURRENT_USER, kKey, name, RRF_RT_REG_SZ, nullptr, w, &size) != ERROR_SUCCESS) return {};
    char c[64]; int n = 0; for (; w[n]; ++n) c[n] = w[n] < 128 ? char(w[n]) : '?'; return std::string(c, size_t(n));
}
void write(const wchar_t* name, const std::string& v) { const std::wstring w(v.begin(), v.end()); RegSetKeyValueW(HKEY_CURRENT_USER, kKey, name, REG_SZ, w.c_str(), DWORD((w.size() + 1) * 2)); }

struct Version { int part[4] = {}; int count = 0; };
bool parse(const char* s, Version& v, size_t* length = nullptr) { // 2 to 4 numbers of up to three digits
    const char* p = s; v = {};
    for (;;) { int n = 0, digits = 0; while (*p >= '0' && *p <= '9' && digits < 4) { n = n * 10 + *p++ - '0'; ++digits; } if (digits < 1 || digits > 3) return false; v.part[v.count++] = n; if (*p != '.' || v.count == 4) break; ++p; }
    if (length) *length = size_t(p - s); return v.count >= 2;
}
bool later(const std::string& a, const char* b) { Version x, y; if (!parse(a.c_str(), x) || !parse(b, y)) return false; for (int i = 0; i < 4; ++i) if (x.part[i] != y.part[i]) return x.part[i] > y.part[i]; return false; }

unsigned long long now() { FILETIME f; GetSystemTimeAsFileTime(&f); return ((unsigned long long)f.dwHighDateTime << 32 | f.dwLowDateTime) / 10000000; } // seconds

void ask() {
    char text[4097] = {}; DWORD got = 0, status = 0, size = sizeof status; bool good = false;
    HINTERNET s = WinHttpOpen(L"Lente", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0); if (!s) return;
    WinHttpSetTimeouts(s, 10000, 10000, 10000, 10000);
    HINTERNET c = WinHttpConnect(s, L"raw.githubusercontent.com", INTERNET_DEFAULT_HTTPS_PORT, 0), r = c ? WinHttpOpenRequest(c, L"GET", L"/graavis/lente/main/src/Version.h", nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
    if (r && WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)
        && WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) && status == 200) {
        DWORD n = 0; good = true; while (got < sizeof text - 1 && (good = WinHttpReadData(r, text + got, DWORD(sizeof text - 1 - got), &n)) && n) got += n;
    }
    if (r) WinHttpCloseHandle(r); if (c) WinHttpCloseHandle(c); WinHttpCloseHandle(s);
    static const char tag[] = "LENTE_VERSION \""; const char* p = good ? std::strstr(text, tag) : nullptr; if (!p) return;
    p += sizeof tag - 1; Version v; size_t length = 0; if (parse(p, v, &length) && p[length] == '"') write(L"latest", std::string(p, length));
}
DWORD WINAPI background(void* module) { ask(); FreeLibraryAndExitThread(HMODULE(module), 0); } // the thread keeps Lente loaded until it is done, also when the app closes the plug-in first

} // namespace

bool on() { return read(L"checksOff").empty(); }
void setOn(bool yes) {
    if (!yes) { write(L"checksOff", "1"); return; }
    for (auto* n : {L"checksOff", L"skipped", L"lastCheck"}) RegDeleteKeyValueW(HKEY_CURRENT_USER, kKey, n);
    look();
}
std::string newer() {
    if (!on()) return {};
    char test[32] = {}; const DWORD n = GetEnvironmentVariableA("LENTE_TEST_LATEST", test, sizeof test); // for the test host
    const std::string v = n && n < sizeof test ? std::string(test) : read(L"latest"); return later(v, LENTE_VERSION) && v != read(L"skipped") ? v : std::string();
}
void skip() { const std::string v = newer(); if (!v.empty()) write(L"skipped", v); }
void look() {
    if (!on() || GetEnvironmentVariableA("LENTE_TEST_LATEST", nullptr, 0)) return;
    const std::string last = read(L"lastCheck"); unsigned long long at = 0; if (std::sscanf(last.c_str(), "%llu", &at) == 1 && at <= now() && now() - at < 86400) return;
    write(L"lastCheck", std::to_string(now()));
    HMODULE self = nullptr; static const int here = 0; if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&here), &self)) return; // counts as one more user of the module
    if (HANDLE t = CreateThread(nullptr, 0, background, self, 0, nullptr)) CloseHandle(t); else FreeLibrary(self);
}
void openDownload() { ShellExecuteW(nullptr, L"open", L"https://github.com/graavis/lente#install", nullptr, nullptr, SW_SHOWNORMAL); }

} // namespace lente::updates
