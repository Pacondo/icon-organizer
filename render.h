// Draws the wallpaper and the labelled boxes, for the preview and for the real wallpaper copy.
#pragma once
#include "desktop.h"
#include "layout.h"
#include <cmath>

using GBitmap = std::shared_ptr<Gdiplus::Bitmap>;

inline GBitmap loadPicture(const std::wstring& path) {
    if (path.empty()) return nullptr;
    Com<IStream> file, mem;                             // copy to memory so the file is not kept locked
    if (FAILED(SHCreateStreamOnFileEx(path.c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, file.out()))) return nullptr;
    STATSTG st{}; file->Stat(&st, STATFLAG_NONAME);
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, mem.out()))) return nullptr;
    ULARGE_INTEGER got{}, put{}; file->CopyTo(mem.p, st.cbSize, &got, &put);
    LARGE_INTEGER z{}; mem->Seek(z, STREAM_SEEK_SET, nullptr);
    Gdiplus::Bitmap src(mem.p);
    if (src.GetLastStatus() != Gdiplus::Ok || !src.GetWidth()) return nullptr;
    UINT n = src.GetPropertyItemSize(PropertyTagOrientation);       // phone photos can be stored sideways
    if (n) {
        std::vector<BYTE> b(n);
        auto* it = (Gdiplus::PropertyItem*)b.data();
        if (src.GetPropertyItem(PropertyTagOrientation, n, it) == Gdiplus::Ok && it->length >= 2) {
            switch (*(USHORT*)it->value) {
                case 3: src.RotateFlip(Gdiplus::Rotate180FlipNone); break;
                case 6: src.RotateFlip(Gdiplus::Rotate90FlipNone); break;
                case 8: src.RotateFlip(Gdiplus::Rotate270FlipNone); break;
            }
        }
    }
    auto out = std::make_shared<Gdiplus::Bitmap>(src.GetWidth(), src.GetHeight(), PixelFormat32bppPARGB);
    Gdiplus::Graphics g(out.get());
    g.DrawImage(&src, Gdiplus::Rect(0, 0, src.GetWidth(), src.GetHeight()), 0, 0, src.GetWidth(), src.GetHeight(), Gdiplus::UnitPixel);
    return out;
}

// The wallpaper as Windows shows it on the main screen, at any size. zoom = W / real screen width.
inline GBitmap paintWallpaper(const GBitmap& pic, const Wallpaper& w, int W, int H, double zoom) {
    using namespace Gdiplus;
    auto out = std::make_shared<Bitmap>(W, H, PixelFormat32bppPARGB);
    Graphics g(out.get());
    g.Clear(Color(255, GetRValue(w.color), GetGValue(w.color), GetBValue(w.color)));
    if (!pic) return out;
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
    ImageAttributes edge; edge.SetWrapMode(WrapModeTileFlipXY);
    double iw = pic->GetWidth(), ih = pic->GetHeight();
    auto draw = [&](double x, double y, double dw, double dh) {
        g.DrawImage(pic.get(), RectF((REAL)x, (REAL)y, (REAL)dw, (REAL)dh), 0, 0, (REAL)iw, (REAL)ih, UnitPixel, &edge);
    };
    double k;
    switch (w.fit) {
        case DWPOS_STRETCH: draw(0, 0, W, H); break;
        case DWPOS_CENTER: draw((W - iw * zoom) / 2, (H - ih * zoom) / 2, iw * zoom, ih * zoom); break;
        case DWPOS_TILE:
            for (double y = 0; y < H; y += ih * zoom) for (double x = 0; x < W; x += iw * zoom) draw(x, y, iw * zoom, ih * zoom);
            break;
        case DWPOS_FIT: k = std::min(W / iw, H / ih); draw((W - iw * k) / 2, (H - ih * k) / 2, iw * k, ih * k); break;
        default: k = std::max(W / iw, H / ih); draw((W - iw * k) / 2, (H - ih * k) / 2, iw * k, ih * k);
    }
    return out;
}

// Soft blur: shrink, average, enlarge.
inline GBitmap blurred(const GBitmap& src) {
    using namespace Gdiplus;
    int W = src->GetWidth(), H = src->GetHeight();
    int w = 150, h = std::max(1, H * w / std::max(1, W));
    Bitmap small(w, h, PixelFormat32bppPARGB);
    ImageAttributes edge; edge.SetWrapMode(WrapModeTileFlipXY);
    {
        Graphics g(&small);
        g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
        g.DrawImage(src.get(), RectF(0, 0, (REAL)w, (REAL)h), 0, 0, (REAL)W, (REAL)H, UnitPixel, &edge);
    }
    BitmapData d; Rect all(0, 0, w, h);
    small.LockBits(&all, ImageLockModeRead | ImageLockModeWrite, PixelFormat32bppPARGB, &d);
    std::vector<BYTE> t(w * h * 4);
    for (int pass = 0; pass < 2; pass++) {
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) for (int c = 0; c < 4; c++) {
            int sum = 0;
            for (int k = -2; k <= 2; k++) sum += ((BYTE*)d.Scan0)[y * d.Stride + std::clamp(x + k, 0, w - 1) * 4 + c];
            t[(y * w + x) * 4 + c] = (BYTE)(sum / 5);
        }
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) for (int c = 0; c < 4; c++) {
            int sum = 0;
            for (int k = -2; k <= 2; k++) sum += t[(std::clamp(y + k, 0, h - 1) * w + x) * 4 + c];
            ((BYTE*)d.Scan0)[y * d.Stride + x * 4 + c] = (BYTE)(sum / 5);
        }
    }
    small.UnlockBits(&d);
    auto out = std::make_shared<Bitmap>(W, H, PixelFormat32bppPARGB);
    Graphics g(out.get());
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
    g.DrawImage(&small, RectF(0, 0, (REAL)W, (REAL)H), 0, 0, (REAL)w, (REAL)h, UnitPixel, &edge);
    return out;
}

inline void roundPath(Gdiplus::GraphicsPath& p, Gdiplus::RectF r, float rad) {
    float d = rad * 2;
    p.AddArc(r.X, r.Y, d, d, 180, 90);
    p.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
    p.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
    p.CloseFigure();
}

inline const wchar_t* titleFont() {
    static const wchar_t* f = Gdiplus::FontFamily(L"Segoe UI Semibold").IsAvailable() ? L"Segoe UI Semibold"
                            : Gdiplus::FontFamily(L"Segoe UI").IsAvailable() ? L"Segoe UI" : L"Arial";
    return f;
}
inline const wchar_t* bodyFont() {
    static const wchar_t* f = Gdiplus::FontFamily(L"Segoe UI").IsAvailable() ? L"Segoe UI" : L"Arial";
    return f;
}

// One labelled box. unit = size of 1 design pixel, so it looks the same in the preview and on the wallpaper.
inline void paintBox(Gdiplus::Graphics& g, Gdiplus::RectF r, const std::wstring& title, float header, float unit,
                     Gdiplus::Bitmap* blur, bool filled, bool lit) {
    using namespace Gdiplus;
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    GraphicsPath p; roundPath(p, r, 10 * unit);
    if (filled) {
        if (blur) { TextureBrush tb(blur); g.FillPath(&tb, &p); }
        SolidBrush tint(Color(150, 18, 20, 30)); g.FillPath(&tint, &p);
    }
    Pen line(lit ? Color(255, 245, 176, 66) : Color(filled ? 70 : 150, 255, 255, 255), std::max(1.0f, (lit ? 2.0f : 1.0f) * unit));
    if (!filled && !lit) line.SetDashStyle(DashStyleDot);
    g.DrawPath(&line, &p);
    Font f(titleFont(), 13 * unit, FontStyleRegular, UnitPixel);
    StringFormat sf(StringFormatFlagsNoWrap); sf.SetTrimming(StringTrimmingEllipsisCharacter); sf.SetLineAlignment(StringAlignmentCenter);
    RectF tr(r.X + 9 * unit, r.Y + 2 * unit, r.Width - 16 * unit, header - 2 * unit);
    if (!filled) { SolidBrush sh(Color(170, 0, 0, 0)); RectF s2 = tr; s2.Offset(unit, unit); g.DrawString(title.c_str(), -1, &f, s2, &sf, &sh); }
    SolidBrush txt(Color(255, 255, 214, 140));
    g.DrawString(title.c_str(), -1, &f, tr, &sf, &txt);
}

inline bool savePng(Gdiplus::Bitmap& b, const std::wstring& path) {
    CLSID png; CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png);
    return b.Save(path.c_str(), &png, nullptr) == Gdiplus::Ok;
}
