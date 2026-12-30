#include "app.h"
#include "hardware.h"

#include <dlfcn.h>
#include <bit>
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <ctime>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace {
using Object = void*;
using Callback = void (*)();
using Bool = int; // GLib gboolean
struct Error { unsigned domain; int code; char* message; };

// Keep successfully loaded modules resident. GTK registers process-wide types
// and cleanup callbacks which may still be called after gtk_main() returns.
struct Module {
    Object handle;
    explicit Module(const char* name) : handle(dlopen(name, RTLD_NOW | RTLD_LOCAL)) {}
    explicit Module(Object lib) : handle(lib) {}
    bool complete = true;

    template<class Signature> Signature* lookup(const char* name) {
        auto address = handle ? dlsym(handle, name) : nullptr;
        if (!address) complete = false;
        return std::bit_cast<Signature*>(address);
    }
};

// Use only GTK3's public C ABI. The CLI and headless worker need no GTK, GLib
// or indicator library at load time. Never call through an incomplete table.
template<class Signature> using Function = Signature*;
#define API(name, signature) Function<signature> name = lookup<signature>(#name)
struct Gtk : Module {
    Gtk() : Module("libgtk-3.so.0") {}
    API(gtk_init_check, Bool(int*, char***));
    API(gtk_main, void());
    API(gtk_main_quit, void());
    API(gtk_builder_new, Object());
    API(gtk_builder_add_from_string, unsigned(Object, const char*, std::size_t, Error**));
    API(gtk_builder_get_object, Object(Object, const char*));
    API(gtk_widget_show_all, void(Object));
    API(gtk_widget_hide, void(Object));
    API(gtk_widget_destroy, void(Object));
    API(gtk_widget_set_visible, void(Object, Bool));
    API(gtk_widget_set_tooltip_text, void(Object, const char*));
    API(gtk_widget_get_visible, Bool(Object));
    API(gtk_widget_set_sensitive, void(Object, Bool));
    API(gtk_window_present, void(Object));
    API(gtk_window_iconify, void(Object));
    API(gtk_label_set_text, void(Object, const char*));
    API(gtk_button_set_label, void(Object, const char*));
    API(gtk_menu_item_set_label, void(Object, const char*));
    API(gtk_combo_box_text_remove_all, void(Object));
    API(gtk_combo_box_text_append_text, void(Object, const char*));
    API(gtk_combo_box_set_active, void(Object, int));
    API(gtk_combo_box_get_active, int(Object));
    API(gtk_toggle_button_set_active, void(Object, Bool));
    API(gtk_toggle_button_get_active, Bool(Object));
    API(gtk_css_provider_new, Object());
    API(gtk_css_provider_load_from_data, Bool(Object, const char*, std::ptrdiff_t, Error**));
    API(gtk_style_context_add_provider_for_screen, void(Object, Object, unsigned));
    API(gtk_style_context_remove_provider_for_screen, void(Object, Object));
    API(gdk_screen_get_default, Object());
    API(g_signal_connect_data, unsigned long(Object, const char*, Callback, void*, void (*)(void*, Object), int));
    API(g_signal_handler_disconnect, void(Object, unsigned long));
    API(g_timeout_add, unsigned(unsigned, Bool (*)(void*), void*));
    API(g_source_remove, Bool(unsigned));
    API(g_object_unref, void(Object));
    API(g_error_free, void(Error*));
};

struct Indicator : Module {
    Indicator() : Module("libayatana-appindicator3.so.1") {}
    API(app_indicator_new, Object(const char*, const char*, int));
    API(app_indicator_set_status, void(Object, int));
    API(app_indicator_set_menu, void(Object, Object));
};

struct StatusIcon : Module {
    explicit StatusIcon(Object gtk) : Module(gtk) {}
    using PositionMenu = void (*)(Object, int*, int*, Bool*, void*);
    API(gdk_display_get_default, Object());
    API(gdk_x11_display_get_type, std::size_t());
    API(g_type_check_instance_is_a, Bool(Object, std::size_t));
    API(gtk_status_icon_new_from_icon_name, Object(const char*));
    API(gtk_status_icon_set_visible, void(Object, Bool));
    API(gtk_status_icon_is_embedded, Bool(Object));
    API(gtk_status_icon_set_tooltip_text, void(Object, const char*));
    API(gtk_status_icon_position_menu, void(Object, int*, int*, Bool*, void*));
    API(gtk_menu_popup, void(Object, Object, Object, PositionMenu, void*, unsigned, unsigned));
};
#undef API

constexpr char layout[] = R"xml(
<interface>
  <requires lib="gtk+" version="3.16"/>
  <object class="GtkWindow" id="window">
    <property name="title">DeepClock</property>
    <property name="icon-name">preferences-system-time</property>
    <property name="default-width">468</property>
    <property name="border-width">22</property>
    <child><object class="GtkBox">
      <property name="orientation">vertical</property>
      <property name="spacing">16</property>
      <child><object class="GtkBox">
        <property name="spacing">12</property>
        <child><object class="GtkLabel">
          <property name="label">AK620 DIGITAL PRO</property>
          <property name="xalign">0</property>
          <property name="hexpand">True</property>
          <attributes><attribute name="weight" value="bold"/></attributes>
        </object></child>
        <child><object class="GtkLabel" id="usb"/></child>
      </object></child>
      <child><object class="GtkBox">
        <property name="name">deepclock-panel</property>
        <property name="orientation">vertical</property>
        <property name="spacing">10</property>
        <child><object class="GtkLabel" id="reading">
          <property name="name">deepclock-reading</property>
          <property name="ellipsize">end</property>
          <property name="max-width-chars">35</property>
        </object></child>
        <child><object class="GtkLabel" id="clock">
          <property name="name">deepclock-time</property>
        </object></child>
        <child><object class="GtkLabel" id="units"/></child>
      </object></child>
      <child><object class="GtkGrid">
        <property name="row-spacing">9</property>
        <property name="column-spacing">18</property>
        <child><object class="GtkLabel" id="formatLabel"><property name="xalign">0</property></object>
          <packing><property name="left-attach">0</property><property name="top-attach">0</property></packing></child>
        <child><object class="GtkComboBoxText" id="format"><property name="hexpand">True</property></object>
          <packing><property name="left-attach">1</property><property name="top-attach">0</property></packing></child>
        <child><object class="GtkLabel" id="sensorLabel"><property name="xalign">0</property></object>
          <packing><property name="left-attach">0</property><property name="top-attach">1</property></packing></child>
        <child><object class="GtkComboBoxText" id="sensor"/>
          <packing><property name="left-attach">1</property><property name="top-attach">1</property></packing></child>
        <child><object class="GtkLabel" id="gpuLabel"><property name="xalign">0</property></object>
          <packing><property name="left-attach">0</property><property name="top-attach">2</property></packing></child>
        <child><object class="GtkComboBoxText" id="gpu"/>
          <packing><property name="left-attach">1</property><property name="top-attach">2</property></packing></child>
        <child><object class="GtkLabel" id="languageLabel"><property name="xalign">0</property></object>
          <packing><property name="left-attach">0</property><property name="top-attach">3</property></packing></child>
        <child><object class="GtkComboBoxText" id="language">
            <items><item>Русский</item><item>English</item></items>
          </object><packing><property name="left-attach">1</property><property name="top-attach">3</property></packing></child>
      </object></child>
      <child><object class="GtkLabel" id="hint">
        <property name="xalign">0</property><property name="wrap">True</property>
        <property name="max-width-chars">48</property>
      </object></child>
      <child><object class="GtkCheckButton" id="startup"/></child>
      <child><object class="GtkCheckButton" id="logging"/></child>
      <child><object class="GtkLabel" id="error">
        <property name="xalign">0</property><property name="wrap">True</property>
        <property name="max-width-chars">48</property>
        <style><class name="error"/></style>
      </object></child>
      <child><object class="GtkBox">
        <property name="spacing">10</property><property name="homogeneous">True</property>
        <child><object class="GtkButton" id="zero"/></child>
        <child><object class="GtkButton" id="retry"/></child>
      </object></child>
      <child><object class="GtkBox">
        <property name="spacing">10</property><property name="homogeneous">True</property>
        <child><object class="GtkButton" id="quit"/></child>
        <child><object class="GtkButton" id="minimize">
          <style><class name="suggested-action"/></style>
        </object></child>
      </object></child>
    </object></child>
  </object>
  <object class="GtkMenu" id="menu">
    <child><object class="GtkMenuItem" id="menuSettings"/></child>
    <child><object class="GtkMenuItem" id="menuRetry"/></child>
    <child><object class="GtkMenuItem" id="menuQuit"/></child>
  </object>
</interface>
)xml";

constexpr char style[] = R"css(
#deepclock-panel { background-color: #0c1015; border-radius: 12px; padding: 18px; }
#deepclock-panel label { color: #b6c3d1; }
#deepclock-panel #deepclock-time { font: bold 32px monospace; color: #eef3f9; }
#deepclock-panel #deepclock-reading { font-weight: bold; color: #5becc9; }
)css";

class Desktop {
    App& app;
    Gtk& gtk;
    Indicator indicatorApi;
    StatusIcon statusApi;
    Object builder{}, window{}, sheet{}, menu{}, indicator{}, icon{};
    unsigned timer{};
    bool syncing{}, indicatorConnected{}, startupMinimized{}, exiting{};
    Options options;
    LinuxSensors::Cards cards;
    std::vector<std::pair<Object, unsigned long>> subscriptions;

    Object get(const char* id) const { return gtk.gtk_builder_get_object(builder, id); }
    const char* tr(const char* ru, const char* en) const { return options.english ? en : ru; }
    void text(const char* id, const char* label) { gtk.gtk_label_set_text(get(id), label); }
    void button(const char* id, const char* label) { gtk.gtk_button_set_label(get(id), label); }

    void warn(const char* message) {
        text("error", message);
        gtk.gtk_widget_set_visible(get("error"), *message != '\0');
    }

    bool trayReady() const {
        return indicatorConnected || (icon && statusApi.gtk_status_icon_is_embedded(icon));
    }

    void list(const char* id, std::initializer_list<const char*> labels, int active) {
        const auto combo = get(id);
        gtk.gtk_combo_box_text_remove_all(combo);
        for (auto label : labels) gtk.gtk_combo_box_text_append_text(combo, label);
        gtk.gtk_combo_box_set_active(combo, active);
    }

    void sync() {
        syncing = true;
        options = app.options();
        text("formatLabel", tr("Формат времени", "Time format"));
        text("sensorLabel", tr("Температура", "Temperature"));
        text("gpuLabel", tr("Видеокарта", "Graphics card"));
        text("languageLabel", tr("Язык", "Language"));
        text("units", tr("USAGE · часы      POWER · мин      FREQ · сек",
                         "USAGE · hours      POWER · min      FREQ · sec"));
        list("format", {tr("24 часа", "24-hour"), tr("12 часов", "12-hour")}, options.twelve);
        list("sensor", {"GPU", "CPU", tr("Скрыть", "Hide")}, static_cast<int>(options.sensor));
        gtk.gtk_combo_box_set_active(get("language"), options.english);

        const auto gpu = get("gpu");
        gtk.gtk_combo_box_text_remove_all(gpu);
        gtk.gtk_combo_box_text_append_text(gpu, tr("Автовыбор", "Automatic"));
        int selected = 0;
        int index = 0;
        for (const auto& [id, label] : cards) {
            gtk.gtk_combo_box_text_append_text(gpu, label.c_str());
            ++index;
            if (id == options.gpu) selected = index;
        }
        // Keep a disconnected manual selection. Rebuilding the list must not
        // silently change which adapter the user is monitoring.
        if (!selected && !options.gpu.empty()) {
            gtk.gtk_combo_box_text_append_text(gpu, tr("Нет выбранной карты", "Selected GPU unavailable"));
            selected = index + 1;
        }
        gtk.gtk_combo_box_set_active(gpu, selected);
        gtk.gtk_widget_set_sensitive(gpu, options.sensor == Sensor::Gpu && index + selected != 0);

        button("startup", tr("Запускать при входе в систему", "Start at login"));
        button("logging", tr("Подробный журнал", "Detailed logging"));
        gtk.gtk_toggle_button_set_active(get("startup"), app.autostart());
        gtk.gtk_toggle_button_set_active(get("logging"), options.logging);
        gtk.gtk_widget_set_tooltip_text(get("logging"),
            "$XDG_STATE_HOME/deepclock/logs/  ·  ~/.local/state/deepclock/logs/");
        button("retry", tr("Переподключить", "Reconnect"));
        button("quit", tr("Выход", "Exit"));
        gtk.gtk_menu_item_set_label(get("menuSettings"), tr("Настройки DeepClock", "DeepClock settings"));
        gtk.gtk_menu_item_set_label(get("menuRetry"), tr("Переподключить", "Reconnect"));
        gtk.gtk_menu_item_set_label(get("menuQuit"), tr("Выход", "Exit"));
        syncing = false;
    }

    void render() {
        auto state = app.live();
        if (state.error) {
            // The USB retry interval can grow to 8 s. Keep preview time current.
            const auto now = std::time(nullptr);
            std::tm local{};
            if (localtime_r(&now,&local))
                state.time = {local.tm_hour,local.tm_min,local.tm_sec};
        }
        char time[40]{};
        std::snprintf(time, sizeof(time), "%02d   %02d   %d.%d",
            displayHour(state.time.hour, options.twelve), state.time.minute,
            state.time.second / 10, state.time.second % 10);
        text("clock", time);
        text("usb", state.error ? tr("Нет связи по USB", "USB disconnected")
                                : tr("Подключено", "Connected"));

        const bool off = options.sensor == Sensor::Off;
        const bool cpu = options.sensor == Sensor::Cpu;
        if (state.error) {
            text("reading", tr("Ожидание панели", "Waiting for panel"));
            if (state.error == EACCES || state.error == EPERM)
                text("hint", tr("Нет доступа к USB. Проверьте правило udev для 3633:0012.",
                                "USB access denied. Check the udev rule for 3633:0012."));
            else {
                const auto message = tr("Проверьте USB. Автоподключение включено. Код ",
                                        "Check USB. Reconnecting automatically. Error ") +
                                     std::to_string(state.error);
                text("hint", message.c_str());
            }
        } else if (state.zeroTest || off) {
            text("reading", state.zeroTest ? tr("Тест 0 °C · 10 секунд", "0 °C test · 10 seconds")
                                           : tr("Температура отключена", "Temperature off"));
            text("hint", tr("На панели могут остаться 0 °C и значок термометра.",
                            "The panel may still show 0 °C and the thermometer icon."));
        } else if (!state.celsius) {
            text("reading", cpu ? tr("Нет данных CPU", "No CPU reading") : tr("Нет данных GPU", "No GPU reading"));
            text("hint", cpu ? tr("Проверьте датчики k10temp или coretemp. Часы продолжают работать.",
                                  "Check k10temp or coretemp. The clock keeps running.")
                             : tr("Проверьте драйвер видеокарты или выберите другой GPU.",
                                  "Check your graphics driver or choose another GPU."));
        } else {
            const auto temp = std::string(cpu ? "CPU   " : "GPU   ") + std::to_string(state.celsius) + " °C";
            text("reading", temp.c_str());
            const auto hint = state.source + (state.source.empty() ? "" : "   ·   ") +
                (cpu ? tr("Индикатор показывает нагрев процессора.", "The indicator follows CPU temperature.")
                     : tr("Индикатор показывает нагрев видеокарты.", "The indicator follows GPU temperature."));
            text("hint", hint.c_str());
        }
        button("zero", state.zeroTest ? tr("Завершить тест", "End test") : tr("Тест 0 °C", "Test 0 °C"));
        gtk.gtk_widget_set_sensitive(get("zero"), !state.error && !off && (state.celsius || state.zeroTest));
        button("minimize", trayReady() ? tr("Свернуть в трей", "Minimize to tray") : tr("Свернуть", "Minimize"));
    }

    void show(bool minimized = false) {
        cards = LinuxSensors::cards();
        gtk.gtk_widget_show_all(window);
        sync();
        warn("");
        render();
        if (minimized) gtk.gtk_window_iconify(window);
        else gtk.gtk_window_present(window);
    }

    void leave() noexcept {
        if (!exiting) {
            exiting = true;
            gtk.gtk_main_quit();
        }
    }

    void changed(Object sender) {
        if (syncing || exiting) return;
        if (sender == get("quit") || sender == get("menuQuit")) return leave();
        if (sender == get("menuSettings") || sender == icon) return show();
        if (sender == get("minimize")) {
            if (trayReady()) gtk.gtk_widget_hide(window);
            else gtk.gtk_window_iconify(window);
            return;
        }
        if (sender == get("retry") || sender == get("menuRetry")) {
            app.reconnect();
            cards = LinuxSensors::cards();
            sync();
        } else if (sender == get("zero")) {
            app.testZero();
        } else if (sender == get("startup")) {
            const bool ok = app.setAutostart(gtk.gtk_toggle_button_get_active(sender) != 0);
            sync();
            warn(ok ? "" : tr("Не удалось изменить автозапуск.", "Could not change startup settings."));
        } else {
            Options next = options;
            if (sender == get("logging")) {
                next.logging = gtk.gtk_toggle_button_get_active(sender) != 0;
            } else {
                int row = gtk.gtk_combo_box_get_active(sender);
                if (row < 0) return;
                if (sender == get("format")) next.twelve = row == 1;
                if (sender == get("language")) next.english = row == 1;
                if (sender == get("sensor")) next.sensor = static_cast<Sensor>(row);
                if (sender == get("gpu") && static_cast<std::size_t>(row) <= cards.size())
                    next.gpu = row ? cards[static_cast<std::size_t>(row - 1)].first : "";
            }
            const bool ok = app.apply(next);
            sync();
            warn(ok ? "" : tr("Не удалось сохранить настройки. Проверьте права на папку конфигурации.",
                              "Could not save settings. Check the permissions on your configuration folder."));
        }
        render();
    }

    void onTimer() {
        if (app.shouldStop()) return leave();
        if (app.takeShow()) show();
        else if (gtk.gtk_widget_get_visible(window)) render();
        // Tray registration may be asynchronous. Keep a taskbar entry when
        // there is no tray, and recover a hidden window if the tray vanishes.
        else if (!trayReady()) show(startupMinimized);
        startupMinimized = false;
    }

    static void event(Object sender, void* context) noexcept {
        auto& self = *static_cast<Desktop*>(context);
        try { self.changed(sender); }
        catch (...) {
            self.syncing = false;
            self.warn(self.tr("Не удалось выполнить действие.", "The action failed."));
        }
    }

    static Bool tick(void* context) noexcept {
        auto& self = *static_cast<Desktop*>(context);
        try { self.onTimer(); }
        catch (...) {
            std::fputs("DeepClock: desktop update failed\n", stderr);
            self.leave();
        }
        return 1; // Removed explicitly when gtk_main returns.
    }

    static Bool closeWindow(Object, Object, void* context) noexcept {
        auto& self = *static_cast<Desktop*>(context);
        if (self.trayReady()) self.gtk.gtk_widget_hide(self.window);
        else self.leave();
        return 1; // The owner destroys the window after the loop exits.
    }

    static void trayConnection(Object, Bool connected, void* context) noexcept {
        static_cast<Desktop*>(context)->indicatorConnected = connected != 0;
    }

    static void popup(Object status, unsigned mouseButton, unsigned time, void* context) noexcept {
        auto& self = *static_cast<Desktop*>(context);
        self.statusApi.gtk_menu_popup(self.menu, nullptr, nullptr,
            self.statusApi.gtk_status_icon_position_menu, status, mouseButton, time);
    }

    template<class Handler> bool listen(Object obj, const char* signal, Handler handler) {
        const auto id = gtk.g_signal_connect_data(obj, signal, std::bit_cast<Callback>(handler), this, nullptr, 0);
        if (!id) return false;
        subscriptions.emplace_back(obj, id);
        return true;
    }

    void setupTray() {
        constexpr auto clockName = "preferences-system-time";
        gtk.gtk_widget_show_all(menu);
        if (indicatorApi.complete) {
            indicator = indicatorApi.app_indicator_new("deepclock", clockName, 0);
            if (indicator && listen(indicator, "connection-changed", trayConnection)) {
                indicatorApi.app_indicator_set_menu(indicator, menu);
                indicatorApi.app_indicator_set_status(indicator, 1); // ACTIVE
                return;
            }
        }
        // GtkStatusIcon relies on XEmbed. A GTK build can expose the X11
        // symbols even when the current session is using native Wayland.
        if (!statusApi.complete || !statusApi.g_type_check_instance_is_a(
                statusApi.gdk_display_get_default(), statusApi.gdk_x11_display_get_type())) return;
        icon = statusApi.gtk_status_icon_new_from_icon_name(clockName);
        if (icon && listen(icon, "activate", event) && listen(icon, "popup-menu", popup)) {
            statusApi.gtk_status_icon_set_tooltip_text(icon, "DeepClock");
            statusApi.gtk_status_icon_set_visible(icon, 1);
        } else if (icon) {
            statusApi.gtk_status_icon_set_visible(icon, 0);
        }
    }

    bool build() {
        builder = gtk.gtk_builder_new();
        Error* error = nullptr;
        if (!builder || !gtk.gtk_builder_add_from_string(builder, layout, sizeof(layout) - 1, &error)) {
            if (error) {
                std::fprintf(stderr, "DeepClock: GTK layout: %s\n", error->message);
                gtk.g_error_free(error);
            }
            return false;
        }
        window = get("window");
        menu = get("menu");
        if (!window || !menu) return false;
        sheet = gtk.gtk_css_provider_new();
        if (sheet && gtk.gtk_css_provider_load_from_data(sheet, style, -1, &error))
            gtk.gtk_style_context_add_provider_for_screen(gtk.gdk_screen_get_default(), sheet, 600);
        else if (error) {
            std::fprintf(stderr, "DeepClock: GTK style: %s\n", error->message);
            gtk.g_error_free(error);
        }

        subscriptions.reserve(16);
        if (!listen(window, "delete-event", closeWindow)) return false;
        for (auto id : {"format", "sensor", "gpu", "language"})
            if (!listen(get(id), "changed", event)) return false;
        for (auto id : {"startup", "logging"})
            if (!listen(get(id), "toggled", event)) return false;
        for (auto id : {"retry", "zero", "minimize", "quit"})
            if (!listen(get(id), "clicked", event)) return false;
        for (auto id : {"menuSettings", "menuRetry", "menuQuit"})
            if (!listen(get(id), "activate", event)) return false;
        return true;
    }

public:
    Desktop(App& owner, Gtk& lib) : app(owner), gtk(lib), statusApi(lib.handle) {}
    ~Desktop() {
        if (timer) gtk.g_source_remove(timer);
        for (const auto& [obj, id] : subscriptions) gtk.g_signal_handler_disconnect(obj, id);
        if (indicator) {
            indicatorApi.app_indicator_set_status(indicator, 0);
            gtk.g_object_unref(indicator);
        }
        if (icon) {
            statusApi.gtk_status_icon_set_visible(icon, 0);
            gtk.g_object_unref(icon);
        }
        if (window) gtk.gtk_widget_destroy(window);
        if (menu) gtk.gtk_widget_destroy(menu);
        if (builder) gtk.g_object_unref(builder);
        if (sheet) {
            gtk.gtk_style_context_remove_provider_for_screen(gtk.gdk_screen_get_default(), sheet);
            gtk.g_object_unref(sheet);
        }
    }

    int run(bool tray, const Options& settings) {
        if (!build()) return -1;
        app.start(settings);
        startupMinimized = tray;
        if (tray) sync();
        else show();
        setupTray(); // Publish the menu only after its labels are populated.
        timer = gtk.g_timeout_add(1000, tick, this);
        if (!timer) return -1;
        gtk.gtk_main();
        return 0;
    }
};
} // namespace

int runDesktop(App& app, bool tray, const Options& settings) {
    static Gtk gtk;
    if (!gtk.complete || !gtk.gtk_init_check(nullptr, nullptr)) return -1;
    try {
        Desktop desktop(app, gtk);
        return desktop.run(tray, settings);
    } catch (...) {
        std::fputs("DeepClock: unable to initialize GTK desktop\n", stderr);
        return -1;
    }
}
