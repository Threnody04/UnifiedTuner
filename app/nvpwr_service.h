#pragma once
/*
    Driver service lifecycle, file location and process logging.

    Extracted from main.cpp so the UI layer does not have to own service
    management, and so the power layer can log without depending on the UI.
*/
#include <Windows.h>
#include <string>

/* Log file path / lifecycle. The handle is opened once and rotated internally. */
std::wstring ResolveLogPath();
void CloseLog();
void LogLine(const std::wstring& message);

/* Win32 error code to readable text (trailing CR/LF trimmed). */
std::wstring Win32Error(DWORD code);

/* Locate a helper file (for example the NVIDIA PnP restart script). */
std::wstring LocateAuxFile(const wchar_t* name);

/* Device handle + demand-start kernel service management. */
void CloseDeviceHandle();
bool EnsureDriverService(std::wstring& error, bool forceRestart);
bool OpenDevice(std::wstring& error);
bool BootstrapDriver(std::wstring& error);