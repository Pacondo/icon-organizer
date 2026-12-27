// Remembers your groups, and the desktop as it was before the first Organize.
#pragma once
#include "desktop.h"
#include <map>

inline std::wstring dataDir() {
    static std::wstring d;
    if (d.empty()) {
        wchar_t b[MAX_PATH] = L"";
        SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, b);
        d = std::wstring(b) + L"\\IconOrganizer";
        CreateDirectoryW(d.c_str(), nullptr);
    }
    return d;
}

inline std::string narrow(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr); return s;
}
inline std::wstring widen(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n); return w;
}

typedef std::vector<std::vector<std::wstring>> Lines;   // tab-separated text file

inline bool writeLines(const std::wstring& file, const Lines& lines) {
    std::string all;
    for (auto& l : lines) { for (size_t i = 0; i < l.size(); i++) { if (i) all += '\t'; all += narrow(l[i]); } all += '\n'; }
    std::wstring tmp = file + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0; BOOL ok = WriteFile(h, all.data(), (DWORD)all.size(), &n, nullptr) && n == all.size();
    CloseHandle(h);
    return ok && MoveFileExW(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING);
}
inline Lines readLines(const std::wstring& file) {
    Lines out;
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return out;
    std::string all(GetFileSize(h, nullptr), 0); DWORD n = 0;
    if (!all.empty()) ReadFile(h, &all[0], (DWORD)all.size(), &n, nullptr);
    CloseHandle(h);
    size_t p = 0;
    while (p < all.size()) {
        size_t e = all.find('\n', p); if (e == std::string::npos) e = all.size();
        std::vector<std::wstring> l; size_t q = p;
        for (;;) { size_t t = all.find('\t', q); if (t == std::string::npos || t >= e) { l.push_back(widen(all.substr(q, e - q))); break; } l.push_back(widen(all.substr(q, t - q))); q = t + 1; }
        out.push_back(l); p = e + 1;
    }
    return out;
}

// Short diary of what the app and Windows did, for finding problems. Starts again after 200 KB.
inline void note(const std::wstring& text) {
    std::wstring f = dataDir() + L"\\log.txt";
    HANDLE h = CreateFileW(f.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    if (GetFileSize(h, nullptr) > 200000) { SetFilePointer(h, 0, nullptr, FILE_BEGIN); SetEndOfFile(h); }
    SetFilePointer(h, 0, nullptr, FILE_END);
    SYSTEMTIME t; GetLocalTime(&t);
    wchar_t b[40]; swprintf(b, 40, L"%04d-%02d-%02d %02d:%02d:%02d.%03d  ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    std::string line = narrow(b + text) + "\r\n"; DWORD n = 0;
    WriteFile(h, line.data(), (DWORD)line.size(), &n, nullptr); CloseHandle(h);
}

struct Backup {
    bool exists = false;
    DWORD flags = 0;
    std::wstring wallpaper, wallpaperCopy;
    std::map<std::wstring, POINT> pos;

    static std::wstring file() { return dataDir() + L"\\before.txt"; }
    void load() {
        *this = Backup();
        for (auto& l : readLines(file())) {
            if (l[0] == L"flags" && l.size() > 1) { exists = true; flags = (DWORD)_wtoi64(l[1].c_str()); }
            else if (l[0] == L"wallpaper" && l.size() > 2) { wallpaper = l[1]; wallpaperCopy = l[2]; }
            else if (l[0] == L"icon" && l.size() > 3) pos[l[3]] = { _wtoi(l[1].c_str()), _wtoi(l[2].c_str()) };
        }
    }
    bool save() const {
        Lines o{ { L"flags", std::to_wstring(flags) }, { L"wallpaper", wallpaper, wallpaperCopy } };
        for (auto& p : pos) o.push_back({ L"icon", std::to_wstring(p.second.x), std::to_wstring(p.second.y), p.first });
        return writeLines(file(), o);
    }
    void remove() { DeleteFileW(file().c_str()); *this = Backup(); }
};

inline bool isOurs(const std::wstring& path) { return lower(path).find(lower(dataDir()) + L"\\") == 0; }
inline bool fileExists(const std::wstring& p) { return !p.empty() && GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
