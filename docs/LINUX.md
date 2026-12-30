# DeepClock для Linux

[English](#english)

Поддерживается **DeepCool AK620 DIGITAL PRO** с тремя нижними полями и USB ID `3633:0012`. У обычной AK620 DIGITAL другой протокол.

В первой бете Linux доступен в исходниках. Для автоматической сборки используется Ubuntu 22.04 x86_64. Сборка и тесты локально прошли в контейнере Debian 12 x86-64 без USB. **Запись на физический дисплей и восстановление после сна под Linux ещё не проверены.** На других дистрибутивах с glibc и компилятором C++20 можно попробовать сборку из исходников. Совместимость зависит от драйверов и окружения рабочего стола.

## Первый запуск

**Если у вас архив из CI.** Распакуйте вложенный `tar.gz`, перенесите `deepclock` и `70-deepclock.rules` в постоянную папку и откройте в ней терминал. Для архива **Source code** выполните сборку по инструкции ниже.

**Из исходников.** Понадобятся GNU Make, компилятор C++20 и заголовки Linux. Из корня репозитория выполните следующие команды. Исполняемый файл появится в `build/linux/deepclock`.

```sh
make -C linux
cd build/linux
cp ../../linux/70-deepclock.rules .
```

Закройте другие программы, обновляющие тот же дисплей. Выполните проверку от обычного пользователя. Она проверяет доступ к панели и совместимость HID-интерфейса без отправки данных на экран.

```sh
chmod +x ./deepclock
./deepclock --check --json
```

Если в ответе есть `"panel":true`, переходите к [запуску часов](#запуск-часов). При этом `"written":false` ожидаемо. Код 4 указывает на проблему с датчиком. Чтобы проверить только USB, выполните `./deepclock --check --sensor off --json`.

Если устройство не найдено или доступ запрещён, проверьте правило и наличие нужного USB-устройства.

```sh
cat 70-deepclock.rules
grep -lFx 'HID_ID=0003:00003633:00000012' /sys/class/hidraw/hidraw*/device/uevent
```

Если `grep` не нашёл совпадений, проверьте модель, внутреннее USB-подключение и наличие `hidraw` в системе. Правило разрешений не поможет, пока ядро не обнаружит панель.

Если панель найдена, но доступ запрещён, убедитесь, что в правиле указаны `hidraw`, `3633`, `0012` и `TAG+="uaccess"`. Следующие команды установят правило и [повторно применят его](https://manpages.ubuntu.com/manpages/jammy/en/man8/udevadm.8.html) только к устройствам с этим USB ID. Сами часы запускайте без `sudo`.

```sh
sudo install -m 0644 70-deepclock.rules /etc/udev/rules.d/70-deepclock.rules
sudo udevadm control --reload
for node in /sys/class/hidraw/hidraw*
do
    if grep -qsFx 'HID_ID=0003:00003633:00000012' "$node/device/uevent"
    then
        sudo udevadm trigger --action=add "$node"
    fi
done
sudo udevadm settle
./deepclock --check --json
```

Метка [uaccess](https://freedesktop.org/software/systemd/man/latest/sd-login.html) даёт доступ пользователю активного локального сеанса через systemd-logind. При входе только по SSH или запуске службы этих прав может не быть. Режим `--headless` тоже требует доступа к USB. Не открывайте всем пользователям доступ к `/dev/hidraw*`.

## Запуск часов

Выберите один режим. Часы работают в одном экземпляре на пользователя. Перед сменой режима завершите его через **Выход** или Ctrl+C в терминале.

| Команда | Действие |
|---|---|
| `./deepclock` | Открыть настройки с предпросмотром, выбором языка и формата 12/24 часа. |
| `./deepclock --tray` | Запустить свёрнутым в трей или на панель задач. |
| `./deepclock --headless` | Обновлять дисплей кулера без графического интерфейса. |
| `./deepclock --list-gpus` | Показать найденные видеокарты и их PCI-адреса. |
| `./deepclock --check --json` | Получить результат диагностики в JSON без записи на дисплей. |
| `./deepclock --once` | Отправить одно обновление на дисплей и выйти. |

Для окна программа динамически загружает GTK 3 (`libgtk-3.so.0`). Если у флажков нет отметок, проверьте наличие загрузчика SVG для GTK (в Debian это librsvg2-common). Для трея можно установить Ayatana AppIndicator (`libayatana-appindicator3.so.1`). Доступность значка зависит от рабочего стола. При наличии трея закрытие окна скрывает его. Без трея закрытие завершает программу, поэтому используйте **Свернуть**. Без GTK 3 или графического сеанса явно укажите `--headless`.

### Температура и выбор видеокарты

В консоли флаг `--sensor` переопределяет источник для текущего запуска, сохраняя настройки окна. Например, `./deepclock --headless --sensor cpu` включает датчик процессора. Для конкретной видеокарты выполните `./deepclock --list-gpus`, затем подставьте её PCI-адрес в `./deepclock --headless --sensor gpu --gpu 0000:01:00.0`.

- **CPU** использует датчики ядра Linux в `/sys/class/hwmon`. Для AMD программа ищет `k10temp` с приоритетом `Tdie` перед `Tctl`, для Intel — `coretemp` с меткой `Package`. PawnIO не нужен.
- **GPU** сначала ищет доступное показание через `hwmon` (`amdgpu`, `i915`, `xe`, `nouveau`, `nvidia`). Для NVIDIA может использовать NVML (`libnvidia-ml.so.1`) из драйвера. Наличие карты в списке не гарантирует показаний. Если выбранная вручную карта недоступна, программа не переключается на другую.
- **Скрыть** (`--sensor off`) прекращает опрос и передаёт 0 °C. При потере показаний часы также отправляют ноль. Кнопка **Тест 0 °C** при работающем датчике позволяет проверить это на 10 секунд.

Внизу панели **USAGE** показывает часы, **POWER** — минуты, **FREQ** — секунды (ожидается `4.7` для 47 секунд). Разделитель и единицы зависят от прошивки. Метки AM/PM нет. Прошивка может оставить 0 °C и термометр на экране. Подтверждённой команды для отдельного отключения термометра или логотипа DeepCool нет. Индикатор реагирует на переданное значение. В режиме GPU он показывает нагрев видеокарты. DeepClock не управляет вентиляторами или ARGB.

### Настройки и диагностика

Если связь с панелью пропала, часы повторяют подключение с паузой до восьми секунд. Кнопка **Переподключить** запускает повторный поиск вручную. Для диагностики включите **Подробный журнал** или запустите `./deepclock --headless --log`. В журнал попадают в том числе время, температура, коды ошибок и данные отправляемых USB-отчётов.

| Файлы пользователя | Путь XDG | По умолчанию |
|---|---|---|
| Настройки | `$XDG_CONFIG_HOME/deepclock/settings` | `~/.config/deepclock/settings` |
| Автозапуск | `$XDG_CONFIG_HOME/autostart/DeepClock.desktop` | `~/.config/autostart/DeepClock.desktop` |
| Журналы | `$XDG_STATE_HOME/deepclock/logs` | `~/.local/state/deepclock/logs` |

**Запускать при входе в систему** сохраняет полный путь к программе и запускает её с `--tray`. Перед переносом или удалением выключите автозапуск и завершите программу. После переноса включите автозапуск заново.

## English

DeepClock targets the **DeepCool AK620 DIGITAL PRO** with three lower readouts and USB ID `3633:0012`. The standard AK620 DIGITAL uses a different protocol.

The first beta includes Linux source code. CI targets Ubuntu 22.04 x86_64. The build and tests passed locally in a Debian 12 x86-64 container without USB. **Physical display writes and recovery from sleep have not been tested on Linux.** Other distributions with glibc and a C++20 compiler may work from source. Compatibility depends on drivers and the desktop environment.

### First run

**From a CI artifact.** Extract the nested `tar.gz`, move `deepclock` and `70-deepclock.rules` to a permanent directory and open a terminal there. For the **Source code** archive, follow the build instructions below.

**From source.** You need GNU Make, a C++20 compiler and Linux headers. Run these commands from the repository root. The executable is `build/linux/deepclock`.

```sh
make -C linux
cd build/linux
cp ../../linux/70-deepclock.rules .
```

Close other programs that update the same display. As your regular user, check access to the panel and HID interface compatibility. This check sends no display updates.

```sh
chmod +x ./deepclock
./deepclock --check --json
```

If you see `"panel":true`, continue to [running the clock](#running-the-clock). Expect `"written":false` during this check. Exit code 4 indicates a sensor issue. To check USB alone, run `./deepclock --check --sensor off --json`.

If the device is missing or access is denied, inspect the rule and look for the matching USB device.

```sh
cat 70-deepclock.rules
grep -lFx 'HID_ID=0003:00003633:00000012' /sys/class/hidraw/hidraw*/device/uevent
```

If `grep` finds no match, check the cooler model, internal USB connection and kernel support for `hidraw`. A permissions rule can only help once the kernel detects the panel.

If the panel is present but access is denied, check that the rule specifies `hidraw`, `3633`, `0012` and `TAG+="uaccess"`. Install it and [replay device events](https://manpages.ubuntu.com/manpages/jammy/en/man8/udevadm.8.html) only for that USB ID. Run DeepClock itself without `sudo`.

```sh
sudo install -m 0644 70-deepclock.rules /etc/udev/rules.d/70-deepclock.rules
sudo udevadm control --reload
for node in /sys/class/hidraw/hidraw*
do
    if grep -qsFx 'HID_ID=0003:00003633:00000012' "$node/device/uevent"
    then
        sudo udevadm trigger --action=add "$node"
    fi
done
sudo udevadm settle
./deepclock --check --json
```

The [uaccess](https://freedesktop.org/software/systemd/man/latest/sd-login.html) tag lets systemd-logind grant access to the active local user. An SSH-only session or a service may lack these permissions. Headless mode also needs USB access. Avoid granting all users access to `/dev/hidraw*`.

### Running the clock

Choose one mode. Only one clock can run per user. To switch modes, stop it with **Exit** or press Ctrl+C in the terminal.

| Command | Action |
|---|---|
| `./deepclock` | Open settings with a preview, language selection and 12/24-hour options. |
| `./deepclock --tray` | Start minimized to the tray or taskbar. |
| `./deepclock --headless` | Run the clock in the foreground without a GUI. |
| `./deepclock --list-gpus` | List detected graphics cards and their PCI addresses. |
| `./deepclock --check --json` | Print diagnostics as JSON without writing to the display. |
| `./deepclock --once` | Send a single display update and exit. |

DeepClock dynamically loads GTK 3 (`libgtk-3.so.0`) for the window. If check marks are missing, check the GTK SVG loader (librsvg2-common on Debian). Ayatana AppIndicator (`libayatana-appindicator3.so.1`) is optional for the tray. Icon support depends on your desktop. Closing the window hides it when the tray is available. Without a tray, closing the window exits the app. Use **Minimize** to keep it running. Without GTK 3 or a graphical session, specify `--headless` explicitly.

### Temperature and GPU selection

Use `--sensor` to override the source for the current console run without changing your desktop preferences. For example, `./deepclock --headless --sensor cpu` selects the processor. To pin a GPU, run `./deepclock --list-gpus`, then substitute its PCI address in `./deepclock --headless --sensor gpu --gpu 0000:01:00.0`.

- **CPU** reads kernel sensors under `/sys/class/hwmon`. DeepClock looks for AMD `k10temp` (preferring `Tdie` over `Tctl`) or Intel `coretemp` with a `Package` label. PawnIO is unnecessary.
- **GPU** prefers a usable `hwmon` reading from `amdgpu`, `i915`, `xe`, `nouveau` or `nvidia`. NVIDIA cards can also use NVML (`libnvidia-ml.so.1`) from the driver. A listed card may lack a readable sensor. If a manually selected GPU becomes unavailable, DeepClock will never substitute another card's temperature.
- **Hide** (`--sensor off`) stops polling and sends 0 °C. Missing readings also result in zero while the clock continues to run. With a working sensor, select **Test 0 °C** to try this for ten seconds.

The lower readouts show **USAGE** for hours, **POWER** for minutes and **FREQ** for seconds (expect `4.7` for 47 seconds). The separator and units depend on firmware. There is no AM/PM indicator. The panel may still show 0 °C and the thermometer. No independent control of the thermometer or DeepCool logo has been confirmed. The temperature indicator follows the value sent to the panel, including GPU temperature in GPU mode. DeepClock leaves fans and ARGB lighting alone.

### Settings and diagnostics

If the panel disconnects, DeepClock retries with a delay of up to eight seconds. **Reconnect** starts a manual rescan. For diagnostics, enable **Detailed logging** or run `./deepclock --headless --log`. Logs include timestamps, temperatures, error codes and outgoing USB report data.

| User files | XDG path | Default |
|---|---|---|
| Settings | `$XDG_CONFIG_HOME/deepclock/settings` | `~/.config/deepclock/settings` |
| Desktop autostart | `$XDG_CONFIG_HOME/autostart/DeepClock.desktop` | `~/.config/autostart/DeepClock.desktop` |
| Logs | `$XDG_STATE_HOME/deepclock/logs` | `~/.local/state/deepclock/logs` |

**Start at login** saves the full executable path and launches DeepClock with `--tray`. Disable autostart and exit before moving or removing the executable. Re-enable autostart after moving it.
