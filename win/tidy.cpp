// Part of the Windows installer. Finds other copies of Lente, by the plug-in ID inside the file and not by its name,
// and moves presets that music apps saved under the old maker name.
//   tidy.exe check <folder of the new Lente.vst3>    exit code 2 if a copy is in use; changes nothing
//   tidy.exe run   <folder of the new Lente.vst3>    removes the copies, moves the presets; exit code 1 if a copy is left
#include <windows.h>
#include <shlobj.h>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <set>
#include <string>
#include <vector>
using std::wstring;

static bool isDir(const wstring& p) { const DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
static wstring parent(const wstring& p) { const size_t n = p.rfind(L'\\'); return n == wstring::npos ? wstring() : p.substr(0, n); }
static bool endsIn(const wstring& s, const wchar_t* e) { const size_t n = wcslen(e); return s.size() >= n && !_wcsicmp(s.c_str() + s.size() - n, e); }
struct Entry { wstring name; DWORD attributes; unsigned long long size; };
static std::vector<Entry> list(const wstring& dir) {
    std::vector<Entry> v; WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &d); if (h == INVALID_HANDLE_VALUE) return v;
    do if (wcscmp(d.cFileName, L".") && wcscmp(d.cFileName, L"..")) v.push_back({d.cFileName, d.dwFileAttributes, (unsigned long long)d.nFileSizeHigh << 32 | d.nFileSizeLow}); while (FindNextFileW(h, &d));
    FindClose(h); return v;
}

// Every Windows version of Lente, from 1.0 on, holds the four parts of its plug-in ID close together, in this order or another.
static bool isLente(const wstring& file) {
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return false;
    std::string s(GetFileSize(h, nullptr), 0); DWORD got = 0; const bool read = ReadFile(h, &s[0], DWORD(s.size()), &got, nullptr) && got == s.size(); CloseHandle(h); if (!read) return false;
    static const unsigned id[4] = {0x6E1C5A37, 0x0B9D4F62, 0x9C3E7D18, 0x4C656E74}; const auto part = [&](int i) { return std::string(reinterpret_cast<const char*>(&id[i]), 4); };
    for (size_t at = s.find(part(0)); at != std::string::npos; at = s.find(part(0), at + 1)) {
        const std::string around = s.substr(at < 128 ? 0 : at - 128, 260); if (around.find(part(1)) != std::string::npos && around.find(part(2)) != std::string::npos && around.find(part(3)) != std::string::npos) return true;
    }
    return false;
}
static void look(const wstring& dir, const wstring& keep, std::vector<wstring>& found, int depth = 0) {
    if (depth > 8 || !_wcsicmp(dir.c_str(), keep.c_str())) return;
    for (auto& e : list(dir)) {
        const wstring p = dir + L"\\" + e.name; if (e.attributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        if (e.attributes & FILE_ATTRIBUTE_DIRECTORY) look(p, keep, found, depth + 1);
        else if (endsIn(p, L".vst3") && e.size > 65536 && e.size < (8u << 20) && isLente(p)) found.push_back(p); // no Lente was ever larger than 5 MB
    }
}
static void removeTree(const wstring& dir) { // a whole X.vst3 bundle; does not follow links out of it
    for (auto& e : list(dir)) {
        const wstring p = dir + L"\\" + e.name; SetFileAttributesW(p.c_str(), e.attributes & ~DWORD(FILE_ATTRIBUTE_READONLY));
        if (!(e.attributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW(p.c_str()); else if (e.attributes & FILE_ATTRIBUTE_REPARSE_POINT) RemoveDirectoryW(p.c_str()); else removeTree(p);
    }
    RemoveDirectoryW(dir.c_str());
}
static bool removeCopy(const wstring& file) {
    SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL); if (!DeleteFileW(file.c_str())) return false;
    const wstring contents = parent(parent(file)), bundle = parent(contents); // X.vst3\Contents\x86_64-win\X.vst3, or the file alone
    if (endsIn(contents, L"\\Contents") && endsIn(bundle, L".vst3")) removeTree(bundle);
    return true;
}
static bool inUse(const wstring& file) {
    HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE | DELETE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) { const DWORD e = GetLastError(); return e == ERROR_SHARING_VIOLATION || e == ERROR_USER_MAPPED_FILE; } CloseHandle(h); return false;
}

// Never replaces a preset that is already there: then both stay where they are.
static void merge(const wstring& from, const wstring& to) {
    for (auto& e : list(from)) {
        const wstring a = from + L"\\" + e.name, b = to + L"\\" + e.name;
        if (!MoveFileExW(a.c_str(), b.c_str(), 0) && isDir(a) && isDir(b)) merge(a, b);
    }
    RemoveDirectoryW(from.c_str()); // only if empty
}
static void movePresets(const wstring& base) {
    const wstring all = base + L"\\VST3 Presets", to = all + L"\\internetadraugi\\Lente";
    for (auto* maker : {L"Davis", L"D\u0101vis"}) {
        const wstring old = all + L"\\" + maker, from = old + L"\\Lente"; if (!isDir(from)) continue;
        CreateDirectoryW(parent(to).c_str(), nullptr); CreateDirectoryW(to.c_str(), nullptr);
        merge(from, to); RemoveDirectoryW(old.c_str()); wprintf(L"presets: %ls\n", to.c_str());
    }
}

static wstring text(HKEY root, const wstring& key, const wchar_t* name) { wchar_t w[1024]; DWORD n = sizeof w; return RegGetValueW(root, key.c_str(), name, RRF_RT_REG_SZ, nullptr, w, &n) ? wstring() : wstring(w); } // expands %SystemDrive%
static std::vector<wstring> subkeys(HKEY root, const wchar_t* key) {
    std::vector<wstring> v; HKEY k; if (RegOpenKeyExW(root, key, 0, KEY_READ, &k)) return v; wchar_t w[256];
    for (DWORD i = 0, n = 256; !RegEnumKeyExW(k, i, w, &n, nullptr, nullptr, nullptr, nullptr); ++i, n = 256) v.push_back(w);
    RegCloseKey(k); return v;
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 3;
    const bool run = !wcscmp(argv[1], L"run"); const wstring keep = argv[2]; const wchar_t* profiles = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ProfileList";
    std::set<wstring> folders, presets; wchar_t w[MAX_PATH];
    for (int id : {CSIDL_PROGRAM_FILES_COMMON, CSIDL_PROGRAM_FILES_COMMONX86}) if (!SHGetFolderPathW(nullptr, id, nullptr, 0, w)) folders.insert(wstring(w) + L"\\VST3");
    for (auto& sid : subkeys(HKEY_LOCAL_MACHINE, profiles)) {
        const wstring home = text(HKEY_LOCAL_MACHINE, wstring(profiles) + L"\\" + sid, L"ProfileImagePath"); if (home.empty()) continue;
        folders.insert(home + L"\\AppData\\Local\\Programs\\Common\\VST3"); presets.insert(home + L"\\Documents"); presets.insert(home + L"\\AppData\\Roaming");
    }
    for (auto& sid : subkeys(HKEY_USERS, L"")) for (auto* name : {L"Personal", L"AppData"}) { // Documents can be elsewhere, such as in OneDrive
        const wstring p = text(HKEY_USERS, sid + L"\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders", name); if (!p.empty()) presets.insert(p);
    }
    std::vector<wstring> found; for (auto& f : folders) look(f, isDir(keep) ? keep : L"", found);
    int result = 0;
    for (auto& f : found) { if (!run) { if (inUse(f)) result = 2; } else if (!removeCopy(f)) result = 1; wprintf(L"copy: %ls\n", f.c_str()); }
    if (run) for (auto& p : presets) movePresets(p);
    return result;
}
