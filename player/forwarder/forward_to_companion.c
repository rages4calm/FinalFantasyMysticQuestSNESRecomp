/* The release zip's FinalFantasyMysticQuestSNESRecomp.exe at the top of the pack.
 *
 * Three jobs, by its arguments:
 *
 *   (none)                      Opens the Companion beside it and exits. Companion launchers up to 0.3.7 refuse an
 *                               update package that has no FinalFantasyMysticQuestSNESRecomp.exe at its top
 *                               (UpdateService.ExtractVerified), and since 0.3.8 the real setup program lives in
 *                               setup\, so a double-click here has to lead somewhere. The Companion deletes this file
 *                               when it starts (SetupPack.RemoveOldSetupExe), except in a RecompLauncher install.
 *   --prepare --rom <ROM>       RecompLauncher's setup step: checks the ROM, then builds the game into build\ with
 *                               setup\FinalFantasyMysticQuestSNESRecomp.exe --companion-build, with no window. Prints
 *                               "progress <0-1> <text>" lines and "wrong-input game <reason>" for a wrong ROM.
 *   anything else               Plays: runs build\FinalFantasyMysticQuestSNESRecomp.exe with the same arguments,
 *                               waits for it and exits with its code. RecompLauncher starts the game this way, so the
 *                               program the player starts is always the one the release shipped.
 *
 * Exit codes of its own: 3 the game is not built yet, 4 wrong ROM, 5 a file is missing from the release.
 *
 * Built by scripts/package_release.sh: clang -O2 -municode -mwindows forward_to_companion.c -o <out>.exe -luser32 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define EXE_NAME L"FinalFantasyMysticQuestSNESRecomp.exe"
#define ROM_SIZE 524288u
#define ROM_CRC32 0x2c52c792u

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
    path_in(exe, 32768, L"final-fantasy-mystic-quest.Companion.exe");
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

static unsigned crc32_of(const unsigned char *p, size_t n)
{
    unsigned c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static int same_file_bytes(const wchar_t *a, const wchar_t *b)
{
    HANDLE ha = CreateFileW(a, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    HANDLE hb = CreateFileW(b, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    int same = 0;
    if (ha != INVALID_HANDLE_VALUE && hb != INVALID_HANDLE_VALUE) {
        static char ba[1 << 16], bb[1 << 16];
        DWORD ra, rb;
        same = 1;
        for (;;) {
            if (!ReadFile(ha, ba, sizeof(ba), &ra, NULL) || !ReadFile(hb, bb, sizeof(bb), &rb, NULL) || ra != rb ||
                memcmp(ba, bb, ra) != 0) { same = 0; break; }
            if (ra == 0) break;
        }
    }
    if (ha != INVALID_HANDLE_VALUE) CloseHandle(ha);
    if (hb != INVALID_HANDLE_VALUE) CloseHandle(hb);
    return same;
}

/* Copies the setup program's lines to RecompLauncher. Its "progress - <text>" (no fraction yet) becomes
 * "progress <last fraction> <text>", so every progress line carries a number. */
static void relay(HANDLE from)
{
    static char buf[1 << 16];
    char line[8192];
    size_t len = 0;
    char last[32] = "0";
    DWORD got;
    while (ReadFile(from, buf, sizeof(buf), &got, NULL) && got > 0) {
        for (DWORD i = 0; i < got; ++i) {
            char ch = buf[i];
            if (ch == '\r') continue;
            if (ch != '\n' && len + 1 < sizeof(line)) { line[len++] = ch; continue; }
            if (ch != '\n') continue;
            line[len] = 0;
            len = 0;
            if (strncmp(line, "progress - ", 11) == 0) {
                char fixed[8300];
                snprintf(fixed, sizeof(fixed), "progress %s %s", last, line + 11);
                say(fixed);
                continue;
            }
            if (strncmp(line, "progress ", 9) == 0) {
                const char *num = line + 9;
                size_t k = strcspn(num, " ");
                if (k > 0 && k < sizeof(last)) { memcpy(last, num, k); last[k] = 0; }
            }
            say(line);
        }
    }
    if (len) { line[len] = 0; say(line); }
}

static int prepare(const wchar_t *rom)
{
    if (!rom || !rom[0]) {
        say("wrong-input game No ROM was given. Choose your Final Fantasy Mystic Quest (USA) (Rev 1) ROM.");
        return 4;
    }
    wchar_t setup[32768], built[32768], marker[32768], built_marker[32768], build_dir[32768];
    path_in(setup, 32768, L"setup\\" EXE_NAME);
    path_in(built, 32768, L"build\\" EXE_NAME);
    path_in(marker, 32768, L"SOURCE_REVISIONS");
    path_in(built_marker, 32768, L"build\\SOURCE_REVISIONS");
    path_in(build_dir, 32768, L"build");
    if (!exists(setup) || !exists(marker)) {
        say("This folder is missing setup\\FinalFantasyMysticQuestSNESRecomp.exe or SOURCE_REVISIONS. "
            "Install the game again; your saves stay.");
        return 5;
    }

    say("progress 0 Checking your ROM");
    HANDLE h = CreateFileW(rom, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        say("wrong-input game That file could not be opened. Choose your ROM again.");
        return 4;
    }
    LARGE_INTEGER size;
    GetFileSizeEx(h, &size);
    DWORD skip = (size.QuadPart == ROM_SIZE + 512) ? 512 : 0; /* a copier header */
    unsigned char *data = NULL;
    DWORD got = 0;
    if (size.QuadPart == ROM_SIZE + skip && (data = (unsigned char *)malloc(ROM_SIZE + skip)) != NULL)
        ReadFile(h, data, ROM_SIZE + skip, &got, NULL);
    CloseHandle(h);
    if (!data || got != ROM_SIZE + skip || crc32_of(data + skip, ROM_SIZE) != ROM_CRC32) {
        free(data);
        say("wrong-input game This is not Final Fantasy - Mystic Quest (USA) (Rev 1). The USA 1.0 release and "
            "other versions are different programs and will not build. Choose your Rev 1 ROM.");
        return 4;
    }

    if (exists(built) && exists(built_marker) && same_file_bytes(marker, built_marker)) {
        free(data);
        say("progress 1 Already built");
        return 0;
    }

    /* The setup program is a narrow-character program: a ROM path outside ASCII would reach it mangled, and it
     * wants the ROM without a copier header. Either way it reads a plain copy in build\, removed after. */
    int plain = !skip;
    for (const wchar_t *c = rom; *c && plain; ++c) plain = *c < 0x80;
    wchar_t copy[32768] = L"";
    const wchar_t *use = rom;
    if (!plain) {
        CreateDirectoryW(build_dir, NULL);
        path_in(copy, 32768, L"build\\companion-rom-input.sfc");
        HANDLE o = CreateFileW(copy, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        DWORD w = 0;
        if (o == INVALID_HANDLE_VALUE || !WriteFile(o, data + skip, ROM_SIZE, &w, NULL) || w != ROM_SIZE) {
            if (o != INVALID_HANDLE_VALUE) CloseHandle(o);
            free(data);
            say("Could not write build\\companion-rom-input.sfc. Check the game folder can be written to.");
            return 1;
        }
        CloseHandle(o);
        use = copy;
    }
    free(data);

    /* Fixes the Companion's own build needed on players' machines (SetupPack.BuildAsync): a non-English Windows
     * locale broke the Python step's file reads, a PowerShell 7 module path breaks Windows PowerShell 5.1, and the
     * setup program finds its source tree from its own folder, never from a stale override. */
    SetEnvironmentVariableW(L"PYTHONUTF8", L"1");
    SetEnvironmentVariableW(L"PYTHONIOENCODING", L"utf-8");
    SetEnvironmentVariableW(L"PSModulePath", NULL);
    SetEnvironmentVariableW(L"SNESRECOMP_PROJECT_ROOT", NULL);
    SetEnvironmentVariableW(L"SNESRECOMP_BUILD_DIR", NULL);

    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return 1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    size_t cap = wcslen(setup) + wcslen(use) + 64;
    wchar_t *cmd = (wchar_t *)calloc(cap, sizeof(wchar_t));
    if (!cmd) return 1;
    _snwprintf(cmd, cap, L"\"%s\" --companion-build --rom \"%s\"", setup, use);
    PROCESS_INFORMATION pi;
    if (!start(cmd, g_dir, wr, wr, CREATE_NO_WINDOW, &pi)) {
        CloseHandle(wr);
        CloseHandle(rd);
        say("Could not start setup\\FinalFantasyMysticQuestSNESRecomp.exe.");
        return 1;
    }
    CloseHandle(wr);
    relay(rd);
    CloseHandle(rd);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    if (copy[0]) DeleteFileW(copy);
    if (code == 0 && !exists(built)) {
        say("The build finished but build\\FinalFantasyMysticQuestSNESRecomp.exe is not there. "
            "The whole build is in build\\snesrecomp_rebuild.log.");
        return 1;
    }
    return (int)code;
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
