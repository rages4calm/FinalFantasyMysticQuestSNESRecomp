/* The release zip's FinalFantasyMysticQuestSNESRecomp.exe at the top of the pack.
 *
 * It is not the game and not a launcher. Companion launchers up to 0.3.7 refuse an update package that has no
 * FinalFantasyMysticQuestSNESRecomp.exe at its top (UpdateService.ExtractVerified), and since 0.3.8 the real setup
 * program lives in setup\. So the package keeps this file under that name: double-clicked, it opens the Companion
 * beside it and exits. The Companion deletes it when it starts (SetupPack.RemoveOldSetupExe), so after the first
 * launch the only program at the top of the folder is the Companion.
 *
 * Built by scripts/package_release.sh: clang -O2 -mwindows forward_to_companion.c -o <out>.exe */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmdline, int show)
{
    (void)inst; (void)prev; (void)cmdline; (void)show;
    wchar_t dir[32768];
    DWORD n = GetModuleFileNameW(NULL, dir, (DWORD)(sizeof(dir) / sizeof(dir[0])));
    if (n == 0 || n >= sizeof(dir) / sizeof(dir[0])) return 1;
    wchar_t *slash = wcsrchr(dir, L'\\');
    if (!slash) return 1;
    *slash = L'\0';

    wchar_t exe[32768];
    if (wsprintfW(exe, L"%s\\final-fantasy-mystic-quest.Companion.exe", dir) <= 0) return 1;
    if (GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(NULL,
                    L"Start final-fantasy-mystic-quest.Companion.exe in this folder to set up and play "
                    L"Final Fantasy Mystic Quest.\n\nIt was not found here: extract the whole release zip.",
                    L"Final Fantasy Mystic Quest", MB_OK | MB_ICONINFORMATION);
        return 1;
    }
    wchar_t cmd[32800];
    wsprintfW(cmd, L"\"%s\"", exe);
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi)) return 1;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
