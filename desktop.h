// Talks to the Windows desktop: reads icons, moves them, reads and sets the wallpaper.
// It only changes positions and the wallpaper. It never moves, renames or deletes files.
#pragma once
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <exdisp.h>
#include <servprov.h>
#include <commoncontrols.h>
#include <memory>
#include <string>
#include <vector>
#include <map>
#include "rules.h"

// missing from some MinGW libraries
static const GUID kImageList = { 0x46EB5926, 0x582E, 0x4017, { 0x9F, 0xDF, 0xE8, 0x99, 0x8D, 0xAA, 0x09, 0x50 } };

template <class T> struct Com {                         // tiny smart pointer for COM objects
    T* p = nullptr;
    Com() {}
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { reset(); }
    void reset() { if (p) { p->Release(); p = nullptr; } }
    T** out() { reset(); return &p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

struct Icon {
    std::wstring name, path;
    std::wstring group;
    POINT pos{};                                        // in desktop-view coordinates
    std::shared_ptr<ITEMIDLIST> pidl;
    std::shared_ptr<Gdiplus::Bitmap> image;
};

inline std::shared_ptr<Gdiplus::Bitmap> bitmapFromIcon(HICON h) {
    ICONINFO ii{};
    if (!h || !GetIconInfo(h, &ii)) return nullptr;
    std::shared_ptr<Gdiplus::Bitmap> out;
    BITMAP bm{};
    if (ii.hbmColor && GetObjectW(ii.hbmColor, sizeof bm, &bm)) {
        int w = bm.bmWidth, ht = bm.bmHeight;
        BITMAPINFO bi{};
        bi.bmiHeader = { sizeof(BITMAPINFOHEADER), w, -ht, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
        std::vector<DWORD> px(w * ht), mask(w * ht);
        HDC dc = GetDC(nullptr);
        GetDIBits(dc, ii.hbmColor, 0, ht, px.data(), &bi, DIB_RGB_COLORS);
        bool alpha = false;
        for (DWORD v : px) if (v >> 24) { alpha = true; break; }
        if (!alpha) {
            GetDIBits(dc, ii.hbmMask, 0, ht, mask.data(), &bi, DIB_RGB_COLORS);
            for (size_t i = 0; i < px.size(); i++) px[i] = (mask[i] & 0xFFFFFF) ? 0 : (px[i] | 0xFF000000);
        }
        ReleaseDC(nullptr, dc);
        out = std::make_shared<Gdiplus::Bitmap>(w, ht, PixelFormat32bppARGB);
        Gdiplus::BitmapData d;
        Gdiplus::Rect r(0, 0, w, ht);
        if (out->LockBits(&r, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &d) == Gdiplus::Ok) {
            for (int y = 0; y < ht; y++) memcpy((BYTE*)d.Scan0 + y * d.Stride, &px[y * w], w * 4);
            out->UnlockBits(&d);
        }
    }
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    if (ii.hbmMask) DeleteObject(ii.hbmMask);
    return out;
}

class Desktop {
public:
    int cellW = 76, cellH = 84, iconPx = 32;            // real sizes, in pixels
    RECT monitor{}, work{};                             // main screen, and the part not covered by the taskbar
    int dpi = 96;

    bool connect();
    std::vector<Icon> icons();
    void place(const std::vector<std::pair<const Icon*, POINT>>& moves);
    bool position(const Icon& i, POINT& p);
    DWORD flags();
    int count();                                        // -1 when Windows Explorer was restarted
    bool selected(const Icon& i);
    void setFlags(DWORD mask, DWORD value);
    void save();
    POINT toView(POINT onMonitor) const { return { onMonitor.x + monitor.left - origin.x, onMonitor.y + monitor.top - origin.y }; }
    void measure(const std::vector<Icon>& list);

private:
    POINT origin{};                                     // screen position of the desktop view's 0,0
    Com<IShellView> shell;
    Com<IFolderView2> view;
    Com<IShellFolder> folder;
};

inline void readMonitor(RECT& monitor, RECT& work, int& dpi) {
    POINT zero{ 0, 0 };
    HMONITOR h = MonitorFromPoint(zero, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{}; mi.cbSize = sizeof mi;
    GetMonitorInfoW(h, &mi);
    monitor = mi.rcMonitor; work = mi.rcWork;
    dpi = GetDpiForSystem();
    typedef HRESULT(WINAPI * Fn)(HMONITOR, int, UINT*, UINT*);
    if (HMODULE m = LoadLibraryW(L"shcore.dll")) {
        UINT x = 0, y = 0;
        if (auto f = (Fn)(void*)GetProcAddress(m, "GetDpiForMonitor")) if (SUCCEEDED(f(h, 0, &x, &y)) && x) dpi = (int)x;
    }
}

#ifdef MOCK
#include "tests/mock_desktop.h"
#else

inline bool Desktop::connect() {
    readMonitor(monitor, work, dpi);
    Com<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_IShellWindows, (void**)windows.out()))) return false;
    VARIANT loc, none; VariantInit(&loc); VariantInit(&none);
    loc.vt = VT_I4; loc.lVal = CSIDL_DESKTOP;
    long hwnd = 0;
    Com<IDispatch> disp;
    if (windows->FindWindowSW(&loc, &none, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH, disp.out()) != S_OK || !disp) return false;
    Com<IServiceProvider> sp;
    Com<IShellBrowser> browser;
    if (FAILED(disp->QueryInterface(IID_IServiceProvider, (void**)sp.out()))) return false;
    if (FAILED(sp->QueryService(SID_STopLevelBrowser, IID_IShellBrowser, (void**)browser.out()))) return false;
    if (FAILED(browser->QueryActiveShellView(shell.out()))) return false;
    if (FAILED(shell->QueryInterface(IID_IFolderView2, (void**)view.out()))) return false;
    if (FAILED(view->GetFolder(IID_IShellFolder, (void**)folder.out()))) return false;

    HWND defView = nullptr;
    shell->GetWindow(&defView);
    HWND list = defView ? FindWindowExW(defView, nullptr, L"SysListView32", nullptr) : nullptr;
    origin = { GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN) };
    if (list || defView) { POINT o{ 0, 0 }; if (ClientToScreen(list ? list : defView, &o)) origin = o; }
    return true;
}

inline int Desktop::count() { int n = 0; return view && SUCCEEDED(view->ItemCount(SVGIO_ALLVIEW, &n)) ? n : -1; }
inline bool Desktop::selected(const Icon& i) {
    DWORD s = 0;
    return SUCCEEDED(view->GetSelectionState((PCUITEMID_CHILD)i.pidl.get(), &s)) && (s & SVSI_SELECT);
}
inline DWORD Desktop::flags() { DWORD f = 0; view->GetCurrentFolderFlags(&f); return f; }
inline void Desktop::setFlags(DWORD mask, DWORD value) { view->SetCurrentFolderFlags(mask, value); }
inline void Desktop::save() { shell->SaveViewState(); }

inline bool Desktop::position(const Icon& i, POINT& p) {
    return SUCCEEDED(view->GetItemPosition((PCUITEMID_CHILD)i.pidl.get(), &p));
}

inline void Desktop::place(const std::vector<std::pair<const Icon*, POINT>>& moves) {
    for (auto& m : moves) {
        PCUITEMID_CHILD id = (PCUITEMID_CHILD)m.first->pidl.get();
        POINT p = m.second;
        view->SelectAndPositionItems(1, &id, &p, SVSI_POSITIONITEM);
    }
}

inline std::wstring shortcutTarget(const std::wstring& path) {
    std::wstring low = lower(path);
    wchar_t buf[2048] = L"";
    if (low.size() > 4 && low.compare(low.size() - 4, 4, L".url") == 0) {
        GetPrivateProfileStringW(L"InternetShortcut", L"URL", L"", buf, 2048, path.c_str());
        return buf;
    }
    if (low.size() > 4 && low.compare(low.size() - 4, 4, L".lnk") == 0) {
        Com<IShellLinkW> link; Com<IPersistFile> file;
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)link.out())) &&
            SUCCEEDED(link->QueryInterface(IID_IPersistFile, (void**)file.out())) &&
            SUCCEEDED(file->Load(path.c_str(), STGM_READ))) {
            link->GetPath(buf, 2048, nullptr, 0);
            return buf;
        }
    }
    return L"";
}

inline std::vector<Icon> Desktop::icons() {
    std::vector<Icon> list;
    int n = 0;
    if (view) view->ItemCount(SVGIO_ALLVIEW, &n);
    Com<IImageList> images;
    SHGetImageList(SHIL_EXTRALARGE, kImageList, (void**)images.out());
    for (int i = 0; i < n; i++) {
        PITEMID_CHILD id = nullptr;
        if (FAILED(view->Item(i, &id)) || !id) continue;
        Icon ic;
        ic.pidl.reset((ITEMIDLIST*)id, [](ITEMIDLIST* p) { CoTaskMemFree(p); });
        PCUITEMID_CHILD cid = id;
        STRRET sr; wchar_t buf[2048];
        if (SUCCEEDED(folder->GetDisplayNameOf(cid, SHGDN_NORMAL, &sr)) && SUCCEEDED(StrRetToBufW(&sr, cid, buf, 2048))) ic.name = buf;
        if (SUCCEEDED(folder->GetDisplayNameOf(cid, SHGDN_FORPARSING, &sr)) && SUCCEEDED(StrRetToBufW(&sr, cid, buf, 2048))) ic.path = buf;
        view->GetItemPosition(cid, &ic.pos);

        SFGAOF at = SFGAO_FOLDER | SFGAO_STREAM;
        bool isFolder = SUCCEEDED(folder->GetAttributesOf(1, &cid, &at)) && (at & SFGAO_FOLDER) && !(at & SFGAO_STREAM);
        std::wstring target = shortcutTarget(ic.path);
        if (!isFolder && !target.empty() && target.find(L"://") == std::wstring::npos) {
            DWORD a = GetFileAttributesW(target.c_str());
            isFolder = a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
        }
        ic.group = classify(ic.name, ic.path, target, isFolder);

        SHFILEINFOW fi{};
        // a desktop item's id is also its full id, because the desktop is the top of the tree
        if (SHGetFileInfoW((LPCWSTR)ic.pidl.get(), 0, &fi, sizeof fi, SHGFI_PIDL | SHGFI_SYSICONINDEX) && images) {
            HICON h = nullptr;
            if (SUCCEEDED(images->GetIcon(fi.iIcon, ILD_TRANSPARENT, &h)) && h) { ic.image = bitmapFromIcon(h); DestroyIcon(h); }
        }
        list.push_back(std::move(ic));
    }
    measure(list);
    return list;
}
#endif

// Works out the real cell and icon size. Windows can report the icon size before or after display scaling,
// so compare both with where the icons sit inside their grid cell.
inline void Desktop::measure(const std::vector<Icon>& list) {
#ifndef MOCK
    POINT s{};
    if (SUCCEEDED(view->GetSpacing(&s)) && s.x > 20 && s.y > 20) { cellW = s.x; cellH = s.y; }
    FOLDERVIEWMODE mode; int size = 0;
    if (FAILED(view->GetViewModeAndIconSize(&mode, &size)) || size <= 0) size = 48;
    int scaled = MulDiv(size, dpi, 96);
    iconPx = scaled < cellW ? scaled : size;
    if (scaled != size && scaled < cellW && !list.empty()) {
        POINT zero = toView({ work.left - monitor.left, work.top - monitor.top });
        std::map<int, int> votes; int best = 0, off = -1;
        for (auto& i : list) { int o = ((i.pos.x - zero.x) % cellW + cellW) % cellW; if (++votes[o] > best) { best = votes[o]; off = o; } }
        if (best * 2 > (int)list.size()) {
            int a = abs(off - (cellW - scaled) / 2), b = abs(off - (cellW - size) / 2);
            iconPx = b < a ? size : scaled;
        }
    }
#else
    (void)list;
#endif
}

// ---------------------------------------------------------------- wallpaper

struct Wallpaper {
    std::wstring path;                                  // empty = plain colour
    int fit = DWPOS_FILL;
    COLORREF color = 0;
    bool rotating = false;                              // slideshow or Spotlight: Windows changes it by itself
};

inline std::wstring mainMonitorId(IDesktopWallpaper* dw, const RECT& monitor) {
    UINT n = 0; dw->GetMonitorDevicePathCount(&n);
    std::wstring id;
    for (UINT i = 0; i < n; i++) {
        LPWSTR s = nullptr; RECT r{};
        if (SUCCEEDED(dw->GetMonitorDevicePathAt(i, &s)) && s) {
            if (dw->GetMonitorRECT(s, &r) == S_OK && r.left == monitor.left && r.top == monitor.top) id = s;
            CoTaskMemFree(s);
        }
    }
    return id;
}

inline Wallpaper readWallpaper(const RECT& monitor) {
    Wallpaper w;
    DWORD type = 0, cb = sizeof type;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Wallpapers", L"BackgroundType",
                 RRF_RT_REG_DWORD, nullptr, &type, &cb);
    w.rotating = type == 2 || type == 3;
    Com<IDesktopWallpaper> dw;
    if (SUCCEEDED(CoCreateInstance(CLSID_DesktopWallpaper, nullptr, CLSCTX_ALL, IID_IDesktopWallpaper, (void**)dw.out()))) {
        std::wstring id = mainMonitorId(dw.p, monitor);
        LPWSTR s = nullptr;
        if (SUCCEEDED(dw->GetWallpaper(id.empty() ? nullptr : id.c_str(), &s)) && s) { w.path = s; CoTaskMemFree(s); }
        DESKTOP_WALLPAPER_POSITION p;
        if (SUCCEEDED(dw->GetPosition(&p))) w.fit = p;
        dw->GetBackgroundColor(&w.color);
        if (w.fit == DWPOS_SPAN && GetSystemMetrics(SM_CMONITORS) > 1) w.rotating = true;   // one picture over many screens
        return w;
    }
    wchar_t buf[MAX_PATH] = L"";
    SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, buf, 0);
    w.path = buf;
    w.color = GetSysColor(COLOR_DESKTOP);
    return w;
}

inline bool setWallpaper(const std::wstring& path, const RECT& monitor) {
    Com<IDesktopWallpaper> dw;
    if (!path.empty() && SUCCEEDED(CoCreateInstance(CLSID_DesktopWallpaper, nullptr, CLSCTX_ALL, IID_IDesktopWallpaper, (void**)dw.out()))) {
        std::wstring id = mainMonitorId(dw.p, monitor);
        if (SUCCEEDED(dw->SetWallpaper(id.empty() ? nullptr : id.c_str(), path.c_str()))) return true;
    }
    return SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (void*)path.c_str(), SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
}
