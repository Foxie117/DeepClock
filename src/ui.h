#pragma once

#include "lang.h"
#include "worker.h"

enum Command : int {
    Hour24 = 101, Hour12, ShowGpu, ShowCpu, HideSensor, CpuGuide, Startup, RetryUsb,
    ToTray, ChooseGpu, ShowSettings, Quit
};

struct Control {
    int id, x, y, width, height;
    const wchar_t *ru, *en;
    const wchar_t* label(int cpuError) const {
        if (id == CpuGuide && cpuError == -2)
            return tr(L"Где скачать?", L"Where to download?");
        return tr(ru, en);
    }
};

inline constexpr Control controls[]{
    {Hour24,     200, 245, 112, 36, L"24 часа", L"24-hour"},
    {Hour12,     316, 245, 112, 36, L"12 часов", L"12-hour"},
    {ShowGpu,    200, 297,  65, 36, L"GPU", L"GPU"},
    {ShowCpu,    269, 297,  65, 36, L"CPU", L"CPU"},
    {HideSensor, 338, 297,  90, 36, L"Скрыть", L"Hide"},
    {CpuGuide,   284, 352, 146, 34, L"Доступ к CPU", L"CPU access"},
    {Startup,     30, 408, 400, 40, L"Запускать вместе с Windows", L"Start with Windows"},
    {RetryUsb,    30, 466, 194, 40, L"Переподключить", L"Reconnect"},
    {ToTray,     236, 466, 194, 40, L"Свернуть в трей", L"Minimize to tray"},
    {ChooseGpu,  302, 343, 128, 29, L"Выбор GPU", L"Select GPU"}
};
static_assert([] {
    int id = Hour24;
    for (const auto& c : controls)
        if (c.id != id++ || !*c.ru || !*c.en) return false;
    return id == ShowSettings;
}());

struct View {
    static constexpr int width = 460, height = 532;
    UINT dpi = 96;
    Settings settings{};
    Status status{};
    bool startup = false;
    int hover = 0;
    int px(int logical) const { return MulDiv(logical, dpi, 96); }
    void createButtons(HWND window);
    void syncLabels(HWND window) const;
    void layout(HWND window) const;
    void paint(HDC dc) const;
    void drawButton(const DRAWITEMSTRUCT& item) const;
    bool needsGuide() const { return settings.sensor == Sensor::Cpu && !status.celsius && !status.error; }
    bool needsGpuMenu() const { return settings.sensor == Sensor::Gpu && !status.error; }
};
