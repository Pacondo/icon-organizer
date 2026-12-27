// Test build only (build.sh test.exe -DMOCK): a pretend desktop read from /tmp/mock, so the app can run in Wine.
// Write a line to /tmp/mock/event.txt while it runs to act as Windows or as the user:
//   scramble            every icon jumps back to its first position and grid snapping comes back on
//   drag NAME|X|Y       the user drops an icon there
//   dragscramble N|X|Y  both: the drop makes Windows reload its old layout
#include <cstdio>
#include <cstring>
static std::vector<Icon> g_mock; static std::vector<POINT> g_old; static DWORD g_mockFlags = FWF_SNAPTOGRID;
static std::wstring g_picked; static bool g_dropped = false; static POINT g_dropAt;
inline bool Desktop::connect() { readMonitor(monitor, work, dpi); origin = { 0, 0 }; return true; }
inline DWORD Desktop::flags() { return g_mockFlags; }
inline void Desktop::setFlags(DWORD m, DWORD v) { g_mockFlags = (g_mockFlags & ~m) | (v & m); }
inline void mockWrite() {
    if (FILE* f = fopen("Z:\\tmp\\mock\\result.txt", "w")) { fprintf(f, "flags %lu\n", g_mockFlags);
        for (auto& i : g_mock) { std::string n; for (wchar_t c : i.name) n += (char)c; fprintf(f, "%ld\t%ld\t%s\n", i.pos.x, i.pos.y, n.c_str()); } fclose(f); }
}
inline void Desktop::save() { mockWrite(); }
inline int Desktop::count() {
    if (FILE* f = fopen("Z:\\tmp\\mock\\event.txt", "r")) {
        char l[300] = ""; if (!fgets(l, sizeof l, f)) l[0] = 0; fclose(f); DeleteFileW(L"Z:\\tmp\\mock\\event.txt");
        if (strstr(l, "drag") == l) {
            char n[200]; int x, y;
            if (sscanf(strchr(l, ' ') + 1, "%199[^|]|%d|%d", n, &x, &y) == 3)
                for (auto& i : g_mock) { std::string s; for (wchar_t c : i.name) s += (char)c; if (s == n) { i.pos = { x - 16, y - 16 }; g_picked = i.path; g_dropped = true; g_dropAt = { x, y }; } }
        }
        if (strstr(l, "scramble")) { for (size_t i = 0; i < g_mock.size(); i++) g_mock[i].pos = g_old[i]; g_mockFlags |= FWF_SNAPTOGRID; }
        mockWrite();
    }
    return (int)g_mock.size();
}
inline bool Desktop::selected(const Icon& i) { return i.path == g_picked; }
inline bool Desktop::position(const Icon& i, POINT& p) { for (auto& m : g_mock) if (m.path == i.path) { p = m.pos; return true; } return false; }
inline void Desktop::place(const std::vector<std::pair<const Icon*, POINT>>& v) {
    for (auto& x : v) for (auto& m : g_mock) if (m.path == x.first->path) { m.pos = x.second; if (m.path == g_picked) g_picked.clear(); }
    mockWrite();
}
inline std::vector<Icon> Desktop::icons() {
    if (g_mock.empty()) if (FILE* f = fopen("Z:\\tmp\\mock\\icons.txt", "r")) {
        char line[512];
        while (fgets(line, sizeof line, f)) {
            char name[200], path[200], target[200]; int x, y, dir;
            if (sscanf(line, "%d\t%d\t%d\t%199[^\t]\t%199[^\t]\t%199[^\t\r\n]", &x, &y, &dir, name, path, target) != 6) continue;
            Icon i; i.pos = { x, y }; for (char* c = name; *c; c++) i.name += (wchar_t)*c; for (char* c = path; *c; c++) i.path += (wchar_t)*c;
            std::wstring t; for (char* c = target; *c; c++) t += (wchar_t)*c; if (t == L"-") t.clear();
            i.group = classify(i.name, i.path, t, dir);
            wchar_t p[100]; swprintf(p, 100, L"Z:\\tmp\\mock\\icons\\%d.png", (int)g_mock.size());
            i.image.reset(Gdiplus::Bitmap::FromFile(p));
            g_mock.push_back(i); g_old.push_back(i.pos);
        }
        fclose(f);
    }
    cellW = 76 * dpi / 96; cellH = 84 * dpi / 96; iconPx = 32 * dpi / 96;
    return g_mock;
}
