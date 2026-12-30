# DeepClock for DeepCool AK620 DIGITAL PRO

**[Download for Windows x64](https://github.com/Foxie117/DeepClock/releases/download/v1.0.0-beta.2/DeepClock-1.0.0-beta.2-win-x64.zip)** · [Release v1.0.0-beta.2](https://github.com/Foxie117/DeepClock/releases/tag/v1.0.0-beta.2) · [Русский](README.ru.md)

DeepClock turns the three lower readouts on your cooler into a clock that updates every second. The upper display can show GPU or CPU temperature. **Check your model** before starting. DeepClock supports the **AK620 DIGITAL PRO** with USB ID `3633:0012`. The standard AK620 DIGITAL uses a different screen and protocol.

[Command line](docs/CLI.md#en) · [Linux](docs/LINUX.md#english) · [Build guide](docs/BUILD.md) · [Logs](docs/LOGGING.md#english) · [Report a bug](https://github.com/Foxie117/DeepClock/issues/new?template=bug_report.yml)

| Display field | Read as | Example at 21:38:47 |
|---|---|---|
| USAGE | Hours | 21 or 9 |
| POWER | Minutes | 38 |
| FREQ | Seconds | 4.7 |

Read the two digits in **FREQ** together. For 47 seconds DeepClock sends 4700 MHz so the panel can display 4.7 GHz. The firmware controls the decimal point, labels, units and leading zeros. In 12-hour mode, noon and midnight both show 12. There is no AM/PM indicator.

![DeepClock settings on Windows with example readings of 21:38:47 and 48 °C](docs/settings-en.png)

## Download and run

The [current beta](CHANGELOG.md) includes a Windows download. Sources for both platforms are available in this repository and the **Source code** archives.

| Platform | Download | Run |
|---|---|---|
| Windows 10 version 1803 or later and Windows 11, x64 | [Portable ZIP](https://github.com/Foxie117/DeepClock/releases/download/v1.0.0-beta.2/DeepClock-1.0.0-beta.2-win-x64.zip) · [SHA-256](https://github.com/Foxie117/DeepClock/releases/download/v1.0.0-beta.2/SHA256SUMS.txt) | `DeepClock.exe` for the desktop and tray, `DeepClockCLI.exe` for the console |
| Linux x86_64, experimental | [Build from source](docs/LINUX.md#english) | `./deepclock` for the desktop, `./deepclock --headless` for the console |

Close DeepCreative, DeepCool Hub and other apps that update the same display. DeepClock leaves fan speeds and side lighting alone. You can keep using your motherboard software for the [separate ARGB strips](https://global.deepcool.com/products/Cooling/cpuaircoolers/AK620-Digital-Pro-Cooler-With-Multi-line-Display-1700-AM5/2024/18681.shtml).

### Windows

1. Extract the portable archive to a permanent folder and run **DeepClock.exe**. The clock needs no installer, .NET runtime, Core Temp or AIDA64. The executables are unsigned.
2. Select **24-hour** or **12-hour** time and a temperature source. Changes are saved immediately. Enable **Start with Windows** to launch the clock at sign-in.
3. Close the window to keep the clock running in the tray. Left-click the icon for settings. Right-click for language selection, reconnect and **Exit**.

### Avoiding display conflicts on Windows

If the clock alternates with system readings, right-click the DeepClock tray icon and select **Check for DeepCool conflicts**. This read-only check looks for the vendor app, which may be controlling another device. Detection alone cannot tell which device it is updating.

**Auto-close DeepCool** is off by default. Save your changes in the vendor app before enabling it. Exiting that app can affect its other devices or fan profiles. While the panel is present, DeepClock checks at startup, after resume and every 30 seconds. It only requests a normal close for a recognized main window of `DeepCool.exe` or `DeepCreative.exe` in your Windows session, after checking the user account and DeepCool publisher signature.

The request is sent once per process during a DeepClock session. If the vendor app minimizes to its tray instead, choose **Exit** there and reconnect the display. DeepClock never force-quits processes, stops services or changes another app's startup settings. The CLI does not close other apps.

### Linux

Run `make -C linux` from the source directory, then `./build/linux/deepclock --check --json` to check access without updating the display. The window requires GTK 3. Ayatana AppIndicator is optional for the tray. The `--headless` mode works without GTK. See the [Linux guide](docs/LINUX.md#english) for the included `70-deepclock.rules` file, desktop autostart and sensor selection.

## Temperature

- **GPU on Windows.** Readings depend on the NVIDIA, AMD or Intel driver exposing temperature through WDDM. **Automatic** prefers the card with the most dedicated memory among those reporting a temperature. **Select GPU** is available when the panel is connected. Only cards with a reliable PCI address support manual selection. Other cards can still work in automatic mode.
- **CPU on Windows.** DeepClock targets AMD Ryzen families 17h, 19h and 1Ah and Intel processors with package thermal monitoring. Only this mode requires the official [PawnIO driver](https://pawnio.eu/) in the default Program Files location. If it is missing, **Where to download?** offers to open the official site. Install it yourself and click **Reconnect**. If administrator permission is required, click **CPU access**. Windows prompts for a separate DeepClock process that exits when you switch sources or quit. The prompt may return on the next launch in CPU mode. [Ryzen example](docs/cpu-ru.png)
- **GPU and CPU on Linux.** DeepClock looks for kernel sensors in `hwmon`. For NVIDIA it can also use NVML from the driver. No PawnIO driver is required.

If a manually selected GPU becomes unavailable, DeepClock never substitutes another card's temperature. Check the driver or switch back to automatic selection. When readings are missing the clock keeps running and sends 0 °C.

### Can I hide the thermometer and logo?

**Hide** stops polling and sends 0 °C. The firmware may still show zero and the thermometer. To check your panel with a working sensor, select **Show 0 °C for 10 seconds** in the Windows tray menu or **Test 0 °C** in the Linux window. Readings return automatically.

No independent control of the temperature digits, thermometer or DeepCool logo has been confirmed. In a [Nexthardware review](https://www.nexthardware.com/recensioni/deepcool-ak620-digital-pro-1715/5/), the logo stayed lit even after the reviewer switched off the display in DeepCreative.

**The color indicator follows the temperature sent to the panel.** In GPU mode, with temperature hidden or when data is missing, you cannot rely on it for CPU overheating warnings.

## Diagnostics

| Check without writing to the display | Windows PowerShell | Linux |
|---|---|---|
| USB and GPU temperature | `.\DeepClockCLI.exe --check --json` | `./deepclock --check --json` |
| USB alone | `.\DeepClockCLI.exe --check --sensor off` | `./deepclock --check --sensor off` |
| List graphics cards | `.\DeepClockCLI.exe --list-gpus` | `./deepclock --list-gpus` |

Exit the tray app before writing to the display from the console. Use `--once` to send a single update or `--headless` to run the clock until you press Ctrl+C. See the [CLI guide](docs/CLI.md#en) for flags and exit codes.

- **Display disconnected or alternating between time and system readings.** Check the internal USB connection, close competing apps and click **Reconnect**. After a long pause or a USB error, DeepClock attempts to reopen the device with a delay of up to eight seconds between retries.
- **Logs.** Detailed logging is off by default. Enable **Detailed logging** in the Windows tray menu or the Linux GTK 3 window. In the console, add `--log`. The folders are `%LOCALAPPDATA%\DeepClock\Logs` on Windows and `$XDG_STATE_HOME/deepclock/logs` (usually `~/.local/state/deepclock/logs`) on Linux. Windows also has an **Open log folder** menu item. [What gets logged](docs/LOGGING.md)
- **Moving or uninstalling.** Disable autostart and select **Exit**. Re-enable autostart after moving the executable. Windows stores preferences under `HKCU\Software\DeepClock\AK620` and uses the `DeepClockAK620` value in the current user's Run key for startup.

## Test coverage

Tests on Windows 11 with an AK620 DIGITAL PRO, RTX 5080 and Ryzen 7 9800X3D covered USB writes, temperature readings, recovery after the zero test and simulated power notifications. **Connected** indicates a successful USB write. Physical appearance of digits and icons, real sleep and hibernation cycles, Windows 10, Intel processors and other GPUs still need testing.

The Linux build and tests passed in a Debian 12 x86_64 container without USB. CI targets Ubuntu 22.04. A physical panel has yet to be tested under Linux.

Independent project by Foxie117 · [MIT license](LICENSE) · [PawnIO module license](vendor/PawnIO/NOTICE.md)
