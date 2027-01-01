/*
    Driver service lifecycle, file location and process logging.

    USER-MODE REVIEW / DEBUG LOGGING
    --------------------------------
    WHAT IS LOGGED: detected GPU + selected profile, the exact Nvpwr.sys path used
    for the service, service stop/start/open failures, every Apply / Restore
    request, and compact driver status snapshots before/after transitions.

    WHY: kernel DbgPrint shows the internal driver phases, while this text file
    shows what the GUI asked for and what readback it received. Together they make
    it possible to correlate user-mode intent with kernel execution.

    LOG FILE: C:\ProgramData\NvpwrControl\nvpwr-control.log
*/
#include "nvpwr_service.h"
#include "app_state.h"
#include <winsvc.h>
#include <sstream>

/*
    Logging
    -------
    The handle is opened once per process instead of per line, and the file is
    rotated at 4 MB so ProgramData cannot grow without bound.
*/
static HANDLE g_logHandle = INVALID_HANDLE_VALUE;

std::wstring ResolveLogPath()
{
    if (!g_logPath.empty()) return g_logPath;

    wchar_t base[MAX_PATH]{};
    DWORD n = GetEnvironmentVariableW(L"ProgramData", base, MAX_PATH);
    std::wstring dir;
    if (n > 0 && n < MAX_PATH) {
        dir = std::wstring(base) + L"\\NvpwrControl";
        CreateDirectoryW(dir.c_str(), nullptr); /* already exists is fine */
    } else {
        wchar_t temp[MAX_PATH]{};
        DWORD t = GetTempPathW(MAX_PATH, temp);
        dir = (t > 0 && t < MAX_PATH) ? std::wstring(temp) : L"C:\\";
    }

    g_logPath = dir + L"\\nvpwr-control.log";
    return g_logPath;
}

static void OpenLog()
{
    const std::wstring path = ResolveLogPath();
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
        ULARGE_INTEGER size{};
        size.LowPart = fad.nFileSizeLow;
        size.HighPart = fad.nFileSizeHigh;
        if (size.QuadPart > (4ull * 1024ull * 1024ull)) {
            const std::wstring rolled = path + L".1";
            DeleteFileW(rolled.c_str());
            MoveFileW(path.c_str(), rolled.c_str());
        }
    }
    g_logHandle = CreateFileW(path.c_str(), FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, nullptr);
}

void CloseLog()
{
    if (g_logHandle != INVALID_HANDLE_VALUE) {
        CloseHandle(g_logHandle);
        g_logHandle = INVALID_HANDLE_VALUE;
    }
}

void LogLine(const std::wstring& message)
{
    SYSTEMTIME st{};
    GetLocalTime(&st);

    wchar_t prefix[128]{};
    swprintf_s(prefix,
        L"[%04u-%02u-%02u %02u:%02u:%02u.%03u][PID %lu] ",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
        st.wMilliseconds, GetCurrentProcessId());

    std::wstring line = std::wstring(prefix) + message + L"\r\n";
    OutputDebugStringW(line.c_str());

    if (g_logHandle == INVALID_HANDLE_VALUE) OpenLog();
    if (g_logHandle == INVALID_HANDLE_VALUE) return;

    int bytesNeeded = WideCharToMultiByte(CP_UTF8, 0, line.c_str(), (int)line.size(),
        nullptr, 0, nullptr, nullptr);
    if (bytesNeeded > 0) {
        std::string utf8((size_t)bytesNeeded, '\0');
        WideCharToMultiByte(CP_UTF8, 0, line.c_str(), (int)line.size(),
            utf8.data(), bytesNeeded, nullptr, nullptr);
        DWORD written = 0;
        WriteFile(g_logHandle, utf8.data(), (DWORD)utf8.size(), &written, nullptr);
    }
}

std::wstring Win32Error(DWORD code)
{
    wchar_t* msg = nullptr;
    DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
        FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, (LPWSTR)&msg, 0, nullptr);
    std::wstring out = n && msg ? msg : L"Unknown error";
    if (msg) LocalFree(msg);
    while (!out.empty() && (out.back() == L'\r' || out.back() == L'\n')) out.pop_back();
    return out;
}

static std::wstring AppDirectory()
{
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring s(path);
    size_t p = s.find_last_of(L"\\/");
    return p == std::wstring::npos ? L"." : s.substr(0, p);
}

static std::wstring ParentDirectory(const std::wstring& path)
{
    size_t p = path.find_last_of(L"\\/");
    if (p == std::wstring::npos) return L"";
    if (p == 2 && path.size() >= 3 && path[1] == L':') return path.substr(0, 3);
    return path.substr(0, p);
}

static bool IsRegularFile(const std::wstring& path)
{
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

static std::wstring LocateDriverFile()
{
    /* Prefer a packaged copy next to the GUI, but also support running the
       freshly-built app\x64\Release\UnifiedTuner.exe directly. */
    std::wstring dir = AppDirectory();
    for (int depth = 0; depth < 6 && !dir.empty(); ++depth) {
        const std::wstring candidates[] = {
            dir + L"\\" + kDriverFile,
            dir + L"\\dist\\" + kDriverFile,
            dir + L"\\driver\\x64\\Release\\" + kDriverFile,
            dir + L"\\driver\\x64\\Debug\\" + kDriverFile
        };
        for (const auto& c : candidates) {
            if (IsRegularFile(c)) return c;
        }
        std::wstring parent = ParentDirectory(dir);
        if (parent.empty() || parent == dir) break;
        dir = parent;
    }
    return L"";
}

void CloseDeviceHandle()
{
    if (g_device != INVALID_HANDLE_VALUE) {
        CloseHandle(g_device);
        g_device = INVALID_HANDLE_VALUE;
    }
}

static bool WaitForServiceState(SC_HANDLE svc, DWORD wanted, DWORD timeoutMs, std::wstring& error)
{
    DWORD start = GetTickCount();
    for (;;) {
        SERVICE_STATUS_PROCESS ssp{};
        DWORD needed = 0;
        if (!QueryServiceStatusEx(svc, SC_STATUS_PROCESS_INFO,
            reinterpret_cast<LPBYTE>(&ssp), sizeof(ssp), &needed)) {
            error = L"QueryServiceStatusEx failed: " + Win32Error(GetLastError());
            return false;
        }
        if (ssp.dwCurrentState == wanted) return true;
        if (ssp.dwCurrentState == SERVICE_STOPPED && wanted != SERVICE_STOPPED) {
            std::wstringstream ss;
            ss << L"Driver service stopped while starting. Win32 service exit="
               << ssp.dwWin32ExitCode << L", driver exit=" << ssp.dwServiceSpecificExitCode;
            error = ss.str();
            return false;
        }
        if (GetTickCount() - start >= timeoutMs) {
            std::wstringstream ss;
            ss << L"Timed out waiting for driver service state " << wanted
               << L" (current=" << ssp.dwCurrentState << L")";
            error = ss.str();
            return false;
        }
        Sleep(100);
    }
}

bool EnsureDriverService(std::wstring& error, bool forceRestart)
{
    std::wstring sys = LocateDriverFile();
    if (sys.empty()) {
        error = L"Nvpwr.sys was not found.\r\n\r\n"
            L"Checked next to UnifiedTuner.exe and the project dist/driver build folders.\r\n"
            L"Run build.ps1 again and make sure Nvpwr.sys was produced.";
        LogLine(L"EnsureDriverService: Nvpwr.sys not found");
        return false;
    }

    LogLine(L"EnsureDriverService: using driver path: " + sys +
        (forceRestart ? L" [force restart]" : L""));

    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    if (!scm) {
        error = L"OpenSCManager failed: " + Win32Error(GetLastError()) +
            L"\r\n\r\nRun UnifiedTuner.exe as administrator.";
        return false;
    }

    const DWORD access = SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS | SERVICE_CHANGE_CONFIG | DELETE;
    SC_HANDLE svc = OpenServiceW(scm, kServiceName, access);
    if (!svc) {
        DWORD e = GetLastError();
        if (e != ERROR_SERVICE_DOES_NOT_EXIST) {
            error = L"OpenService failed: " + Win32Error(e);
            CloseServiceHandle(scm);
            LogLine(L"EnsureDriverService: OpenService failed: " + Win32Error(e));
            return false;
        }
        LogLine(L"EnsureDriverService: service does not exist; creating demand-start kernel service");
        svc = CreateServiceW(scm, kServiceName, L"Nvpwr GPU Power Control",
            access, SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
            sys.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr);
        if (!svc) {
            error = L"CreateService failed: " + Win32Error(GetLastError());
            CloseServiceHandle(scm);
            return false;
        }
    } else {
        if (!ChangeServiceConfigW(svc, SERVICE_NO_CHANGE, SERVICE_DEMAND_START, SERVICE_NO_CHANGE,
            sys.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr)) {
            error = L"ChangeServiceConfig failed: " + Win32Error(GetLastError());
            CloseServiceHandle(svc);
            CloseServiceHandle(scm);
            return false;
        }
    }

    SERVICE_STATUS_PROCESS ssp{};
    DWORD needed = 0;
    if (!QueryServiceStatusEx(svc, SC_STATUS_PROCESS_INFO,
        reinterpret_cast<LPBYTE>(&ssp), sizeof(ssp), &needed)) {
        error = L"QueryServiceStatusEx failed: " + Win32Error(GetLastError());
        CloseServiceHandle(svc);
        CloseServiceHandle(scm);
        return false;
    }

    if (forceRestart && (ssp.dwCurrentState == SERVICE_RUNNING || ssp.dwCurrentState == SERVICE_START_PENDING)) {
        CloseDeviceHandle();
        SERVICE_STATUS tmp{};
        if (!ControlService(svc, SERVICE_CONTROL_STOP, &tmp)) {
            DWORD e = GetLastError();
            if (e != ERROR_SERVICE_NOT_ACTIVE) {
                error = L"Could not restart stale Nvpwr driver (stop failed): " + Win32Error(e);
                CloseServiceHandle(svc);
                CloseServiceHandle(scm);
                return false;
            }
        }
        if (!WaitForServiceState(svc, SERVICE_STOPPED, 5000, error)) {
            LogLine(L"EnsureDriverService: stop timeout/failure: " + error);
            CloseServiceHandle(svc);
            CloseServiceHandle(scm);
            return false;
        }
        ssp.dwCurrentState = SERVICE_STOPPED;
        LogLine(L"EnsureDriverService: stale service stopped; new image can be loaded");
    }

    if (ssp.dwCurrentState != SERVICE_RUNNING) {
        if (ssp.dwCurrentState == SERVICE_STOP_PENDING) {
            if (!WaitForServiceState(svc, SERVICE_STOPPED, 5000, error)) {
                CloseServiceHandle(svc);
                CloseServiceHandle(scm);
                return false;
            }
        }

        if (!StartServiceW(svc, 0, nullptr)) {
            DWORD e = GetLastError();
            if (e != ERROR_SERVICE_ALREADY_RUNNING) {
                std::wstringstream ss;
                ss << L"StartService failed (" << e << L"): " << Win32Error(e)
                   << L"\r\n\r\nThis build is test-signed and requires TESTSIGNING ON with Secure Boot disabled.";
                error = ss.str();
                CloseServiceHandle(svc);
                CloseServiceHandle(scm);
                return false;
            }
        }
        if (!WaitForServiceState(svc, SERVICE_RUNNING, 5000, error)) {
            LogLine(L"EnsureDriverService: start timeout/failure: " + error);
            CloseServiceHandle(svc);
            CloseServiceHandle(scm);
            return false;
        }
    }

    LogLine(L"EnsureDriverService: kernel service RUNNING");
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return true;
}

bool OpenDevice(std::wstring& error)
{
    if (g_device != INVALID_HANDLE_VALUE) return true;
    for (int i = 0; i < 30; ++i) {
        g_device = CreateFileW(NVPWR_DEVICE_WIN32, GENERIC_READ | GENERIC_WRITE,
            0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (g_device != INVALID_HANDLE_VALUE) {
            LogLine(L"OpenDevice: opened \\\\.\\Nvpwr successfully");
            return true;
        }
        Sleep(100);
    }
    error = L"Cannot open \\\\.\\Nvpwr: " + Win32Error(GetLastError());
    LogLine(L"OpenDevice: FAILED: " + error);
    return false;
}

std::wstring LocateAuxFile(const wchar_t* name)
{
    std::wstring dir = AppDirectory();
    for (int depth = 0; depth < 6 && !dir.empty(); ++depth) {
        std::wstring c = dir + L"\\" + name;
        if (IsRegularFile(c)) return c;
        std::wstring parent = ParentDirectory(dir);
        if (parent.empty() || parent == dir) break;
        dir = parent;
    }
    return L"";
}

bool BootstrapDriver(std::wstring& error)
{
    LogLine(L"BootstrapDriver: begin");
    /* Always restart the demand-start service once when this GUI starts.
       Updating ImagePath alone does not replace an already loaded kernel image. */
    CloseDeviceHandle();
    if (!EnsureDriverService(error, true)) {
        LogLine(L"BootstrapDriver: service bootstrap FAILED: " + error);
        return false;
    }
    if (!OpenDevice(error)) {
        error += L"\r\n\r\nNvpwr service reached RUNNING but \\\\.\\Nvpwr is absent. Reboot once, then run UnifiedTuner.exe as administrator.";
        return false;
    }
    LogLine(L"BootstrapDriver: SUCCESS");
    return true;
}