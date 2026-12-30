# DeepClock CLI

[Русский](#ru) · [English](#en)

<a id="ru"></a>
## Русский

Для проверки подключения без изменения экрана выполните `--check`. По умолчанию эта команда также проверяет температуру видеокарты. Чтобы проверить только USB, укажите `--sensor off`. Команды проверки и перечисления GPU можно выполнять при работающей программе в трее.

### Windows PowerShell

Откройте PowerShell в папке с программой. Для командной строки используется `DeepClockCLI.exe`. Без аргументов он запускает часы в консоли. Оконная версия называется `DeepClock.exe`.

~~~powershell
.\DeepClockCLI.exe --check --sensor off
.\DeepClockCLI.exe --list-gpus
.\DeepClockCLI.exe --check --sensor cpu --json
$LASTEXITCODE
~~~

Для вывода на панель сначала выберите «Выход» в меню значка DeepClock в трее и закройте другие программы управления дисплеем. Для постоянной работы запустите вторую команду. Остановить её можно клавишами **Ctrl+C**.

~~~powershell
.\DeepClockCLI.exe --once --sensor gpu --24h
.\DeepClockCLI.exe --headless --sensor gpu --12h --log
~~~

Режим CPU использует системный драйвер [PawnIO](https://pawnio.eu/). Консольная программа сама не запрашивает повышение прав. При отказе в доступе можно запустить её из терминала с правами администратора. Для часов и температуры GPU установленный PawnIO не нужен.

### Linux

Без аргументов `deepclock` открывает настройки. На машине без графического окружения укажите `--headless`. В примерах файл находится в текущем каталоге.

~~~sh
./deepclock --check --sensor off
./deepclock --list-gpus
./deepclock --check --gpu 0000:01:00.0 --json
echo $?
~~~

Замените адрес в примере идентификатором из списка. Перед записью закройте другие программы управления дисплеем. Первая команда обновляет панель один раз, вторая работает до **Ctrl+C**.

~~~sh
./deepclock --once --sensor off
./deepclock --headless --sensor cpu --24h --log
~~~

### Параметры

Выберите один режим. Параметры консольного запуска не изменяют настройки окна и автозапуска.

| Аргумент | Назначение |
|---|---|
| `--check` | Проверить доступ к панели и выбранному датчику без отправки данных на экран |
| `--list-gpus` | Вывести доступные видеокарты и их идентификаторы |
| `--once` | Отправить один кадр и завершить работу |
| `--headless` | Запустить часы без окна с автоматическим переподключением |
| `--tray` | Запустить графическую версию в трее, только Linux |
| `--help`, `--version` | Показать справку или версию |
| `--sensor gpu`, `--sensor cpu`, `--sensor off` | Выбрать видеокарту, процессор или отключить опрос датчиков |
| `--gpu auto`, `--gpu ID` | Автовыбор или конкретная карта из `--list-gpus`. В Windows ID шестнадцатеричный, в Linux используется полный PCI-адрес. Карты без устойчивого ID доступны только через автовыбор |
| `--12h`, `--24h` | Формат локального времени |
| `--json` | Один объект JSON на строку. Без указания режима запускает `--headless`. С `--tray` не сочетается |
| `--log` | Включить диагностический журнал на этот запуск |

Без датчика или при отключённой температуре программа передаёт 0 °C. Физический экран может продолжать показывать ноль и значок термометра. В режиме GPU индикатор зависит от температуры видеокарты.

### Результаты и журнал

В режиме `--json` данные и ошибки выводятся в стандартный поток вывода. Пример проверки подключения без датчика

~~~json
{"code":0,"time":"13:05:27","panel":true,"written":false,"sensor":"off","celsius":null,"source":null,"panel_error":null,"sensor_error":null}
~~~

Поле `written` подтверждает отправку USB-отчёта. Оно не подтверждает, какие сегменты загорелись. `celsius: null` означает, что измерения нет. В режиме постоянной работы при временных ошибках программа продолжает попытки, а код каждого обновления указан в `code`.

| Код | Результат |
|---|---|
| 0 | Успех или штатная остановка |
| 1 | Ошибка запуска, вывода данных или открытия журнала |
| 2 | Неверные аргументы |
| 3 | Панель недоступна или передача не удалась |
| 4 | Датчик недоступен. При `--once` время уже могло быть отправлено с температурой 0 °C |
| 5 | Другой экземпляр DeepClock уже управляет панелью |

Файл `deepclock.log` содержит метки времени UTC, состояние подключения, показания датчика и отправляемые USB-кадры. В Windows он находится в `%LOCALAPPDATA%\DeepClock\Logs`, в Linux в `$XDG_STATE_HOME/deepclock/logs` или `~/.local/state/deepclock/logs`. Хранятся текущий файл и две предыдущие части по 2 МиБ. Перед публикацией журнала проверьте его содержимое.

<a id="en"></a>
## English

Run `--check --sensor off` to test USB access without changing the display. Omit `--sensor off` to check the GPU sensor too. You can run diagnostics and list GPUs while the tray app is running.

### Windows PowerShell

Open PowerShell in the program folder. With no arguments, `DeepClockCLI.exe` starts the clock in the console. Use `DeepClock.exe` for the desktop app.

~~~powershell
.\DeepClockCLI.exe --check --sensor off
.\DeepClockCLI.exe --list-gpus
.\DeepClockCLI.exe --check --sensor cpu --json
$LASTEXITCODE
~~~

Before writing, exit the tray app and close other display controllers. The first command sends one update. The second runs until **Ctrl+C**.

~~~powershell
.\DeepClockCLI.exe --once --sensor gpu --24h
.\DeepClockCLI.exe --headless --sensor gpu --12h --log
~~~

CPU readings require [PawnIO](https://pawnio.eu/) on Windows. The CLI never prompts for elevation. If access is denied, use an administrator terminal for CPU mode. GPU readings and time-only mode work without PawnIO.

### Linux

By default, `deepclock` opens settings. Use `--headless` on systems without a graphical session. Replace the example PCI address with one from the GPU list.

~~~sh
./deepclock --check --sensor off
./deepclock --list-gpus
./deepclock --check --gpu 0000:01:00.0 --json
echo $?
~~~

Close other display controllers before writing. The second command runs until **Ctrl+C**.

~~~sh
./deepclock --once --sensor off
./deepclock --headless --sensor cpu --24h --log
~~~

### Options

Choose a single mode. Console options do not change desktop preferences or startup settings.

| Argument | Purpose |
|---|---|
| `--check` | Verify USB access and the selected sensor without sending a display update |
| `--list-gpus` | List GPU IDs and available readings |
| `--once` | Send one frame and exit |
| `--headless` | Run continuously and retry disconnected devices |
| `--tray` | Start the graphical app in the system tray on Linux |
| `--help`, `--version` | Print help or the version |
| `--sensor gpu`, `--sensor cpu`, `--sensor off` | Choose GPU, CPU or no sensor |
| `--gpu auto`, `--gpu ID` | Use automatic selection or choose an ID from `--list-gpus`. Windows accepts a hexadecimal ID. Linux expects a full PCI address. Adapters without a stable ID support automatic selection only |
| `--12h`, `--24h` | Set the local time format |
| `--json` | Emit one JSON object per line. Implies `--headless` when no mode is supplied. Incompatible with `--tray` |
| `--log` | Enable diagnostic logging for the current run |

With the sensor disabled or unavailable, the app sends 0 °C. The panel may still display zero and the thermometer icon. In GPU mode the indicator reflects GPU temperature.

### Results and logs

JSON output and JSON errors go to stdout. Example USB check with temperature disabled

~~~json
{"code":0,"time":"13:05:27","panel":true,"written":false,"sensor":"off","celsius":null,"source":null,"panel_error":null,"sensor_error":null}
~~~

The `written` field indicates a successful USB report. It cannot verify the physical segments. A null `celsius` means no reading. Continuous mode retries recoverable errors and reports the status of each update in `code`.

| Exit code | Meaning |
|---|---|
| 0 | Success or clean shutdown |
| 1 | Startup, output or logging failure |
| 2 | Invalid arguments |
| 3 | Panel unavailable or write failed |
| 4 | Sensor unavailable. With `--once` the app may have sent the time with 0 °C |
| 5 | Another DeepClock instance controls the panel |

The `deepclock.log` file contains UTC timestamps, device status, sensor readings and outgoing USB frames. On Windows, find it under `%LOCALAPPDATA%\DeepClock\Logs`. Linux uses `$XDG_STATE_HOME/deepclock/logs` or `~/.local/state/deepclock/logs`. The app retains the current file and two previous files, up to 2 MiB each. Review the log before sharing it.
