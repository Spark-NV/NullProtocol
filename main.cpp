#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <cstring>
#include <string>

#pragma comment(lib, "Shlwapi.lib")
#pragma comment(lib, "Advapi32.lib")
#pragma comment(lib, "Shell32.lib")

namespace {

constexpr wchar_t kInstallPath[] = L"C:\\Windows\\System32\\NullProtocol.exe";
constexpr wchar_t kBackupDir[] = L"C:\\ProgramData\\NullProtocol";
constexpr wchar_t kStateFile[] = L"C:\\ProgramData\\NullProtocol\\install-state.json";
constexpr wchar_t kRegBackupFile[] = L"C:\\ProgramData\\NullProtocol\\ms-gamebar-backup.reg";
constexpr wchar_t kProtocolKey[] = L"ms-gamebar";
constexpr REGSAM kRegView = KEY_READ | KEY_WRITE | KEY_WOW64_64KEY;

std::wstring GetModulePath() {
    DWORD capacity = MAX_PATH;
    std::wstring path(capacity, L'\0');
    for (;;) {
        const DWORD len = GetModuleFileNameW(nullptr, &path[0], capacity);
        if (len == 0) {
            return L"";
        }
        if (len < capacity) {
            path.resize(len);
            return path;
        }
        capacity *= 2;
        path.resize(capacity);
    }
}

bool PathsEqualIgnoreCase(const std::wstring& a, const std::wstring& b) {
    return a.size() == b.size() &&
           CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

bool IsRunningFromInstallPath() {
    return PathsEqualIgnoreCase(GetModulePath(), kInstallPath);
}

bool IsProcessElevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return false;
    }
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
    CloseHandle(token);
    return ok && elevation.TokenIsElevated;
}

bool RelaunchElevated(const wchar_t* params) {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    const HINSTANCE result = ShellExecuteW(nullptr, L"runas", exePath, params, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(result) > 32;
}

void ShowError(const wchar_t* action, DWORD err) {
    wchar_t msg[512];
    swprintf_s(msg, L"%s failed.\n\nError code: %lu", action, err);
    MessageBoxW(nullptr, msg, L"NullProtocol", MB_OK | MB_ICONERROR);
}

void ShowInfo(const wchar_t* text) {
    MessageBoxW(nullptr, text, L"NullProtocol", MB_OK | MB_ICONINFORMATION);
}

bool HasSwitch(int argc, wchar_t** argv, const wchar_t* name) {
    for (int i = 1; i < argc; ++i) {
        if (_wcsicmp(argv[i], name) == 0) {
            return true;
        }
    }
    return false;
}

bool EnsureBackupDir() {
    if (CreateDirectoryW(kBackupDir, nullptr)) {
        return true;
    }
    return GetLastError() == ERROR_ALREADY_EXISTS;
}

bool WriteStateFile(const char* action) {
    HANDLE file = CreateFileW(kStateFile, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    char buf[64];
    const int n = sprintf_s(buf, "{\"action\":\"%s\"}", action);
    DWORD written = 0;
    const BOOL ok = WriteFile(file, buf, static_cast<DWORD>(n), &written, nullptr);
    CloseHandle(file);
    return ok && written == static_cast<DWORD>(n);
}

bool RegKeyExists(HKEY root, const wchar_t* subkey) {
    HKEY key = nullptr;
    const LSTATUS st = RegOpenKeyExW(root, subkey, 0, KEY_READ | KEY_WOW64_64KEY, &key);
    if (st == ERROR_SUCCESS) {
        RegCloseKey(key);
        return true;
    }
    return false;
}

bool ProtocolKeyHasHandler() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, L"ms-gamebar\\shell\\open\\command", 0,
                      KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t buf[512]{};
    DWORD size = sizeof(buf);
    const LSTATUS st = RegQueryValueExW(key, nullptr, nullptr, nullptr,
                                        reinterpret_cast<LPBYTE>(buf), &size);
    RegCloseKey(key);
    return st == ERROR_SUCCESS && buf[0] != L'\0';
}

bool ExportProtocolKeyToRegFile() {
    wchar_t cmd[1024];
    swprintf_s(cmd, L"reg.exe export \"HKCR\\%s\" \"%s\" /y", kProtocolKey, kRegBackupFile);
    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &si, &pi)) {
        return false;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return exitCode == 0;
}

bool BackupRegistryBeforeInstall() {
    if (!EnsureBackupDir()) {
        return false;
    }
    if (!RegKeyExists(HKEY_CLASSES_ROOT, kProtocolKey) || !ProtocolKeyHasHandler()) {
        return WriteStateFile("created");
    }
    if (!ExportProtocolKeyToRegFile()) {
        return false;
    }
    return WriteStateFile("modified");
}

struct ProtocolRegEntry {
    const wchar_t* subkey;
    const wchar_t* name;
    const wchar_t* value;
};

constexpr ProtocolRegEntry kProtocolRegEntries[] = {
    { kProtocolKey, nullptr, L"URL:ms-gamebar Protocol" },
    { kProtocolKey, L"URL Protocol", L"" },
    { L"ms-gamebar\\DefaultIcon", nullptr, L"%SystemRoot%\\System32\\shell32.dll,0" },
    { L"ms-gamebar\\shell\\open\\command", nullptr,
      L"\"C:\\Windows\\System32\\NullProtocol.exe\" \"%1\"" },
};

std::wstring FormatRegPath(const wchar_t* subkey, const wchar_t* name) {
    std::wstring path = L"HKCR\\";
    path += subkey;
    if (name != nullptr && name[0] != L'\0') {
        path += L'\\';
        path += name;
    } else {
        path += L"\\(Default)";
    }
    return path;
}

bool WriteProtocolRegistry() {
    for (const auto& e : kProtocolRegEntries) {
        HKEY key = nullptr;
        LSTATUS st = RegCreateKeyExW(HKEY_CLASSES_ROOT, e.subkey, 0, nullptr, 0, kRegView, nullptr, &key, nullptr);
        if (st != ERROR_SUCCESS) {
            return false;
        }
        const DWORD cb = static_cast<DWORD>((wcslen(e.value) + 1) * sizeof(wchar_t));
        st = RegSetValueExW(key, e.name, 0, REG_SZ, reinterpret_cast<const BYTE*>(e.value), cb);
        RegCloseKey(key);
        if (st != ERROR_SUCCESS) {
            return false;
        }
    }
    return true;
}

bool VerifyInstall(std::wstring* detail) {
    if (detail != nullptr) {
        detail->clear();
    }

    if (!PathFileExistsW(kInstallPath)) {
        if (detail != nullptr) {
            detail->assign(L"The installed exe was not found at:\n");
            detail->append(kInstallPath);
        }
        return false;
    }

    for (const auto& e : kProtocolRegEntries) {
        const std::wstring regPath = FormatRegPath(e.subkey, e.name);

        HKEY key = nullptr;
        LSTATUS st = RegOpenKeyExW(HKEY_CLASSES_ROOT, e.subkey, 0, KEY_READ | KEY_WOW64_64KEY, &key);
        if (st != ERROR_SUCCESS) {
            if (detail != nullptr) {
                wchar_t msg[768];
                swprintf_s(msg, L"Registry key not found:\n%s\n\nError code: %ld", regPath.c_str(),
                           static_cast<long>(st));
                detail->assign(msg);
            }
            return false;
        }

        wchar_t buf[512]{};
        DWORD size = sizeof(buf);
        DWORD type = 0;
        st = RegQueryValueExW(key, e.name, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &size);
        RegCloseKey(key);

        if (st != ERROR_SUCCESS) {
            if (detail != nullptr) {
                wchar_t msg[768];
                swprintf_s(msg, L"Registry value missing:\n%s\n\nError code: %ld", regPath.c_str(),
                           static_cast<long>(st));
                detail->assign(msg);
            }
            return false;
        }
        if (type != REG_SZ) {
            if (detail != nullptr) {
                wchar_t msg[768];
                swprintf_s(msg, L"Registry value has unexpected type at:\n%s", regPath.c_str());
                detail->assign(msg);
            }
            return false;
        }
        if (CompareStringOrdinal(e.value, -1, buf, -1, TRUE) != CSTR_EQUAL) {
            if (detail != nullptr) {
                wchar_t msg[768];
                swprintf_s(msg, L"Registry value mismatch at:\n%s\n\nExpected: %s\nActual:   %s",
                           regPath.c_str(), e.value, buf);
                detail->assign(msg);
            }
            return false;
        }
    }
    return true;
}

bool DeleteProtocolKeyRecursive(HKEY root, const std::wstring& subkey) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subkey.c_str(), 0, kRegView, &key) != ERROR_SUCCESS) {
        return true;
    }

    wchar_t name[256];
    DWORD nameLen = 256;
    while (RegEnumKeyExW(key, 0, name, &nameLen, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
        DeleteProtocolKeyRecursive(root, subkey + L"\\" + name);
        nameLen = 256;
    }
    RegCloseKey(key);
    return RegDeleteKeyW(root, subkey.c_str()) == ERROR_SUCCESS;
}

bool RestoreRegistryFromBackup() {
    if (!PathFileExistsW(kRegBackupFile)) {
        return false;
    }
    wchar_t cmd[1024];
    swprintf_s(cmd, L"reg.exe import \"%s\"", kRegBackupFile);
    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &si, &pi)) {
        return false;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return exitCode == 0;
}

bool ReadStateAction(wchar_t* action, size_t actionChars) {
    if (!PathFileExistsW(kStateFile)) {
        return false;
    }
    HANDLE file = CreateFileW(kStateFile, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    char buf[128]{};
    DWORD read = 0;
    const BOOL ok = ReadFile(file, buf, sizeof(buf) - 1, &read, nullptr);
    CloseHandle(file);
    if (!ok || read == 0) {
        return false;
    }

    const char* p = strstr(buf, "\"action\"");
    if (!p) {
        return false;
    }
    p = strchr(p, ':');
    if (!p) {
        return false;
    }
    p = strchr(p, '"');
    if (!p) {
        return false;
    }
    ++p;
    const char* end = strchr(p, '"');
    if (!end) {
        return false;
    }
    std::string actionUtf8(p, end - p);
    MultiByteToWideChar(CP_UTF8, 0, actionUtf8.c_str(), -1, action, static_cast<int>(actionChars));
    return true;
}

bool ConfirmInstall() {
    const wchar_t* text =
        L"NullProtocol registers a handler for the ms-gamebar URL protocol so Xbox "
        L"Game Bar launches this harmless stub when your controller turns on.\n\n"
        L"It will:\n"
        L"  \x2022 Copy itself to C:\\Windows\\System32\\NullProtocol.exe\n"
        L"  \x2022 Create or update registry keys under HKCR\\ms-gamebar\n"
        L"  \x2022 Save a backup so --uninstall can restore prior settings\n\n"
        L"Continue?";
    return MessageBoxW(nullptr, text, L"NullProtocol Setup", MB_YESNO | MB_ICONINFORMATION) == IDYES;
}

bool RunInstallElevated() {
    if (!BackupRegistryBeforeInstall()) {
        ShowError(L"Registry backup", GetLastError());
        return false;
    }
    const std::wstring source = GetModulePath();
    if (!CopyFileW(source.c_str(), kInstallPath, FALSE)) {
        ShowError(L"Copy to System32", GetLastError());
        return false;
    }
    if (!WriteProtocolRegistry()) {
        ShowError(L"Registry write", GetLastError());
        return false;
    }
    std::wstring verifyDetail;
    if (!VerifyInstall(&verifyDetail)) {
        std::wstring msg = L"Install verification failed.\n\n";
        msg += verifyDetail;
        msg += L"\n\nNullProtocol may be only partially installed.";
        MessageBoxW(nullptr, msg.c_str(), L"NullProtocol", MB_OK | MB_ICONERROR);
        return false;
    }
    ShowInfo(L"NullProtocol installed successfully.");
    return true;
}

void RunInstallFlow() {
    if (!ConfirmInstall()) {
        return;
    }
    if (IsProcessElevated()) {
        RunInstallElevated();
        return;
    }
    RelaunchElevated(nullptr);
}

bool ConfirmUninstall() {
    const wchar_t* text =
        L"Remove NullProtocol from System32 and restore or remove ms-gamebar registry keys?";
    return MessageBoxW(nullptr, text, L"NullProtocol Uninstall", MB_YESNO | MB_ICONQUESTION) == IDYES;
}

bool DeleteInstallExeDeferred(bool* rebootRequired) {
    if (rebootRequired) {
        *rebootRequired = false;
    }
    wchar_t cmd[512];
    swprintf_s(cmd, L"cmd.exe /c ping 127.0.0.1 -n 2 >nul & del /f /q \"%s\"", kInstallPath);
    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                       nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 15000);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        if (!PathFileExistsW(kInstallPath)) {
            return true;
        }
    }
    if (MoveFileExW(kInstallPath, nullptr, MOVEFILE_DELAY_UNTIL_REBOOT)) {
        if (rebootRequired) {
            *rebootRequired = true;
        }
        return true;
    }
    return false;
}

void RemoveBackupDir() {
    DeleteFileW(kStateFile);
    DeleteFileW(kRegBackupFile);
    RemoveDirectoryW(kBackupDir);
}

bool RunUninstallElevated() {
    const bool exeExists = PathFileExistsW(kInstallPath);
    const bool stateExists = PathFileExistsW(kStateFile);
    if (!exeExists && !stateExists) {
        ShowInfo(L"NullProtocol does not appear to be installed.");
        return false;
    }

    wchar_t action[32]{};
    if (!ReadStateAction(action, 32)) {
        wcscpy_s(action, L"created");
    }

    bool ok = true;
    if (_wcsicmp(action, L"modified") == 0) {
        ok = RestoreRegistryFromBackup();
    } else {
        ok = DeleteProtocolKeyRecursive(HKEY_CLASSES_ROOT, kProtocolKey);
    }
    if (!ok) {
        ShowError(L"Registry restore", GetLastError());
        return false;
    }

    if (exeExists) {
        bool rebootRequired = false;
        if (!DeleteInstallExeDeferred(&rebootRequired)) {
            ShowError(L"Delete installed exe", GetLastError());
            return false;
        }
        if (rebootRequired) {
            ShowInfo(L"NullProtocol uninstalled. Restart your PC to remove the System32 copy.");
            RemoveBackupDir();
            return true;
        }
    }

    RemoveBackupDir();
    ShowInfo(L"NullProtocol uninstalled successfully.");
    return true;
}

void RunUninstallFlow() {
    if (!IsProcessElevated() && !ConfirmUninstall()) {
        return;
    }
    if (IsProcessElevated()) {
        RunUninstallElevated();
        return;
    }
    RelaunchElevated(L"--uninstall");
}

}  // namespace

int WINAPI wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE hPrevInstance,
                    _In_ PWSTR lpCmdLine, _In_ int nShowCmd) {
    (void)hInstance;
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nShowCmd;
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) {
        return 1;
    }

    const bool uninstall = HasSwitch(argc, argv, L"--uninstall") ||
                           HasSwitch(argc, argv, L"/uninstall");

    if (uninstall) {
        RunUninstallFlow();
        LocalFree(argv);
        return 0;
    }

    if (IsRunningFromInstallPath()) {
        LocalFree(argv);
        return 0;
    }

    if (IsProcessElevated()) {
        RunInstallElevated();
    } else {
        RunInstallFlow();
    }

    LocalFree(argv);
    return 0;
}
