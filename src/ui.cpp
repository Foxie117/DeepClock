#include "ui.h"
#include <commctrl.h>
#include <cwchar>

namespace {
constexpr auto bg = RGB(24, 28, 34);
constexpr auto border = RGB(51, 60, 69);
constexpr auto card = RGB(12, 16, 21);
constexpr auto surface = RGB(37, 44, 53);
constexpr auto raised = RGB(49, 59, 70);
constexpr auto white = RGB(238, 243, 249);
constexpr auto minor = RGB(164, 179, 194);
constexpr auto mint = RGB(91, 236, 201);
constexpr auto amber = RGB(255, 195, 106);

// Owner-drawn buttons receive a separate DC, outside the parent's back buffer.
class ButtonBuffer {
    HDC target, memory;
    HBITMAP image;
    HGDIOBJ old;
    int width, height;
public:
    explicit ButtonBuffer(const DRAWITEMSTRUCT& item) :
        target(item.hDC), memory(CreateCompatibleDC(target)),
        image(nullptr), old(nullptr),
        width(item.rcItem.right - item.rcItem.left),
        height(item.rcItem.bottom - item.rcItem.top) {
        if (memory) image = CreateCompatibleBitmap(target, width, height);
        if (image) old = SelectObject(memory, image);
    }
    HDC dc() const { return old ? memory : target; }
    ~ButtonBuffer() {
        if (old) {
            BitBlt(target, 0, 0, width, height, memory, 0, 0, SRCCOPY);
            SelectObject(memory, old);
        }
        if (image) DeleteObject(image);
        if (memory) DeleteDC(memory);
    }
};

class Canvas {
    HDC dc;
    const View& view;
    int saved;
    int p(int n) const { return view.px(n); }
public:
    Canvas(HDC output, const View& v) : dc(output), view(v), saved(SaveDC(dc)) {
        SelectObject(dc, GetStockObject(DC_BRUSH));
        SelectObject(dc, GetStockObject(NULL_PEN));
        SetBkMode(dc, TRANSPARENT);
    }
    ~Canvas() { RestoreDC(dc, saved); }

    void box(int x, int y, int w, int h, int r, COLORREF fill) {
        SetDCBrushColor(dc, fill);
        if (r) {
            RoundRect(dc, p(x), p(y), p(x+w)+1, p(y+h)+1, p(r*2), p(r*2));
        } else {
            RECT rect{p(x),p(y),p(x+w),p(y+h)};
            FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        }
    }
    void text(const wchar_t* str, int x, int y, int w, int h, int size, COLORREF color,
              int weight = 400, UINT align = DT_LEFT) {
        HFONT font = CreateFontW(-p(size), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                         CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        auto old = SelectObject(dc, font);
        RECT rect{p(x),p(y),p(x+w),p(y+h)};
        SetTextColor(dc, color);
        DrawTextW(dc, str, -1, &rect, DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER |
                                      DT_END_ELLIPSIS | align);
        SelectObject(dc, old);
        DeleteObject(font);
    }

    void digit(int x, int y, int n, int scale, COLORREF color) {
        constexpr BYTE masks[]{0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
        auto bar = [&](int bit, int left, int top, bool vertical) {
            POINT pts[]{{0,2},{2,0},{13,0},{15,2},{13,4},{2,4}};
            for (auto& pt : pts) {
                int dx = left + (vertical ? pt.y : pt.x);
                int dy = top + (vertical ? pt.x : pt.y);
                pt = {p(x) + MulDiv(p(dx),scale,100), p(y) + MulDiv(p(dy),scale,100)};
            }
            SetDCBrushColor(dc, masks[n] & bit ? color : RGB(23, 31, 38));
            Polygon(dc, pts, _countof(pts));
        };
        bar(1,3,0,false);
        bar(2,17,3,true);
        bar(4,17,20,true);
        bar(8,3,34,false);
        bar(16,0,20,true);
        bar(32,0,3,true);
        bar(64,3,17,false);
    }

    void timeField(int x, int n, const wchar_t* title, bool point) {
        const int offset = point ? 4 : 0;
        digit(x-24-offset, 151, n/10, 100, white);
        digit(x+3+offset, 151, n%10, 100, white);
        if (point) box(x-2,185,4,4,2,mint);
        text(title, x-65, 119, 130, 24, 13, minor, 500, DT_CENTER);
    }
};

LRESULT CALLBACK mouseTracking(HWND button, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    auto& view = *reinterpret_cast<View*>(data);
    if (msg == WM_ERASEBKGND) return TRUE;
    if (msg == WM_MOUSEMOVE && view.hover != static_cast<int>(id)) {
        view.hover = static_cast<int>(id);
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, button, 0};
        TrackMouseEvent(&track);
        InvalidateRect(button, nullptr, FALSE);
    }
    if (msg == WM_MOUSELEAVE || (msg == WM_SHOWWINDOW && !w)) {
        if (view.hover == static_cast<int>(id)) view.hover = 0;
        InvalidateRect(button, nullptr, FALSE);
    }
    if (msg == WM_SETCURSOR) {
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return TRUE;
    }
    return DefSubclassProc(button, msg, w, l);
}
} // namespace

void View::createButtons(HWND window) {
    for (const auto& c : controls) {
        const bool conditional = c.id == CpuGuide || c.id == ChooseGpu;
        auto button = CreateWindowExW(0, L"BUTTON", c.label(status.cpuError),
                WS_CHILD | WS_TABSTOP | BS_OWNERDRAW | (conditional ? 0 : WS_VISIBLE),
                0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(c.id)),
                GetModuleHandleW(nullptr), nullptr);
        SetWindowSubclass(button, mouseTracking, c.id, reinterpret_cast<DWORD_PTR>(this));
    }
    layout(window);
}

void View::syncLabels(HWND window) const {
    // Keep accessible names and WM_GETTEXT in sync with the painted labels.
    for (const auto& c : controls) {
        const auto button = GetDlgItem(window, c.id);
        wchar_t current[64]{};
        GetWindowTextW(button, current, _countof(current));
        const auto label = c.label(status.cpuError);
        if (wcscmp(current, label) != 0) SetWindowTextW(button, label);
    }
}

void View::layout(HWND window) const {
    for (const auto& c : controls)
        MoveWindow(GetDlgItem(window, c.id), px(c.x), px(c.y),
                   px(c.width), px(c.height), TRUE);
}

void View::drawButton(const DRAWITEMSTRUCT& item) const {
    ButtonBuffer buffer(item);
    Canvas g(buffer.dc(), *this);
    const int id = item.CtlID;
    const auto& c = controls[id - Hour24];
    const auto label = c.label(status.cpuError);
    const int w = c.width, h = c.height;
    const bool on = (id == Hour24 && !settings.twelve) || (id == Hour12 && settings.twelve) ||
                    (id == ShowCpu && settings.sensor == Sensor::Cpu) ||
                    (id == ShowGpu && settings.sensor == Sensor::Gpu) ||
                    (id == HideSensor && settings.sensor == Sensor::Off);
    const bool down = (item.itemState & ODS_SELECTED) != 0;
    const bool hot = id == hover;
    const bool focus = (item.itemState & (ODS_FOCUS | ODS_NOFOCUSRECT)) == ODS_FOCUS;
    const bool segment = id <= HideSensor;
    g.box(0,0,w,h,0, segment ? card : bg);
    if (id == Startup) {
        g.text(label, 0,0, w-65,h, 15, hot ? mint : white, 500);
        g.box(w-46,8,46,24,12, startup ? mint : (hot ? minor : RGB(79,92,106)));
        g.box(w-(startup ? 21 : 43),11,18,18,9, startup ? card : white);
    } else {
        const bool solid = id == ToTray;
        const bool action = id == CpuGuide || id == ChooseGpu;
        COLORREF fill = solid ? (hot ? RGB(126,250,220) : mint) :
                        on ? RGB(30,75,70) : hot ? raised : segment ? card : surface;
        if (down) fill = solid ? RGB(70,206,176) : RGB(45,64,69);
        g.box(0,0,w,h,7,fill);
        g.text(label, 0,0,w,h, action ? 13 : 15,
               solid ? card : on || action ? mint : white, 600, DT_CENTER);
    }
    if (focus) {
        auto rect = item.rcItem;
        InflateRect(&rect, -2,-2);
        DrawFocusRect(buffer.dc(), &rect);
    }
}

void View::paint(HDC dc) const {
    Canvas g(dc,*this);
    g.box(0,0,width,height,0,bg);
    const bool connected = status.error == ERROR_SUCCESS;
    g.text(L"AK620 DIGITAL PRO",30,0,230,54,16,white,600);
    const wchar_t* state = connected ? tr(L"Подключено", L"Connected") :
                           status.error == ERROR_IO_PENDING ? tr(L"Поиск USB", L"Searching USB") :
                           tr(L"Нет связи", L"Disconnected");
    g.text(state,268,0,145,54,14,connected ? mint : amber,500,DT_RIGHT);
    g.box(422,23,8,8,4,connected ? mint : amber);
    g.box(28,54,404,164,16,border);
    g.box(29,55,402,162,15,card);
    if (status.zeroTest) {
        g.text(tr(L"Тест 0 °C · 10 секунд", L"0 °C test · 10 seconds"),30,56,400,58,14,mint,500,DT_CENTER);
    } else if (settings.sensor == Sensor::Off) {
        g.text(tr(L"Температура отключена", L"Temperature off"),30,56,400,58,14,minor,400,DT_CENTER);
    } else if (status.celsius) {
        const int t = status.celsius;
        const int x = t > 99 ? 193 : 207;
        const auto color = t >= 90 ? RGB(255,105,95) : t >= 80 ? amber : mint;
        g.text(settings.sensor == Sensor::Gpu ? L"GPU" : L"CPU",x-55,58,43,54,14,minor,600,DT_RIGHT);
        if (t > 99) g.digit(x,66,1,100,color);
        const int offset = t > 99 ? 27 : 0;
        if (t >= 10) g.digit(x+offset,66,t/10%10,100,color);
        g.digit(x+offset+27,66,t%10,100,color);
        g.text(L"°C",x+offset+54,60,44,32,20,color,600);
    } else {
        g.text(connected ? tr(L"Нет показаний", L"No reading") :
                           tr(L"Ожидание панели", L"Waiting for the panel"),
               30,56,400,58,14,minor,500,DT_CENTER);
    }
    g.box(56,113,348,1,0,RGB(34,43,52));
    g.box(167,133,1,56,0,RGB(34,43,52));
    g.box(292,133,1,56,0,RGB(34,43,52));
    g.timeField(106, displayHour(status.time.hour,settings.twelve),tr(L"USAGE · часы", L"USAGE · hours"),false);
    g.timeField(230, status.time.minute,tr(L"POWER · мин", L"POWER · min"),false);
    g.timeField(354, status.time.second,tr(L"FREQ · сек", L"FREQ · sec"),true);

    g.text(tr(L"Формат времени", L"Time format"),30,243,156,40,15,white,500);
    g.text(tr(L"Температура", L"Temperature"),30,295,156,40,15,white,500);
    g.box(196,241,236,44,10,card);
    g.box(196,293,236,44,10,card);

    const wchar_t *first, *second;
    wchar_t errorLine[128]{};
    bool warn = false;
    if (!connected) {
        swprintf_s(errorLine,tr(L"Ожидание USB  ·  код %lu", L"Waiting for USB  ·  code %lu"),status.error);
        first = status.error == ERROR_NOT_FOUND ? tr(L"Панель не найдена", L"Panel not found") : errorLine;
        second = tr(L"Проверьте USB и закройте другие программы DeepCool.",
                    L"Check the USB connection and close other DeepCool apps.");
        warn = true;
    } else if (settings.sensor == Sensor::Off) {
        first = tr(L"Опрос датчиков выключен", L"Sensor polling is off");
        second = tr(L"На панели могут остаться 0 °C и значок термометра.",
                    L"The panel may still show 0 °C and the thermometer icon.");
    } else if (needsGuide()) {
        first = status.cpuError == -1 ? tr(L"Нужно разрешение Windows", L"Windows permission required") :
                status.cpuError == -2 ? tr(L"Драйвер PawnIO не найден", L"PawnIO driver not found") :
                status.cpuError == -3 ? tr(L"Процессор не поддерживается", L"Unsupported processor") :
                tr(L"Нет данных о температуре CPU", L"CPU temperature unavailable");
        second = tr(L"Часы продолжают работать.", L"The clock is still running.");
        warn = true;
    } else if (!status.celsius) {
        first = tr(L"Нет данных о температуре GPU", L"GPU temperature unavailable");
        second = tr(L"Проверьте драйвер видеокарты. Часы продолжают идти.",
                    L"Check your GPU driver. The clock is still running.");
        warn = true;
    } else {
        first = *status.source ? status.source : settings.sensor == Sensor::Gpu ?
                tr(L"Датчик видеокарты Windows", L"Windows GPU sensor") : tr(L"Датчик CPU", L"CPU sensor");
        second = settings.sensor == Sensor::Gpu ?
                 tr(L"Цвет индикатора зависит от температуры видеокарты.",
                    L"The indicator changes color with GPU temperature.") :
                 tr(L"Цвет индикатора зависит от температуры процессора.",
                    L"The indicator changes color with CPU temperature.");
    }
    g.text(first,30,348,needsGuide() ? 250 : needsGpuMenu() ? 262 : 400,22,14,warn ? amber : minor,600);
    g.text(second,30,372,needsGuide() ? 250 : 400,22,13,minor);
    g.box(30,400,400,1,0,border);
}
