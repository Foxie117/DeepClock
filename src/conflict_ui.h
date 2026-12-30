#pragma once

#include "conflicts.h"
#include "diagnostics.h"
#include "lang.h"
#include <chrono>
#include <future>
#include <shellapi.h>

namespace deepcool {
// The window thread owns the timer and notifications. File signature checks
// run off both the UI thread and the one-second clock worker.
class ConflictWatch {
    static constexpr UINT_PTR timerId = 3;
    HWND window = nullptr;
    Scanner scanner;
    bool enabled = false, present = false, manual = false, queued = false;
    Result last = Result::Clear;
    std::atomic_bool permit{false};
    std::future<Result> pending; // Joined before scanner and permit are destroyed.

    static const wchar_t* message(Result result) {
        switch (result) {
        case Result::Clear:
            return tr(L"Приложения DeepCool не обнаружены.", L"No DeepCool apps detected.");
        case Result::Detected:
            return tr(L"Приложение DeepCool может обновлять тот же дисплей. Закройте его через меню в трее или включите автозакрытие.",
                      L"A DeepCool app may be updating this display. Exit it from its tray menu or enable automatic closing.");
        case Result::Unverified:
            return tr(L"Не удалось подтвердить издателя или владельца приложения. Проверьте программы в трее вручную.",
                      L"Could not verify the app publisher or user. Check the tray manually.");
        case Result::Requested:
            return tr(L"Приложению DeepCool отправлен запрос на закрытие.",L"DeepCool was asked to close.");
        case Result::NoWindow:
        case Result::StillRunning:
        case Result::Blocked:
            return tr(L"DeepCool продолжает работать. Выберите «Выход» в его меню в трее, затем переподключите панель.",
                      L"DeepCool is still running. Exit it from its tray menu and reconnect the display.");
        default:
            return tr(L"Не удалось проверить запущенные приложения.", L"Could not check running applications.");
        }
    }

    void notify(Result result) const {
        NOTIFYICONDATAW data{sizeof(data)};
        data.hWnd = window;
        data.uID = 1;
        data.uFlags = NIF_INFO;
        data.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND;
        wcscpy_s(data.szInfoTitle,tr(L"DeepClock · Дисплей DeepCool", L"DeepClock · DeepCool display"));
        wcscpy_s(data.szInfo,message(result));
        Shell_NotifyIconW(NIM_MODIFY,&data);
    }

    void begin(bool requested) {
        if (!window) return;
        if (pending.valid()) {
            if (requested) queued = true;
            return;
        }
        if (!requested && !present) return;
        manual = requested;
        permit = !manual && present && enabled;
        try {
            pending = std::async(std::launch::async,[this]{ return scanner.scan(permit); });
            SetTimer(window,timerId,200,nullptr);
        } catch (...) {
            permit = false;
            if (requested) MessageBoxW(window,message(Result::Failed),L"DeepClock",MB_ICONWARNING);
            if (present) SetTimer(window,timerId,30000,nullptr);
        }
    }

public:
    void start(HWND target, bool autoClose) {
        window = target;
        enabled = autoClose;
    }
    void stop() {
        permit = false;
        if (window) KillTimer(window,timerId);
        window = nullptr;
        if (pending.valid()) pending.wait();
    }
    ~ConflictWatch() { stop(); }
    bool automatic() const { return enabled; }
    void setAutomatic(bool on) {
        enabled = on;
        permit = false;
        diagnostics::write("conflict","automatic=%d",int(on));
        if (present && window && !pending.valid()) begin(false);
    }
    void check() { begin(true); } // Always read-only.
    void panel(DWORD error) {
        const bool available = !error || error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED;
        if (present == available || !window) return;
        present = available;
        if (present) begin(false);
        else {
            permit = false;
            if (!pending.valid()) KillTimer(window,timerId);
        }
    }
    void resume() {
        if (window && present && !pending.valid()) SetTimer(window,timerId,1500,nullptr);
    }
    bool timer(WPARAM id) {
        if (id != timerId || !window) return false;
        if (!pending.valid()) {
            KillTimer(window,timerId);
            begin(false);
            return false;
        }
        if (pending.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) return false;
        KillTimer(window,timerId);
        const Result result = pending.get();
        permit = false;
        const bool reconnect = present && !manual && result == Result::Clear && last == Result::Requested;
        diagnostics::write("conflict","result=%s manual=%d automatic=%d",
                           description(result),int(manual),int(enabled));
        if (present) SetTimer(window,timerId,result == Result::Requested ? 4000 : 30000,nullptr);
        if (manual) {
            MessageBoxW(window,message(result),L"DeepClock",MB_ICONINFORMATION);
        } else if (present && result != last) {
            last = result;
            if (result != Result::Clear && result != Result::Requested && result != Result::Failed)
                notify(result);
        }
        if (queued) {
            queued = false;
            begin(true);
        }
        return reconnect;
    }
};
}
