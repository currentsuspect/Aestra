// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Windows only. Started by Aestra (Source/App/CrashCatcher.cpp), it sleeps until Aestra ends. If Aestra crashed first,
// it writes down where (CrashRecord.h) and a small memory dump beside that, then lets Aestra finish closing. It never
// goes online: the next start of Aestra asks whether to send anything.
//
//   AestraCrashHelper.exe <process> <shared memory> <crashed event> <written event> "<record file>"

#include "CrashHandover.h"
#include "CrashRecord.h"

#include <dbghelp.h>
#include <psapi.h>

#include <cwchar>
#include <filesystem>
#include <fstream>

namespace {

using namespace Aestra;

std::string reasonFor(DWORD code) {
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return "access violation";
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "division by zero";
    case kEndedOnPurpose: return "ended by an error";
    default: break;
    }
    char text[32];
    std::snprintf(text, sizeof(text), "exception 0x%08lx", code);
    return text;
}

std::string placeOf(HANDLE process, DWORD64 address) {
    const DWORD64 base = SymGetModuleBase64(process, address);
    wchar_t name[MAX_PATH] = L"";
    if (!base || !GetModuleFileNameExW(process, reinterpret_cast<HMODULE>(base), name, MAX_PATH)) return "unknown";
    return CrashText::place(std::filesystem::path(name).filename().u8string(), address - base);
}

template <class T> bool readFrom(HANDLE process, const void* address, T& into) {
    SIZE_T got = 0;
    return ReadProcessMemory(process, address, &into, sizeof(T), &got) && got == sizeof(T);
}

void writeRecord(HANDLE process, const CrashHandover& crash, const std::filesystem::path& path) {
    std::ofstream out(path, std::ios::trunc);
    out << "aestra-crash 1\nversion: " << std::string(crash.version, strnlen(crash.version, sizeof(crash.version))) << "\n";
    EXCEPTION_POINTERS pointers{};
    EXCEPTION_RECORD record{};
    CONTEXT context{};
    const bool known = readFrom(process, reinterpret_cast<const void*>(crash.exception), pointers) &&
                       readFrom(process, pointers.ExceptionRecord, record) && readFrom(process, pointers.ContextRecord, context);
    out << "reason: " << (known ? reasonFor(record.ExceptionCode) : std::string("unknown")) << "\n";
    out << "message: " << std::string(crash.message, strnlen(crash.message, sizeof(crash.message))) << "\n";
    out.flush(); // the walk below reads a damaged process: keep what is certain
    if (!known) return;
#if defined(_M_X64)
    STACKFRAME64 frame{};
    frame.AddrPC = {context.Rip, 0, AddrModeFlat};
    frame.AddrFrame = {context.Rbp, 0, AddrModeFlat};
    frame.AddrStack = {context.Rsp, 0, AddrModeFlat};
    for (int i = 0; i < 64; ++i) {
        // The thread is only used for 32-bit programs; the context says everything here.
        if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, nullptr, &frame, &context, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr)) break;
        if (frame.AddrPC.Offset == 0) break;
        out << "frame: " << placeOf(process, frame.AddrPC.Offset) << "\n";
        out.flush();
    }
#endif
}

void writeDump(HANDLE process, const CrashHandover& crash, const std::filesystem::path& path) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    MINIDUMP_EXCEPTION_INFORMATION exception{crash.thread, reinterpret_cast<EXCEPTION_POINTERS*>(crash.exception), TRUE};
    // Threads, their stacks and the list of loaded files. Not the rest of memory: that is where songs and sounds are.
    const BOOL ok = MiniDumpWriteDump(process, GetProcessId(process), file, static_cast<MINIDUMP_TYPE>(MiniDumpNormal | MiniDumpWithUnloadedModules),
                                      &exception, nullptr, nullptr);
    CloseHandle(file);
    if (!ok) DeleteFileW(path.c_str());
}

HANDLE handleFrom(const wchar_t* text) { return reinterpret_cast<HANDLE>(static_cast<uintptr_t>(std::wcstoull(text, nullptr, 10))); }

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 6) return 2;
    const HANDLE process = handleFrom(argv[1]), crashed = handleFrom(argv[3]), written = handleFrom(argv[4]);
    const auto* shared = static_cast<const CrashHandover*>(MapViewOfFile(handleFrom(argv[2]), FILE_MAP_READ, 0, 0, sizeof(CrashHandover)));
    if (!shared) return 2;
    // The crash comes first in the list: when both are true, it is a crash.
    const HANDLE either[] = {crashed, process};
    if (WaitForMultipleObjects(2, either, FALSE, INFINITE) != WAIT_OBJECT_0) return 0;

    const CrashHandover crash = *shared;
    const std::filesystem::path record = argv[5];
    SymSetOptions(SYMOPT_DEFERRED_LOADS | SYMOPT_FAIL_CRITICAL_ERRORS);
    SymInitializeW(process, L".", TRUE); // "." : never look for symbols anywhere else, and never online
    writeRecord(process, crash, record);
    writeDump(process, crash, std::filesystem::path(record).replace_extension(".dmp"));
    SetEvent(written);
    return 0;
}
