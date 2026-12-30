#include "helper.h"
#include "device.h"
#include "version.h"
#include "diagnostics.h"
#ifdef DEEPCLOCK_TRAY_TEST
#include "../tests/tray_preferences.h"
#else
#include "preferences.h"
#endif
#include "ui.h"
#include "conflict_ui.h"
#include <commctrl.h>
#include <dbt.h>
#include <dwmapi.h>
#include <objbase.h>
#include <shellapi.h>
#include <cwchar>

namespace {
constexpr UINT WM_TRAY = WM_APP + 3;
constexpr UINT WM_OPEN_SETTINGS = WM_APP + 4;
constexpr UINT_PTR retryTray = 1, previewTimer = 2;
constexpr DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
constexpr wchar_t title[] = L"DeepClock";
constexpr int switchLanguage = 120, testTemperature = 121, about = 122;
constexpr int toggleLogs = 123, showLogs = 124;
constexpr int checkDeepCool = 125, closeDeepCool = 126;

class App {
    HWND window = nullptr;
    HICON icon = nullptr;
    UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    View view;
    Worker worker;
    SensorHelper helper;
    deepcool::ConflictWatch conflicts;
    bool installed = false;
    bool pendingCpu = false;
#ifdef DEEPCLOCK_TRAY_TEST
    bool cpuGuideDone = false;
#endif

    void tray(DWORD action) {
        NOTIFYICONDATAW data{sizeof(data)};
        data.hWnd = window;
        data.uID = 1;
        data.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        data.uCallbackMessage = WM_TRAY;
        data.hIcon = icon;
        wcscpy_s(data.szTip, view.status.error ?
                   tr(L"DeepClock · Подключение к AK620", L"DeepClock · Connecting to AK620") :
                   view.status.zeroTest ? tr(L"DeepClock · Тест 0 °C", L"DeepClock · 0 °C test") :
                   view.settings.sensor == Sensor::Cpu && !view.status.celsius ?
                   tr(L"DeepClock · Нет данных CPU", L"DeepClock · CPU unavailable") : L"DeepClock · AK620 DIGITAL PRO");
        const auto ok = Shell_NotifyIconW(action,&data);
        if (action == NIM_DELETE) return;
        installed = ok != FALSE;
        if (!installed) SetTimer(window,retryTray,3000,nullptr);
        else KillTimer(window,retryTray);
    }

    void menu() {
        HMENU popup = CreatePopupMenu();
        if (!popup) return;
        AppendMenuW(popup,MF_STRING,ShowSettings,tr(L"Настройки",L"Settings"));
        SetMenuDefaultItem(popup,ShowSettings,FALSE);
        AppendMenuW(popup,MF_STRING,RetryUsb,tr(L"Переподключить панель",L"Reconnect display"));
        AppendMenuW(popup,view.status.error || view.settings.sensor == Sensor::Off ? MF_GRAYED : MF_STRING,
                    testTemperature,view.status.zeroTest ? tr(L"Завершить тест",L"End test") :
                    tr(L"Показать 0 °C на 10 секунд",L"Show 0 °C for 10 seconds"));
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        AppendMenuW(popup,MF_STRING,checkDeepCool,tr(L"Проверить конфликты DeepCool",L"Check for DeepCool conflicts"));
        AppendMenuW(popup,conflicts.automatic() ? MF_CHECKED : MF_STRING,closeDeepCool,
                    tr(L"Автозакрытие DeepCool",L"Auto-close DeepCool"));
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        AppendMenuW(popup,diagnostics::enabled() ? MF_CHECKED : MF_STRING,toggleLogs,
                    tr(L"Подробный журнал",L"Detailed logging"));
        AppendMenuW(popup,MF_STRING,showLogs,tr(L"Открыть папку журналов",L"Open log folder"));
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        AppendMenuW(popup,MF_STRING,switchLanguage,tr(L"English",L"Русский"));
        AppendMenuW(popup,MF_STRING,about,tr(L"О программе",L"About DeepClock"));
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        AppendMenuW(popup,MF_STRING,Quit,tr(L"Выход",L"Exit"));
        POINT pt{};
        GetCursorPos(&pt);
        SetForegroundWindow(window);
        const auto id = TrackPopupMenu(popup,TPM_RETURNCMD | TPM_RIGHTBUTTON,pt.x,pt.y,0,window,nullptr);
        DestroyMenu(popup);
        PostMessageW(window,WM_NULL,0,0);
        if (id) PostMessageW(window,WM_COMMAND,id,0);
    }

    bool selectGpu() {
        const auto cards = GraphicsSensor::list();
        HMENU popup = CreatePopupMenu();
        if (!popup) return false;
        const auto key = view.settings.gpu;
        bool selectedFound = !key;
        AppendMenuW(popup, key ? MF_STRING : MF_CHECKED,1,tr(L"Автовыбор",L"Automatic"));
        for (unsigned i = 0; i < cards.count; ++i) {
            const auto& card = cards.cards[i];
            selectedFound |= card.key == key;
            wchar_t label[220]{}, value[32]{};
            if (card.celsius) swprintf_s(value,L"%d °C",card.celsius);
            else wcscpy_s(value,tr(L"нет показаний",L"no reading"));
            swprintf_s(label,L"%s  [%02X:%02X.%X]   %s",card.name,
                static_cast<unsigned>(card.key >> 8 & 255),static_cast<unsigned>(card.key >> 3 & 31),
                static_cast<unsigned>(card.key & 7),value);
            AppendMenuW(popup,card.key == key ? MF_CHECKED : MF_STRING,2 + i,label);
        }
        if (!selectedFound)
            AppendMenuW(popup,MF_GRAYED,0,tr(L"Выбранная карта недоступна", L"Selected GPU unavailable"));
        if (cards.automaticOnly)
            AppendMenuW(popup,MF_GRAYED,0,tr(L"Некоторые карты доступны только в автовыборе",
                                           L"Some GPUs are available in Automatic mode only"));
        if (!cards.count && !cards.automaticOnly)
            AppendMenuW(popup,MF_GRAYED,0,tr(L"Видеокарты не найдены",L"No GPUs detected"));
        RECT area{};
        GetWindowRect(GetDlgItem(window,ChooseGpu),&area);
        const UINT id = TrackPopupMenu(popup,TPM_RETURNCMD | TPM_RIGHTALIGN,area.right,area.bottom,0,window,nullptr);
        DestroyMenu(popup);
        if (id == 0 || id > cards.count+1) return false;
        view.settings.gpu = id == 1 ? 0 : cards.cards[id-2].key;
        return true;
    }

    void togglePreviewTimer() {
        if (view.status.error && IsWindowVisible(window))
            SetTimer(window,previewTimer,1000,nullptr);
        else KillTimer(window,previewTimer);
    }
    void show() {
        view.startup = prefs::startsWithWindows();
        tick();
        ShowWindow(window,SW_RESTORE);
        SetForegroundWindow(window);
        SetFocus(GetDlgItem(window,view.settings.twelve ? Hour12 : Hour24));
        togglePreviewTimer();
    }
    void hide() {
        if (!installed) tray(NIM_ADD);
        if (!installed) {
            if (MessageBoxW(window,tr(L"Значок в трее недоступен. Выйти из DeepClock?",
                       L"The tray icon is unavailable. Exit DeepClock?"),title,MB_YESNO | MB_ICONWARNING) == IDYES)
                DestroyWindow(window);
            return;
        }
        ShowWindow(window,SW_HIDE);
        KillTimer(window,previewTimer);
    }

    void activateCpu(bool explain) {
        if (helper.active()) {
            MessageBoxW(window,tr(L"Датчик не вернул температуру. DeepClock повторит попытку автоматически.",
                L"The sensor returned no temperature. DeepClock will retry automatically."),title,MB_ICONINFORMATION);
            return;
        }
        if (view.status.cpuError == -2) {
            if (MessageBoxW(window,tr(
                 L"Для температуры CPU нужен драйвер PawnIO. После установки выберите «Переподключить».\n\n"
                 L"Открыть официальный сайт pawnio.eu?",
                 L"CPU temperature requires the PawnIO driver. After installation, select Reconnect.\n\n"
                 L"Open the official website at pawnio.eu?"),title,MB_YESNO | MB_ICONINFORMATION) == IDYES)
                ShellExecuteW(window,L"open",L"https://pawnio.eu/",nullptr,nullptr,SW_SHOWNORMAL);
            return;
        }
        if (view.status.cpuError == -3) {
            MessageBoxW(window,tr(L"Поддерживаются AMD Ryzen и Intel с датчиком температуры CPU Package.",
                L"DeepClock supports AMD Ryzen and Intel CPUs with package thermal monitoring."),
                title,MB_ICONINFORMATION);
            return;
        }
        if (explain && MessageBoxW(window,tr(
             L"Разрешить DeepClock читать температуру процессора через системный драйвер PawnIO?\n\n"
             L"Windows запросит права администратора для отдельного процесса DeepClock. "
             L"Он нужен только в режиме CPU. При следующем запуске в этом режиме "
             L"Windows снова запросит разрешение.",
             L"Allow DeepClock to read the CPU temperature through the PawnIO driver?\n\n"
             L"Windows will request administrator permission for a separate DeepClock process. "
             L"It only runs in CPU mode. Windows will ask again the next time you start in this mode."),
             title,MB_YESNO | MB_ICONINFORMATION) != IDYES)
            return;
        const bool ok = helper.launch(window);
        diagnostics::write("cpu.helper","started=%d",int(ok));
        prefs::requestCpu(ok,HKEY_CURRENT_USER);
        if (!ok && explain)
            MessageBoxW(window,tr(L"Нет доступа к датчику. Часы продолжат работать без температуры.",
                        L"Sensor access denied. The clock will continue without temperature readings."),
                        title,MB_ICONINFORMATION);
    }

    void tick() {
        const auto old = view.status;
        view.status = worker.status();
        conflicts.panel(view.status.error);
        if (old.error != view.status.error || (!old.celsius) != (!view.status.celsius) ||
            old.zeroTest != view.status.zeroTest) {
            if (installed) tray(NIM_MODIFY);
            togglePreviewTimer();
        }
        const HWND guide = GetDlgItem(window,CpuGuide);
        const bool visible = (GetWindowLongPtrW(guide,GWL_STYLE) & WS_VISIBLE) != 0;
        if (visible != view.needsGuide()) ShowWindow(guide,visible ? SW_HIDE : SW_SHOWNA);
        if (old.cpuError != view.status.cpuError) {
            view.syncLabels(window);
            InvalidateRect(guide,nullptr,FALSE);
        }
        const HWND choose = GetDlgItem(window,ChooseGpu);
        if (((GetWindowLongPtrW(choose,GWL_STYLE) & WS_VISIBLE) != 0) != view.needsGpuMenu())
            ShowWindow(choose, view.needsGpuMenu() ? SW_SHOWNA : SW_HIDE);
        if (IsWindowVisible(window)) InvalidateRect(window,nullptr,FALSE);
        if (pendingCpu && !view.status.error && view.settings.sensor == Sensor::Cpu &&
            (view.status.cpuError || view.status.celsius)) {
            pendingCpu = false;
            if (view.status.cpuError == -1) activateCpu(false);
        }
    }

    void command(int id) {
        if (id == checkDeepCool) { conflicts.check(); return; }
        if (id == closeDeepCool) {
            const bool on = !conflicts.automatic();
            if (on && MessageBoxW(window,tr(
                L"Просить официальное приложение DeepCool закрыться, пока подключена панель?\n\n"
                L"Проверка выполняется каждые 30 секунд. Сначала сохраните изменения. "
                L"Выход из DeepCool может повлиять на другие устройства и профили вентиляторов. "
                L"Службы не останавливаются. Если программа остаётся в трее, выйдите из неё вручную.",
                L"Ask the official DeepCool app to close while the display is connected?\n\n"
                L"Checks run every 30 seconds. Save changes first. Exiting DeepCool can affect "
                L"other devices and fan profiles. Services keep running. If the app stays in the tray, exit it manually."),
                title,MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
            const bool saved = prefs::saveAutoClose(on);
            conflicts.setAutomatic(on && saved);
            if (!saved) MessageBoxW(window,tr(L"Не удалось сохранить настройку. Автозакрытие выключено до перезапуска.",
                L"Could not save this setting. Automatic closing is disabled for this session."),title,MB_ICONWARNING);
            return;
        }
        if (id == toggleLogs) {
            const bool on = !diagnostics::enabled();
            if (!diagnostics::enable(on) || !prefs::saveLogging(on))
                MessageBoxW(window,tr(L"Не удалось изменить или сохранить настройку журнала.",
                                      L"Could not change or save the log setting."),title,MB_ICONWARNING);
            return;
        }
        if (id == showLogs) {
            const auto path = diagnostics::folder();
            std::error_code ec;
            if (path.empty() || !std::filesystem::is_directory(path,ec) ||
                reinterpret_cast<INT_PTR>(ShellExecuteW(window,L"open",path.c_str(),nullptr,nullptr,SW_SHOWNORMAL)) <= 32)
                MessageBoxW(window,tr(L"Нет доступной папки журналов. Включите подробный журнал.",
                                      L"No log folder available. Enable detailed logging first."),title,MB_ICONINFORMATION);
            return;
        }
        if (id == switchLanguage) {
            english = !english;
            prefs::saveLanguage(english);
            view.syncLabels(window);
            RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE | RDW_ALLCHILDREN);
            if (installed) tray(NIM_MODIFY);
            return;
        }
        if (id == testTemperature) { worker.testZero(!view.status.zeroTest); return; }
        if (id == about) {
            MessageBoxW(window,tr(
                DEEPCLOCK_TITLE L"  ·  AK620 DIGITAL PRO\n\n"
                L"В поле FREQ значение 4.7 означает 47 секунд. Точка и единицы измерения зависят от прошивки.\n\n"
                L"Цвет термометра зависит от переданной температуры. В режиме GPU он не предупреждает "
                L"о перегреве процессора. В режиме «Скрыть» отправляется 0 °C.\n\n"
                L"Модули PawnIO 0.2.12 © 2025 namazso, LGPL 2.1 или новее. Независимый проект.",
                DEEPCLOCK_TITLE L"  ·  AK620 DIGITAL PRO\n\n"
                L"In FREQ, 4.7 means 47 seconds. The display firmware controls the decimal point and units.\n\n"
                L"The thermometer reflects the temperature sent to the panel. In GPU mode it cannot warn "
                L"about CPU overheating. Hide sends 0 °C.\n\n"
                L"PawnIO Modules 0.2.12 © 2025 namazso, LGPL 2.1 or later. Independent project."),
                title,MB_ICONINFORMATION);
            return;
        }
        if (id == ShowSettings) { show(); return; }
        if (id == Quit) { DestroyWindow(window); return; }
        if (id == ToTray || id == IDCANCEL) { hide(); return; }
        if (id == RetryUsb) { conflicts.resume(); worker.update(view.settings,Change::Reopen); return; }
        if (id == CpuGuide) {
            if (!view.needsGuide() || view.status.sensor != Sensor::Cpu) return;
            activateCpu(true);
#ifdef DEEPCLOCK_TRAY_TEST
            cpuGuideDone = true;
#endif
            return;
        }
        if (id == Startup) {
            if (!prefs::setStartup(!view.startup))
                MessageBoxW(window,tr(L"Не удалось изменить автозапуск. Проверьте путь к программе и права доступа.",
                            L"Could not change startup settings. Check the file path and permissions."),
                            title,MB_ICONWARNING);
            view.startup = prefs::startsWithWindows();
            InvalidateRect(GetDlgItem(window,Startup),nullptr,FALSE);
            return;
        }
        const auto last = view.settings.sensor;
        switch (id) {
            case Hour24: view.settings.twelve = false; break;
            case Hour12: view.settings.twelve = true; break;
            case ShowGpu: view.settings.sensor = Sensor::Gpu; break;
            case ShowCpu: view.settings.sensor = Sensor::Cpu; break;
            case HideSensor: view.settings.sensor = Sensor::Off; break;
            case ChooseGpu: if (!selectGpu()) return; break;
            default: return;
        }
        if (last != view.settings.sensor) {
#ifdef DEEPCLOCK_TRAY_TEST
            cpuGuideDone = false;
#endif
            pendingCpu = false;
            helper.stop(window);
            prefs::requestCpu(false,HKEY_CURRENT_USER);
            view.status.celsius = view.status.cpuError = 0;
            view.status.source[0] = 0;
            ShowWindow(GetDlgItem(window,CpuGuide),SW_HIDE);
            ShowWindow(GetDlgItem(window,ChooseGpu),SW_HIDE);
        }
        if (!prefs::save(view.settings))
            MessageBoxW(window,tr(L"Параметры применены, но сохранить их для следующего запуска не удалось.",
                        L"Settings applied, but could not be saved for the next launch."),
                        title,MB_ICONWARNING);
        worker.update(view.settings);
        RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE | RDW_ALLCHILDREN);
    }

    void resize(const RECT* where = nullptr) {
        RECT box{0,0,view.px(View::width),view.px(View::height)};
        AdjustWindowRectExForDpi(&box,style,FALSE,0,view.dpi);
        const int w = box.right - box.left, h = box.bottom - box.top;
        RECT area{};
        SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0);
        const int x = where ? where->left : (area.left + area.right - w)/2;
        const int y = where ? where->top : (area.top + area.bottom - h)/2;
        SetWindowPos(window,nullptr,x,y,w,h,SWP_NOACTIVATE | SWP_NOZORDER);
        view.layout(window);
    }

    void paint() {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(window,&ps);
        auto memory = CreateCompatibleDC(dc);
        const int w = view.px(View::width), h = view.px(View::height);
        auto bitmap = CreateCompatibleBitmap(dc,w,h);
        auto previous = SelectObject(memory,bitmap);
        view.paint(memory);
        BitBlt(dc,0,0,w,h,memory,0,0,SRCCOPY);
        SelectObject(memory,previous);
        DeleteObject(bitmap);
        DeleteDC(memory);
        EndPaint(window,&ps);
    }

    LRESULT message(UINT msg, WPARAM w, LPARAM l) {
        if (taskbarCreated && msg == taskbarCreated) { tray(NIM_ADD); return 0; }
        switch (msg) {
#ifdef DEEPCLOCK_TRAY_TEST
            case WM_APP + 10: {
                const auto snapshot = worker.status();
                switch (w) {
                    case 0: return 0xDC01;
                    case 1: return snapshot.error;
                    case 2: return snapshot.celsius;
                    case 3: return snapshot.cpuError;
                    case 4: return helper.active();
                    case 5: return static_cast<int>(view.settings.sensor);
                    case 6: return english;
                    case 7: return snapshot.time.second;
                    case 8: return static_cast<int>(snapshot.sensor);
                    case 9: return cpuGuideDone;
                    default: return 0;
                }
            }
#endif
            case WM_OPEN_SETTINGS: show(); return 0;
            case WM_CLOCK_TICK: tick(); return 0;
            case WM_CPU_READING:
                if (helper.accepts(w) && l >= -4 && l <= 125 && l != 0) {
                    diagnostics::write("cpu.helper","sample=%d",static_cast<int>(l));
                    worker.submitCpu(static_cast<int>(l));
                }
                return 0;
            case WM_PAINT: paint(); return 0;
            case WM_ERASEBKGND: return 1;
            case WM_DRAWITEM:
                if (w >= Hour24 && w <= ChooseGpu) {
                    view.drawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(l));
                    return TRUE;
                }
                break;
            case WM_DPICHANGED:
                view.dpi = HIWORD(w);
                resize(reinterpret_cast<RECT*>(l));
                return 0;
            case WM_TRAY:
                if (l == WM_LBUTTONUP) show();
                if (l == WM_RBUTTONUP) menu();
                return 0;
            case WM_TIMER:
                if (conflicts.timer(w)) worker.update(view.settings,Change::Reopen);
                if (w == retryTray) tray(NIM_ADD);
                if (w == previewTimer && view.status.error) {
                    SYSTEMTIME now{};
                    GetLocalTime(&now);
                    view.status.time = {now.wHour, now.wMinute, now.wSecond};
                    InvalidateRect(window,nullptr,FALSE);
                }
                return 0;
            case WM_COMMAND: command(LOWORD(w)); return 0;
            case WM_POWERBROADCAST:
                diagnostics::write("power","event=%llu",static_cast<unsigned long long>(w));
                if (w == PBT_APMSUSPEND) worker.update(view.settings,Change::Suspend);
                if (w == PBT_APMRESUMEAUTOMATIC || w == PBT_APMRESUMESUSPEND ||
                    w == PBT_APMRESUMECRITICAL) {
                    conflicts.resume();
                    worker.update(view.settings,Change::Reopen);
                }
                return TRUE;
            case WM_DEVICECHANGE:
                diagnostics::write("device","event=%llu",static_cast<unsigned long long>(w));
                if (w == DBT_DEVNODES_CHANGED && view.status.error)
                    worker.update(view.settings,Change::Reopen);
                return TRUE;
            case WM_TIMECHANGE:
                diagnostics::write("clock","system time changed");
                worker.update(view.settings);
                return 0;
            case WM_SYSCOMMAND:
                if ((w & 0xfff0) == SC_MINIMIZE) { hide(); return 0; }
                break;
            case WM_CLOSE: hide(); return 0;
            case WM_ENDSESSION:
                if (!w) break;
                [[fallthrough]];
            case WM_DESTROY:
                conflicts.stop();
                helper.stop(window);
                tray(NIM_DELETE);
                worker.stop();
                diagnostics::enable(false);
                PostQuitMessage(0);
                return 0;
        }
        return DefWindowProcW(window,msg,w,l);
    }

    static LRESULT CALLBACK route(HWND h, UINT m, WPARAM w, LPARAM l) {
        auto app = reinterpret_cast<App*>(GetWindowLongPtrW(h,GWLP_USERDATA));
        if (m == WM_NCCREATE) {
            app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            app->window = h;
            SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(app));
        }
        return app ? app->message(m,w,l) : DefWindowProcW(h,m,w,l);
    }

public:
    int run(HINSTANCE instance, bool startup) {
        INITCOMMONCONTROLSEX init{sizeof(init),ICC_STANDARD_CLASSES};
        InitCommonControlsEx(&init);
        icon = static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(1),IMAGE_ICON,
                GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED));
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = route;
        wc.hInstance = instance;
        wc.hIcon = LoadIconW(instance,MAKEINTRESOURCEW(1));
        wc.hIconSm = icon;
        wc.hCursor = LoadCursorW(nullptr,IDC_ARROW);
        wc.lpszClassName = windowClass;
        if (!RegisterClassExW(&wc)) return 1;
        view.settings = prefs::load();
        if (prefs::logsEnabled()) diagnostics::enable(true);
        diagnostics::write("start","windows tray=%d sensor=%d clock=%d gpu=%s",int(startup),
            int(view.settings.sensor),view.settings.twelve ? 12 : 24,view.settings.gpu ? "manual" : "auto");
        pendingCpu = view.settings.sensor == Sensor::Cpu && prefs::requestCpu();
        if (!CreateWindowExW(0,windowClass,title,style | WS_CLIPCHILDREN,
                     0,0,0,0,nullptr,nullptr,instance,this)) return 1;
        const BOOL dark = TRUE;
        DwmSetWindowAttribute(window,20,&dark,sizeof(dark));
        view.dpi = GetDpiForWindow(window);
        view.createButtons(window);
        resize();
        conflicts.start(window,prefs::autoClose());
        worker.start(window,view.settings);
        tray(NIM_ADD);
        if (!startup || !installed) show();

        MSG msg{};
        while (GetMessageW(&msg,nullptr,0,0) > 0) {
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN &&
                IsChild(window,msg.hwnd)) {
                SendMessageW(msg.hwnd,BM_CLICK,0,0);
                continue;
            }
            if (msg.message < WM_KEYFIRST || msg.message > WM_KEYLAST || !IsDialogMessageW(window,&msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        return 0;
    }
};
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR args, int) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!wcsncmp(args,L"/sensor ",8)) return sensorProcess(args);
    const bool startup = !_wcsicmp(args,L"/tray");
    HANDLE singleton = CreateMutexW(nullptr,FALSE,L"Local\\DeepClock.AK620.Tray");
    if (!singleton) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (!startup) {
            if (auto window = FindWindowW(windowClass,nullptr)) {
                DWORD pid{};
                GetWindowThreadProcessId(window,&pid);
                AllowSetForegroundWindow(pid);
                PostMessageW(window,WM_OPEN_SETTINGS,0,0);
            }
        }
        CloseHandle(singleton);
        return 0;
    }
    const HRESULT com = CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    if (!_wcsicmp(args,L"/ru") || !_wcsicmp(args,L"/en")) prefs::saveLanguage(!_wcsicmp(args,L"/en"));
    english = prefs::useEnglish();
    int result = 1;
    try {
        App app;
        result = app.run(instance,startup);
    } catch (...) {
        MessageBoxW(nullptr,tr(L"Не удалось запустить DeepClock.",L"Unable to start DeepClock."),title,MB_ICONERROR);
    }
    if (SUCCEEDED(com)) CoUninitialize();
    CloseHandle(singleton);
    return result;
}
