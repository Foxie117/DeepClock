# DeepClock releases

[English](README.md) · [Русский](README.ru.md) · [CLI](docs/CLI.md) · [Linux](docs/LINUX.md) · [Logs](docs/LOGGING.md)

## 1.0.0-beta.2

The Windows tray now checks for possible display conflicts. **Check for DeepCool conflicts** is read-only. **Auto-close DeepCool** is optional and asks a verified vendor application to close normally. The app can remain in the tray. Detection was tested with an isolated window and publisher verification with a signed DeepCool 1.2.4 executable. The actual vendor application's response to closing remains unverified.

В трее Windows добавлена команда **Проверить конфликты DeepCool**. Опция **Автозакрытие DeepCool** выключена по умолчанию и отправляет проверенному приложению запрос на штатное закрытие. Программа может остаться в трее. Обработку запроса проверили на тестовом окне, цифровую подпись — на файле DeepCool 1.2.4. Реакцию запущенного фирменного приложения ещё предстоит проверить.

## 1.0.0-beta.1

### First beta

For DeepCool AK620 DIGITAL PRO, USB ID `3633:0012`. USAGE, POWER and FREQ display hours, minutes and seconds. The upper reading can use a GPU or CPU sensor. A missing or disabled sensor sends 0 °C while the clock keeps running. The firmware may still display zero, a thermometer and the logo.

- Native Windows x64 tray app and experimental Linux x86_64 GTK 3 desktop. English and Russian, 12/24 hours, login startup, GPU selection.
- Console mode on both platforms with one-shot updates, a read-only connectivity check and JSON output.
- Automatic reconnect, a ten-second zero test and optional local diagnostic logs.
- Windows GPU mode uses a compatible display driver. CPU mode may need PawnIO and elevation. Linux uses hwmon or NVML.

**Limitations**. Windows builds are unsigned. Successful USB writes on Windows 11 have been verified. The physical digits and icons, Windows 10, Intel CPUs, additional GPUs, actual sleep and hibernation, and physical Linux USB operation still need testing. Other DeepCool models are outside this beta's scope.

### Первая бета

Для DeepCool AK620 DIGITAL PRO с USB ID `3633:0012`. Внизу отображаются часы, минуты и секунды, сверху — температура GPU либо CPU. Часы продолжают работать, если датчик недоступен. При отключении датчика программа передаёт 0 °C. Прошивка может оставить на экране ноль, термометр и логотип.

- Окно и трей на Windows x64, экспериментальная версия GTK 3 для Linux x86_64. Русский и английский интерфейсы, форматы 12 и 24 часа, автозапуск, выбор видеокарты.
- Консольная версия для обеих систем, однократное обновление экрана и проверка подключения без записи. Вывод JSON для скриптов.
- Автоматическое переподключение при потере связи, тест 0 °C на 10 секунд, подробный локальный журнал по желанию.
- Для GPU в Windows достаточно совместимого драйвера. Режим CPU может потребовать PawnIO и подтверждение UAC. Linux использует hwmon или NVML.

**Ограничения**. Windows EXE без подписи. Проверка USB на Windows 11 подтверждает успешную передачу, внешний вид цифр и значков требует наблюдения. Пока нет проверки на Windows 10, процессорах Intel, других GPU, при физическом сне и гибернации, а также с реальным USB-дисплеем под Linux. Поддержка других моделей DeepCool не заявлена.
