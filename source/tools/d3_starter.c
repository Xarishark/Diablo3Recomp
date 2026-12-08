// Diablo3Recomp.exe: the starter in the top of the packaged build (Claude 2026-11-17, the tester: "pack up the game to look more
// professional with less files lurking around"). The program itself and its libraries are in bin\, the game's data
// (game files, settings, saves, caches, resources) in data\. (The program keeps its own name: the recompiled game code,
// lasgame.dll, is linked against it.)
//
// Every start: bin\lasrecomp.exe --d3-setup (runtime/d3_setup.c) checks the game files. Ready -> the game starts at
// once. Not yet (first start: the player's base + update NSPs and prod.keys in data\) -> this window shows the setup's
// progress (unpacking, building the game code), then the game starts. Closing the window stops the setup; the next
// start picks up where it left off.
//
// RecompLauncher (https://recomplauncher.com, its recomplauncher.json at the top of the release): RECOMPLAUNCHER_DATA,
// when set, is the data folder instead of data\. `Diablo3Recomp.exe --prepare --game=<base NSP> --update=<update NSP>
// --prod-keys=<prod.keys> [--dlc1=<NSP> ...]` is its setup step: the same setup with no window, its progress as
// "progress <0-1> <text>" lines on stdout, exit 0 once the game is ready (it isn't started), 1 when it can't be.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define WM_SETUP_LINE (WM_APP + 1)
#define WM_SETUP_END (WM_APP + 2)
static const wchar_t TITLE[] = L"Diablo III Recomp";
static HWND g_win, g_text, g_bar, g_note;
static HANDLE g_job, g_read;
static bool g_shown, g_done;
static wchar_t g_exe[MAX_PATH + 64], g_data[MAX_PATH + 64];

static void fail_box(const wchar_t *msg) {
    if (g_win) ShowWindow(g_win, SW_HIDE);
    MessageBoxW(NULL, msg, TITLE, MB_OK | MB_ICONERROR);
}

static DWORD WINAPI reader(LPVOID arg) {
    (void)arg;
    char buf[4096], line[2048];
    size_t n = 0;
    DWORD got;
    while (ReadFile(g_read, buf, sizeof buf, &got, NULL) && got) {
        for (DWORD i = 0; i < got; i++) {
            if (buf[i] == '\n' || n == sizeof line - 1) {
                line[n] = 0;
                int wn = MultiByteToWideChar(CP_UTF8, 0, line, -1, NULL, 0);
                wchar_t *w = malloc(wn * sizeof(wchar_t));
                if (w) {
                    MultiByteToWideChar(CP_UTF8, 0, line, -1, w, wn);
                    PostMessageW(g_win, WM_SETUP_LINE, 0, (LPARAM)w);
                }
                n = 0;
            } else if (buf[i] != '\r') {
                line[n++] = buf[i];
            }
        }
    }
    PostMessageW(g_win, WM_SETUP_END, 0, 0);
    return 0;
}

static const wchar_t *g_args = L"";
// Under RecompLauncher this process stays until the game has closed (its play time, the save backup when it ends, its
// exit code): g_game_job holds the game and any copy of it the game starts again.
static bool g_launcher;
static HANDLE g_game, g_game_job;
static bool start_game(void) {
    wchar_t cmd[MAX_PATH + 600];
    _snwprintf(cmd, MAX_PATH + 600, L"\"%ls\" --play %ls", g_exe, g_args);
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    ZeroMemory(&pi, sizeof pi);
    if (g_launcher) g_game_job = CreateJobObjectW(NULL, NULL);
    if (!CreateProcessW(g_exe, cmd, NULL, NULL, FALSE, g_game_job ? CREATE_SUSPENDED : 0, NULL, g_data, &si, &pi))
        return false;
    if (g_game_job) {
        AssignProcessToJobObject(g_game_job, pi.hProcess);
        ResumeThread(pi.hThread);
        g_game = pi.hProcess;
    } else {
        CloseHandle(pi.hProcess);
    }
    CloseHandle(pi.hThread);
    return true;
}
static int wait_game(void) {
    DWORD code = 0;
    WaitForSingleObject(g_game, INFINITE);
    GetExitCodeProcess(g_game, &code);
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION ai;
    while (QueryInformationJobObject(g_game_job, JobObjectBasicAccountingInformation, &ai, sizeof ai, NULL) &&
           ai.ActiveProcesses)
        Sleep(500);
    return (int)code;
}

// the FAIL text's line breaks come as the two characters \ and n (one line per message: runtime/d3_setup.c)
static void unescape(wchar_t *s) {
    wchar_t *o = s;
    for (wchar_t *p = s; *p; p++) {
        if (p[0] == L'\\' && p[1] == L'n') { *o++ = L'\n'; p++; }
        else *o++ = *p;
    }
    *o = 0;
}

static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_SETUP_LINE: {
        wchar_t *w = (wchar_t *)lp;
        if (!wcsncmp(w, L"STEP ", 5)) {
            SetWindowTextW(g_text, w + 5);
            if (!g_shown) { ShowWindow(h, SW_SHOW); SetForegroundWindow(h); g_shown = true; }
        } else if (!wcsncmp(w, L"PROG ", 5)) {
            SendMessageW(g_bar, PBM_SETPOS, (WPARAM)_wtoi(w + 5), 0);
        } else if (!wcsncmp(w, L"FAIL ", 5)) {
            g_done = true;
            unescape(w + 5);
            fail_box(w + 5);
            DestroyWindow(h);
        } else if (!wcsncmp(w, L"READY", 5)) {
            g_done = true;
            if (!start_game()) fail_box(L"Diablo III could not be started.");
            DestroyWindow(h);
        }
        free(w);
        return 0;
    }
    case WM_SETUP_END:
        if (!g_done) {
            g_done = true;
            fail_box(L"The setup stopped unexpectedly.\n\nStart Diablo3Recomp.exe again; it continues where it left off. "
                     L"(Details: data\\lasrecomp.log)");
            DestroyWindow(h);
        }
        return 0;
    case WM_CLOSE:
        if (g_done || MessageBoxW(h, L"Stop the setup?\n\nNext time it continues where it left off.", TITLE,
                                  MB_YESNO | MB_ICONQUESTION) == IDYES) {
            g_done = true;
            if (g_job) TerminateJobObject(g_job, 1);
            DestroyWindow(h);
        }
        return 0;
    case WM_CTLCOLORSTATIC:
        SetBkMode((HDC)wp, TRANSPARENT);
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

// ---- RecompLauncher's setup step (--prepare): the setup's lines as the launcher reads them, on this process's stdout
static HANDLE g_out;
static void put(const char *fmt, ...) {
    char b[4400];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n >= (int)sizeof b) n = (int)sizeof b - 1;
    DWORD w;
    WriteFile(g_out, b, (DWORD)n, &w, NULL);
}

static int prepare(const wchar_t *args) {
    g_out = GetStdHandle(STD_OUTPUT_HANDLE);
    if ((!g_out || g_out == INVALID_HANDLE_VALUE) && AttachConsole(ATTACH_PARENT_PROCESS))  // (run by hand from a console)
        g_out = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (GetFileAttributesW(g_exe) == INVALID_FILE_ATTRIBUTES) {
        put("This copy of Diablo III Recomp is incomplete (bin\\lasrecomp.exe is missing). Install it again.\n");
        return 1;
    }
    // One setup at a time. The lock is a file only this process holds open: the OS lets go of it when the process
    // ends, however it ends (the launcher's Cancel ends the whole process tree), so a cancelled run never blocks the next.
    wchar_t lockp[MAX_PATH + 96];
    _snwprintf(lockp, MAX_PATH + 96, L"%ls\\d3-setup.lock", g_data);
    HANDLE lock = CreateFileW(lockp, GENERIC_WRITE | DELETE, 0, NULL, OPEN_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (lock == INVALID_HANDLE_VALUE) {
        put("Another setup of Diablo III Recomp is still running. Wait until it ends, then try again.\n");
        return 1;
    }
    HANDLE job = CreateJobObjectW(NULL, NULL);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
        ZeroMemory(&li, sizeof li);
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_BREAKAWAY_OK;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return 1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    size_t cn = wcslen(g_exe) + wcslen(args) + 32;
    wchar_t *cmd = malloc(cn * sizeof(wchar_t));
    if (!cmd) return 1;
    _snwprintf(cmd, cn, L"\"%ls\" --d3-setup %ls", g_exe, args);
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = wr;
    si.hStdError = wr;
    wchar_t hv[32];
    _snwprintf(hv, 32, L"%llx", (unsigned long long)(uintptr_t)wr);
    SetEnvironmentVariableW(L"D3_SETUP_OUT", hv);
    BOOL started = CreateProcessW(g_exe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, g_data, &si, &pi);
    SetEnvironmentVariableW(L"D3_SETUP_OUT", NULL);
    free(cmd);
    if (!started) {
        put("Diablo III Recomp's setup could not be started (error %lu).\n", (unsigned long)GetLastError());
        return 1;
    }
    if (job) AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    CloseHandle(wr);
    // STEP <text> / PROG <0..1000> -> progress lines; FAIL <text> -> its lines, the reason last; WRONG <id> <reason>
    // -> wrong-input (the launcher marks that file); READY -> done. The setup's log lines are passed on as they are.
    char buf[4096], line[2400], step[1200] = "Checking your game files...", wrong_in[4000] = "";
    size_t n = 0;
    double frac = 0;
    bool stepped = false;
    int rc = -1;
    DWORD got;
    while (rc < 0 && ReadFile(rd, buf, sizeof buf, &got, NULL) && got) {
        for (DWORD i = 0; i < got && rc < 0; i++) {
            if (buf[i] == '\r') continue;
            if (buf[i] != '\n' && n < sizeof line - 1) { line[n++] = buf[i]; continue; }
            line[n] = 0;
            n = 0;
            if (!strncmp(line, "STEP ", 5)) {
                snprintf(step, sizeof step, "%s", line + 5);
                stepped = true;
                put("progress %.3f %s\n", frac, step);
            } else if (!strncmp(line, "PROG ", 5)) {
                double f = atoi(line + 5) / 1000.0;
                if (f != frac) frac = f, put("progress %.3f %s\n", frac, step);
            } else if (!strncmp(line, "WRONG ", 6)) {
                size_t wl = strlen(wrong_in);  // (each wrong file: one line, all after the reason)
                snprintf(wrong_in + wl, sizeof wrong_in - wl, "wrong-input %s\n", line + 6);
            } else if (!strncmp(line, "FAIL ", 5)) {
                for (char *p = line + 5; *p; p++)  // (its line breaks come as the two characters \ and n)
                    if (p[0] == '\\' && p[1] == 'n') p[0] = '\r', p[1] = '\n';
                put("%s\n", line + 5);
                put("%s", wrong_in);
                rc = 1;
            } else if (!strncmp(line, "READY", 5)) {
                put(stepped ? "progress 1 Ready to play\n" : "progress 1 Already built\n");
                rc = 0;
            } else if (line[0]) {
                put("%s\n", line);
            }
        }
    }
    WaitForSingleObject(pi.hProcess, 30000);  // (it ends right after its last line)
    if (rc < 0) {
        DWORD code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        put("The setup stopped unexpectedly (code %lu). Press Set Up again: it continues where it left off.\n",
            (unsigned long)code);
        rc = 1;
    }
    CloseHandle(pi.hProcess);
    CloseHandle(lock);
    return rc;
}

static bool has_arg(const wchar_t *want) {
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool found = false;
    for (int i = 1; argv && i < argc && !found; i++) found = !wcscmp(argv[i], want);
    if (argv) LocalFree(argv);
    return found;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR args, int show) {
    (void)prev; (void)show;
    bool prep = has_arg(L"--prepare");
    if (!prep && args && wcslen(args) < 500) g_args = args;
    wchar_t here[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, here, MAX_PATH);
    if (!n || n >= MAX_PATH) return 1;
    wchar_t *slash = wcsrchr(here, L'\\');
    if (slash) *slash = 0;
    _snwprintf(g_exe, MAX_PATH + 64, L"%ls\\bin\\lasrecomp.exe", here);
    DWORD rn = GetEnvironmentVariableW(L"RECOMPLAUNCHER_DATA", g_data, MAX_PATH + 64);
    g_launcher = rn && rn < MAX_PATH;
    if (g_launcher) CreateDirectoryW(g_data, NULL);  // (the launcher makes it; it's there already)
    else _snwprintf(g_data, MAX_PATH + 64, L"%ls\\data", here);
    if (prep) {
        wchar_t ex[MAX_PATH + 80];
        _snwprintf(ex, MAX_PATH + 80, L"%ls\\extracted", g_data);
        CreateDirectoryW(ex, NULL);
        SetEnvironmentVariableW(L"LARECOMP_NO_LAUNCHER", L"1");
        return prepare(args ? args : L"");
    }
    if (GetFileAttributesW(g_exe) == INVALID_FILE_ATTRIBUTES || GetFileAttributesW(g_data) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(NULL, L"The bin and data folders must be next to Diablo3Recomp.exe.\n\nKeep the whole folder together.",
                    TITLE, MB_OK | MB_ICONERROR);
        return 1;
    }
    {   // (the data folder is the program's own: runtime/paths.c takes it as the data root when extracted\ is there)
        wchar_t ex[MAX_PATH + 80];
        _snwprintf(ex, MAX_PATH + 80, L"%ls\\extracted", g_data);
        CreateDirectoryW(ex, NULL);
    }
    SetEnvironmentVariableW(L"LARECOMP_NO_LAUNCHER", L"1");

    INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&icc);
    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.lpszClassName = L"D3RecompSetup";
    RegisterClassExW(&wc);
    UINT dpi = 96;
    HDC sdc = GetDC(NULL);
    if (sdc) { dpi = (UINT)GetDeviceCaps(sdc, LOGPIXELSX); ReleaseDC(NULL, sdc); }
#define S(v) MulDiv((v), (int)dpi, 96)
    RECT r = {0, 0, S(520), S(150)};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRect(&r, style, FALSE);
    int w = r.right - r.left, hgt = r.bottom - r.top;
    g_win = CreateWindowExW(0, wc.lpszClassName, L"Diablo III Recomp - first-time setup", style,
                            (GetSystemMetrics(SM_CXSCREEN) - w) / 2, (GetSystemMetrics(SM_CYSCREEN) - hgt) / 2, w, hgt,
                            NULL, NULL, inst, NULL);
    HFONT font = CreateFontW(-S(15), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    HFONT small = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_text = CreateWindowExW(0, L"STATIC", L"Checking your game files...", WS_CHILD | WS_VISIBLE, S(20), S(18), S(480),
                             S(44), g_win, NULL, inst, NULL);
    g_bar = CreateWindowExW(0, PROGRESS_CLASSW, NULL, WS_CHILD | WS_VISIBLE, S(20), S(70), S(480), S(20), g_win, NULL,
                            inst, NULL);
    SendMessageW(g_bar, PBM_SETRANGE32, 0, 1000);
    g_note = CreateWindowExW(0, L"STATIC", L"This happens once. You can close this window to stop; it continues next time.",
                             WS_CHILD | WS_VISIBLE, S(20), S(104), S(480), S(36), g_win, NULL, inst, NULL);
    SendMessageW(g_text, WM_SETFONT, (WPARAM)font, TRUE);
    SendMessageW(g_note, WM_SETFONT, (WPARAM)small, TRUE);

    // the setup, its output into a pipe; it and what it starts end with this process (the job)
    g_job = CreateJobObjectW(NULL, NULL);
    if (g_job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
        ZeroMemory(&li, sizeof li);
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_BREAKAWAY_OK;
        SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE wr;
    if (!CreatePipe(&g_read, &wr, &sa, 0)) return 1;
    SetHandleInformation(g_read, HANDLE_FLAG_INHERIT, 0);
    wchar_t cmd[MAX_PATH + 100];
    _snwprintf(cmd, MAX_PATH + 100, L"\"%ls\" --d3-setup", g_exe);
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = wr;
    si.hStdError = wr;
    {   // (its log setup takes over stdout: runtime/d3_setup.c writes to this handle, inherited)
        wchar_t hv[32];
        _snwprintf(hv, 32, L"%llx", (unsigned long long)(uintptr_t)wr);
        SetEnvironmentVariableW(L"D3_SETUP_OUT", hv);
    }
    BOOL started = CreateProcessW(g_exe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, g_data, &si, &pi);
    SetEnvironmentVariableW(L"D3_SETUP_OUT", NULL);
    if (!started) {
        MessageBoxW(NULL, L"Diablo III could not be started.", TITLE, MB_OK | MB_ICONERROR);
        return 1;
    }
    if (g_job) AssignProcessToJobObject(g_job, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(wr);
    CreateThread(NULL, 0, reader, NULL, 0, NULL);
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return g_game ? wait_game() : 0;
}
