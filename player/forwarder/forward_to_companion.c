/* The release zip's FinalFantasyMysticQuestSNESRecomp.exe at the top of the pack.
 *
 * Three jobs, by its arguments:
 *
 *   (none)                      Opens the Companion beside it and exits. Companion launchers up to 0.3.7 refuse an
 *                               update package that has no FinalFantasyMysticQuestSNESRecomp.exe at its top
 *                               (UpdateService.ExtractVerified). The Companion deletes this file when it starts
 *                               (SetupPack.RemoveOldPrograms), except in a RecompLauncher install.
 *   --prepare --rom <ROM>       RecompLauncher's setup step: the Companion checks the ROM and builds the game into
 *                               build\ (--recomplauncher-prepare), with no window. It prints "progress <0-1> <text>"
 *                               lines and "wrong-input game <reason>" for a wrong ROM.
 *   anything else               Plays: runs build\FinalFantasyMysticQuestSNESRecomp.exe with the same arguments,
 *                               waits for it and exits with its code. RecompLauncher starts the game this way, so the
 *                               program the player starts is always the one the release shipped.
 *
 * Exit codes of its own: 3 the game is not built yet, 4 wrong ROM, 5 a file is missing from the release.
 *
 * Linux has the same program as a shell script: forward_to_companion.sh.
 *
 * Built by scripts/package_release.py: clang -O2 -municode -mwindows forward_to_companion.c -o <out>.exe -luser32 -lshell32 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define EXE_NAME L"FinalFantasyMysticQuestSNESRecomp.exe"
#define COMPANION L"final-fantasy-mystic-quest.Companion.exe"

static wchar_t g_dir[32768];
static HANDLE g_job;

static void say(const char *text)
{
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!out || out == INVALID_HANDLE_VALUE) return;
    DWORD w;
    WriteFile(out, text, (DWORD)strlen(text), &w, NULL);
    WriteFile(out, "\n", 1, &w, NULL);
}

static int path_in(wchar_t *out, size_t cap, const wchar_t *rel)
{
    return _snwprintf(out, cap, L"%s\\%s", g_dir, rel) > 0;
}

static int exists(const wchar_t *path) { return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES; }

/* Every process this one starts ends with it: cancelling the step or the game in RecompLauncher stops them all. */
static void make_job(void)
{
    g_job = CreateJobObjectW(NULL, NULL);
    if (!g_job) return;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info;
    ZeroMemory(&info, sizeof(info));
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &info, sizeof(info));
}

static int start(wchar_t *cmd, const wchar_t *cwd, HANDLE out, HANDLE err, DWORD flags, PROCESS_INFORMATION *pi)
{
    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(pi, sizeof(*pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = out;
    si.hStdError = err;
    if (!CreateProcessW(NULL, cmd, NULL, NULL, TRUE, flags | CREATE_SUSPENDED, NULL, cwd, &si, pi)) return 0;
    if (g_job) AssignProcessToJobObject(g_job, pi->hProcess);
    ResumeThread(pi->hThread);
    CloseHandle(pi->hThread);
    return 1;
}

static int open_companion(void)
{
    wchar_t exe[32768], cmd[32800];
    path_in(exe, 32768, COMPANION);
    if (!exists(exe)) {
        MessageBoxW(NULL,
                    L"Start final-fantasy-mystic-quest.Companion.exe in this folder to set up and play "
                    L"Final Fantasy Mystic Quest.\n\nIt was not found here: extract the whole release zip.",
                    L"Final Fantasy Mystic Quest", MB_OK | MB_ICONINFORMATION);
        return 1;
    }
    _snwprintf(cmd, 32800, L"\"%s\"", exe);
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, 0, NULL, g_dir, &si, &pi)) return 1;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}

/* What follows argv[0] on this program's own command line, untouched. */
static const wchar_t *rest_of_command_line(void)
{
    const wchar_t *p = GetCommandLineW();
    if (*p == L'"') {
        ++p;
        while (*p && *p != L'"') ++p;
        if (*p) ++p;
    } else {
        while (*p && *p != L' ' && *p != L'\t') ++p;
    }
    while (*p == L' ' || *p == L'\t') ++p;
    return p;
}

static int play(void)
{
    wchar_t exe[32768], cwd[32768];
    path_in(exe, 32768, L"build\\" EXE_NAME);
    path_in(cwd, 32768, L"build");
    if (!exists(exe)) {
        say("The game is not built yet. Set it up first (in RecompLauncher: Set Up; otherwise open "
            "final-fantasy-mystic-quest.Companion.exe and press Play).");
        return 3;
    }
    size_t cap = wcslen(exe) + wcslen(rest_of_command_line()) + 8;
    wchar_t *cmd = (wchar_t *)calloc(cap, sizeof(wchar_t));
    if (!cmd) return 1;
    _snwprintf(cmd, cap, L"\"%s\" %s", exe, rest_of_command_line());
    PROCESS_INFORMATION pi;
    if (!start(cmd, cwd, GetStdHandle(STD_OUTPUT_HANDLE), GetStdHandle(STD_ERROR_HANDLE), 0, &pi)) {
        say("Could not start build\\" "FinalFantasyMysticQuestSNESRecomp.exe.");
        return 1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    return (int)code;
}

/* The Companion does the work; its lines go straight to RecompLauncher. */
static int prepare(const wchar_t *rom)
{
    if (!rom || !rom[0]) {
        say("wrong-input game No ROM was given. Choose your Final Fantasy Mystic Quest (USA) (Rev 1) ROM.");
        return 4;
    }
    wchar_t exe[32768];
    path_in(exe, 32768, COMPANION);
    if (!exists(exe)) {
        say("This folder is missing final-fantasy-mystic-quest.Companion.exe. Install the game again; your saves stay.");
        return 5;
    }
    size_t cap = wcslen(exe) + wcslen(rom) + 64;
    wchar_t *cmd = (wchar_t *)calloc(cap, sizeof(wchar_t));
    if (!cmd) return 1;
    _snwprintf(cmd, cap, L"\"%s\" --recomplauncher-prepare \"--rom=%s\"", exe, rom);
    PROCESS_INFORMATION pi;
    if (!start(cmd, g_dir, GetStdHandle(STD_OUTPUT_HANDLE), GetStdHandle(STD_ERROR_HANDLE), CREATE_NO_WINDOW, &pi)) {
        say("Could not start final-fantasy-mystic-quest.Companion.exe.");
        return 5;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    return code == 2 ? 4 : (int)code; /* 2: a wrong ROM (RecompLauncherPrepare.WrongInput) */
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmdline, int show)
{
    (void)inst; (void)prev; (void)cmdline; (void)show;
    DWORD n = GetModuleFileNameW(NULL, g_dir, (DWORD)(sizeof(g_dir) / sizeof(g_dir[0])));
    if (n == 0 || n >= sizeof(g_dir) / sizeof(g_dir[0])) return 1;
    wchar_t *slash = wcsrchr(g_dir, L'\\');
    if (!slash) return 1;
    *slash = L'\0';

    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv || argc <= 1) return open_companion();
    make_job();
    if (wcscmp(argv[1], L"--prepare") == 0) {
        const wchar_t *rom = NULL;
        for (int i = 2; i < argc; ++i) {
            if (wcscmp(argv[i], L"--rom") == 0 && i + 1 < argc) rom = argv[++i];
            else if (wcsncmp(argv[i], L"--rom=", 6) == 0) rom = argv[i] + 6;
        }
        return prepare(rom);
    }
    return play();
}
