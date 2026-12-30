# Подробный журнал DeepClock

[English](#english) · [Командная строка](CLI.md)

По умолчанию запись выключена. При обычной работе в файлы ничего не пишется. Настройка графической версии сохраняется между запусками. Консольные команды включают журнал только с флагом `--log`.

| Где включить | Где читать |
|---|---|
| Windows → правый щелчок по часам в трее → **Подробный журнал** | В том же меню **Открыть папку журналов** или `%LOCALAPPDATA%\DeepClock\Logs` |
| Linux → **Подробный журнал** в окне настроек | `$XDG_STATE_HOME/deepclock/logs` или `~/.local/state/deepclock/logs` |

Чтобы проверить датчик и USB без изменения показаний на экране, используйте одну из команд ниже. Она также работает при запущенном интерфейсе.

~~~powershell
.\DeepClockCLI.exe --check --sensor gpu --log --json
~~~

~~~sh
./deepclock --check --sensor gpu --log --json
~~~

Для диагностики сбоя после сна включите журнал в работающих часах до сна. После пробуждения дайте программе время подключиться повторно, затем выключите запись. Для наблюдения в реальном времени откройте PowerShell и выполните следующую команду.

~~~powershell
Get-Content -LiteralPath "$env:LOCALAPPDATA\DeepClock\Logs\deepclock.log" -Tail 30 -Wait
~~~

Текущий файл называется **deepclock.log**, предыдущие части — **deepclock.1.log** и **deepclock.2.log**. Максимум 2 МиБ на файл. Старые записи заменяются. При ошибке записи журнал останавливается, работающий процесс часов продолжает обновлять экран. Если журнал больше не нужен, выключите его и удалите эти файлы.

## Как читать записи

В начале строки стоят время UTC с миллисекундами и идентификатор процесса. Время часов на панели местное. Значения времени и температуры могут раскрыть распорядок работы ПК. Файлы остаются на компьютере. Программа не отправляет их разработчику. Перед публикацией просмотрите нужный фрагмент.

| Метка | Что проверить |
|---|---|
| session, start, cli, exit | Версия, запуск, режим и завершение. Режимы CLI 2, 3, 4 и 5 соответствуют проверке, разовой записи, списку GPU и непрерывной работе. |
| settings, sensor, cpu.helper | Источник 0 — GPU, 1 — CPU, 2 — выключен. Для CPU в Windows код −1 означает отказ в доступе, −2 — нет PawnIO, −3 — неподдерживаемый процессор, −4 — ошибка чтения. |
| usb.tx | Все 64 байта исходящего отчёта в hex. Проверяйте результат записи в следующем событии USB или CLI. В режиме проверки отправки нет. |
| usb.open, usb.write, usb | Результат доступа к панели. Ноль в поле win32 или errno означает успех. Здесь же можно увидеть задержку, повторную попытку и признак теста нуля. |
| power, device, reconnect | Системные уведомления Windows и повторное открытие устройства. В Linux видна длительность паузы между обновлениями. |
| conflict | Проверка приложений в Windows. `detected` означает возможный конфликт, `unverified` — проверка не пройдена. После `close_requested` проверьте следующую запись. При `still_running` выйдите из фирменного приложения вручную. |
| resources | Примерно раз в минуту при непрерывной работе. cpu_ms — суммарное время процессора с запуска процесса. Сравнивайте прирост за равные интервалы. Память указана в КиБ. В Windows также видны частная память и число открытых дескрипторов. |

Приложение не записывает в журнал имя пользователя, полные пути, серийные номера, содержимое других USB-устройств или произвольные аргументы командной строки. На время длительной обычной работы журнал лучше выключить, чтобы избежать ежесекундной записи на диск.

## English

Logging is off by default. Windows users can right-click the tray icon, select **Detailed logging**, then **Open log folder**. On Linux, select **Detailed logging** in the settings window. GUI preferences persist. For console runs use **--log**. The commands above check the panel and GPU without writing a display report.

Use **%LOCALAPPDATA%\DeepClock\Logs** on Windows. Linux uses **$XDG_STATE_HOME/deepclock/logs** or **~/.local/state/deepclock/logs**. Review **deepclock.log** and its two backups **deepclock.1.log** and **deepclock.2.log**. Each file holds up to 2 MiB. A write failure stops logging. Turn logging off after reproducing the issue to avoid ongoing disk writes. You can then remove these three files.

Each line has a UTC timestamp and process ID. The panel uses local time. Sensor modes 0, 1 and 2 mean GPU, CPU and off. The **usb.tx** record shows the complete outgoing 64-byte report. Confirm success using the USB or CLI result. **win32=0** or **errno=0** indicates success. **reconnect** records reopening after a delay or a manual request. Continuous mode records **resources** about once a minute, including cumulative CPU milliseconds, memory in KiB and Windows handle count.

On Windows, **conflict** records a possible conflict as `detected` or a failed identity check as `unverified`. A `close_requested` entry confirms that the request was sent. If the next check says `still_running`, exit the vendor app manually.

Logs stay local. DeepClock omits account names, full paths, device serial numbers, unrelated USB traffic and raw command lines. Review log excerpts before sharing them because timestamps and temperatures can reveal usage patterns.
