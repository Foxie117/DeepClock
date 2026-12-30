#include "worker.h"
#include "preferences.h"
#include "device.h"
#include "ui.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>

static void check(bool passed, const char* message) {
    if (!passed) {
        std::fprintf(stderr, "FAILED: %s\n", message);
        std::exit(1);
    }
}

static void testFrames() {
    // Match the packet layout independently of the encoding functions.
    constexpr Report expected{0x10,0x68,1,4,0x0d,1,2,8,0,37,0,0x42,0x28,0,0,3,
                              0x12,0x5c,0x85,0x16};
    static_assert(makeReport({3,37,47},false,42) == expected);
    static_assert(makeReport({0,0,0},false,0)[15] == 0);
    static_assert(makeReport({0,0,0},true,0)[15] == 12);
    static_assert(makeReport({12,0,0},true,0)[15] == 12);
    static_assert(makeReport({23,59,59},true,0)[15] == 11);
    for (int h = 0; h < 24; ++h) for (int m = 0; m < 60; ++m)
    for (int s = 0; s < 60; ++s) for (bool twelve : {false,true}) {
        const auto d = makeReport({h,m,s},twelve,53);
        const int expectedHour = !twelve ? h : h == 0 ? 12 : h > 12 ? h - 12 : h;
        check(d[15] == expectedHour && d[8] == 0 && d[9] == m, "hour/minute");
        check(d[16]*256 + d[17] == s*100, "seconds");
        check(d[10] == 0 && d[11] == 0x42 && d[12] == 0x54 && !d[13] && !d[14], "temperature");
        int checksum = 0;
        for (int i = 1; i < 18; ++i) checksum += d[i];
        check(d[18] == checksum%256 && d[19] == 0x16, "checksum and trailer");
        for (int i=20; i<64; ++i) check(d[i] == 0, "padding");
    }
    for (int t : {-4,0,126,999}) {
        auto d = makeReport({0,0,0},true,t);
        check(!d[11] && !d[12] && !d[13] && !d[14], "disabled sensor");
    }
    for (unsigned ms = 0; ms<1000; ++ms)
        check(ms+nextTick(ms) == 1003, "wall clock synchronization");
    Retry retry;
    ULONGLONG n = 0;
    for (unsigned ms : {1000,2000,4000,8000,8000,8000}) {
        retry.failed(n);
        check(retry.due == n+ms,"backoff");
        n = retry.due;
    }
    check(prefs::command().starts_with(L"\"") && prefs::command().ends_with(L"\" /tray"),"startup quoting");
    std::puts("172800 clock frames, sensor bounds, timer and retry OK");
}

// Exercise the real registry code in an isolated test subtree only.
static void testPrefs() {
    wchar_t path[96]{};
    swprintf_s(path,L"Software\\DeepClockTest-%lu-%llu",GetCurrentProcessId(),GetTickCount64());
    HKEY root{};
    DWORD disposition{};
    check(RegCreateKeyExW(HKEY_CURRENT_USER,path,0,nullptr,0,KEY_ALL_ACCESS,nullptr,
          &root,&disposition) == ERROR_SUCCESS && disposition == REG_CREATED_NEW_KEY,"create private key");
    check(!prefs::startsWithWindows(root) && !prefs::requestCpu(root), "initial startup");
    check(!prefs::logsEnabled(root), "logging defaults to off");
    check(!prefs::autoClose(root), "auto-close defaults to off");
    for (auto mode : {Sensor::Off, Sensor::Cpu, Sensor::Gpu}) for (bool twelve : {false,true}) {
        check(prefs::save({mode,twelve,0x10de123400000001},root),"save options");
        auto settings = prefs::load(root);
        check(settings.sensor == mode && settings.twelve == twelve && settings.gpu == 0x10de123400000001, "load options");
    }
    for (bool on : {true,false}) {
        check(prefs::setStartup(on,root) && prefs::startsWithWindows(root) == on, "startup preference");
        check(prefs::requestCpu(on,root) && prefs::requestCpu(root) == on, "cpu preference");
        check(prefs::saveLogging(on,root) && prefs::logsEnabled(root) == on, "logging preference");
        check(prefs::saveAutoClose(on,root) && prefs::autoClose(root) == on, "auto-close preference");
    }
    check(RegDeleteTreeW(root,nullptr) == ERROR_SUCCESS,"clear private key");
    RegCloseKey(root);
    check(RegDeleteKeyW(HKEY_CURRENT_USER,path) == ERROR_SUCCESS,"remove private key");
    std::puts("Preference round trips OK (private registry subtree)");
}

static void testPainting() {
    View view;
    HDC screen = GetDC(nullptr);
    auto memory = CreateCompatibleDC(screen);
    auto bitmap = CreateCompatibleBitmap(screen,View::width*2,View::height*2);
    ReleaseDC(nullptr,screen);
    check(memory && bitmap,"GDI test resources");
    auto old = SelectObject(memory,bitmap);
    view.paint(memory);
    auto process = GetCurrentProcess();
    auto count = GetGuiResources(process,GR_GDIOBJECTS);
    for (int i=0; i<500; ++i) {
        english = i%2 == 0;
        view.dpi = 96 + 24*(i%5);
        view.settings.sensor = static_cast<Sensor>(i%3);
        view.settings.twelve = (i%4) < 2;
        view.status.error = i%7 ? ERROR_SUCCESS : ERROR_NOT_FOUND;
        view.status.time = {i%24,i%60,(i*7)%60};
        view.status.celsius = i%9 ? i%126 : 0;
        view.status.cpuError = -(i%5);
        view.status.zeroTest = i%17 == 0;
        view.paint(memory);
        for (auto& c:controls) {
            DRAWITEMSTRUCT item{};
            item.CtlID = c.id;
            item.hDC = memory;
            item.rcItem = {0,0,view.px(c.width),view.px(c.height)};
            view.drawButton(item);
        }
    }
    auto after = GetGuiResources(process,GR_GDIOBJECTS);
    std::printf("500 frames + 5000 buttons, GDI objects %lu -> %lu\n",count,after);
    check(count == after,"stable GDI object count");
    SelectObject(memory,old);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

static void testHardware() {
    GraphicsSensor gpu;
    Panel panel;
    const auto list = GraphicsSensor::list();
    check(list.count != 0 || list.automaticOnly,"at least one card");
    for (unsigned i = 0; i < list.count; ++i) {
        const auto& c = list.cards[i];
        std::printf("GPU %llx: %d C\n",c.key,c.celsius);
        if (c.celsius) check(gpu.read(c.key) > 0,"selected by ID");
        for (unsigned j = 0; j < i; ++j) check(list.cards[j].key != c.key,"deduplication");
    }
    check(!gpu.read(0xdeadbeef),"absent selected card");
    auto sample = [&] {
        check(!panel.connect(),"connect to AK620");
        check(gpu.read() > 0,"GPU");
        panel.close();
        gpu.close();
    };
    sample();
    DWORD initial{},after{};
    GetProcessHandleCount(GetCurrentProcess(),&initial);
    for (int i = 0; i < 100; ++i) sample();
    GetProcessHandleCount(GetCurrentProcess(),&after);
    std::printf("100 GPU/HID opens and closes, handles %lu -> %lu\n",initial,after);
    check(initial == after,"stable handle count");
}

static void testWake() {
    Worker worker;
    Settings settings{};
    worker.start(nullptr,settings);
    Sleep(1300);
    auto sample = worker.status();
    check(sample.celsius && !sample.error, "before suspend");
    worker.update(settings,Change::Suspend);
    Sleep(400);
    worker.update(settings,Change::Reopen);
    Sleep(1300);
    auto after = worker.status();
    check(after.celsius && !after.error && sample.time.second != after.time.second,"after resume");
    worker.testZero(true);
    Sleep(1300);
    auto zero = worker.status();
    check(zero.zeroTest && !zero.error && zero.celsius, "test zero while sampling");
    Sleep(10000);
    auto restored = worker.status();
    check(!restored.zeroTest && !restored.error && restored.celsius, "restore live temperature");
    std::printf("10 s zero temperature USB test + restore OK, %d C\n", restored.celsius);
    worker.stop();
    std::printf("USB/GPU suspend + reopen OK, %d -> %d C\n",sample.celsius,after.celsius);
}

int main(int argc, char** argv) {
    testFrames();
    if (argc == 1) testPainting();
    if (argc == 2 && !strcmp(argv[1],"--preferences")) testPrefs();
    if (argc == 2 && !strcmp(argv[1],"--handles")) testHardware();
    if (argc == 2 && !strcmp(argv[1],"--wake")) testWake();
}
