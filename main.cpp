// Icon Organizer - sorts desktop icons into labelled boxes. Plain Win32 + GDI+, no installs needed.
#include <windows.h>
#include <windowsx.h>
#include "render.h"
#include "store.h"
#include <dwmapi.h>

using namespace Gdiplus;

enum { ID_LEFT = 101, ID_RIGHT, ID_TOP, ID_BOTTOM, ID_BOXES = 110, ID_KEEP, ID_GO = 120, ID_BACK, MENU_NEW = 900, MENU_OPEN, MENU_NOW, MENU_START, MENU_EXIT, MENU_GROUP = 1000 };
enum { TIMER = 1, WM_TRAY = WM_APP + 1, WM_LEAVE = WM_APP + 2, VERSION = 120 };
static const wchar_t* VERSION_PROP = L"IconOrganizer.Version";

static const Color INK(255, 236, 233, 226), MUTED(255, 160, 158, 168), PAPER(255, 27, 26, 34), PANEL(255, 36, 35, 45),
                   AMBER(255, 245, 176, 66), LINE(255, 62, 60, 74), BAD(255, 255, 138, 120), GOOD(255, 150, 214, 150);

struct App {
    HWND wnd = nullptr;
    HWND btn[8]{};                                      // left, right, top, bottom, boxes, organize, back, keep
    int dpi = 96;

    Desktop desk;
    bool ready = false;
    std::vector<Icon> icons;
    std::vector<std::wstring> groups;                   // order of the boxes
    std::map<std::wstring, std::wstring> chosen;        // file path -> group picked by the user
    Backup before;

    Wallpaper wall;
    GBitmap picture, shown, shownBlur;                  // original picture, and it at preview size
    bool boxes = true;
    int preset = ID_LEFT;                               // 0 = the user drew the area
    Box area;                                           // in screen pixels, 0,0 = top left of the main screen

    std::vector<int> visible;                           // indexes into groups that have icons
    std::vector<std::vector<int>> members;              // icons per visible group
    Packing pack;
    std::vector<std::vector<std::wstring>> shelves;     // groups that share a row, kept so boxes do not jump around

    RECT view{};                                        // preview rectangle in the window
    double zoom = 1;
    std::wstring status; Color statusColor = MUTED;

    int hover = -1, drag = -1, dropBox = -1;
    POINT mouse{}, press{};
    int edge = 0; Box areaStart;                        // bits: 1 left, 2 right, 4 top, 8 bottom, 16 move
    bool busy = false;

    // keeping icons in place after Organize
    bool keep = true;
    bool start = true;                                  // also after a restart; can be turned off in the menu near the clock
    ULONGLONG retryAt = 0, pauseUntil = 0; int retries = 0;
    bool applied = false;                               // Organize was pressed (or the app started with Windows)
    std::map<std::wstring, POINT> target;               // where each icon belongs, in desktop-view coordinates
    std::vector<Box> doneBoxes; std::vector<std::wstring> doneNames;
    std::wstring drawn;                                 // what the current wallpaper copy shows
    RECT doneMonitor{}, doneWork{};
    bool wasDown = false; POINT dropAt{};
    ULONGLONG dropTime = 0, watchUntil = 0, nextLook = 0, changeSeen = 0, nextWall = 0;
    size_t lastMoved = 0; std::vector<ULONGLONG> fixes;
    bool trayShown = false, told = false; UINT taskbarMsg = 0;
} A;

static int S(double v) { return (int)lround(v * A.dpi / 96); }
static double U() { return A.desk.dpi / 96.0; }

static Metrics metrics() {
    double u = U();
    Metrics m;
    m.cellW = A.desk.cellW; m.cellH = A.desk.cellH;
    m.pad = (int)lround(6 * u); m.gap = (int)lround(8 * u); m.header = (int)lround(27 * u);
    int used = A.desk.iconPx + (int)lround(6 * u + 32 * u);     // icon, a small space, two lines of text
    m.trim = std::max(0, m.cellH - used - (int)lround(6 * u));
    return m;
}

static Box workArea() {
    auto& d = A.desk; int k = (int)lround(10 * U());
    return { (int)(d.work.left - d.monitor.left) + k, (int)(d.work.top - d.monitor.top) + k,
             (int)(d.work.right - d.work.left) - 2 * k, (int)(d.work.bottom - d.work.top) - 2 * k };
}

static void say(const std::wstring& s, Color c) { A.status = s; A.statusColor = c; InvalidateRect(A.wnd, nullptr, FALSE); }

// ------------------------------------------------------------ groups and layout

static void saveSettings() {
    Lines o;
    for (auto& g : A.groups) o.push_back({ L"group", g });
    for (auto& c : A.chosen) if (!c.first.empty()) o.push_back({ L"mine", c.second, c.first });
    o.push_back({ L"boxes", A.boxes ? L"1" : L"0" });
    o.push_back({ L"keep", A.keep ? L"1" : L"0" });
    o.push_back({ L"start", A.start ? L"1" : L"0" });
    o.push_back({ L"where", std::to_wstring(A.preset), std::to_wstring(A.area.x), std::to_wstring(A.area.y), std::to_wstring(A.area.w), std::to_wstring(A.area.h) });
    for (auto& s : A.shelves) { o.push_back({ L"row" }); for (auto& g : s) o.back().push_back(g); }
    writeLines(dataDir() + L"\\settings.txt", o);
}

static void loadSettings() {
    A.groups.clear();
    for (auto& l : readLines(dataDir() + L"\\settings.txt")) {
        if (l[0] == L"group" && l.size() > 1 && !l[1].empty()) A.groups.push_back(l[1]);
        else if (l[0] == L"mine" && l.size() > 2) A.chosen[l[2]] = l[1];
        else if (l[0] == L"icon" && l.size() > 2 && l[1] != L"Other") A.chosen[l[2]] = l[1];   // from version 1.0
        else if (l[0] == L"row" && l.size() > 1) A.shelves.push_back(std::vector<std::wstring>(l.begin() + 1, l.end()));
        else if (l[0] == L"keep" && l.size() > 1) A.keep = l[1] == L"1";
        else if (l[0] == L"start" && l.size() > 1) A.start = l[1] == L"1";
        else if (l[0] == L"boxes" && l.size() > 1) A.boxes = l[1] == L"1";
        else if (l[0] == L"where" && l.size() > 5) {
            A.preset = _wtoi(l[1].c_str());
            A.area = { _wtoi(l[2].c_str()), _wtoi(l[3].c_str()), _wtoi(l[4].c_str()), _wtoi(l[5].c_str()) };
            if (A.preset && (A.preset < ID_LEFT || A.preset > ID_BOTTOM)) A.preset = ID_LEFT;
        }
    }
    if (A.groups.empty()) A.groups = defaultGroups();
}

static void readIcons() {
    A.icons = A.desk.icons();
    for (auto& i : A.icons) {
        auto c = A.chosen.find(i.path);
        if (c != A.chosen.end()) { if (c->second == i.group) A.chosen.erase(c); else i.group = c->second; }
        if (std::find(A.groups.begin(), A.groups.end(), i.group) == A.groups.end()) A.groups.push_back(i.group);
    }
}

static int titleWidth(const std::wstring& s) {
    Bitmap b(1, 1); Graphics g(&b); Font f(titleFont(), (REAL)(13 * U()), FontStyleRegular, UnitPixel); RectF r;
    g.MeasureString(s.c_str(), -1, &f, PointF(0, 0), &r);
    return std::min((int)(r.Width + 20 * U()), metrics().cellW * 3);
}

static void refreshButtons() {
    if (A.btn[5]) EnableWindow(A.btn[5], A.ready && A.pack.fits && !A.icons.empty() && !A.busy);
    if (A.btn[6]) EnableWindow(A.btn[6], A.before.exists && !A.busy);
}

static void arrange() {
    A.visible.clear(); A.members.clear();
    std::vector<int> counts;
    for (size_t g = 0; g < A.groups.size(); g++) {
        std::vector<int> m;
        for (size_t i = 0; i < A.icons.size(); i++) if (A.icons[i].group == A.groups[g]) m.push_back((int)i);
        if (m.empty()) continue;
        std::sort(m.begin(), m.end(), [](int a, int b) {
            bool sa = A.icons[a].path.compare(0, 2, L"::") == 0, sb = A.icons[b].path.compare(0, 2, L"::") == 0;
            if (sa != sb) return sa;                    // Recycle Bin and This PC first
            return StrCmpLogicalW(A.icons[a].name.c_str(), A.icons[b].name.c_str()) < 0;
        });
        A.visible.push_back((int)g); A.members.push_back(m); counts.push_back((int)m.size());
    }
    Metrics m = metrics();
    Box w = workArea();
    std::vector<int> minW;
    for (int g : A.visible) minW.push_back(titleWidth(A.groups[g]));

    // First try the same rows as last time. A box then only grows or shrinks when one of its icons changes.
    std::vector<std::vector<int>> keep; size_t found = 0;
    for (auto& s : A.shelves) {
        std::vector<int> k;
        for (auto& name : s) for (size_t i = 0; i < A.visible.size(); i++) if (A.groups[A.visible[i]] == name) { k.push_back((int)i); found++; }
        if (!k.empty()) keep.push_back(k);
    }
    if (!keep.empty() && found == A.visible.size() && A.area.w > 0) {
        Box a = A.area; a.w = std::min(a.w, w.w);
        if (A.preset) { a.y = w.y; a.h = w.h; }
        a.x = std::clamp(a.x, w.x, w.x + w.w - a.w); a.y = std::clamp(a.y, w.y, w.y + w.h - 1); a.h = std::min(a.h, w.y + w.h - a.y);
        Packing p = packGroups(counts, a, m, minW, keep);
        if (p.fits) {
            if (A.preset) { a.h = p.usedH; if (A.preset == ID_BOTTOM) { a.y = w.y + w.h - a.h; p = packGroups(counts, a, m, minW, keep); } }
            A.area = a; A.pack = p; refreshButtons(); return;
        }
    }
    if (A.preset == ID_LEFT || A.preset == ID_RIGHT) {
        for (int k = 2; ; k++) {                        // the narrowest block that is not too tall
            Box a{ w.x, w.y, std::min(w.w, k * m.cellW + 4 * m.pad + m.gap), w.h };
            A.pack = packGroups(counts, a, m, minW);
            bool last = a.w == w.w;
            if ((A.pack.fits && A.pack.usedH <= w.h * 0.82) || last) {
                a.w = std::max(A.pack.usedW, m.cellW); a.h = std::min(w.h, A.pack.usedH);
                if (A.preset == ID_RIGHT) a.x = w.x + w.w - a.w;
                A.area = a; break;
            }
        }
    } else if (A.preset == ID_TOP || A.preset == ID_BOTTOM) {
        A.pack = packGroups(counts, w, m, minW);
        A.area = { w.x, w.y, A.pack.usedW ? A.pack.usedW : w.w, std::min(w.h, A.pack.usedH) };
        if (A.preset == ID_BOTTOM) A.area.y = w.y + w.h - A.area.h;
    } else {
        A.area.w = std::clamp(A.area.w, m.cellW + 2 * m.pad, w.w); A.area.h = std::clamp(A.area.h, m.header + m.cellH, w.h);
        A.area.x = std::clamp(A.area.x, w.x, w.x + w.w - A.area.w); A.area.y = std::clamp(A.area.y, w.y, w.y + w.h - A.area.h);
    }
    A.pack = packGroups(counts, A.area, m, minW);
    A.shelves.clear();
    if (A.pack.fits) for (auto& s : A.pack.shelves) { A.shelves.push_back({}); for (int g : s) A.shelves.back().push_back(A.groups[A.visible[g]]); }
    refreshButtons();
}

static std::wstring themeCopy() {
    wchar_t b[MAX_PATH] = L""; SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, b);
    return std::wstring(b) + L"\\Microsoft\\Windows\\Themes\\TranscodedWallpaper";
}

static void readWall() {
    A.wall = readWallpaper(A.desk.monitor);
    A.picture = nullptr; A.shown = nullptr;
    if (isOurs(A.wall.path) && A.before.exists) {       // our copy is showing: work from the original
        A.wall.path = A.before.wallpaper;
        A.picture = loadPicture(A.before.wallpaperCopy);
        if (!A.picture) A.picture = loadPicture(A.before.wallpaper);
        return;
    }
    A.picture = loadPicture(A.wall.path);
    if (!A.picture && !A.wall.path.empty()) A.picture = loadPicture(themeCopy());
}

static bool boxesPossible() { return !A.wall.rotating && (A.picture || A.wall.path.empty()); }

// ------------------------------------------------------------ the two big buttons

static RectF rf(Box b, double k) { return RectF((REAL)(b.x * k), (REAL)(b.y * k), (REAL)(b.w * k), (REAL)(b.h * k)); }

static std::wstring makeBoxWallpaper() {
    int W = A.desk.monitor.right - A.desk.monitor.left, H = A.desk.monitor.bottom - A.desk.monitor.top;
    GBitmap b = paintWallpaper(A.picture, A.wall, W, H, 1);
    GBitmap soft = blurred(b);
    {
        Graphics g(b.get());
        for (size_t i = 0; i < A.visible.size(); i++)
            paintBox(g, rf(A.pack.groups[i].box, 1), A.groups[A.visible[i]], (float)metrics().header, (float)U(), soft.get(), true, false);
    }
    // a new name each time, because Windows can ignore a picture whose name did not change
    std::wstring a = dataDir() + L"\\wallpaper_a.png", c = dataDir() + L"\\wallpaper_b.png";
    std::wstring now = lower(readWallpaper(A.desk.monitor).path);
    std::wstring out = now == lower(a) ? c : a;
    return savePng(*b, out) ? out : L"";
}

static bool takeBackup() {
    bool ours = isOurs(readWallpaper(A.desk.monitor).path) && A.before.exists;
    Backup b = A.before;
    if (!b.exists) {
        b.flags = A.desk.flags();
    }
    for (auto& i : A.icons) b.pos.insert({ i.path, i.pos });        // keeps the first known place of each icon
    if (!ours) {                                        // first time, or the user picked a new wallpaper since
        b.wallpaper = A.wall.path; b.wallpaperCopy.clear();
        if (!A.wall.path.empty()) {
            size_t dot = A.wall.path.find_last_of(L'.'), sl = A.wall.path.find_last_of(L'\\');
            std::wstring ext = dot != std::wstring::npos && (sl == std::wstring::npos || dot > sl) ? A.wall.path.substr(dot) : L".jpg";
            std::wstring copy = dataDir() + L"\\original" + ext;
            if (CopyFileW(A.wall.path.c_str(), copy.c_str(), FALSE)) b.wallpaperCopy = copy;
        }
    }
    b.exists = true;
    if (!b.save()) return false;
    A.before = b;
    return true;
}

static bool putWallpaperBack() {
    if (!isOurs(readWallpaper(A.desk.monitor).path)) return true;   // the user already changed it: leave it alone
    std::wstring p = A.before.wallpaper;
    bool themeFile = lower(p).find(L"\\windows\\themes\\") != std::wstring::npos;   // Windows overwrites this one
    if (!p.empty() && (themeFile || !fileExists(p)) && fileExists(A.before.wallpaperCopy)) p = A.before.wallpaperCopy;
    return setWallpaper(p, A.desk.monitor);
}

static std::wstring count(size_t n, const wchar_t* one) { return std::to_wstring(n) + L" " + one + (n == 1 ? L"" : L"s"); }

// Moves the icons and checks where they landed. Returns how many are not where they should be.
static size_t moveAndCheck(const std::vector<std::pair<const Icon*, POINT>>& moves) {
    auto todo = moves;
    for (int tries = 0; tries < 3 && !todo.empty(); tries++) {
        A.desk.place(todo);
        Sleep(120);
        std::vector<std::pair<const Icon*, POINT>> off;
        for (auto& m : todo) {
            POINT p{};
            if (!A.desk.position(*m.first, p) || abs(p.x - m.second.x) > 4 || abs(p.y - m.second.y) > 4) off.push_back(m);
        }
        todo = off;
    }
    return todo.size();
}

static void setStart(bool on);

static std::vector<std::pair<const Icon*, POINT>> movesToTargets() {
    std::vector<std::pair<const Icon*, POINT>> v;
    for (auto& i : A.icons) { auto t = A.target.find(i.path); if (t != A.target.end()) v.push_back({ &i, t->second }); }
    return v;
}

// quiet = done by the app itself while it keeps the desktop tidy
static bool organize(bool quiet) {
    readMonitor(A.desk.monitor, A.desk.work, A.desk.dpi);
    std::wstring cur = readWallpaper(A.desk.monitor).path;
    if (!isOurs(cur) && cur != A.wall.path) readWall();
    readIcons(); arrange();
    if (!A.pack.fits || A.icons.empty()) { note(L"organize: does not fit"); return false; }
    if (!takeBackup()) { say(L"Could not save an undo copy, so nothing was changed.", BAD); return false; }
    saveSettings();

    // The wallpaper goes first, because Windows may touch the icons when it changes.
    bool wallOk = true, wallChanged = false;
    if (A.boxes && boxesPossible()) {
        std::wstring look = A.wall.path + L"|" + std::to_wstring(A.wall.fit) + L"|" + std::to_wstring(A.desk.monitor.right) + L"x" + std::to_wstring(A.desk.monitor.bottom);
        for (size_t i = 0; i < A.visible.size(); i++) { Box& b = A.pack.groups[i].box; look += L"|" + A.groups[A.visible[i]] + L"," + std::to_wstring(b.x) + L"," + std::to_wstring(b.y) + L"," + std::to_wstring(b.w) + L"," + std::to_wstring(b.h); }
        if (!quiet || look != A.drawn || !isOurs(cur)) {
            std::wstring p = makeBoxWallpaper();
            wallOk = !p.empty() && setWallpaper(p, A.desk.monitor); wallChanged = true;
            A.drawn = wallOk ? look : L"";
        }
    } else { wallChanged = isOurs(cur); wallOk = putWallpaperBack(); A.drawn.clear(); }
    if (wallChanged) Sleep(600);

    A.desk.setFlags(FWF_AUTOARRANGE | FWF_SNAPTOGRID, 0);   // both would pull icons out of the boxes
    A.target.clear(); A.doneBoxes.clear(); A.doneNames.clear();
    int in = (A.desk.cellW - A.desk.iconPx) / 2, down = (int)lround(2 * U());
    for (size_t g = 0; g < A.members.size(); g++) {
        A.doneBoxes.push_back(A.pack.groups[g].box); A.doneNames.push_back(A.groups[A.visible[g]]);
        for (size_t j = 0; j < A.members[g].size(); j++) {
            Cell c = A.pack.groups[g].cells[j];
            A.target[A.icons[A.members[g][j]].path] = A.desk.toView({ c.x + in, c.y + down });
        }
    }
    auto moves = movesToTargets();
    size_t missed = moveAndCheck(moves);
    A.desk.save();
    for (auto& i : A.icons) A.desk.position(i, i.pos);
    A.doneMonitor = A.desk.monitor; A.doneWork = A.desk.work;
    A.applied = true; A.changeSeen = 0; A.lastMoved = 0; A.retryAt = 0;
    setStart(A.keep && A.start);
    A.watchUntil = GetTickCount64() + 15000; A.nextLook = GetTickCount64() + 300;   // Windows sometimes reacts late
    note((quiet ? L"tidied by itself: " : L"organize: ") + std::to_wstring(moves.size()) + L" icons, " + std::to_wstring(missed) + L" missed, wallpaper " +
         (wallChanged ? (wallOk ? L"changed" : L"FAILED") : L"same") + L", flags " + std::to_wstring(A.desk.flags()) + L", cell " + std::to_wstring(A.desk.cellW) + L"x" + std::to_wstring(A.desk.cellH) +
         L", icon " + std::to_wstring(A.desk.iconPx) + L", dpi " + std::to_wstring(A.desk.dpi));
    if (missed) say(count(missed, L"icon") + L" did not move. Close other desktop tools and try again.", BAD);
    else if (!wallOk) say(L"Icons are in place, but the wallpaper could not be changed.", BAD);
    else if (!quiet) say(L"Done. " + count(moves.size(), L"icon") + L" in place. Press Win + D to see your desktop.", GOOD);
    return !missed;
}

static void putBack() {
    if (!A.before.exists) return;
    A.applied = false; A.retryAt = 0; A.target.clear(); A.drawn.clear();
    setStart(false);
    note(L"put back");
    readIcons();
    A.desk.setFlags(FWF_AUTOARRANGE | FWF_SNAPTOGRID, 0);
    std::vector<std::pair<const Icon*, POINT>> moves;
    for (auto& i : A.icons) { auto p = A.before.pos.find(i.path); if (p != A.before.pos.end()) moves.push_back({ &i, p->second }); }
    size_t missed = moveAndCheck(moves);
    A.desk.setFlags(FWF_AUTOARRANGE | FWF_SNAPTOGRID, A.before.flags & (FWF_AUTOARRANGE | FWF_SNAPTOGRID));
    A.desk.save();
    bool wallOk = putWallpaperBack();
    if (missed || !wallOk) {                            // keep the undo copy so it can be tried again
        arrange();
        say(missed ? count(missed, L"icon") + L" did not go back. Press the button to try again." : L"Icons are back, but the wallpaper is not. Press the button to try again.", BAD);
        return;
    }
    A.before.remove();
    readWall(); arrange();
    say(L"Your desktop is back to how it was.", GOOD);
}

// ------------------------------------------------------------ keeping icons in place

static bool inside(const Box& b, POINT p) { return p.x >= b.x && p.y >= b.y && p.x < b.x + b.w && p.y < b.y + b.h; }

// Called when icons are not where they belong. Either the user dragged some, or Windows moved them, or both:
// dropping an icon can make Windows reload an old layout for all icons.
static void handleMoved(const std::vector<int>& off) {
    ULONGLONG now = GetTickCount64();
    bool byUser = A.dropTime && now - A.dropTime < 5000;
    std::vector<int> dragged;
    if (byUser) for (int i : off) if (A.desk.selected(A.icons[i])) dragged.push_back(i);
    if (byUser && dragged.empty() && off.size() == 1) dragged = off;
    if (dragged.size() > 20) dragged.clear();
    POINT drop{ A.dropAt.x - A.desk.monitor.left, A.dropAt.y - A.desk.monitor.top };
    int box = -1;
    for (size_t b = 0; b < A.doneBoxes.size(); b++) if (inside(A.doneBoxes[b], drop)) box = (int)b;
    note(std::to_wstring(off.size()) + L" of " + std::to_wstring(A.icons.size()) + L" icons moved, " + std::to_wstring(dragged.size()) + L" dragged by the user" +
         (dragged.empty() ? L"" : L" (" + A.icons[dragged[0]].name + L" to " + (box >= 0 ? A.doneNames[box] : L"open space") + L")") + L", flags " + std::to_wstring(A.desk.flags()));

    if (byUser) A.dropTime = 0;
    else {
        A.fixes.push_back(now);
        while (!A.fixes.empty() && now - A.fixes.front() > 60000) A.fixes.erase(A.fixes.begin());
        if (A.fixes.size() > 6) {                       // something else keeps moving them: do not fight forever
            A.pauseUntil = now + 60000; A.fixes.clear(); note(L"paused for a minute: something else keeps moving the icons");
            say(L"Another app keeps moving your icons. Trying again in a minute.", BAD); return;
        }
    }
    if (!dragged.empty() && box >= 0) {
        bool changed = false; std::wstring to = A.doneNames[box];
        for (int i : dragged) if (A.icons[i].group != to) { A.icons[i].group = to; A.chosen[A.icons[i].path] = to; changed = true; }
        if (changed) {
            std::wstring who = dragged.size() == 1 ? A.icons[dragged[0]].name + L" is" : count(dragged.size(), L"icon") + L" are";
            if (std::find(A.groups.begin(), A.groups.end(), to) == A.groups.end()) A.groups.push_back(to);
            if (organize(true)) say(who + L" now in " + to + L".", GOOD);
            return;
        }
    } else if (!dragged.empty()) {                      // dropped outside the boxes: leave it where the user put it
        for (int i : dragged) {
            POINT p{};
            if (off.size() > dragged.size() + 2 || !A.desk.position(A.icons[i], p)) p = A.desk.toView({ drop.x - A.desk.iconPx / 2, drop.y - A.desk.iconPx / 2 });
            A.target[A.icons[i].path] = p;
        }
    }
    A.desk.setFlags(FWF_AUTOARRANGE | FWF_SNAPTOGRID, 0);
    size_t missed = moveAndCheck(movesToTargets());
    A.desk.save();
    A.nextLook = GetTickCount64() + 300;
    note(L"put " + std::to_wstring(off.size()) + L" icons back, " + std::to_wstring(missed) + L" missed");
}

static void look() {
    ULONGLONG now = GetTickCount64();
    QUERY_USER_NOTIFICATION_STATE q;
    if (SUCCEEDED(SHQueryUserNotificationState(&q)) && q == QUNS_RUNNING_D3D_FULL_SCREEN) return;   // not during games
    int n = A.desk.count();
    if (n < 0) {                                        // Explorer was restarted: connect to the new one
        if (!A.desk.connect()) return;
        note(L"Windows Explorer was restarted"); readIcons(); A.dropTime = 0; A.nextLook = now + 1500; return;
    }
    RECT mon, wk; int dpi; readMonitor(mon, wk, dpi);
    bool other = !EqualRect(&mon, &A.doneMonitor) || !EqualRect(&wk, &A.doneWork) || n != (int)A.icons.size();
    std::vector<int> off; size_t sum = 0;
    if (!other) for (size_t i = 0; i < A.icons.size(); i++) {
        auto t = A.target.find(A.icons[i].path); POINT p{};
        if (t == A.target.end()) continue;
        if (!A.desk.position(A.icons[i], p)) { other = true; break; }           // renamed or gone
        if (abs(p.x - t->second.x) > 4 || abs(p.y - t->second.y) > 4) { off.push_back((int)i); sum = sum * 31 + (size_t)p.x * 7919 + (size_t)p.y + i; }
    }
    if (!other && A.keep && A.boxes && now > A.nextWall) {                      // a new wallpaper hides the boxes
        A.nextWall = now + 4000;
        std::wstring cur = readWallpaper(A.desk.monitor).path;
        if (!isOurs(cur) && cur != A.wall.path) { readWall(); if (boxesPossible()) other = true; }
    }
    if (other) {                                        // new, deleted or renamed icons, or a new screen size
        if (!A.keep) return;
        if (!A.changeSeen) { A.changeSeen = now; return; }
        if (now - A.changeSeen < 2500) return;          // wait until downloads and copies settle
        A.changeSeen = 0; organize(true); return;
    }
    A.changeSeen = 0;
    if (off.empty()) { A.lastMoved = 0; return; }
    if (sum != A.lastMoved) { A.lastMoved = sum; A.nextLook = now + 250; return; }   // still moving
    A.lastMoved = 0;
    handleMoved(off);
}

static void tick() {
    ULONGLONG now = GetTickCount64();
    bool down = (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000) != 0;
    if (A.wasDown && !down) { GetCursorPos(&A.dropAt); A.dropTime = now; A.nextLook = std::min(A.nextLook, now + 400); }
    A.wasDown = down;
    if (A.retryAt && now >= A.retryAt && !A.busy && !down) {                      // the desktop was not ready yet
        A.retryAt = 0; A.busy = true;
        if (!A.desk.connect()) note(L"desktop not ready"); else { A.ready = true; organize(true); }
        A.busy = false;
        if (!A.applied && ++A.retries < 60) A.retryAt = GetTickCount64() + 3000;
        return;
    }
    if (now < A.pauseUntil) return;
    if (!A.applied || A.busy || down || A.drag >= 0 || A.edge || (!A.keep && now > A.watchUntil) || now < A.nextLook) return;
    A.nextLook = now + (now - A.dropTime < 5000 || now < A.watchUntil ? 300 : 1200);
    A.busy = true;
    look();
#ifdef MOCK
    if (g_dropped) { g_dropped = false; A.dropAt = g_dropAt; A.dropTime = GetTickCount64(); }
#endif
    A.busy = false;
    if (IsWindowVisible(A.wnd)) { if (A.btn[5]) EnableWindow(A.btn[5], A.pack.fits && !A.icons.empty()); EnableWindow(A.btn[6], A.before.exists); }
}

// ------------------------------------------------------------ icon near the clock, start with Windows

static const wchar_t* RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static bool startsWithWindows() { return RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, L"IconOrganizer", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS; }
static void setStart(bool on) {
    if (!on) { if (startsWithWindows()) RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"IconOrganizer"); return; }
    wchar_t p[MAX_PATH], now[MAX_PATH + 20] = L""; GetModuleFileNameW(nullptr, p, MAX_PATH);
    std::wstring v = L"\"" + std::wstring(p) + L"\" /tray";                      // follows the file if it was moved
    DWORD cb = sizeof now;
    if (RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, L"IconOrganizer", RRF_RT_REG_SZ, nullptr, now, &cb) == ERROR_SUCCESS && v == now) return;
    RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"IconOrganizer", REG_SZ, v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
}
static void tray(bool on, const wchar_t* balloon = nullptr) {
    NOTIFYICONDATAW n{}; n.cbSize = sizeof n; n.hWnd = A.wnd; n.uID = 1;
    if (!on) { if (A.trayShown) Shell_NotifyIconW(NIM_DELETE, &n); A.trayShown = false; return; }
    n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | (balloon ? NIF_INFO : 0); n.uCallbackMessage = WM_TRAY;
    n.hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
    lstrcpynW(n.szTip, L"Icon Organizer", 64);
    if (balloon) { lstrcpynW(n.szInfoTitle, L"Icon Organizer is still running", 60); lstrcpynW(n.szInfo, balloon, 250); }
    Shell_NotifyIconW(A.trayShown ? NIM_MODIFY : NIM_ADD, &n); A.trayShown = true;
}
static void openWindow() { ShowWindow(A.wnd, IsIconic(A.wnd) ? SW_RESTORE : SW_SHOW); SetForegroundWindow(A.wnd); }
static void trayMenu() {
    HMENU m = CreatePopupMenu(); POINT p; GetCursorPos(&p);
    AppendMenuW(m, MF_STRING, MENU_OPEN, L"Open"); AppendMenuW(m, MF_STRING, MENU_NOW, L"Organize now");
    AppendMenuW(m, MF_STRING | (startsWithWindows() ? MF_CHECKED : 0), MENU_START, L"Start with Windows");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr); AppendMenuW(m, MF_STRING, MENU_EXIT, L"Exit");
    SetMenuDefaultItem(m, MENU_OPEN, FALSE); SetForegroundWindow(A.wnd);
    int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, A.wnd, nullptr); DestroyMenu(m);
    if (c == MENU_OPEN) openWindow();
    else if (c == MENU_NOW) SendMessageW(A.wnd, WM_COMMAND, ID_GO, 0);
    else if (c == MENU_START) { A.start = !startsWithWindows(); setStart(A.start); saveSettings(); }
    else if (c == MENU_EXIT) { note(L"closed from the menu near the clock"); DestroyWindow(A.wnd); }
}

// ------------------------------------------------------------ name box

static std::wstring g_text, g_title;
static INT_PTR CALLBACK nameProc(HWND d, UINT m, WPARAM w, LPARAM) {
    if (m == WM_INITDIALOG) {
        SetWindowTextW(d, g_title.c_str());
        SetDlgItemTextW(d, 10, g_text.c_str());
        SendDlgItemMessageW(d, 10, EM_LIMITTEXT, 40, 0);
        SendDlgItemMessageW(d, 10, EM_SETSEL, 0, -1);
        SetFocus(GetDlgItem(d, 10));
        return FALSE;
    }
    if (m == WM_COMMAND && LOWORD(w) == IDOK) {
        wchar_t b[64]; GetDlgItemTextW(d, 10, b, 64);
        g_text = b;
        for (auto& c : g_text) if (c == L'\t' || c == L'\n' || c == L'\r') c = L' ';
        StrTrimW(&g_text[0], L" "); g_text = g_text.c_str();
        EndDialog(d, g_text.empty() ? IDCANCEL : IDOK); return TRUE;
    }
    if (m == WM_COMMAND && LOWORD(w) == IDCANCEL) { EndDialog(d, IDCANCEL); return TRUE; }
    return FALSE;
}
static bool askName(const wchar_t* title, std::wstring& text) {
    g_title = title; g_text = text;
    if (DialogBoxW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(50), A.wnd, nameProc) != IDOK) return false;
    text = g_text; return true;
}

static void moveIcon(int icon, const std::wstring& group) {
    if (std::find(A.groups.begin(), A.groups.end(), group) == A.groups.end()) A.groups.push_back(group);
    A.icons[icon].group = group; A.chosen[A.icons[icon].path] = group;
    arrange(); saveSettings();
    say(A.icons[icon].name + L" is now in " + group + (A.applied ? L". Press Organize to update your desktop." : L"."), MUTED);
}
static void renameGroup(int g) {
    std::wstring old = A.groups[g], text = old;
    if (!askName(L"Rename group", text) || text == old) return;
    auto same = std::find(A.groups.begin(), A.groups.end(), text);
    if (same != A.groups.end()) { A.groups.erase(A.groups.begin() + g); A.shelves.clear(); } else A.groups[g] = text;
    for (auto& s : A.shelves) for (auto& n : s) if (n == old) n = text;
    for (auto& i : A.icons) if (i.group == old) { i.group = text; A.chosen[i.path] = text; }
    for (auto& c : A.chosen) if (c.second == old) c.second = text;
    arrange(); saveSettings(); InvalidateRect(A.wnd, nullptr, FALSE);
}

// ------------------------------------------------------------ hit testing (window -> screen pixels)

static POINT toScreen(POINT p) { return { (LONG)lround((p.x - A.view.left) / A.zoom), (LONG)lround((p.y - A.view.top) / A.zoom) }; }
static bool inBox(const Box& b, POINT p) { return p.x >= b.x && p.y >= b.y && p.x < b.x + b.w && p.y < b.y + b.h; }

static int boxAt(POINT p) { if (A.pack.fits) for (size_t i = 0; i < A.visible.size(); i++) if (inBox(A.pack.groups[i].box, p)) return (int)i; return -1; }
static int iconAt(POINT p) {
    if (!A.pack.fits) return -1;
    Metrics m = metrics();
    for (size_t g = 0; g < A.members.size(); g++) for (size_t j = 0; j < A.members[g].size(); j++) {
        Cell c = A.pack.groups[g].cells[j];
        if (inBox({ c.x, c.y, m.cellW, m.cellH - m.trim }, p)) return A.members[g][j];
    }
    return -1;
}
static int edgeAt(POINT p) {
    int t = (int)lround(S(7) / A.zoom); const Box& a = A.area;
    if (p.x < a.x - t || p.y < a.y - t || p.x > a.x + a.w + t || p.y > a.y + a.h + t) return 0;
    int e = 0;
    if (abs(p.x - a.x) <= t) e |= 1; else if (abs(p.x - a.x - a.w) <= t) e |= 2;
    if (abs(p.y - a.y) <= t) e |= 4; else if (abs(p.y - a.y - a.h) <= t) e |= 8;
    if (!e && iconAt(p) < 0) e = 16;
    return e;
}

// ------------------------------------------------------------ painting

static void text(Graphics& g, const std::wstring& s, RectF r, float px, Color c, bool strong = false, StringAlignment al = StringAlignmentNear) {
    Font f(strong ? titleFont() : bodyFont(), (REAL)S(px), FontStyleRegular, UnitPixel);
    StringFormat sf; sf.SetAlignment(al); sf.SetTrimming(StringTrimmingEllipsisWord);
    SolidBrush b(c); g.DrawString(s.c_str(), -1, &f, r, &sf, &b);
}

static void paintPreview(Graphics& g) {
    int W = A.view.right - A.view.left, H = A.view.bottom - A.view.top;
    if (W < 10 || H < 10) return;
    if (!A.shown || (int)A.shown->GetWidth() != W || (int)A.shown->GetHeight() != H) {
        A.shown = paintWallpaper(A.picture, A.wall, W, H, A.zoom);
        A.shownBlur = blurred(A.shown);
    }
    Bitmap scene(W, H, PixelFormat32bppPARGB);
    Graphics s(&scene);
    s.DrawImage(A.shown.get(), 0, 0, W, H);
    s.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    s.SetSmoothingMode(SmoothingModeAntiAlias);
    s.SetTextRenderingHint(TextRenderingHintAntiAlias);
    double k = A.zoom; float u = (float)(U() * k);
    Metrics m = metrics();
    bool filled = A.boxes && boxesPossible();
    if (A.pack.fits) {
        Font f(bodyFont(), 12 * u, FontStyleRegular, UnitPixel);
        StringFormat sf; sf.SetAlignment(StringAlignmentCenter); sf.SetTrimming(StringTrimmingEllipsisCharacter); sf.SetFormatFlags(StringFormatFlagsLineLimit);
        SolidBrush white(Color(255, 255, 255, 255)), dark(Color(190, 0, 0, 0)), hot(Color(70, 255, 255, 255));
        for (size_t b = 0; b < A.visible.size(); b++) {
            paintBox(s, rf(A.pack.groups[b].box, k), A.groups[A.visible[b]], (float)(m.header * k), u, A.shownBlur.get(), filled, A.drag >= 0 && A.dropBox == (int)b);
            for (size_t j = 0; j < A.members[b].size(); j++) {
                int id = A.members[b][j]; Icon& ic = A.icons[id]; Cell c = A.pack.groups[b].cells[j];
                double sz = A.desk.iconPx * k, x = c.x * k + (m.cellW * k - sz) / 2, y = c.y * k + 2 * u;
                if (id == A.hover && A.drag < 0) { GraphicsPath p; roundPath(p, RectF((REAL)(c.x * k + u), (REAL)(c.y * k), (REAL)(m.cellW * k - 2 * u), (REAL)((m.cellH - m.trim) * k)), 4 * u); s.FillPath(&hot, &p); }
                if (id == A.drag) continue;
                if (ic.image) s.DrawImage(ic.image.get(), RectF((REAL)x, (REAL)y, (REAL)sz, (REAL)sz));
                RectF tr((REAL)(c.x * k), (REAL)(y + sz + 3 * u), (REAL)(m.cellW * k), 36 * u), sh = tr; sh.Offset(0.8f * u, 0.8f * u);
                s.DrawString(ic.name.c_str(), -1, &f, sh, &sf, &dark);
                s.DrawString(ic.name.c_str(), -1, &f, tr, &sf, &white);
            }
        }
    }
    Pen frame(A.pack.fits ? AMBER : BAD, (REAL)S(1.5)); frame.SetDashStyle(DashStyleDash);
    RectF fr = rf(A.area, k); fr.Inflate((REAL)S(3), (REAL)S(3));
    s.DrawRectangle(&frame, fr);
    SolidBrush knob(A.pack.fits ? AMBER : BAD);
    for (int i = 0; i < 9; i++) if (i != 4) {
        REAL kx = fr.X + fr.Width * (i % 3) / 2, ky = fr.Y + fr.Height * (i / 3) / 2, q = (REAL)S(3.5);
        s.FillEllipse(&knob, kx - q, ky - q, 2 * q, 2 * q);
    }
    int px = A.mouse.x - A.view.left, py = A.mouse.y - A.view.top;
    if (A.drag >= 0 && A.icons[A.drag].image) { REAL z = (REAL)S(34); s.DrawImage(A.icons[A.drag].image.get(), RectF(px - z / 2, py - z / 2, z, z)); }
    else if (A.hover >= 0) {
        Font f(bodyFont(), (REAL)S(13), FontStyleRegular, UnitPixel); RectF bb;
        const std::wstring& n = A.icons[A.hover].name;
        s.MeasureString(n.c_str(), -1, &f, PointF(0, 0), &bb);
        RectF pill((REAL)px + S(14), (REAL)py + S(16), bb.Width + S(10), bb.Height + S(6));
        if (pill.X + pill.Width > W) pill.X = W - pill.Width - S(4);
        if (pill.Y + pill.Height > H) pill.Y = (REAL)py - pill.Height - S(6);
        GraphicsPath p; roundPath(p, pill, (REAL)S(5)); SolidBrush bg(Color(240, 27, 26, 34)), ink(INK); s.FillPath(&bg, &p);
        s.DrawString(n.c_str(), -1, &f, PointF(pill.X + S(5), pill.Y + S(3)), &ink);
    }
    g.DrawImage(&scene, (INT)A.view.left, (INT)A.view.top, W, H);
}

static void paint(HDC out) {
    RECT rc; GetClientRect(A.wnd, &rc);
    HDC dc = CreateCompatibleDC(out); HBITMAP bm = CreateCompatibleBitmap(out, rc.right, rc.bottom); HGDIOBJ old = SelectObject(dc, bm);
    {
        Graphics g(dc);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        g.Clear(PAPER);
        int pw = S(270); REAL x = (REAL)rc.right - pw + S(20), w = (REAL)pw - S(40);
        SolidBrush panel(PANEL); g.FillRectangle(&panel, rc.right - pw, 0, pw, (int)rc.bottom);
        if (A.ready) paintPreview(g);
        text(g, A.ready ? count(A.icons.size(), L"icon") + L" in " + count(A.visible.size(), L"group") : L"Desktop not found", RectF(x, (REAL)S(18), w, (REAL)S(26)), 17, INK, true);
        text(g, L"Wrong group? Drag the icon to another box, or right-click it. Double-click a box title to rename it.", RectF(x, (REAL)S(46), w, (REAL)S(70)), 13, MUTED);
        text(g, L"Where the icons go", RectF(x, (REAL)S(120), w, (REAL)S(22)), 14, INK, true);
        text(g, L"Or drag the dashed frame.", RectF(x, (REAL)S(216), w, (REAL)S(22)), 13, MUTED);
        text(g, boxesPossible() ? L"Uses a copy of your wallpaper. The original is kept."
                                : L"Not available with a slideshow, Spotlight or this picture type.", RectF(x, (REAL)S(280), w, (REAL)S(42)), 13, MUTED);
        text(g, L"Puts them back if Windows moves them, also after a restart. Runs near the clock, even when this window is closed.", RectF(x, (REAL)S(360), w, (REAL)S(76)), 13, MUTED);
        std::wstring st = !A.ready ? L"Restart Windows Explorer, then open this app again."
                        : !A.pack.fits ? L"The frame is too small for all icons. Make it bigger." : A.status;
        text(g, st, RectF(x, (REAL)rc.bottom - S(172), w, (REAL)S(62)), 13, A.ready && A.pack.fits ? A.statusColor : BAD);
    }
    BitBlt(out, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old); DeleteObject(bm); DeleteDC(dc);
}

static void paintButton(DRAWITEMSTRUCT* d) {
    int id = (int)d->CtlID; RECT r = d->rcItem;
    HDC dc = CreateCompatibleDC(d->hDC); HBITMAP bm = CreateCompatibleBitmap(d->hDC, r.right, r.bottom); HGDIOBJ old = SelectObject(dc, bm);
    {
        Graphics g(dc); g.Clear(PANEL); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        bool off = d->itemState & ODS_DISABLED, down = d->itemState & ODS_SELECTED, focus = (d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT);
        wchar_t s[80]; GetWindowTextW(d->hwndItem, s, 80);
        RectF b(1.0f, 1.0f, (REAL)r.right - 2, (REAL)r.bottom - 2);
        Color ink = off ? Color(255, 110, 108, 120) : INK;
        StringFormat sf; sf.SetLineAlignment(StringAlignmentCenter);
        Font f(id == ID_GO ? titleFont() : bodyFont(), (REAL)S(id == ID_GO ? 15 : 14), FontStyleRegular, UnitPixel);
        GraphicsPath p; roundPath(p, b, (REAL)S(6));
        if (id == ID_BOXES || id == ID_KEEP) {
            bool on = (id == ID_BOXES ? A.boxes : A.keep) && !off; REAL q = (REAL)S(18), y = (r.bottom - q) / 2;
            GraphicsPath c; roundPath(c, RectF(1, y, q, q), (REAL)S(4));
            SolidBrush fill(on ? AMBER : PANEL); g.FillPath(&fill, &c); Pen pen(on ? AMBER : MUTED, (REAL)S(1.5)); g.DrawPath(&pen, &c);
            if (on) { Pen t(PAPER, (REAL)S(2)); PointF v[3] = { { 1 + q * .24f, y + q * .52f }, { 1 + q * .43f, y + q * .71f }, { 1 + q * .78f, y + q * .3f } }; g.DrawLines(&t, v, 3); }
            SolidBrush tb(ink); g.DrawString(s, -1, &f, RectF(q + S(8), 0, b.Width - q - S(8), (REAL)r.bottom), &sf, &tb);
        } else {
            bool on = id == A.preset; sf.SetAlignment(StringAlignmentCenter);
            if (id == ID_GO) { SolidBrush fill(off ? LINE : down ? Color(255, 222, 152, 40) : AMBER); g.FillPath(&fill, &p); if (!off) ink = PAPER; }
            else { if (on || down) { SolidBrush fill(on ? Color(255, 74, 62, 44) : LINE); g.FillPath(&fill, &p); } Pen pen(on ? AMBER : LINE, (REAL)S(1.2)); g.DrawPath(&pen, &p); }
            SolidBrush tb(ink); g.DrawString(s, -1, &f, RectF(0, 0, (REAL)r.right, (REAL)r.bottom), &sf, &tb);
        }
        if (focus) { RectF i = b; i.Inflate(-(REAL)S(2.5), -(REAL)S(2.5)); GraphicsPath q; roundPath(q, i, (REAL)S(4)); Pen pen(id == ID_GO ? PAPER : INK, 1); pen.SetDashStyle(DashStyleDot); g.DrawPath(&pen, &q); }
    }
    BitBlt(d->hDC, 0, 0, r.right, r.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old); DeleteObject(bm); DeleteDC(dc);
}

// ------------------------------------------------------------ window

static void place() {
    RECT rc; GetClientRect(A.wnd, &rc);
    int pw = S(270), x = rc.right - pw + S(20), w = pw - S(40), half = (w - S(8)) / 2;
    auto put = [&](int i, int bx, int by, int bw, int bh) { MoveWindow(A.btn[i], bx, by, bw, bh, TRUE); };
    put(0, x, S(144), half, S(30)); put(1, x + half + S(8), S(144), half, S(30));
    put(2, x, S(180), half, S(30)); put(3, x + half + S(8), S(180), half, S(30));
    put(4, x, S(250), w, S(28)); put(7, x, S(330), w, S(28));
    put(5, x, rc.bottom - S(106), w, S(42)); put(6, x, rc.bottom - S(54), w, S(34));
    if (!A.ready) return;
    int W = A.desk.monitor.right - A.desk.monitor.left, H = A.desk.monitor.bottom - A.desk.monitor.top;
    int aw = rc.right - pw - S(40), ah = rc.bottom - S(40);
    A.zoom = std::max(0.02, std::min((double)aw / W, (double)ah / H));
    int vw = (int)(W * A.zoom), vh = (int)(H * A.zoom);
    A.view = { S(20) + (aw - vw) / 2, S(20) + (ah - vh) / 2, 0, 0 };
    A.view.right = A.view.left + vw; A.view.bottom = A.view.top + vh;
    A.shown = nullptr;
}

static void iconMenu(int icon, POINT at) {
    HMENU m = CreatePopupMenu();
    for (size_t g = 0; g < A.groups.size(); g++) {
        std::wstring t = A.groups[g]; for (size_t p = 0; (p = t.find(L'&', p)) != std::wstring::npos; p += 2) t.insert(p, 1, L'&');
        AppendMenuW(m, MF_STRING | (A.icons[icon].group == A.groups[g] ? MF_CHECKED : 0), MENU_GROUP + g, (L"Move to " + t).c_str());
    }
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr); AppendMenuW(m, MF_STRING, MENU_NEW, L"New group...");
    int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, 0, A.wnd, nullptr);
    DestroyMenu(m);
    if (c >= MENU_GROUP) moveIcon(icon, A.groups[c - MENU_GROUP]);
    else if (c == MENU_NEW) { std::wstring t; if (askName(L"New group", t)) moveIcon(icon, t); }
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); paint(dc); EndPaint(h, &ps); return 0; }
    case WM_DRAWITEM: paintButton((DRAWITEMSTRUCT*)l); return TRUE;
    case WM_SIZE: if (w != SIZE_MINIMIZED && A.btn[0]) { place(); InvalidateRect(h, nullptr, FALSE); } return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO*)l)->ptMinTrackSize = { S(820), S(640) }; return 0;
    case WM_DPICHANGED: {
        A.dpi = HIWORD(w); RECT* r = (RECT*)l;
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        place(); InvalidateRect(h, nullptr, FALSE); return 0;
    }
    case WM_ACTIVATE:                                   // pick up icons and wallpapers changed while we were in the back
        if (LOWORD(w) != WA_INACTIVE && A.ready && !A.busy && A.drag < 0 && !A.applied) {
            A.busy = true;
            readMonitor(A.desk.monitor, A.desk.work, A.desk.dpi);
            readIcons();
            std::wstring cur = readWallpaper(A.desk.monitor).path;
            if (!isOurs(cur) && cur != A.wall.path) readWall();
            A.busy = false;
            arrange(); place(); InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (id >= ID_LEFT && id <= ID_BOTTOM) { A.preset = id; A.shelves.clear(); arrange(); saveSettings(); A.status.clear(); InvalidateRect(h, nullptr, FALSE); for (auto b : A.btn) InvalidateRect(b, nullptr, FALSE); }
        else if (id == ID_BOXES) { A.boxes = !A.boxes; saveSettings(); InvalidateRect(h, nullptr, FALSE); InvalidateRect(A.btn[4], nullptr, FALSE); }
        else if (id == ID_KEEP) { A.keep = !A.keep; setStart(A.keep && A.start && A.before.exists); saveSettings(); note(A.keep ? L"keep on" : L"keep off"); InvalidateRect(A.btn[7], nullptr, FALSE); }
        else if ((id == ID_GO || id == ID_BACK) && !A.busy) {
            A.busy = true; HCURSOR c = SetCursor(LoadCursor(nullptr, IDC_WAIT));
            if (id == ID_GO) { A.fixes.clear(); A.pauseUntil = 0; organize(false); } else putBack();
            A.busy = false; arrange(); SetCursor(c); InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT p{ GET_X_LPARAM(l), GET_Y_LPARAM(l) }; A.press = A.mouse = p;
        if (!A.ready || !PtInRect(&A.view, p)) return 0;
        POINT s = toScreen(p); A.edge = edgeAt(s); A.areaStart = A.area;
        if (!(A.edge & 15)) { int i = iconAt(s); if (i >= 0) { A.drag = i; A.dropBox = boxAt(s); A.edge = 0; } }
        SetCapture(h); InvalidateRect(h, &A.view, FALSE); return 0;
    }
    case WM_MOUSEMOVE: {
        POINT p{ GET_X_LPARAM(l), GET_Y_LPARAM(l) }; A.mouse = p;
        if (!A.ready) return 0;
        POINT s = toScreen(p);
        if (A.drag >= 0) { A.dropBox = boxAt(s); InvalidateRect(h, &A.view, FALSE); }
        else if (A.edge && GetCapture() == h) {
            int dx = (int)((p.x - A.press.x) / A.zoom), dy = (int)((p.y - A.press.y) / A.zoom);
            if (!dx && !dy) return 0;
            Box a = A.areaStart, wa = workArea(); Metrics mt = metrics(); int mw = mt.cellW + 2 * mt.pad, mh = mt.header + mt.cellH;
            if (A.edge & 16) { a.x += dx; a.y += dy; }
            if (A.edge & 1) { int r = a.x + a.w; a.x = std::clamp(a.x + dx, wa.x, r - mw); a.w = r - a.x; }
            if (A.edge & 2) a.w = std::clamp(a.w + dx, mw, wa.x + wa.w - a.x);
            if (A.edge & 4) { int b = a.y + a.h; a.y = std::clamp(a.y + dy, wa.y, b - mh); a.h = b - a.y; }
            if (A.edge & 8) a.h = std::clamp(a.h + dy, mh, wa.y + wa.h - a.y);
            if (A.preset) { A.preset = 0; for (int i = 0; i < 4; i++) InvalidateRect(A.btn[i], nullptr, FALSE); }
            A.area = a; A.shelves.clear(); arrange(); InvalidateRect(h, nullptr, FALSE);
        } else {
            int hv = PtInRect(&A.view, p) ? iconAt(s) : -1;
            if (hv != A.hover || hv >= 0) { A.hover = hv; InvalidateRect(h, &A.view, FALSE); }
            TRACKMOUSEEVENT t{ sizeof t, TME_LEAVE, h, 0 }; TrackMouseEvent(&t);
        }
        return 0;
    }
    case WM_MOUSELEAVE: if (A.hover >= 0) { A.hover = -1; InvalidateRect(h, &A.view, FALSE); } return 0;
    case WM_LBUTTONUP: {
        int icon = A.drag, box = A.dropBox; bool framed = A.edge != 0;
        A.drag = -1; A.dropBox = -1; A.edge = 0; ReleaseCapture();
        if (icon >= 0 && box >= 0 && A.icons[icon].group != A.groups[A.visible[box]]) moveIcon(icon, A.groups[A.visible[box]]);
        else if (framed) saveSettings();
        InvalidateRect(h, nullptr, FALSE); return 0;
    }
    case WM_CAPTURECHANGED: A.drag = -1; A.dropBox = -1; A.edge = 0; return 0;
    case WM_LBUTTONDBLCLK: case WM_RBUTTONUP: {
        POINT p{ GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        if (!A.ready || !PtInRect(&A.view, p)) return 0;
        POINT s = toScreen(p); int i = iconAt(s), b = boxAt(s);
        ClientToScreen(h, &p); A.hover = -1;
        if (m == WM_RBUTTONUP && i >= 0) iconMenu(i, p);
        else if (i < 0 && b >= 0) renameGroup(A.visible[b]);
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT && (HWND)w == h && A.ready && !A.busy) {
            POINT p; GetCursorPos(&p); ScreenToClient(h, &p); LPCWSTR c = IDC_ARROW;
            if (PtInRect(&A.view, p)) {
                POINT s = toScreen(p); int e = edgeAt(s);
                if ((e & 5) == 5 || (e & 10) == 10) c = IDC_SIZENWSE; else if ((e & 9) == 9 || (e & 6) == 6) c = IDC_SIZENESW;
                else if (e & 3) c = IDC_SIZEWE; else if (e & 12) c = IDC_SIZENS; else if (iconAt(s) >= 0) c = IDC_HAND; else if (e & 16) c = IDC_SIZEALL;
            }
            SetCursor(LoadCursorW(nullptr, c)); return TRUE;
        }
        break;
    case WM_TIMER: if (w == TIMER) tick(); return 0;
    case WM_TRAY:
        if (LOWORD(l) == WM_RBUTTONUP) trayMenu(); else if (LOWORD(l) == WM_LBUTTONUP) openWindow();
        return 0;
    case WM_CLOSE:                                      // keep working in the background when asked to
        if (A.keep && A.applied) {
            tray(true, A.told ? nullptr : L"It keeps your icons in place. To stop it, right-click its icon near the clock and choose Exit."); A.told = true;
            note(L"window closed, still running near the clock"); ShowWindow(h, SW_HIDE); return 0;
        }
        note(L"closed");
        break;
    case WM_LEAVE: note(L"closed: a newer version was opened"); DestroyWindow(h); return 0;
    case WM_ENDSESSION: if (w) note(L"Windows is shutting down"); return 0;
    case WM_POWERBROADCAST: if (w == PBT_APMRESUMEAUTOMATIC) { note(L"woke up from sleep"); A.nextLook = GetTickCount64() + 2000; } return TRUE;
    case WM_DESTROY: RemovePropW(h, VERSION_PROP); KillTimer(h, TIMER); tray(false); PostQuitMessage(0); return 0;
    }
    if (m == A.taskbarMsg && m && A.trayShown) { A.trayShown = false; tray(true); return 0; }   // Explorer came back
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR args, int show) {
    bool background = wcsstr(args, L"/tray") != nullptr;             // started with Windows
    HANDLE one = CreateMutexW(nullptr, FALSE, L"IconOrganizer.One");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND o = FindWindowW(L"IconOrganizer", nullptr);
        if (o && (INT_PTR)GetPropW(o, VERSION_PROP) < VERSION) {        // an older version is running: take over
            DWORD_PTR r;
            SendMessageTimeoutW(o, GetPropW(o, VERSION_PROP) ? (UINT)WM_LEAVE : (UINT)WM_DESTROY, 0, 0, SMTO_ABORTIFHUNG, 3000, &r);
            for (int i = 0; i < 50; i++) {              // wait until it is gone
                CloseHandle(one); Sleep(100); SetLastError(0);
                one = CreateMutexW(nullptr, FALSE, L"IconOrganizer.One");
                if (GetLastError() != ERROR_ALREADY_EXISTS) break;
            }
        } else {
            if (o && !background) { ShowWindow(o, IsIconic(o) ? SW_RESTORE : SW_SHOW); SetForegroundWindow(o); }
            return 0;
        }
    }
    if (FAILED(OleInitialize(nullptr))) return 1;
    GdiplusStartupInput gi; ULONG_PTR tok; GdiplusStartup(&tok, &gi, nullptr);

    A.ready = A.desk.connect();
    for (int i = 0; background && !A.ready && i < 120; i++) { Sleep(1000); A.ready = A.desk.connect(); }
    if (!A.ready) readMonitor(A.desk.monitor, A.desk.work, A.desk.dpi);
    A.dpi = A.desk.dpi;
    A.before.load(); loadSettings();
    if (A.ready) { readIcons(); readWall(); }

    WNDCLASSEXW wc{}; wc.cbSize = sizeof wc; wc.style = CS_DBLCLKS; wc.lpfnWndProc = proc; wc.hInstance = inst; wc.lpszClassName = L"IconOrganizer";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)); wc.hIconSm = wc.hIcon;
    RegisterClassExW(&wc);
    RECT wk = A.desk.work; int ww = wk.right - wk.left, wh = wk.bottom - wk.top;
    int cx = std::min(S(1180), (int)(ww * 0.94)), cy = std::min(S(700), (int)(wh * 0.94));
    A.wnd = CreateWindowExW(0, L"IconOrganizer", L"Icon Organizer", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            wk.left + (ww - cx) / 2, wk.top + (wh - cy) / 2, cx, cy, nullptr, nullptr, inst, nullptr);
    BOOL darkBar = TRUE; DwmSetWindowAttribute(A.wnd, 20, &darkBar, sizeof darkBar);
    const struct { int id; const wchar_t* t; } bs[8] = { { ID_LEFT, L"Left" }, { ID_RIGHT, L"Right" }, { ID_TOP, L"Top" }, { ID_BOTTOM, L"Bottom" },
        { ID_BOXES, L"Draw boxes on the wallpaper" }, { ID_GO, L"Organize my desktop" }, { ID_BACK, L"Put it back how it was" }, { ID_KEEP, L"Keep icons in place" } };
    for (int i = 0; i < 8; i++)
        A.btn[i] = CreateWindowExW(0, L"BUTTON", bs[i].t, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 10, 10, A.wnd, (HMENU)(INT_PTR)bs[i].id, inst, nullptr);
    EnableWindow(A.btn[4], A.ready && boxesPossible());
    if (A.ready) arrange(); else { EnableWindow(A.btn[5], FALSE); EnableWindow(A.btn[6], FALSE); }
    A.status = A.before.exists ? L"Press Organize to tidy your desktop again." : L"Only icon positions change. Your files stay where they are.";
    place();
    A.taskbarMsg = RegisterWindowMessageW(L"TaskbarCreated");
    SetPropW(A.wnd, VERSION_PROP, (HANDLE)(INT_PTR)VERSION);
    note(L"started 1.2" + std::wstring(background ? L" with Windows" : L"") + L", " + std::to_wstring(A.icons.size()) + L" icons");
    bool again = A.keep && A.before.exists;             // the desktop was organized before: put it right by itself
    if (background && !again) return 0;
    if (background) { A.told = true; tray(true); } else { ShowWindow(A.wnd, show); UpdateWindow(A.wnd); }
    if (again) { A.retryAt = GetTickCount64() + (background ? 1500 : 300); say(L"Icons are kept in place.", MUTED); }
    SetTimer(A.wnd, TIMER, 80, nullptr);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) if (!IsDialogMessageW(A.wnd, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return 0;                                           // Windows frees the rest
}
