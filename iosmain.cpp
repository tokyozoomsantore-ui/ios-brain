#include <windows.h>
#include <wchar.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <math.h>

// iOS-like launcher for Sharp Brain (Windows CE 6.0 / PW-SH5).
// Lock screen, home screen with icon grid and dock, and a set of
// built-in mini apps. Everything is drawn with plain GDI so it runs
// on stock Windows CE coredll GDI (no GradientFill / AlphaBlend).

namespace {

constexpr int kMaxInputLength = 256;

void CopyWideString(wchar_t* dest, size_t destCapacity, const wchar_t* src) {
    if (dest == nullptr || destCapacity == 0) {
        return;
    }
    if (src == nullptr) {
        dest[0] = L'\0';
        return;
    }
    wcsncpy(dest, src, destCapacity - 1);
    dest[destCapacity - 1] = L'\0';
}

void FormatWideString(wchar_t* dest, size_t destCapacity, const wchar_t* format, ...) {
    if (dest == nullptr || destCapacity == 0 || format == nullptr) {
        return;
    }
    va_list args;
    va_start(args, format);
    _vsnwprintf(dest, destCapacity - 1, format, args);
    va_end(args);
    dest[destCapacity - 1] = L'\0';
}

void AppendWideChar(wchar_t* dest, size_t destCapacity, wchar_t ch) {
    const size_t len = wcslen(dest);
    if (len + 1 < destCapacity) {
        dest[len] = ch;
        dest[len + 1] = L'\0';
    }
}

COLORREF MixColor(COLORREF a, COLORREF b, int t, int tMax) {
    const int r = GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t / tMax;
    const int g = GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t / tMax;
    const int bl = GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t / tMax;
    return RGB(r, g, bl);
}

void FillRectColor(HDC hdc, int x, int y, int w, int h, COLORREF color) {
    RECT rc = { x, y, x + w, y + h };
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(hdc, &rc, brush);
    DeleteObject(brush);
}

void DrawRoundRectColor(HDC hdc, int x, int y, int w, int h, int radius, COLORREF fill) {
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, fill);
    HGDIOBJ oldBrush = SelectObject(hdc, brush);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    RoundRect(hdc, x, y, x + w, y + h, radius, radius);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
}

void DrawEllipseColor(HDC hdc, int x, int y, int w, int h, COLORREF fill) {
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, fill);
    HGDIOBJ oldBrush = SelectObject(hdc, brush);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    Ellipse(hdc, x, y, x + w, y + h);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
}

void DrawLineColor(HDC hdc, int x1, int y1, int x2, int y2, COLORREF color, int width) {
    HPEN pen = CreatePen(PS_SOLID, width, color);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    MoveToEx(hdc, x1, y1, nullptr);
    LineTo(hdc, x2, y2);
    SelectObject(hdc, oldPen);
    DeleteObject(pen);
}

void DrawTextInRect(HDC hdc, const wchar_t* text, RECT rc, UINT flags, COLORREF color, HFONT font) {
    HGDIOBJ oldFont = (font != nullptr) ? SelectObject(hdc, font) : nullptr;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, color);
    DrawTextW(hdc, text, -1, &rc, flags);
    if (font != nullptr) {
        SelectObject(hdc, oldFont);
    }
}

// ---------------- App identity ----------------
enum AppId {
    AppPhone = 0,
    AppMessages,
    AppSafari,
    AppMail,
    AppPhotos,
    AppCamera,
    AppClock,
    AppCalendar,
    AppWeather,
    AppMaps,
    AppMusic,
    AppNotes,
    AppSettings,
    AppCalc,
    AppHealth,
    AppStore,
    AppTips,
    AppVoice,
    AppStocks,
    AppPodcast,
    AppCount
};

const wchar_t* AppName(int app) {
    static const wchar_t* const kNames[AppCount] = {
        L"電話", L"メッセージ", L"Safari", L"メール", L"写真",
        L"カメラ", L"時計", L"カレンダー", L"天気", L"マップ",
        L"ミュージック", L"メモ", L"設定", L"計算機", L"ヘルスケア",
        L"App Store", L"ヒント", L"ボイスメモ", L"株価", L"Podcast"
    };
    return kNames[app];
}

COLORREF AppColor(int app) {
    static const COLORREF kColors[AppCount] = {
        RGB(52, 199, 89), RGB(52, 199, 89), RGB(255, 255, 255), RGB(10, 132, 255), RGB(255, 255, 255),
        RGB(142, 142, 147), RGB(0, 0, 0), RGB(255, 255, 255), RGB(10, 132, 255), RGB(120, 220, 130),
        RGB(252, 60, 90), RGB(255, 255, 255), RGB(142, 142, 147), RGB(28, 28, 30), RGB(255, 255, 255),
        RGB(10, 132, 255), RGB(255, 204, 0), RGB(255, 59, 48), RGB(0, 0, 0), RGB(125, 80, 200)
    };
    return kColors[app];
}

// ---------------- Global state ----------------
enum class View { Lock, Home, App };

View g_view = View::Lock;
int g_homePage = 0;
int g_currentApp = -1;
int g_theme = 0;

HFONT g_fontHuge = nullptr;
HFONT g_fontBig = nullptr;
HFONT g_fontMid = nullptr;
HFONT g_fontSmall = nullptr;
HFONT g_fontTiny = nullptr;

COLORREF WallpaperTop(int theme) {
    static const COLORREF kTop[4] = { RGB(38, 84, 160), RGB(255, 120, 90), RGB(20, 130, 110), RGB(40, 40, 60) };
    return kTop[theme % 4];
}

COLORREF WallpaperBottom(int theme) {
    static const COLORREF kBottom[4] = { RGB(120, 60, 160), RGB(200, 60, 130), RGB(30, 80, 160), RGB(10, 10, 16) };
    return kBottom[theme % 4];
}

void DrawWallpaper(HDC hdc, int w, int h) {
    const int bands = 32;
    for (int i = 0; i < bands; ++i) {
        const COLORREF c = MixColor(WallpaperTop(g_theme), WallpaperBottom(g_theme), i, bands - 1);
        FillRectColor(hdc, 0, h * i / bands, w, h * (i + 1) / bands - h * i / bands + 1, c);
    }
}

int BatteryPercent() {
#if defined(_WIN32_WCE)
    SYSTEM_POWER_STATUS_EX status;
    ZeroMemory(&status, sizeof(status));
    if (GetSystemPowerStatusEx(&status, TRUE)) {
        return status.BatteryLifePercent;
    }
    return -1;
#else
    SYSTEM_POWER_STATUS status;
    ZeroMemory(&status, sizeof(status));
    if (GetSystemPowerStatus(&status)) {
        return status.BatteryLifePercent;
    }
    return -1;
#endif
}

void DrawStatusBar(HDC hdc, int w, COLORREF textColor) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t timeText[16];
    FormatWideString(timeText, 16, L"%02d:%02d", st.wHour, st.wMinute);
    RECT left = { 14, 2, 120, 24 };
    DrawTextInRect(hdc, timeText, left, DT_LEFT | DT_VCENTER | DT_SINGLELINE, textColor, g_fontSmall);

    const int battery = BatteryPercent();
    wchar_t battText[16];
    if (battery >= 0 && battery <= 100) {
        FormatWideString(battText, 16, L"%d%%", battery);
    } else {
        CopyWideString(battText, 16, L"--%");
    }
    RECT right = { w - 130, 2, w - 44, 24 };
    DrawTextInRect(hdc, battText, right, DT_RIGHT | DT_VCENTER | DT_SINGLELINE, textColor, g_fontSmall);
    // Battery outline.
    const int bx = w - 38;
    const int by = 7;
    DrawRoundRectColor(hdc, bx, by, 26, 12, 4, textColor);
    DrawRoundRectColor(hdc, bx + 2, by + 2, 22, 8, 3, RGB(60, 60, 60));
    if (battery > 0 && battery <= 100) {
        DrawRoundRectColor(hdc, bx + 2, by + 2, 22 * battery / 100, 8, 3, RGB(52, 199, 89));
    }
    FillRectColor(hdc, bx + 27, by + 3, 3, 6, textColor);
}

void DrawHomeBar(HDC hdc, int w, int h, COLORREF color) {
    const int barW = 150;
    DrawRoundRectColor(hdc, (w - barW) / 2, h - 10, barW, 5, 3, color);
}

// Days from civil date (Howard Hinnant's algorithm), for weekday math.
long DaysFromCivil(int y, int m, int d) {
    y -= (m <= 2) ? 1 : 0;
    const long era = (y >= 0 ? y : y - 399) / 400;
    const long yoe = y - era * 400;
    const long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

int WeekdayOf(int y, int m, int d) {
    // 1970-01-01 was a Thursday (weekday 4 with Sunday=0).
    long w = (DaysFromCivil(y, m, d) + 4) % 7;
    if (w < 0) {
        w += 7;
    }
    return static_cast<int>(w);
}

bool IsLeapYear(int y) {
    return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

int DaysInMonth(int y, int m) {
    static const int kDays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m == 2 && IsLeapYear(y)) {
        return 29;
    }
    return kDays[m - 1];
}

// ---------------- Icons ----------------
void DrawGlyph(HDC hdc, int app, int cx, int cy, int s) {
    const COLORREF white = RGB(255, 255, 255);
    const int u = s / 2;  // half size
    switch (app) {
    case AppPhone: {
        // Handset: two earpiece blocks joined by an arc band.
        DrawRoundRectColor(hdc, cx - u + 2, cy - u + 6, 10, 16, 4, white);
        DrawRoundRectColor(hdc, cx + u - 12, cy - u + 6, 10, 16, 4, white);
        DrawRoundRectColor(hdc, cx - u + 2, cy - u + 4, s - 4, 8, 4, white);
        break;
    }
    case AppMessages:
        DrawEllipseColor(hdc, cx - u, cy - u + 2, s, s - 8, white);
        {
            POINT tail[3] = { { cx - u + 8, cy + u - 6 }, { cx - u + 4, cy + u + 4 }, { cx - u + 18, cy + u - 4 } };
            HBRUSH brush = CreateSolidBrush(white);
            HPEN pen = CreatePen(PS_SOLID, 1, white);
            HGDIOBJ ob = SelectObject(hdc, brush);
            HGDIOBJ op = SelectObject(hdc, pen);
            Polygon(hdc, tail, 3);
            SelectObject(hdc, ob);
            SelectObject(hdc, op);
            DeleteObject(brush);
            DeleteObject(pen);
        }
        break;
    case AppSafari:
        DrawEllipseColor(hdc, cx - u, cy - u, s, s, white);
        DrawEllipseColor(hdc, cx - u + 3, cy - u + 3, s - 6, s - 6, RGB(10, 132, 255));
        {
            POINT needleA[3] = { { cx, cy - u + 7 }, { cx + 5, cy }, { cx - 5, cy } };
            HBRUSH brush = CreateSolidBrush(RGB(255, 59, 48));
            HPEN pen = CreatePen(PS_SOLID, 1, RGB(255, 59, 48));
            HGDIOBJ ob = SelectObject(hdc, brush);
            HGDIOBJ op = SelectObject(hdc, pen);
            Polygon(hdc, needleA, 3);
            SelectObject(hdc, ob);
            SelectObject(hdc, op);
            DeleteObject(brush);
            DeleteObject(pen);
        }
        break;
    case AppMail:
        DrawRoundRectColor(hdc, cx - u, cy - u + 6, s, s - 12, 3, white);
        DrawLineColor(hdc, cx - u + 2, cy - u + 8, cx, cy + 2, RGB(10, 132, 255), 2);
        DrawLineColor(hdc, cx + u - 2, cy - u + 8, cx, cy + 2, RGB(10, 132, 255), 2);
        break;
    case AppPhotos: {
        static const COLORREF kPetal[8] = {
            RGB(255, 204, 0), RGB(255, 149, 0), RGB(255, 59, 48), RGB(255, 45, 120),
            RGB(175, 82, 222), RGB(10, 132, 255), RGB(90, 200, 250), RGB(52, 199, 89)
        };
        for (int i = 0; i < 8; ++i) {
            const double ang = 3.14159265 * i / 4.0;
            const int px = cx + static_cast<int>(cos(ang) * u * 0.52);
            const int py = cy + static_cast<int>(sin(ang) * u * 0.52);
            DrawEllipseColor(hdc, px - 6, py - 6, 12, 12, kPetal[i]);
        }
        break;
    }
    case AppCamera:
        DrawRoundRectColor(hdc, cx - u, cy - u + 8, s, s - 14, 4, RGB(60, 60, 64));
        DrawEllipseColor(hdc, cx - 10, cy - 10, 20, 20, RGB(30, 30, 34));
        DrawEllipseColor(hdc, cx - 5, cy - 5, 10, 10, RGB(90, 160, 220));
        break;
    case AppClock: {
        DrawEllipseColor(hdc, cx - u, cy - u, s, s, white);
        SYSTEMTIME st;
        GetLocalTime(&st);
        const double hAng = ((st.wHour % 12) + st.wMinute / 60.0) * 3.14159265 / 6.0 - 3.14159265 / 2.0;
        const double mAng = (st.wMinute + st.wSecond / 60.0) * 3.14159265 / 30.0 - 3.14159265 / 2.0;
        DrawLineColor(hdc, cx, cy, cx + static_cast<int>(cos(hAng) * u * 0.5), cy + static_cast<int>(sin(hAng) * u * 0.5), RGB(0, 0, 0), 3);
        DrawLineColor(hdc, cx, cy, cx + static_cast<int>(cos(mAng) * u * 0.78), cy + static_cast<int>(sin(mAng) * u * 0.78), RGB(0, 0, 0), 2);
        break;
    }
    case AppCalendar: {
        SYSTEMTIME st;
        GetLocalTime(&st);
        wchar_t dayNum[8];
        FormatWideString(dayNum, 8, L"%d", st.wDay);
        RECT rc = { cx - u, cy - u + 8, cx + u, cy + u };
        DrawTextInRect(hdc, dayNum, rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE, RGB(0, 0, 0), g_fontBig);
        break;
    }
    case AppWeather:
        DrawEllipseColor(hdc, cx - 12, cy - 14, 22, 22, RGB(255, 204, 0));
        DrawEllipseColor(hdc, cx - 14, cy + 2, 30, 12, white);
        DrawEllipseColor(hdc, cx - 2, cy - 2, 22, 12, white);
        break;
    case AppMaps:
        DrawLineColor(hdc, cx - u + 2, cy + 4, cx + u - 2, cy - 6, white, 4);
        DrawLineColor(hdc, cx - 6, cy - u + 2, cx + 2, cy + u - 2, RGB(255, 204, 0), 3);
        DrawEllipseColor(hdc, cx + 2, cy - u + 2, 14, 14, RGB(255, 59, 48));
        break;
    case AppMusic:
        DrawEllipseColor(hdc, cx - u + 4, cy + 6, 11, 9, white);
        DrawLineColor(hdc, cx + u - 6, cy - u + 4, cx + u - 6, cy + 8, white, 3);
        DrawLineColor(hdc, cx + u - 6, cy - u + 4, cx - u + 13, cy - u + 8, white, 3);
        DrawEllipseColor(hdc, cx + u - 15, cy + 6, 11, 9, white);
        break;
    case AppNotes:
        FillRectColor(hdc, cx - u, cy - u, s, 9, RGB(255, 204, 0));
        DrawLineColor(hdc, cx - u + 5, cy - 2, cx + u - 5, cy - 2, RGB(190, 190, 195), 2);
        DrawLineColor(hdc, cx - u + 5, cy + 5, cx + u - 5, cy + 5, RGB(190, 190, 195), 2);
        DrawLineColor(hdc, cx - u + 5, cy + 12, cx + u - 9, cy + 12, RGB(190, 190, 195), 2);
        break;
    case AppSettings:
        DrawEllipseColor(hdc, cx - u + 3, cy - u + 3, s - 6, s - 6, RGB(220, 220, 224));
        for (int i = 0; i < 8; ++i) {
            const double ang = 3.14159265 * i / 4.0;
            const int px = cx + static_cast<int>(cos(ang) * u * 0.78);
            const int py = cy + static_cast<int>(sin(ang) * u * 0.78);
            DrawEllipseColor(hdc, px - 4, py - 4, 8, 8, RGB(220, 220, 224));
        }
        DrawEllipseColor(hdc, cx - 7, cy - 7, 14, 14, RGB(142, 142, 147));
        break;
    case AppCalc:
        DrawEllipseColor(hdc, cx - u + 4, cy - u + 4, 9, 9, RGB(165, 165, 170));
        DrawEllipseColor(hdc, cx - 4, cy - u + 4, 9, 9, RGB(165, 165, 170));
        DrawEllipseColor(hdc, cx + u - 13, cy - u + 4, 9, 9, RGB(255, 149, 0));
        DrawEllipseColor(hdc, cx - u + 4, cy - 4, 9, 9, RGB(51, 51, 54));
        DrawEllipseColor(hdc, cx - 4, cy - 4, 9, 9, RGB(51, 51, 54));
        DrawEllipseColor(hdc, cx + u - 13, cy - 4, 9, 9, RGB(255, 149, 0));
        DrawEllipseColor(hdc, cx - u + 4, cy + u - 13, 9, 9, RGB(51, 51, 54));
        DrawEllipseColor(hdc, cx - 4, cy + u - 13, 9, 9, RGB(51, 51, 54));
        DrawEllipseColor(hdc, cx + u - 13, cy + u - 13, 9, 9, RGB(255, 149, 0));
        break;
    case AppHealth:
        DrawEllipseColor(hdc, cx - 13, cy - 8, 15, 15, RGB(255, 45, 85));
        DrawEllipseColor(hdc, cx - 1, cy - 8, 15, 15, RGB(255, 45, 85));
        {
            POINT heart[3] = { { cx - 14, cy }, { cx + 14, cy }, { cx, cy + u - 2 } };
            HBRUSH brush = CreateSolidBrush(RGB(255, 45, 85));
            HPEN pen = CreatePen(PS_SOLID, 1, RGB(255, 45, 85));
            HGDIOBJ ob = SelectObject(hdc, brush);
            HGDIOBJ op = SelectObject(hdc, pen);
            Polygon(hdc, heart, 3);
            SelectObject(hdc, ob);
            SelectObject(hdc, op);
            DeleteObject(brush);
            DeleteObject(pen);
        }
        break;
    case AppStore:
        DrawLineColor(hdc, cx - 10, cy + 8, cx, cy - u + 5, white, 4);
        DrawLineColor(hdc, cx, cy - u + 5, cx + 10, cy + 8, white, 4);
        DrawLineColor(hdc, cx - 6, cy + 2, cx + 6, cy + 2, white, 4);
        break;
    case AppTips:
        DrawEllipseColor(hdc, cx - 11, cy - u + 2, 22, 22, RGB(255, 235, 120));
        DrawLineColor(hdc, cx - 5, cy + u - 8, cx + 5, cy + u - 8, RGB(120, 120, 120), 3);
        DrawLineColor(hdc, cx - 5, cy + u - 4, cx + 5, cy + u - 4, RGB(120, 120, 120), 3);
        break;
    case AppVoice:
        DrawRoundRectColor(hdc, cx - 6, cy - u + 2, 12, 20, 6, white);
        DrawLineColor(hdc, cx, cy + 12, cx, cy + u - 6, white, 3);
        DrawLineColor(hdc, cx - 8, cy + u - 6, cx + 8, cy + u - 6, white, 3);
        break;
    case AppStocks:
        DrawLineColor(hdc, cx - u + 3, cy + 8, cx - 6, cy - 2, RGB(52, 199, 89), 3);
        DrawLineColor(hdc, cx - 6, cy - 2, cx + 2, cy + 4, RGB(52, 199, 89), 3);
        DrawLineColor(hdc, cx + 2, cy + 4, cx + u - 3, cy - u + 5, RGB(52, 199, 89), 3);
        break;
    case AppPodcast:
        DrawEllipseColor(hdc, cx - 5, cy - 12, 10, 10, white);
        DrawEllipseColor(hdc, cx - 3, cy + 2, 6, 14, white);
        DrawEllipseColor(hdc, cx - 11, cy - 4, 22, 22, RGB(0, 0, 0));
        DrawEllipseColor(hdc, cx - 11, cy - 4, 22, 22, RGB(125, 80, 200));
        DrawEllipseColor(hdc, cx - 5, cy - 12, 10, 10, white);
        DrawEllipseColor(hdc, cx - 3, cy + 2, 6, 14, white);
        break;
    default:
        break;
    }
}

void DrawAppIcon(HDC hdc, int app, int x, int y, int size, bool withLabel) {
    DrawRoundRectColor(hdc, x, y, size, size, size / 4, AppColor(app));
    DrawGlyph(hdc, app, x + size / 2, y + size / 2, size - 14);
    if (withLabel) {
        RECT shadow = { x - 10, y + size + 3, x + size + 10, y + size + 20 };
        DrawTextInRect(hdc, AppName(app), shadow, DT_CENTER | DT_SINGLELINE, RGB(30, 30, 40), g_fontTiny);
        RECT label = { x - 10, y + size + 2, x + size + 10, y + size + 19 };
        DrawTextInRect(hdc, AppName(app), label, DT_CENTER | DT_SINGLELINE, RGB(255, 255, 255), g_fontTiny);
    }
}

// Home layout: returns the icon rect for (page, index).
constexpr int kCols = 6;
constexpr int kRows = 3;
constexpr int kPageCount = 2;

const int* HomePageApps(int page, int& outCount) {
    static const int kPage0[] = {
        AppCalendar, AppPhotos, AppClock, AppWeather, AppMaps, AppNotes,
        AppCamera, AppMail, AppStocks, AppHealth, AppStore, AppTips,
        AppVoice, AppPodcast, AppCalc, AppSettings, -1, -1
    };
    static const int kPage1[] = {
        AppPhone, AppMessages, AppSafari, AppMusic, -1, -1,
        -1, -1, -1, -1, -1, -1,
        -1, -1, -1, -1, -1, -1
    };
    outCount = kCols * kRows;
    return (page == 0) ? kPage0 : kPage1;
}

const int* DockApps(int& outCount) {
    static const int kDock[] = { AppPhone, AppSafari, AppMessages, AppMusic };
    outCount = 4;
    return kDock;
}

void HomeIconRect(int w, int /*h*/, int index, RECT& out) {
    const int marginX = 36;
    const int top = 44;
    const int cellW = (w - marginX * 2) / kCols;
    const int cellH = 92;
    const int size = 54;
    const int col = index % kCols;
    const int row = index / kCols;
    const int x = marginX + col * cellW + (cellW - size) / 2;
    const int y = top + row * cellH;
    out.left = x;
    out.top = y;
    out.right = x + size;
    out.bottom = y + size;
}

void DockIconRect(int w, int h, int index, RECT& out) {
    const int size = 54;
    const int dockH = 76;
    const int gap = 26;
    const int totalW = size * 4 + gap * 3;
    const int x = (w - totalW) / 2 + index * (size + gap);
    const int y = h - dockH + (dockH - size) / 2 - 4;
    out.left = x;
    out.top = y;
    out.right = x + size;
    out.bottom = y + size;
}

void DrawLock(HDC hdc, int w, int h) {
    DrawWallpaper(hdc, w, h);
    DrawStatusBar(hdc, w, RGB(255, 255, 255));
    SYSTEMTIME st;
    GetLocalTime(&st);
    static const wchar_t* const kWeek[7] = { L"日曜日", L"月曜日", L"火曜日", L"水曜日", L"木曜日", L"金曜日", L"土曜日" };
    wchar_t dateText[64];
    FormatWideString(dateText, 64, L"%d月%d日 %ls", st.wMonth, st.wDay, kWeek[st.wDayOfWeek % 7]);
    RECT dateRc = { 0, 64, w, 96 };
    DrawTextInRect(hdc, dateText, dateRc, DT_CENTER | DT_SINGLELINE, RGB(255, 255, 255), g_fontMid);
    wchar_t timeText[16];
    FormatWideString(timeText, 16, L"%02d:%02d", st.wHour, st.wMinute);
    RECT timeRc = { 0, 92, w, 170 };
    DrawTextInRect(hdc, timeText, timeRc, DT_CENTER | DT_SINGLELINE, RGB(255, 255, 255), g_fontHuge);
    RECT hint = { 0, h - 70, w, h - 44 };
    DrawTextInRect(hdc, L"タップしてロック解除", hint, DT_CENTER | DT_SINGLELINE, RGB(255, 255, 255), g_fontSmall);
    DrawHomeBar(hdc, w, h, RGB(255, 255, 255));
}

void DrawHome(HDC hdc, int w, int h) {
    DrawWallpaper(hdc, w, h);
    DrawStatusBar(hdc, w, RGB(255, 255, 255));

    int count = 0;
    const int* apps = HomePageApps(g_homePage, count);
    for (int i = 0; i < count; ++i) {
        if (apps[i] < 0) {
            continue;
        }
        RECT rc;
        HomeIconRect(w, h, i, rc);
        DrawAppIcon(hdc, apps[i], rc.left, rc.top, rc.right - rc.left, true);
    }

    // Page dots.
    for (int p = 0; p < kPageCount; ++p) {
        const int cx = w / 2 + (p - (kPageCount - 1) / 2) * 16 - 4;
        DrawEllipseColor(hdc, cx, h - 96, 8, 8, (p == g_homePage) ? RGB(255, 255, 255) : RGB(255, 255, 255));
        if (p != g_homePage) {
            DrawEllipseColor(hdc, cx + 1, h - 95, 6, 6, MixColor(WallpaperTop(g_theme), WallpaperBottom(g_theme), 1, 2));
        }
    }

    // Dock.
    DrawRoundRectColor(hdc, 14, h - 84, w - 28, 76, 18, RGB(255, 255, 255));
    DrawRoundRectColor(hdc, 14, h - 84, w - 28, 76, 18, RGB(235, 240, 248));
    int dockCount = 0;
    const int* dock = DockApps(dockCount);
    for (int i = 0; i < dockCount; ++i) {
        RECT rc;
        DockIconRect(w, h, i, rc);
        DrawAppIcon(hdc, dock[i], rc.left, rc.top, rc.right - rc.left, false);
    }
}

// ---------------- Mini-app state ----------------
wchar_t g_calcDisplay[32] = L"0";
double g_calcAcc = 0.0;
wchar_t g_calcOp = L'\0';
bool g_calcFresh = true;

wchar_t g_notes[1024] = L"";
bool g_notesLoaded = false;

wchar_t g_dial[24] = L"";
bool g_calling = false;
int g_callSeconds = 0;

int g_calYear = 0;
int g_calMonth = 0;

bool g_musicPlaying = false;
int g_musicProgress = 0;
int g_musicTrack = 0;

int g_photoSel = -1;
int g_flashTicks = 0;

bool g_recording = false;
int g_recSeconds = 0;

void NotesFilePath(wchar_t* out, size_t cap) {
    wchar_t modulePath[260];
    GetModuleFileNameW(nullptr, modulePath, 260);
    wchar_t* slash = nullptr;
    for (wchar_t* p = modulePath; *p != L'\0'; ++p) {
        if (*p == L'\\' || *p == L'/') {
            slash = p;
        }
    }
    if (slash != nullptr) {
        *slash = L'\0';
        FormatWideString(out, cap, L"%ls\\memo.txt", modulePath);
    } else {
        CopyWideString(out, cap, L"memo.txt");
    }
}

void NotesLoad() {
    if (g_notesLoaded) {
        return;
    }
    g_notesLoaded = true;
    wchar_t path[300];
    NotesFilePath(path, 300);
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    DWORD readBytes = 0;
    ReadFile(file, g_notes, sizeof(g_notes) - sizeof(wchar_t), &readBytes, nullptr);
    CloseHandle(file);
    g_notes[readBytes / sizeof(wchar_t)] = L'\0';
}

void NotesSave() {
    wchar_t path[300];
    NotesFilePath(path, 300);
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    DWORD written = 0;
    WriteFile(file, g_notes, static_cast<DWORD>(wcslen(g_notes) * sizeof(wchar_t)), &written, nullptr);
    CloseHandle(file);
}

// ---------------- App screens ----------------
int DrawAppShell(HDC hdc, int w, int h, const wchar_t* title) {
    FillRectColor(hdc, 0, 0, w, h, RGB(255, 255, 255));
    DrawStatusBar(hdc, w, RGB(0, 0, 0));
    RECT back = { 10, 26, 130, 54 };
    DrawTextInRect(hdc, L"＜ ホーム", back, DT_LEFT | DT_VCENTER | DT_SINGLELINE, RGB(10, 132, 255), g_fontSmall);
    RECT titleRc = { 130, 26, w - 130, 54 };
    DrawTextInRect(hdc, title, titleRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE, RGB(0, 0, 0), g_fontMid);
    DrawLineColor(hdc, 0, 56, w, 56, RGB(220, 220, 224), 1);
    return 64;
}

void DrawClockApp(HDC hdc, int w, int h) {
    const int top = DrawAppShell(hdc, w, h, L"時計");
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t timeText[32];
    FormatWideString(timeText, 32, L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
    RECT trc = { 0, top + 6, w, top + 70 };
    DrawTextInRect(hdc, timeText, trc, DT_CENTER | DT_SINGLELINE, RGB(0, 0, 0), g_fontHuge);
    static const wchar_t* const kWeek[7] = { L"日", L"月", L"火", L"水", L"木", L"金", L"土" };
    wchar_t dateText[64];
    FormatWideString(dateText, 64, L"%d年%d月%d日（%ls）", st.wYear, st.wMonth, st.wDay, kWeek[st.wDayOfWeek % 7]);
    RECT drc = { 0, top + 74, w, top + 104 };
    DrawTextInRect(hdc, dateText, drc, DT_CENTER | DT_SINGLELINE, RGB(90, 90, 95), g_fontMid);
    // Analog clock.
    const int cx = w / 2;
    const int cy = top + 210;
    const int r = 78;
    DrawEllipseColor(hdc, cx - r, cy - r, r * 2, r * 2, RGB(0, 0, 0));
    DrawEllipseColor(hdc, cx - r + 3, cy - r + 3, r * 2 - 6, r * 2 - 6, RGB(255, 255, 255));
    const double hAng = ((st.wHour % 12) + st.wMinute / 60.0) * 3.14159265 / 6.0 - 3.14159265 / 2.0;
    const double mAng = (st.wMinute + st.wSecond / 60.0) * 3.14159265 / 30.0 - 3.14159265 / 2.0;
    const double sAng = st.wSecond * 3.14159265 / 30.0 - 3.14159265 / 2.0;
    DrawLineColor(hdc, cx, cy, cx + static_cast<int>(cos(hAng) * r * 0.5), cy + static_cast<int>(sin(hAng) * r * 0.5), RGB(0, 0, 0), 6);
    DrawLineColor(hdc, cx, cy, cx + static_cast<int>(cos(mAng) * r * 0.75), cy + static_cast<int>(sin(mAng) * r * 0.75), RGB(0, 0, 0), 4);
    DrawLineColor(hdc, cx, cy, cx + static_cast<int>(cos(sAng) * r * 0.85), cy + static_cast<int>(sin(sAng) * r * 0.85), RGB(255, 149, 0), 2);
}

void DrawCalendarApp(HDC hdc, int w, int h) {
    const int top = DrawAppShell(hdc, w, h, L"カレンダー");
    SYSTEMTIME st;
    GetLocalTime(&st);
    if (g_calYear == 0) {
        g_calYear = st.wYear;
        g_calMonth = st.wMonth;
    }
    wchar_t head[32];
    FormatWideString(head, 32, L"%d年 %d月", g_calYear, g_calMonth);
    RECT prev = { 16, top, 70, top + 36 };
    DrawTextInRect(hdc, L"＜", prev, DT_CENTER | DT_VCENTER | DT_SINGLELINE, RGB(10, 132, 255), g_fontMid);
    RECT hrc = { 70, top, w - 70, top + 36 };
    DrawTextInRect(hdc, head, hrc, DT_CENTER | DT_VCENTER | DT_SINGLELINE, RGB(0, 0, 0), g_fontMid);
    RECT next = { w - 70, top, w - 16, top + 36 };
    DrawTextInRect(hdc, L"＞", next, DT_CENTER | DT_VCENTER | DT_SINGLELINE, RGB(10, 132, 255), g_fontMid);

    static const wchar_t* const kWeek[7] = { L"日", L"月", L"火", L"水", L"木", L"金", L"土" };
    const int gridTop = top + 44;
    const int cellW = (w - 32) / 7;
    const int cellH = 44;
    for (int d = 0; d < 7; ++d) {
        RECT rc = { 16 + d * cellW, gridTop, 16 + (d + 1) * cellW, gridTop + 24 };
        const COLORREF c = (d == 0) ? RGB(255, 59, 48) : (d == 6) ? RGB(10, 132, 255) : RGB(90, 90, 95);
        DrawTextInRect(hdc, kWeek[d], rc, DT_CENTER | DT_SINGLELINE, c, g_fontSmall);
    }
    const int firstWeekday = WeekdayOf(g_calYear, g_calMonth, 1);
    const int days = DaysInMonth(g_calYear, g_calMonth);
    for (int day = 1; day <= days; ++day) {
        const int idx = firstWeekday + day - 1;
        const int col = idx % 7;
        const int row = idx / 7;
        const int x = 16 + col * cellW;
        const int y = gridTop + 28 + row * cellH;
        const bool isToday = (g_calYear == st.wYear && g_calMonth == st.wMonth && day == st.wDay);
        if (isToday) {
            DrawEllipseColor(hdc, x + cellW / 2 - 15, y + 2, 30, 30, RGB(255, 59, 48));
        }
        wchar_t num[8];
        FormatWideString(num, 8, L"%d", day);
        RECT rc = { x, y + 4, x + cellW, y + 30 };
        const COLORREF c = isToday ? RGB(255, 255, 255) : (col == 0) ? RGB(255, 59, 48) : (col == 6) ? RGB(10, 132, 255) : RGB(0, 0, 0);
        DrawTextInRect(hdc, num, rc, DT_CENTER | DT_SINGLELINE, c, g_fontSmall);
    }
}

void DrawWeatherApp(HDC hdc, int w, int h) {
    FillRectColor(hdc, 0, 0, w, h, RGB(70, 140, 220));
    DrawStatusBar(hdc, w, RGB(255, 255, 255));
    RECT back = { 10, 26, 130, 54 };
    DrawTextInRect(hdc, L"＜ ホーム", back, DT_LEFT | DT_VCENTER | DT_SINGLELINE, RGB(255, 255, 255), g_fontSmall);
    SYSTEMTIME st;
    GetLocalTime(&st);
    const int seed = st.wYear * 372 + st.wMonth * 31 + st.wDay;
    static const wchar_t* const kCond[4] = { L"晴れ", L"晴れ時々曇り", L"曇り", L"晴れ" };
    const wchar_t* cond = kCond[seed % 4];
    const int temp = 6 + (seed % 9);
    RECT city = { 0, 70, w, 104 };
    DrawTextInRect(hdc, L"東京", city, DT_CENTER | DT_SINGLELINE, RGB(255, 255, 255), g_fontBig);
    wchar_t tempText[16];
    FormatWideString(tempText, 16, L"%d°", temp);
    RECT trc = { 0, 104, w, 180 };
    DrawTextInRect(hdc, tempText, trc, DT_CENTER | DT_SINGLELINE, RGB(255, 255, 255), g_fontHuge);
    RECT crc = { 0, 182, w, 210 };
    DrawTextInRect(hdc, cond, crc, DT_CENTER | DT_SINGLELINE, RGB(255, 255, 255), g_fontMid);
    static const wchar_t* const kWeek[7] = { L"日", L"月", L"火", L"水", L"木", L"金", L"土" };
    for (int i = 0; i < 5; ++i) {
        int wd = (st.wDayOfWeek + i) % 7;
        const int hi = temp + ((seed + i * 3) % 5) - 2;
        const int lo = hi - 6;
        wchar_t row[64];
        FormatWideString(row, 64, L"%ls曜日        %d° / %d°", kWeek[wd], lo, hi);
        RECT rc = { 60, 226 + i * 34, w - 60, 226 + (i + 1) * 34 };
        DrawTextInRect(hdc, row, rc, DT_LEFT | DT_SINGLELINE, RGB(255, 255, 255), g_fontSmall);
    }
    DrawHomeBar(hdc, w, h, RGB(255, 255, 255));
}

// Calculator geometry shared by drawing and taps.
void CalcButtonRect(int w, int h, int index, RECT& out) {
    const int cols = 4;
    const int rows = 5;
    const int top = 150;
    const int gridH = h - top - 30;
    const int cellW = (w - 40) / cols;
    const int cellH = gridH / rows;
    int row = index / cols;
    int col = index % cols;
    int span = 1;
    if (index == 18) {  // '=' spans two columns (indices 18,19 visually)
        col = 2;
        span = 2;
    }
    out.left = 20 + col * cellW + 4;
    out.top = top + row * cellH + 4;
    out.right = 20 + (col + span) * cellW - 4;
    out.bottom = top + (row + 1) * cellH - 4;
}

const wchar_t* CalcLabel(int index) {
    static const wchar_t* const kLabels[19] = {
        L"C", L"⌫", L"%", L"÷",
        L"7", L"8", L"9", L"×",
        L"4", L"5", L"6", L"－",
        L"1", L"2", L"3", L"＋",
        L"0", L".", L"＝"
    };
    return kLabels[index];
}

void CalcPress(int index) {
    const wchar_t* label = CalcLabel(index);
    const wchar_t ch = label[0];
    if (ch >= L'0' && ch <= L'9') {
        if (g_calcFresh) {
            CopyWideString(g_calcDisplay, 32, L"");
            g_calcFresh = false;
        }
        if (wcslen(g_calcDisplay) < 14) {
            AppendWideChar(g_calcDisplay, 32, ch);
        }
        return;
    }
    if (ch == L'.') {
        if (g_calcFresh) {
            CopyWideString(g_calcDisplay, 32, L"0");
            g_calcFresh = false;
        }
        if (wcsstr(g_calcDisplay, L".") == nullptr) {
            AppendWideChar(g_calcDisplay, 32, L'.');
        }
        return;
    }
    if (label[0] == L'C') {
        CopyWideString(g_calcDisplay, 32, L"0");
        g_calcAcc = 0.0;
        g_calcOp = L'\0';
        g_calcFresh = true;
        return;
    }
    if (label[0] == 0x232B) {  // ⌫
        size_t len = wcslen(g_calcDisplay);
        if (len > 1) {
            g_calcDisplay[len - 1] = L'\0';
        } else {
            CopyWideString(g_calcDisplay, 32, L"0");
        }
        return;
    }
    if (ch == L'%') {
        double v = wcstod(g_calcDisplay, nullptr);
        FormatWideString(g_calcDisplay, 32, L"%.8g", v / 100.0);
        g_calcFresh = true;
        return;
    }
    // Operators and equals.
    wchar_t op = L'\0';
    if (label[0] == L'÷') op = L'/';
    if (label[0] == L'×') op = L'*';
    if (label[0] == 0xFF0D || label[0] == L'－') op = L'-';
    if (label[0] == L'＋') op = L'+';
    const bool isEquals = (label[0] == L'＝');
    if (op != L'\0' || isEquals) {
        const double cur = wcstod(g_calcDisplay, nullptr);
        if (g_calcOp != L'\0' && !g_calcFresh) {
            double result = g_calcAcc;
            if (g_calcOp == L'+') result = g_calcAcc + cur;
            if (g_calcOp == L'-') result = g_calcAcc - cur;
            if (g_calcOp == L'*') result = g_calcAcc * cur;
            if (g_calcOp == L'/') result = (cur == 0.0) ? 0.0 : g_calcAcc / cur;
            g_calcAcc = result;
        } else {
            g_calcAcc = cur;
        }
        FormatWideString(g_calcDisplay, 32, L"%.8g", g_calcAcc);
        g_calcOp = isEquals ? L'\0' : op;
        g_calcFresh = true;
    }
}

void DrawCalcApp(HDC hdc, int w, int h) {
    FillRectColor(hdc, 0, 0, w, h, RGB(0, 0, 0));
    DrawStatusBar(hdc, w, RGB(255, 255, 255));
    RECT back = { 10, 26, 130, 54 };
    DrawTextInRect(hdc, L"＜ ホーム", back, DT_LEFT | DT_VCENTER | DT_SINGLELINE, RGB(10, 132, 255), g_fontSmall);
    RECT disp = { 20, 66, w - 24, 140 };
    DrawTextInRect(hdc, g_calcDisplay, disp, DT_RIGHT | DT_VCENTER | DT_SINGLELINE, RGB(255, 255, 255), g_fontHuge);
    for (int i = 0; i < 19; ++i) {
        RECT rc;
        CalcButtonRect(w, h, i, rc);
        COLORREF bg = RGB(51, 51, 54);
        COLORREF fg = RGB(255, 255, 255);
        if (i < 3) {
            bg = RGB(165, 165, 170);
            fg = RGB(0, 0, 0);
        }
        if (i % 4 == 3 || i == 18) {
            bg = RGB(255, 149, 0);
        }
        DrawEllipseColor(hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, bg);
        if (i == 18) {
            DrawRoundRectColor(hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, (rc.bottom - rc.top) / 2, bg);
        }
        DrawTextInRect(hdc, CalcLabel(i), rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE, fg, g_fontMid);
    }
    DrawHomeBar(hdc, w, h, RGB(255, 255, 255));
}

void DrawNotesApp(HDC hdc, int w, int h) {
    NotesLoad();
    const int top = DrawAppShell(hdc, w, h, L"メモ");
    for (int y = top + 28; y < h - 30; y += 28) {
        DrawLineColor(hdc, 16, y, w - 16, y, RGB(230, 230, 234), 1);
    }
    RECT rc = { 18, top + 2, w - 18, h - 30 };
    const wchar_t* text = (g_notes[0] != L'\0') ? g_notes : L"キーボードで入力してください（自動保存）";
    DrawTextInRect(hdc, text, rc, DT_LEFT | DT_WORDBREAK, (g_notes[0] != L'\0') ? RGB(0, 0, 0) : RGB(150, 150, 155), g_fontSmall);
}

void DrawSettingsApp(HDC hdc, int w, int h) {
    const int top = DrawAppShell(hdc, w, h, L"設定");
    RECT label = { 18, top + 4, w - 18, top + 30 };
    DrawTextInRect(hdc, L"壁紙", label, DT_LEFT | DT_SINGLELINE, RGB(90, 90, 95), g_fontSmall);
    for (int i = 0; i < 4; ++i) {
        const int x = 20 + i * 74;
        const int y = top + 36;
        DrawRoundRectColor(hdc, x, y, 62, 44, 8, MixColor(WallpaperTop(i), WallpaperBottom(i), 1, 2));
        if (i == g_theme) {
            DrawRoundRectColor(hdc, x - 3, y - 3, 68, 50, 10, RGB(10, 132, 255));
            DrawRoundRectColor(hdc, x, y, 62, 44, 8, MixColor(WallpaperTop(i), WallpaperBottom(i), 1, 2));
        }
    }
    wchar_t info[256];
    FormatWideString(
        info,
        256,
        L"iOS風ランチャー for Brain\r\nバージョン 1.0\r\n対応機種: SHARP Brain (Windows CE 6.0)\r\n画面サイズ: %d x %d",
        GetSystemMetrics(SM_CXSCREEN),
        GetSystemMetrics(SM_CYSCREEN)
    );
    RECT irc = { 18, top + 100, w - 18, top + 220 };
    DrawTextInRect(hdc, info, irc, DT_LEFT | DT_WORDBREAK, RGB(0, 0, 0), g_fontSmall);
}

void DrawPhotosApp(HDC hdc, int w, int h) {
    const int top = DrawAppShell(hdc, w, h, L"写真");
    if (g_photoSel >= 0) {
        const int bands = 16;
        const int y0 = top + 6;
        const int y1 = h - 40;
        for (int i = 0; i < bands; ++i) {
            const COLORREF c = MixColor(RGB(255, 170, 60 + g_photoSel * 10), RGB(60, 60, 160 + g_photoSel * 8), i, bands - 1);
            FillRectColor(hdc, 16, y0 + (y1 - y0) * i / bands, w - 32, (y1 - y0) / bands + 1, c);
        }
        DrawEllipseColor(hdc, w - 120, y0 + 26, 44, 44, RGB(255, 240, 180));
        wchar_t cap[32];
        FormatWideString(cap, 32, L"写真 %d（タップで戻る）", g_photoSel + 1);
        RECT crc = { 16, y1 + 4, w - 16, y1 + 28 };
        DrawTextInRect(hdc, cap, crc, DT_CENTER | DT_SINGLELINE, RGB(0, 0, 0), g_fontSmall);
        return;
    }
    const int cols = 4;
    const int cell = (w - 40) / cols;
    for (int i = 0; i < 12; ++i) {
        const int x = 16 + (i % cols) * cell;
        const int y = top + 6 + (i / cols) * (cell + 6);
        const int bands = 6;
        for (int b = 0; b < bands; ++b) {
            const COLORREF c = MixColor(RGB(255, 170, 60 + i * 10), RGB(60, 60, 160 + i * 8), b, bands - 1);
            FillRectColor(hdc, x, y + cell * b / bands, cell - 6, cell / bands + 1, c);
        }
        DrawEllipseColor(hdc, x + cell - 34, y + 8, 16, 16, RGB(255, 240, 180));
    }
}

void DrawCameraApp(HDC hdc, int w, int h) {
    FillRectColor(hdc, 0, 0, w, h, RGB(20, 24, 30));
    DrawStatusBar(hdc, w, RGB(255, 255, 255));
    RECT back = { 10, 26, 130, 54 };
    DrawTextInRect(hdc, L"＜ ホーム", back, DT_LEFT | DT_VCENTER | DT_SINGLELINE, RGB(255, 255, 255), g_fontSmall);
    const int y0 = 70;
    const int y1 = h - 110;
    const int bands = 16;
    for (int i = 0; i < bands; ++i) {
        const COLORREF c = MixColor(RGB(140, 190, 235), RGB(90, 150, 90), i, bands - 1);
        FillRectColor(hdc, 30, y0 + (y1 - y0) * i / bands, w - 60, (y1 - y0) / bands + 1, c);
    }
    DrawEllipseColor(hdc, w - 130, y0 + 20, 40, 40, RGB(255, 244, 190));
    // Shutter button.
    DrawEllipseColor(hdc, w / 2 - 30, h - 92, 60, 60, RGB(255, 255, 255));
    DrawEllipseColor(hdc, w / 2 - 24, h - 86, 48, 48, RGB(230, 230, 234));
    if (g_flashTicks > 0) {
        FillRectColor(hdc, 0, 0, w, h, RGB(255, 255, 255));
    }
    DrawHomeBar(hdc, w, h, RGB(255, 255, 255));
}

void DrawMusicApp(HDC hdc, int w, int h) {
    const int top = DrawAppShell(hdc, w, h, L"ミュージック");
    static const wchar_t* const kTitles[3] = { L"Pi Song", L"Brain Beats", L"CE Memories" };
    static const wchar_t* const kArtists[3] = { L"Sharp Tones", L"Dictionary Club", L"Windows CE" };
    static const int kDurations[3] = { 214, 187, 243 };
    const int track = g_musicTrack % 3;
    const int artX = w / 2 - 70;
    const int artY = top + 4;
    const int bands = 12;
    for (int i = 0; i < bands; ++i) {
        const COLORREF c = MixColor(RGB(252, 60, 90), RGB(125, 80, 200), i, bands - 1);
        FillRectColor(hdc, artX, artY + 140 * i / bands, 140, 140 / bands + 1, c);
    }
    DrawGlyph(hdc, AppMusic, w / 2, artY + 70, 60);
    RECT trc = { 0, artY + 152, w, artY + 180 };
    DrawTextInRect(hdc, kTitles[track], trc, DT_CENTER | DT_SINGLELINE, RGB(0, 0, 0), g_fontMid);
    RECT arc = { 0, artY + 180, w, artY + 202 };
    DrawTextInRect(hdc, kArtists[track], arc, DT_CENTER | DT_SINGLELINE, RGB(120, 120, 125), g_fontSmall);
    // Progress bar.
    const int barY = artY + 216;
    DrawRoundRectColor(hdc, 40, barY, w - 80, 6, 3, RGB(220, 220, 224));
    const int dur = kDurations[track];
    const int prog = (dur > 0) ? g_musicProgress % (dur + 1) : 0;
    DrawRoundRectColor(hdc, 40, barY, (w - 80) * prog / dur, 6, 3, RGB(90, 90, 95));
    wchar_t ptext[32];
    FormatWideString(ptext, 32, L"%d:%02d / %d:%02d", prog / 60, prog % 60, dur / 60, dur % 60);
    RECT prc = { 0, barY + 8, w, barY + 30 };
    DrawTextInRect(hdc, ptext, prc, DT_CENTER | DT_SINGLELINE, RGB(90, 90, 95), g_fontTiny);
    // Controls: prev / play-pause / next circles.
    const int cy = barY + 62;
    DrawEllipseColor(hdc, w / 2 - 110, cy - 20, 40, 40, RGB(0, 0, 0));
    DrawEllipseColor(hdc, w / 2 - 30, cy - 30, 60, 60, RGB(0, 0, 0));
    DrawEllipseColor(hdc, w / 2 + 70, cy - 20, 40, 40, RGB(0, 0, 0));
    RECT prev = { w / 2 - 110, cy - 20, w / 2 - 70, cy + 20 };
    DrawTextInRect(hdc, L"|◀", prev, DT_CENTER | DT_VCENTER | DT_SINGLELINE, RGB(255, 255, 255), g_fontSmall);
    RECT next = { w / 2 + 70, cy - 20, w / 2 + 110, cy + 20 };
    DrawTextInRect(hdc, L"▶|", next, DT_CENTER | DT_VCENTER | DT_SINGLELINE, RGB(255, 255, 255), g_fontSmall);
    RECT play = { w / 2 - 30, cy - 30, w / 2 + 30, cy + 30 };
    DrawTextInRect(hdc, g_musicPlaying ? L"❚❚" : L"▶", play, DT_CENTER | DT_VCENTER | DT_SINGLELINE, RGB(255, 255, 255), g_fontMid);
}

void DrawPhoneApp(HDC hdc, int w, int h) {
    const int top = DrawAppShell(hdc, w, h, L"電話");
    RECT disp = { 20, top, w - 20, top + 44 };
    const wchar_t* shown = (g_dial[0] != L'\0') ? g_dial : L" ";
    DrawTextInRect(hdc, shown, disp, DT_CENTER | DT_VCENTER | DT_SINGLELINE, RGB(0, 0, 0), g_fontBig);
    if (g_calling) {
        wchar_t ct[32];
        FormatWideString(ct, 32, L"発信中 %d:%02d", g_callSeconds / 60, g_callSeconds % 60);
        RECT crc = { 20, top + 44, w - 20, top + 68 };
        DrawTextInRect(hdc, ct, crc, DT_CENTER | DT_SINGLELINE, RGB(52, 199, 89), g_fontSmall);
    }
    static const wchar_t* const kKeys[12] = {
        L"1", L"2", L"3", L"4", L"5", L"6", L"7", L"8", L"9", L"*", L"0", L"#"
    };
    const int cols = 3;
    const int cellW = 76;
    const int cellH = 52;
    const int x0 = (w - cellW * cols) / 2;
    const int y0 = top + 76;
    for (int i = 0; i < 12; ++i) {
        const int x = x0 + (i % cols) * cellW;
        const int y = y0 + (i / cols) * cellH;
        DrawEllipseColor(hdc, x + 8, y + 2, cellW - 16, cellH - 6, RGB(242, 242, 247));
        RECT rc = { x, y, x + cellW, y + cellH };
        DrawTextInRect(hdc, kKeys[i], rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE, RGB(0, 0, 0), g_fontMid);
    }
    const int by = y0 + 4 * cellH + 6;
    DrawEllipseColor(hdc, w / 2 - 28, by, 56, 56, g_calling ? RGB(255, 59, 48) : RGB(52, 199, 89));
    DrawGlyph(hdc, AppPhone, w / 2, by + 28, 30);
}

void DrawListApp(HDC hdc, int w, int h, const wchar_t* title, const wchar_t* const* rows, int rowCount, const wchar_t* footer) {
    const int top = DrawAppShell(hdc, w, h, title);
    int y = top + 2;
    for (int i = 0; i < rowCount; ++i) {
        RECT rc = { 18, y, w - 18, y + 30 };
        DrawTextInRect(hdc, rows[i], rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE, RGB(0, 0, 0), g_fontSmall);
        y += 32;
        DrawLineColor(hdc, 18, y, w - 18, y, RGB(232, 232, 236), 1);
        y += 2;
    }
    if (footer != nullptr) {
        RECT frc = { 18, y + 8, w - 18, y + 60 };
        DrawTextInRect(hdc, footer, frc, DT_LEFT | DT_WORDBREAK, RGB(120, 120, 125), g_fontTiny);
    }
}

void DrawApp(HDC hdc, int w, int h) {
    switch (g_currentApp) {
    case AppClock:
        DrawClockApp(hdc, w, h);
        break;
    case AppCalendar:
        DrawCalendarApp(hdc, w, h);
        break;
    case AppWeather:
        DrawWeatherApp(hdc, w, h);
        break;
    case AppCalc:
        DrawCalcApp(hdc, w, h);
        break;
    case AppNotes:
        DrawNotesApp(hdc, w, h);
        break;
    case AppSettings:
        DrawSettingsApp(hdc, w, h);
        break;
    case AppPhotos:
        DrawPhotosApp(hdc, w, h);
        break;
    case AppCamera:
        DrawCameraApp(hdc, w, h);
        break;
    case AppMusic:
        DrawMusicApp(hdc, w, h);
        break;
    case AppPhone:
        DrawPhoneApp(hdc, w, h);
        break;
    case AppMessages: {
        const int top = DrawAppShell(hdc, w, h, L"メッセージ");
        DrawRoundRectColor(hdc, 18, top + 6, 300, 36, 14, RGB(232, 232, 236));
        RECT a = { 28, top + 6, 308, top + 42 };
        DrawTextInRect(hdc, L"Brain買ったよ", a, DT_LEFT | DT_VCENTER | DT_SINGLELINE, RGB(0, 0, 0), g_fontSmall);
        DrawRoundRectColor(hdc, w - 330, top + 54, 312, 36, 14, RGB(52, 199, 89));
        RECT b = { w - 320, top + 54, w - 28, top + 90 };
        DrawTextInRect(hdc, L"iOS風の画面にした", b, DT_LEFT | DT_VCENTER | DT_SINGLELINE, RGB(255, 255, 255), g_fontSmall);
        DrawRoundRectColor(hdc, 18, top + 102, 300, 36, 14, RGB(232, 232, 236));
        RECT c = { 28, top + 102, 308, top + 138 };
        DrawTextInRect(hdc, L"そっくり！", c, DT_LEFT | DT_VCENTER | DT_SINGLELINE, RGB(0, 0, 0), g_fontSmall);
        break;
    }
    case AppMail: {
        static const wchar_t* const kRows[] = {
            L"Apple - ご注文の確認",
            L"Brain Library - 新着コンテンツのお知らせ",
            L"学校 - 来週の時間割について",
            L"Sharp - アップデート情報"
        };
        DrawListApp(hdc, w, h, L"メール", kRows, 4, L"受信トレイ（モック表示）");
        break;
    }
    case AppSafari: {
        const int top = DrawAppShell(hdc, w, h, L"Safari");
        DrawRoundRectColor(hdc, 30, top + 2, w - 60, 32, 10, RGB(242, 242, 247));
        RECT arc = { 40, top + 2, w - 40, top + 34 };
        DrawTextInRect(hdc, L"apple.com/jp", arc, DT_CENTER | DT_VCENTER | DT_SINGLELINE, RGB(0, 0, 0), g_fontSmall);
        RECT t1 = { 30, top + 52, w - 30, top + 92 };
        DrawTextInRect(hdc, L"iPhone", t1, DT_LEFT | DT_SINGLELINE, RGB(0, 0, 0), g_fontBig);
        FillRectColor(hdc, 30, top + 100, w - 60, 90, RGB(200, 215, 235));
        RECT t2 = { 30, top + 204, w - 30, top + 260 };
        DrawTextInRect(hdc, L"これはBrain上で動くモックページです。実際の通信はしません。", t2, DT_LEFT | DT_WORDBREAK, RGB(90, 90, 95), g_fontSmall);
        break;
    }
    case AppMaps: {
        const int top = DrawAppShell(hdc, w, h, L"マップ");
        FillRectColor(hdc, 0, top, w, h - top, RGB(215, 235, 200));
        DrawLineColor(hdc, 0, top + 90, w, top + 90, RGB(255, 255, 255), 14);
        DrawLineColor(hdc, 0, top + 200, w, top + 200, RGB(255, 255, 255), 14);
        DrawLineColor(hdc, w / 3, top, w / 3, h, RGB(255, 255, 255), 14);
        DrawLineColor(hdc, w * 2 / 3, top, w * 2 / 3, h, RGB(255, 255, 255), 14);
        DrawLineColor(hdc, 0, top + 145, w, top + 145, RGB(255, 214, 90), 5);
        FillRectColor(hdc, 0, h - 90, w, 26, RGB(170, 205, 240));
        DrawEllipseColor(hdc, w / 2 - 13, top + 128, 26, 26, RGB(255, 59, 48));
        RECT prc = { w / 2 - 60, top + 158, w / 2 + 60, top + 180 };
        DrawTextInRect(hdc, L"現在地", prc, DT_CENTER | DT_SINGLELINE, RGB(0, 0, 0), g_fontSmall);
        break;
    }
    case AppHealth: {
        const int top = DrawAppShell(hdc, w, h, L"ヘルスケア");
        static const COLORREF kRing[3] = { RGB(255, 45, 85), RGB(52, 199, 89), RGB(90, 200, 250) };
        static const double kFrac[3] = { 0.72, 0.45, 0.85 };
        for (int ring = 0; ring < 3; ++ring) {
            const int cx = w / 2;
            const int cy = top + 120;
            const int r = 84 - ring * 20;
            for (int i = 0; i <= 60; ++i) {
                const double frac = kFrac[ring] * i / 60.0;
                const double ang = -3.14159265 / 2.0 + frac * 2.0 * 3.14159265;
                const int x = cx + static_cast<int>(cos(ang) * r);
                const int y = cy + static_cast<int>(sin(ang) * r);
                DrawEllipseColor(hdc, x - 5, y - 5, 10, 10, kRing[ring]);
            }
        }
        RECT trc = { 18, top + 226, w - 18, top + 320 };
        DrawTextInRect(hdc, L"ムーブ 320/450 kcal\r\nエクササイズ 14/30 分\r\nスタンド 7/12 時間", trc, DT_LEFT | DT_WORDBREAK, RGB(0, 0, 0), g_fontSmall);
        break;
    }
    case AppStore: {
        static const wchar_t* const kRows[] = {
            L"円周率の小説 - ブック",
            L"appmain - ユーティリティ",
            L"Brain英単語 - 教育",
            L"おみくじ - エンターテインメント"
        };
        DrawListApp(hdc, w, h, L"App Store", kRows, 4, L"モック表示です。実際の購入はできません。");
        break;
    }
    case AppTips: {
        static const wchar_t* const kRows[] = {
            L"ホーム画面で左右にスワイプするとページが切り替わります",
            L"アプリ画面の下のバーをタップするとホームに戻ります",
            L"メモは自動で保存されます",
            L"設定で壁紙の色を変えられます"
        };
        DrawListApp(hdc, w, h, L"ヒント", kRows, 4, nullptr);
        break;
    }
    case AppVoice: {
        const int top = DrawAppShell(hdc, w, h, L"ボイスメモ");
        wchar_t ttext[32];
        FormatWideString(ttext, 32, L"%d:%02d", g_recSeconds / 60, g_recSeconds % 60);
        RECT trc = { 0, top + 30, w, top + 80 };
        DrawTextInRect(hdc, ttext, trc, DT_CENTER | DT_SINGLELINE, RGB(0, 0, 0), g_fontBig);
        DrawEllipseColor(hdc, w / 2 - 34, top + 130, 68, 68, RGB(255, 59, 48));
        if (!g_recording) {
            DrawEllipseColor(hdc, w / 2 - 24, top + 140, 48, 48, RGB(255, 255, 255));
            DrawEllipseColor(hdc, w / 2 - 17, top + 147, 34, 34, RGB(255, 59, 48));
        }
        RECT hrc = { 0, top + 214, w, top + 240 };
        DrawTextInRect(hdc, g_recording ? L"録音中…タップで停止" : L"タップで録音開始（モック）", hrc, DT_CENTER | DT_SINGLELINE, RGB(90, 90, 95), g_fontSmall);
        break;
    }
    case AppStocks: {
        static const wchar_t* const kRows[] = {
            L"シャープ 684.5 +1.2%",
            L"Apple 232.1 +0.8%",
            L"任天堂 8,120 -0.4%",
            L"ソニー 3,240 +2.1%"
        };
        DrawListApp(hdc, w, h, L"株価", kRows, 4, L"モック表示です。実際の株価ではありません。");
        break;
    }
    case AppPodcast: {
        static const wchar_t* const kRows[] = {
            L"#12 円周率を100万桁読む",
            L"#11 Brain改造入門",
            L"#10 CEアプリ開発の話"
        };
        DrawListApp(hdc, w, h, L"Podcast", kRows, 3, L"モック表示です。");
        break;
    }
    default: {
        const int top = DrawAppShell(hdc, w, h, AppName(g_currentApp));
        RECT rc = { 18, top + 10, w - 18, top + 60 };
        DrawTextInRect(hdc, L"このアプリは準備中です。", rc, DT_LEFT | DT_SINGLELINE, RGB(90, 90, 95), g_fontSmall);
        break;
    }
    }
    if (g_currentApp != AppWeather && g_currentApp != AppCalc && g_currentApp != AppCamera) {
        DrawHomeBar(hdc, w, h, RGB(0, 0, 0));
    }
}

// ---------------- Input handling ----------------
int g_downX = -1;
int g_downY = -1;

void GoHome(HWND hwnd) {
    g_view = View::Home;
    g_currentApp = -1;
    g_photoSel = -1;
    InvalidateRect(hwnd, nullptr, TRUE);
}

void OpenApp(HWND hwnd, int app) {
    g_currentApp = app;
    g_view = View::App;
    if (app == AppCalendar) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        g_calYear = st.wYear;
        g_calMonth = st.wMonth;
    }
    if (app == AppNotes) {
        NotesLoad();
    }
    InvalidateRect(hwnd, nullptr, TRUE);
}

bool InRect(int x, int y, const RECT& rc) {
    return x >= rc.left && x < rc.right && y >= rc.top && y < rc.bottom;
}

void HandleAppTap(HWND hwnd, int x, int y, int w, int h) {
    // Home bar.
    if (y > h - 26 && x > w / 2 - 120 && x < w / 2 + 120) {
        GoHome(hwnd);
        return;
    }
    // Back button (weather/calc/camera draw their own but share the zone).
    if (x < 130 && y >= 24 && y < 58) {
        GoHome(hwnd);
        return;
    }
    const int top = 64;
    switch (g_currentApp) {
    case AppCalc:
        for (int i = 0; i < 19; ++i) {
            RECT rc;
            CalcButtonRect(w, h, i, rc);
            if (InRect(x, y, rc)) {
                CalcPress(i);
                InvalidateRect(hwnd, nullptr, TRUE);
                return;
            }
        }
        break;
    case AppCalendar: {
        RECT prev = { 16, top, 70, top + 36 };
        RECT next = { w - 70, top, w - 16, top + 36 };
        if (InRect(x, y, prev)) {
            --g_calMonth;
            if (g_calMonth < 1) {
                g_calMonth = 12;
                --g_calYear;
            }
            InvalidateRect(hwnd, nullptr, TRUE);
        } else if (InRect(x, y, next)) {
            ++g_calMonth;
            if (g_calMonth > 12) {
                g_calMonth = 1;
                ++g_calYear;
            }
            InvalidateRect(hwnd, nullptr, TRUE);
        }
        break;
    }
    case AppSettings:
        for (int i = 0; i < 4; ++i) {
            RECT rc = { 20 + i * 74, top + 36, 20 + i * 74 + 62, top + 80 };
            if (InRect(x, y, rc)) {
                g_theme = i;
                InvalidateRect(hwnd, nullptr, TRUE);
                return;
            }
        }
        break;
    case AppPhotos: {
        if (g_photoSel >= 0) {
            g_photoSel = -1;
            InvalidateRect(hwnd, nullptr, TRUE);
            return;
        }
        const int cols = 4;
        const int cell = (w - 40) / cols;
        for (int i = 0; i < 12; ++i) {
            RECT rc = { 16 + (i % cols) * cell, top + 6 + (i / cols) * (cell + 6),
                        16 + (i % cols) * cell + cell - 6, top + 6 + (i / cols) * (cell + 6) + cell };
            if (InRect(x, y, rc)) {
                g_photoSel = i;
                InvalidateRect(hwnd, nullptr, TRUE);
                return;
            }
        }
        break;
    }
    case AppCamera: {
        const int dx = x - w / 2;
        const int dy = y - (h - 62);
        if (dx * dx + dy * dy < 34 * 34) {
            g_flashTicks = 2;
            InvalidateRect(hwnd, nullptr, TRUE);
        }
        break;
    }
    case AppMusic: {
        const int artY = top + 4;
        const int barY = artY + 216;
        const int cy = barY + 62;
        const int dxp = x - w / 2;
        const int dyp = y - cy;
        if (dxp * dxp + dyp * dyp < 32 * 32) {
            g_musicPlaying = !g_musicPlaying;
            InvalidateRect(hwnd, nullptr, TRUE);
            return;
        }
        const int dxPrev = x - (w / 2 - 90);
        if (dxPrev * dxPrev + dyp * dyp < 22 * 22) {
            g_musicTrack = (g_musicTrack + 2) % 3;
            g_musicProgress = 0;
            InvalidateRect(hwnd, nullptr, TRUE);
            return;
        }
        const int dxNext = x - (w / 2 + 90);
        if (dxNext * dxNext + dyp * dyp < 22 * 22) {
            g_musicTrack = (g_musicTrack + 1) % 3;
            g_musicProgress = 0;
            InvalidateRect(hwnd, nullptr, TRUE);
            return;
        }
        break;
    }
    case AppPhone: {
        static const wchar_t* const kKeys[12] = {
            L"1", L"2", L"3", L"4", L"5", L"6", L"7", L"8", L"9", L"*", L"0", L"#"
        };
        const int cellW = 76;
        const int cellH = 52;
        const int x0 = (w - cellW * 3) / 2;
        const int y0 = top + 76;
        for (int i = 0; i < 12; ++i) {
            RECT rc = { x0 + (i % 3) * cellW, y0 + (i / 3) * cellH, x0 + (i % 3) * cellW + cellW, y0 + (i / 3) * cellH + cellH };
            if (InRect(x, y, rc)) {
                if (wcslen(g_dial) < 20) {
                    AppendWideChar(g_dial, 24, kKeys[i][0]);
                }
                InvalidateRect(hwnd, nullptr, TRUE);
                return;
            }
        }
        const int by = y0 + 4 * cellH + 6;
        const int dx = x - w / 2;
        const int dy = y - (by + 28);
        if (dx * dx + dy * dy < 30 * 30) {
            g_calling = !g_calling;
            if (g_calling) {
                g_callSeconds = 0;
            }
            InvalidateRect(hwnd, nullptr, TRUE);
        }
        break;
    }
    case AppVoice: {
        const int dx = x - w / 2;
        const int dy = y - (top + 164);
        if (dx * dx + dy * dy < 42 * 42) {
            g_recording = !g_recording;
            if (g_recording) {
                g_recSeconds = 0;
            }
            InvalidateRect(hwnd, nullptr, TRUE);
        }
        break;
    }
    default:
        break;
    }
}

void HandleTap(HWND hwnd, int x, int y) {
    RECT client;
    GetClientRect(hwnd, &client);
    const int w = client.right - client.left;
    const int h = client.bottom - client.top;

    if (g_view == View::Lock) {
        g_view = View::Home;
        InvalidateRect(hwnd, nullptr, TRUE);
        return;
    }
    if (g_view == View::App) {
        HandleAppTap(hwnd, x, y, w, h);
        return;
    }
    // Home: dock first, then grid icons.
    int dockCount = 0;
    const int* dock = DockApps(dockCount);
    for (int i = 0; i < dockCount; ++i) {
        RECT rc;
        DockIconRect(w, h, i, rc);
        if (InRect(x, y, rc)) {
            OpenApp(hwnd, dock[i]);
            return;
        }
    }
    int count = 0;
    const int* apps = HomePageApps(g_homePage, count);
    for (int i = 0; i < count; ++i) {
        if (apps[i] < 0) {
            continue;
        }
        RECT rc;
        HomeIconRect(w, h, i, rc);
        if (InRect(x, y, rc)) {
            OpenApp(hwnd, apps[i]);
            return;
        }
    }
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        g_fontHuge = CreateFontW(-64, 0, 0, 0, FW_LIGHT, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"");
        g_fontBig = CreateFontW(-32, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"");
        g_fontMid = CreateFontW(-20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"");
        g_fontSmall = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"");
        g_fontTiny = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"");
        SetTimer(hwnd, 1, 1000, nullptr);
        return 0;
    }

    case WM_TIMER:
        if (g_musicPlaying) {
            ++g_musicProgress;
        }
        if (g_calling) {
            ++g_callSeconds;
        }
        if (g_recording) {
            ++g_recSeconds;
        }
        if (g_flashTicks > 0) {
            --g_flashTicks;
        }
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;

    case WM_LBUTTONDOWN:
        g_downX = static_cast<int>(LOWORD(lParam));
        g_downY = static_cast<int>(HIWORD(lParam));
        return 0;

    case WM_LBUTTONUP: {
        const int x = static_cast<int>(LOWORD(lParam));
        const int y = static_cast<int>(HIWORD(lParam));
        if (g_view == View::Home && g_downX >= 0) {
            const int dx = x - g_downX;
            if (dx < -40 && g_homePage < kPageCount - 1) {
                ++g_homePage;
                InvalidateRect(hwnd, nullptr, TRUE);
                g_downX = -1;
                return 0;
            }
            if (dx > 40 && g_homePage > 0) {
                --g_homePage;
                InvalidateRect(hwnd, nullptr, TRUE);
                g_downX = -1;
                return 0;
            }
        }
        g_downX = -1;
        HandleTap(hwnd, x, y);
        return 0;
    }

    case WM_CHAR: {
        if (g_view == View::App && g_currentApp == AppNotes) {
            const wchar_t ch = static_cast<wchar_t>(wParam);
            NotesLoad();
            if (ch == L'\b') {
                const size_t len = wcslen(g_notes);
                if (len > 0) {
                    g_notes[len - 1] = L'\0';
                }
            } else if (ch == L'\r' || ch == L'\n') {
                AppendWideChar(g_notes, 1024, L'\n');
            } else if (ch >= 32) {
                AppendWideChar(g_notes, 1024, ch);
            }
            NotesSave();
            InvalidateRect(hwnd, nullptr, TRUE);
        }
        return 0;
    }

    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            if (g_view == View::App) {
                GoHome(hwnd);
            } else if (g_view == View::Home) {
                g_view = View::Lock;
                InvalidateRect(hwnd, nullptr, TRUE);
            } else {
                DestroyWindow(hwnd);
            }
            return 0;
        }
        break;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (hdc != nullptr) {
            RECT client;
            GetClientRect(hwnd, &client);
            const int w = client.right - client.left;
            const int h = client.bottom - client.top;
            if (g_view == View::Lock) {
                DrawLock(hdc, w, h);
            } else if (g_view == View::Home) {
                DrawHome(hdc, w, h);
            } else {
                DrawApp(hdc, w, h);
            }
        }
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_DESTROY:
        KillTimer(hwnd, 1);
        if (g_fontHuge != nullptr) DeleteObject(g_fontHuge);
        if (g_fontBig != nullptr) DeleteObject(g_fontBig);
        if (g_fontMid != nullptr) DeleteObject(g_fontMid);
        if (g_fontSmall != nullptr) DeleteObject(g_fontSmall);
        if (g_fontTiny != nullptr) DeleteObject(g_fontTiny);
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

// Windows CE is Unicode-only, and its entry point is called WinMain
// even though the command line is wide. Desktop Windows built with
// UNICODE expects the same function to be named wWinMain instead.
#if defined(_WIN32_WCE)
#define APPMAIN_ENTRY_POINT WinMain
#else
#define APPMAIN_ENTRY_POINT wWinMain
#endif

int WINAPI APPMAIN_ENTRY_POINT(
    HINSTANCE hInstance,
    HINSTANCE hPrevInstance,
    LPWSTR lpCmdLine,
    int nCmdShow) {
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);
    UNREFERENCED_PARAMETER(nCmdShow);

    const wchar_t* className = L"IosBrainWindowClass";
    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = className;

    if (RegisterClassW(&wc) == 0) {
        return 1;
    }

    const int screenWidth = GetSystemMetrics(SM_CXSCREEN);
    const int screenHeight = GetSystemMetrics(SM_CYSCREEN);

    HWND hwnd = CreateWindowExW(
        0,
        className,
        L"iOS Brain",
        WS_POPUP | WS_VISIBLE,
        0,
        0,
        screenWidth,
        screenHeight,
        nullptr,
        nullptr,
        hInstance,
        nullptr
    );

    if (hwnd == nullptr) {
        return 1;
    }

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    return static_cast<int>(msg.wParam);
}
