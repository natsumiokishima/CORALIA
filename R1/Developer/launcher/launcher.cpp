// SPDX-License-Identifier: GPL-3.0
// Build for baseline Windows x64. There is deliberately no USI parser or relay.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>
#include "cpu.h"
#ifndef PROC_THREAD_ATTRIBUTE_JOB_LIST
#define PROC_THREAD_ATTRIBUTE_JOB_LIST 0x0002000D
#endif

namespace {
using Coralia::Engine;
const wchar_t* filename(Engine e) {
    switch (e) {
    case Engine::AVX512VNNI: return L"CORALIA_AVX512VNNI.exe";
    case Engine::AVXVNNI: return L"CORALIA_AVXVNNI.exe";
    case Engine::AVX2:    return L"CORALIA_AVX2.exe";
    case Engine::SSE42:   return L"CORALIA_SSE42.exe";
    default:              return L"unsupported";
    }
}
void output(DWORD channel, const wchar_t* text) {
    DWORD mode, n;
    HANDLE stream = GetStdHandle(channel);
    if (!stream || stream == INVALID_HANDLE_VALUE) return;
    if (GetConsoleMode(stream, &mode)) {
        WriteConsoleW(stream, text, (DWORD)wcslen(text), &n, nullptr);
    } else {
        char bytes[2048];
        const int count = WideCharToMultiByte(CP_UTF8, 0, text, -1, bytes,
                                             sizeof bytes, nullptr, nullptr);
        if (count > 1) WriteFile(stream, bytes, (DWORD)count - 1, &n, nullptr);
    }
}
int error(const wchar_t* detail, DWORD code = 0) {
    wchar_t message[512];
    if (code) swprintf(message, 512, L"CORALIA R1 Edition 1.0β2: %ls (Win32 %lu)\r\n", detail, code);
    else      swprintf(message, 512, L"CORALIA R1 Edition 1.0β2: %ls\r\n", detail);
    output(STD_ERROR_HANDLE, message);
    return 2;
}
// Windows parses argv[0] specially. Pass on every character after it unchanged.
const wchar_t* tail() {
    const wchar_t* s = GetCommandLineW();
    bool quoted = false;
    while (*s && (quoted || (*s != L' ' && *s != L'\t'))) {
        if (*s == L'"') quoted = !quoted;
        ++s;
    }
    return s;
}
HANDLE inherit(DWORD stream) {
    HANDLE h = GetStdHandle(stream);
    if (!h || h == INVALID_HANDLE_VALUE) return nullptr;
    // This launcher is single-threaded. The private job handle, created
    // non-inheritable, is never one of these handles.
    SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    return h;
}
// [CORALIA 追加] GUI の標準入出力を子に渡し、起動役が強制終了した場合にも子が残らないようジョブに結び付ける。
bool start(HANDLE job, wchar_t* app, wchar_t* command, wchar_t* dir,
           PROCESS_INFORMATION& process) {
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = inherit(STD_INPUT_HANDLE);
    si.StartupInfo.hStdOutput = inherit(STD_OUTPUT_HANDLE);
    si.StartupInfo.hStdError = inherit(STD_ERROR_HANDLE);
    DWORD flags = CREATE_SUSPENDED;
    if (!GetConsoleWindow()) flags |= CREATE_NO_WINDOW;

    // Assign at creation so even a TerminateProcess during startup cannot
    // leave a suspended child outside the job on Windows 10 and later.
    SIZE_T bytes = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
    auto list = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(
        HeapAlloc(GetProcessHeap(), 0, bytes));
    const bool init = list && InitializeProcThreadAttributeList(list, 1, 0, &bytes);
    bool created = false;
    if (init && UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST,
                                          &job, sizeof job, nullptr, nullptr)) {
        si.lpAttributeList = list;
        // CreateProcessW is allowed to edit its argument buffer even on
        // failure. Keep the original intact for the compatibility path.
        static wchar_t extendedCommand[32768];
        wcscpy(extendedCommand, command);
        created = CreateProcessW(app, extendedCommand, nullptr, nullptr, TRUE,
            flags | EXTENDED_STARTUPINFO_PRESENT, nullptr, dir,
            &si.StartupInfo, &process) != FALSE;
    }
    if (init) DeleteProcThreadAttributeList(list);
    if (list) HeapFree(GetProcessHeap(), 0, list);
    if (created) return true;

    // On older Windows place the launcher itself in the job BEFORE creating
    // the engine. Child membership is inherited. If a restrictive enclosing
    // job prevents this, fail closed. The OS closes our handle on process exit.
    if (!AssignProcessToJobObject(job, GetCurrentProcess())) return false;
    si.StartupInfo.cb = sizeof(STARTUPINFOW);
    si.lpAttributeList = nullptr;
    return CreateProcessW(app, command, nullptr, nullptr, TRUE, flags,
                          nullptr, dir, &si.StartupInfo, &process) != FALSE;
}
}

// [CORALIA 追加] GUI の登録先を CORALIA.exe に固定し、実際の探索と USI 応答は選んだ CPU 版に委ねる。
int wmain(int argc, wchar_t** argv) {
    auto cpu = Coralia::probe(IsProcessorFeaturePresent(PF_XMMI64_INSTRUCTIONS_AVAILABLE) != FALSE);
    const Engine selected = Coralia::selectEngine(cpu);
    const auto name = filename(selected);
    if (argc == 2 && wcscmp(argv[1], L"--print-engine") == 0) {
        output(STD_OUTPUT_HANDLE, name);
        output(STD_OUTPUT_HANDLE, L"\r\n");
        return selected == Engine::None ? 2 : 0;
    }
    if (selected == Engine::None)
        return error(L"このCPUまたはOSでは起動できません。Windows x64 と SSE4.2 が必要です。");

    constexpr DWORD capacity = 32768;
    static wchar_t root[capacity], app[capacity], command[capacity];
    DWORD len = GetModuleFileNameW(nullptr, root, capacity);
    if (!len || len >= capacity) return error(L"起動パスを取得できません。", GetLastError());
    wchar_t* slash = wcsrchr(root, L'\\');
    if (!slash) return error(L"起動フォルダーを取得できません。");
    slash[1] = 0; // Preserve C:\ for an installation at the drive root.
    if (swprintf(app, capacity, L"%lsengine\\%ls", root, name) < 0 ||
        swprintf(command, capacity, L"\"%ls\"%ls", app, tail()) < 0)
        return error(L"実行ファイルのパスまたは引数が長すぎます。");
    if (GetFileAttributesW(app) == INVALID_FILE_ATTRIBUTES) {
        const DWORD code = GetLastError();
        wchar_t missing[128];
        swprintf(missing, 128, L"engine\\%ls を開けません。配布物一式を展開してください。", name);
        return error(missing, code);
    }
    if (!SetCurrentDirectoryW(root))
        return error(L"作業フォルダーを設定できません。", GetLastError());

    // No copy of this handle reaches the engine. Windows closes the last
    // handle on normal exit as well as on forced termination of the launcher.
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (!job) return error(L"ジョブを作成できません。", GetLastError());
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation,
                                  &limits, sizeof limits))
        return error(L"ジョブに終了条件を設定できません。", GetLastError());
    PROCESS_INFORMATION child{};
    if (!start(job, app, command, root, child))
        return error(L"エンジンをジョブ内で起動できません。", GetLastError());

    BOOL bound = FALSE;
    if (!IsProcessInJob(child.hProcess, job, &bound) ||
        (!bound && !AssignProcessToJobObject(job, child.hProcess)) ||
        ResumeThread(child.hThread) == DWORD(-1)) {
        const DWORD code = GetLastError();
        TerminateProcess(child.hProcess, 2);
        return error(L"エンジンをジョブ内で実行できません。", code);
    }
    CloseHandle(child.hThread);
    DWORD result = 2;
    if (WaitForSingleObject(child.hProcess, INFINITE) != WAIT_OBJECT_0 ||
        !GetExitCodeProcess(child.hProcess, &result))
        return error(L"エンジンの終了状態を取得できません。", GetLastError());
    CloseHandle(child.hProcess);
    return static_cast<int>(result);
}
