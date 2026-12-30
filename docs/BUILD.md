# Building DeepClock

## Windows

Use a Windows x64 machine with Visual Studio 2022 Build Tools, MSVC v143, the Windows SDK (tested with 10.0.19041.0) and PowerShell. No network access or package manager is required. Exit the running copy before rebuilding in the same folder.

```powershell
.\build.cmd
.\build.cmd test
.\package.ps1
```

The build produces native x64 binaries `DeepClock.exe` (tray) and `DeepClockCLI.exe` (console) with /MT. The tray app accepts `/tray` to start minimized and `/ru` or `/en` on first launch to set the language. Switching languages from the tray also saves the choice.

Run `package.ps1` on its own for a clean build. It stages an explicit list of files under `build`, checks both PawnIO module hashes, builds and tests the staged sources, verifies version metadata and compares every ZIP entry with its input. It writes the two executables, the portable ZIP with source, and SHA256SUMS.txt under `release`. A matching Linux x86_64 archive in that folder is also included in the hash list. Compare the output of `Get-FileHash .\release\*.zip` with the listed hash. The build does not sign executables, install a driver or publish a release.

## Testing

The default suite checks both time formats for every second in a day, a known HID frame, validation and retry timing, rendering in two languages at several display scales, GDI resource counts and synthetic AMD and Intel readings. It also checks the worker with simulated USB failures, GPU selection, command parsing and log rotation. It needs no physical cooler.

The Windows conflict test runs a temporary second copy of the test executable with a hidden window. The test build restricts scanning to that child PID and substitutes a test publisher check. It verifies detection with automatic closing off, rejection of an unverified image, a single close request and recovery after exit. The shipping tray application uses [WinVerifyTrust](https://learn.microsoft.com/en-us/windows/win32/api/wintrust/nf-wintrust-winverifytrust) with cached trust data and inspects the publisher of the signed executable. No online revocation check is performed.

| Optional test | What it does |
|---|---|
| `.\build\test.exe --preferences` | Tests preferences in a unique temporary HKCU subtree and removes it. Does not touch actual startup entries. |
| `.\build\test.exe --handles` | Enumerates graphics adapters and opens/closes GPU and HID handles 100 times. Requires a compatible GPU and cooler. |
| `.\build\test.exe --wake` | Writes the clock to the actual display. Simulates suspend and resume and sends zero for 10 seconds, then restores GPU temperature. Exit all other display controllers first. |
| `.\build\cpu_test.exe --probe` | Reads the CPU sensor twice with the caller's existing permissions. Code −1 means access denied, −2 indicates missing PawnIO, −3 means unsupported hardware, −4 indicates invalid data or a temporary failure. |
| `.\build.cmd probe` followed by `.\build\probe.exe` | Opens the AK620 PRO and reads the GPU sensor. The additional `--clock` flag writes five time updates. |

The PowerShell smoke test requires the special build at `build\DeepClockCheck.exe` and a physical cooler. It writes to the display. Run the following in a desktop session with the main app closed. The preview briefly opens the settings window. Sleep messages are sent only to the test copy.

```powershell
.\build.cmd tray-test
Start-Process -FilePath .\build\DeepClockCheck.exe -ArgumentList /tray -WindowStyle Hidden
Start-Sleep -Seconds 2
.\tests\tray.ps1 -ShowPreview
.\tests\tray.ps1 -ExitCheck
```

The optional `-Cpu` test requests elevation for the helper and records a settings preview under `build`. Use only in an interactive session with compatible hardware and PawnIO. The optional `-SwitchLanguage` switches and restores the language. Test preferences are held in memory. A production binary copied into the test folder will be rejected.

## Linux

Use GNU Make, a C++20 compiler and Linux headers. Run these commands in the repository root.

```sh
make -C linux -j 2 test package
./build/linux/deepclock --version --json
sha256sum release/*.tar.gz
```

Tests cover sensor discovery with synthetic sysfs trees, GPU selection, HID descriptor validation, CLI parsing and log rotation. The archive includes the executable, an optional udev rule, documentation and licenses. No graphical session or USB panel is required to build. See the [Linux guide](LINUX.md#english) for runtime requirements.

The GitHub workflow builds and tests both platforms on pushes, pull requests and manual runs. Artifacts are available for inspection after a successful run. GitHub Releases are a separate manual step.

## References

The display encoder follows the [captured AK620 PRO reports](https://github.com/Nortank12/deepcool-digital-linux/issues/31) and [mapping table](https://github.com/Nortank12/deepcool-digital-linux/blob/main/device-list/tables/ak620-pro.md). The equivalent Windows implementation has an [owner's test report](https://github.com/Shark1nat0r/deepcool-digital-windows/issues/7). The asynchronous transfer buffer stays valid until completion, including after cancellation.

GPU readings use [D3DKMT_ADAPTER_PERFDATA](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dkmthk/ns-d3dkmthk-_d3dkmt_adapter_perfdata). CPU reads use [PawnIO](https://pawnio.eu/) and the included [module sources and license](../vendor/PawnIO/NOTICE.md). Reference implementations for temperature decoding include [k10temp](https://github.com/torvalds/linux/blob/master/drivers/hwmon/k10temp.c) and [coretemp](https://github.com/torvalds/linux/blob/master/drivers/hwmon/coretemp.c).
