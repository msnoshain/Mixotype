#include "CrashHandler.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#include <cstdio>
#include <cstring>
#include <cstdlib> // _set_purecall_handler
#pragma comment(lib, "dbghelp.lib")

namespace
{
    // The exception filter writes the report and dump, then terminates.
    // A flag prevents infinite recursion if the handler itself faults.
    volatile LONG handlerRunning = 0;

    void makeDirectory(const char* path)
    {
        // Create each path segment; paths here are next to the executable.
        char tmp[1024];
        strncpy(tmp, path, sizeof(tmp) - 1);
        tmp[sizeof(tmp) - 1] = 0;
        for (char* p = tmp + 3; *p; ++p)
        {
            if (*p == '\\')
            {
                *p = 0;
                CreateDirectoryA(tmp, nullptr);
                *p = '\\';
            }
        }
        CreateDirectoryA(tmp, nullptr);
    }

    void getCrashDirectory(char* out, size_t outSize)
    {
        // Crashes live next to the executable so the app is fully portable.
        GetModuleFileNameA(nullptr, out, (DWORD) outSize);
        out[outSize - 1] = 0;
        for (char* p = out + strlen(out); p > out && *p != '\\'; --p)
            *p = 0;
        _snprintf(out + strlen(out), outSize - strlen(out), "crashes");
        out[outSize - 1] = 0;
    }

    void getTimestamp(char* out, size_t outSize)
    {
        SYSTEMTIME st;
        GetLocalTime(&st);
        _snprintf(out, outSize, "%04d%02d%02d-%02d%02d%02d",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        out[outSize - 1] = 0;
    }

    // Resolves the module name + offset for an address (pure Win32).
    void writeAddressInfo(HANDLE logFile, const void* address)
    {
        HMODULE module = nullptr;
        char modulePath[MAX_PATH] = "?";
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                                   | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               (LPCSTR) address, &module))
        {
            GetModuleFileNameA(module, modulePath, MAX_PATH);
        }

        char line[1024];
        _snprintf(line, sizeof(line), "    0x%p  in  %s (+0x%llX)\r\n",
                  address, modulePath,
                  module != nullptr ? (unsigned long long) ((char*) address - (char*) module) : 0ULL);
        DWORD written = 0;
        WriteFile(logFile, line, (DWORD) strlen(line), &written, nullptr);
    }

    void writeText(HANDLE logFile, const char* text)
    {
        DWORD written = 0;
        WriteFile(logFile, text, (DWORD) strlen(text), &written, nullptr);
    }

    // Writes a crash report with exception info and a symbol-resolved stack.
    void writeCrashReport(const char* crashDir, const char* timestamp, EXCEPTION_POINTERS* ep)
    {
        char path[1024];
        _snprintf(path, sizeof(path), "%s\\mixotype-%s.txt", crashDir, timestamp);

        HANDLE logFile = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                     CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (logFile == INVALID_HANDLE_VALUE)
            return;

        char header[512];
        _snprintf(header, sizeof(header),
                  "Mixotype crash report\r\n"
                  "Time: %s\r\n"
                  "Exception code: 0x%08lX\r\n"
                  "Exception address: 0x%p\r\n",
                  timestamp,
                  ep != nullptr && ep->ExceptionRecord != nullptr
                      ? ep->ExceptionRecord->ExceptionCode : 0,
                  ep != nullptr && ep->ExceptionRecord != nullptr
                      ? ep->ExceptionRecord->ExceptionAddress : nullptr);
        writeText(logFile, header);

        if (ep != nullptr && ep->ExceptionRecord != nullptr)
        {
            writeText(logFile, "\r\nFaulting location:\r\n");
            writeAddressInfo(logFile, ep->ExceptionRecord->ExceptionAddress);
        }

        writeText(logFile, "\r\nStack (bottom-up):\r\n");

        // Load dbghelp dynamically so a missing/old dbghelp cannot take the
        // handler down.
        HMODULE dbghelp = LoadLibraryA("dbghelp.dll");
        if (dbghelp != nullptr)
        {
            typedef BOOL (WINAPI* SymInitializeFn)(HANDLE, PCSTR, BOOL);
            typedef BOOL (WINAPI* SymFromAddrFn)(HANDLE, DWORD64, PDWORD64, PSYMBOL_INFO);
            typedef BOOL (WINAPI* StackWalk64Fn)(DWORD, HANDLE, HANDLE, LPSTACKFRAME64,
                                                 PVOID, PREAD_PROCESS_MEMORY_ROUTINE64,
                                                 PFUNCTION_TABLE_ACCESS_ROUTINE64,
                                                 PGET_MODULE_BASE_ROUTINE64,
                                                 PTRANSLATE_ADDRESS_ROUTINE64);
            typedef PVOID (WINAPI* SymFunctionTableAccess64Fn)(HANDLE, DWORD64);
            typedef DWORD64 (WINAPI* SymGetModuleBase64Fn)(HANDLE, DWORD64);

            auto symInit = (SymInitializeFn) GetProcAddress(dbghelp, "SymInitialize");
            auto symFromAddr = (SymFromAddrFn) GetProcAddress(dbghelp, "SymFromAddr");
            auto stackWalk = (StackWalk64Fn) GetProcAddress(dbghelp, "StackWalk64");
            auto symFuncTable = (SymFunctionTableAccess64Fn) GetProcAddress(dbghelp, "SymFunctionTableAccess64");
            auto symModuleBase = (SymGetModuleBase64Fn) GetProcAddress(dbghelp, "SymGetModuleBase64");

            if (symInit != nullptr && symFromAddr != nullptr && stackWalk != nullptr
                && symFuncTable != nullptr && symModuleBase != nullptr
                && ep != nullptr && ep->ContextRecord != nullptr)
            {
                // Point SymInitialize at the exe/PDB directory
                char exeDir[MAX_PATH] = "";
                GetModuleFileNameA(nullptr, exeDir, MAX_PATH);
                for (char* p = exeDir + strlen(exeDir); p > exeDir && *p != '\\'; --p)
                    *p = 0;

                symInit(GetCurrentProcess(), exeDir, TRUE);

                CONTEXT context = *ep->ContextRecord;
                STACKFRAME64 frame;
                memset(&frame, 0, sizeof(frame));

#ifdef _M_X64
                frame.AddrPC.Offset = context.Rip;
                frame.AddrPC.Mode = AddrModeFlat;
                frame.AddrFrame.Offset = context.Rbp;
                frame.AddrFrame.Mode = AddrModeFlat;
                frame.AddrStack.Offset = context.Rsp;
                frame.AddrStack.Mode = AddrModeFlat;
#else
                frame.AddrPC.Offset = context.Eip;
                frame.AddrPC.Mode = AddrModeFlat;
                frame.AddrFrame.Offset = context.Ebp;
                frame.AddrFrame.Mode = AddrModeFlat;
                frame.AddrStack.Offset = context.Esp;
                frame.AddrStack.Mode = AddrModeFlat;
#endif

                for (int i = 0; i < 48; ++i)
                {
                    if (!stackWalk(IMAGE_FILE_MACHINE_AMD64, GetCurrentProcess(),
                                   GetCurrentThread(), &frame, &context, nullptr,
                                   symFuncTable, symModuleBase, nullptr))
                        break;

                    const DWORD64 address = frame.AddrPC.Offset;
                    if (address == 0)
                        break;

                    char line[1024];
                    line[0] = 0;

                    BYTE symbolBuffer[sizeof(SYMBOL_INFO) + MAX_SYM_NAME * sizeof(TCHAR)];
                    PSYMBOL_INFO symbol = (PSYMBOL_INFO) symbolBuffer;
                    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
                    symbol->MaxNameLen = MAX_SYM_NAME;
                    DWORD64 displacement = 0;

                    if (symFromAddr(GetCurrentProcess(), address, &displacement, symbol))
                    {
                        _snprintf(line, sizeof(line), "  #%02d  0x%llX  %s + 0x%llX\r\n",
                                  i, address, symbol->Name, displacement);
                    }
                    else
                    {
                        HMODULE module = nullptr;
                        char modulePath[MAX_PATH] = "?";
                        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                                                   | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                               (LPCSTR) address, &module))
                            GetModuleFileNameA(module, modulePath, MAX_PATH);
                        _snprintf(line, sizeof(line), "  #%02d  0x%llX  %s\r\n", i, address, modulePath);
                    }
                    writeText(logFile, line);
                }
            }
        }

        writeText(logFile, "\r\nThread ID: ");
        char tid[64];
        _snprintf(tid, sizeof(tid), "%lu\r\n", GetCurrentThreadId());
        writeText(logFile, tid);

        CloseHandle(logFile);
    }

    // Writes a minidump next to the crash report.
    void writeMinidump(const char* crashDir, const char* timestamp, EXCEPTION_POINTERS* ep)
    {
        char path[1024];
        _snprintf(path, sizeof(path), "%s\\mixotype-%s.dmp", crashDir, timestamp);

        HANDLE dumpFile = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                      CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (dumpFile == INVALID_HANDLE_VALUE)
            return;

        HMODULE dbghelp = LoadLibraryA("dbghelp.dll");
        if (dbghelp != nullptr)
        {
            typedef BOOL (WINAPI* MiniDumpWriteDumpFn)(
                HANDLE, DWORD, HANDLE, MINIDUMP_TYPE,
                PMINIDUMP_EXCEPTION_INFORMATION, PMINIDUMP_USER_STREAM_INFORMATION,
                PMINIDUMP_CALLBACK_INFORMATION);
            auto miniDump = (MiniDumpWriteDumpFn) GetProcAddress(dbghelp, "MiniDumpWriteDump");
            if (miniDump != nullptr)
            {
                MINIDUMP_EXCEPTION_INFORMATION mei;
                mei.ThreadId = GetCurrentThreadId();
                mei.ExceptionPointers = ep;
                mei.ClientPointers = FALSE;

                miniDump(GetCurrentProcess(), GetCurrentProcessId(), dumpFile,
                         MINIDUMP_TYPE(MiniDumpNormal | MiniDumpWithDataSegs
                                       | MiniDumpWithIndirectlyReferencedMemory),
                         &mei, nullptr, nullptr);
            }
        }

        CloseHandle(dumpFile);
    }

    LONG WINAPI exceptionFilter(EXCEPTION_POINTERS* ep)
    {
        if (InterlockedCompareExchange(&handlerRunning, 1, 0) != 0)
        {
            // The handler itself faulted; nothing more we can do.
            TerminateProcess(GetCurrentProcess(), 0xC0000005);
            return EXCEPTION_EXECUTE_HANDLER;
        }

        char crashDir[1024];
        getCrashDirectory(crashDir, sizeof(crashDir));
        makeDirectory(crashDir);

        char timestamp[64];
        getTimestamp(timestamp, sizeof(timestamp));

        writeCrashReport(crashDir, timestamp, ep);
        writeMinidump(crashDir, timestamp, ep);

        TerminateProcess(GetCurrentProcess(), 0xDEAD);
        return EXCEPTION_EXECUTE_HANDLER; // never reached
    }
}

void installCrashHandler()
{
    SetUnhandledExceptionFilter(&exceptionFilter);
    // Also make _purecall / abort() style failures go through the filter
    _set_purecall_handler([]() { RaiseException(0xC0000005, 0, 0, nullptr); });
}

#else // !_WIN32

void installCrashHandler()
{
    // POSIX builds could install signal handlers here; not needed yet.
}

#endif
