# NullProtocol

Stub handler for the ms-gamebar URL protocol. When Xbox Game Bar tries to launch on controller connect, Windows runs this exe instead - it exits immediately and does nothing. This is for windows versions that dont have gamebar installed like IOT and have the gamebar message popup everytime a controller connects.

## What it does

On install, NullProtocol:

1. Backs up any existing `ms-gamebar` keys to `C:\ProgramData\NullProtocol\` (or records that it is creating them fresh)
2. Copies itself to `C:\Windows\System32\NullProtocol.exe`
3. Creates or updates these registry keys under `HKCR\ms-gamebar`:
   - `(Default)` = `URL:ms-gamebar Protocol`
   - `URL Protocol` = (empty string)
   - `DefaultIcon\(Default)` = `%SystemRoot%\System32\shell32.dll,0`
   - `shell\open\command\(Default)` = `"C:\Windows\System32\NullProtocol.exe" "%1"`

After that, Windows launches the System32 copy when something triggers the `ms-gamebar://` protocol (e.g. controller connect). The exe starts and exits right away — no UI, no Game Bar.

## Install (recommended)

1. Build or download NullProtocol.exe (Release x64).
2. Run it once (not from System32). Confirm the setup dialog and approve UAC.
3. Done. A backup of any prior ms-gamebar registry settings is saved under C:\ProgramData\NullProtocol\ for uninstall.

## Uninstall

    NullProtocol.exe --uninstall

Confirm the prompt and approve UAC. Registry keys are restored or removed, and the System32 copy is deleted.

## Manual install (batch script)

In Manual_Install/:

- **NullGameBar-ManualSetup.bat** - double-click this chose install or uninstall.

The script copies NullProtocol.exe from that folder to System32, writes the registry keys, and logs each step to NullGameBar-ManualSetup.log. If the exe is missing, it can download from GitHub.

Remove works the same way: deletes the System32 exe and the ms-gamebar registry tree.

## Build

Requires Visual Studio 2022 with the C++ desktop workload.

    msbuild NullProtocol.sln /p:Configuration=Release /p:Platform=x64

Output: x64\Release\NullProtocol.exe

## Notes

- Install and uninstall require administrator privileges once (System32 + HKCR).
- Copying to System32 may trigger AV heuristics on some systems.
- If registry write fails after copy, the System32 exe may remain until you delete it manually or re-run install.
