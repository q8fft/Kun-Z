/* launcher.c - Kun-Z.exe: asks once for the player's own cartridge file, opens Kun-Z, and has the game compiled in the background.
 *
 *   game/cartridge.nes        the file he chose, if it is the game (its data is compared by SHA-1, its header does not matter)
 *   engine/NekketsuSoccer.exe the program itself; it plays at once, interpreting the cartridge
 *   compiler/                 recompiler, C compiler, and what they need (tools/release/package.py)
 *   game/native-BUILD/        what they make; with `done` in it the next start uses it (native.c)
 *
 * Nothing leaves the computer. A file dropped on Kun-Z.exe is tried first.
 * `--prepare FILE`: take the file and compile it, without a window (tests/release_check.py).
 */
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <bcrypt.h>
#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "build.h"                      /* tools/release/facts.py */

#ifdef KUNZ_GAME_ONLY                   /* only the original game (tools/release/package.py --game): in English, with a window of its own */
#include "settings.h"
#define NAME TITLE
#define SAY(arabic, english) L"" english
#else
#define SAY(arabic, english) arabic L"\n\n" english L"\u200E"
#define NAME L"Kun-Z"
#define OPTIONS L" --frames 2000000000 --ram-init zeros --input studio\\scene.txt --content content --view wide --sprites all --studio open"
#endif
#define CARTRIDGE L"game\\cartridge.nes"
#define NATIVE L"game\\native-" KUNZ_BUILD
enum { DATA = 0x40000 };                /* 128 KB of program and 128 KB of pictures */
static const BYTE HEADER[16] = { 'N', 'E', 'S', 0x1A, 8, 16, 0x40 };
static const char SHA[] = KUNZ_ROM_SHA1;

static int box(const wchar_t *text, UINT how) { return MessageBoxW(NULL, text, NAME, how | MB_SETFOREGROUND | (*SAY(L"", L"") ? MB_RTLREADING : 0)); }
static BOOL there(const wchar_t *path) { return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES; }

/* The game's data in this file, or NULL. */
static BYTE *cartridge(const wchar_t *path)
{
    static BYTE b[16 + DATA];
    BYTE hash[20];
    char text[41];
    FILE *f = _wfopen(path, L"rb");
    size_t n = f ? fread(b, 1, sizeof b, f) : 0;
    if (f) fclose(f);
    const BYTE *data = n == sizeof b && !memcmp(b, HEADER, 4) ? b + 16 : n == DATA ? b : NULL;
    BCRYPT_ALG_HANDLE alg;
    if (!data || BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA1_ALGORITHM, NULL, 0)) return NULL;
    BCRYPT_HASH_HANDLE h;
    BOOL ok = !BCryptCreateHash(alg, &h, NULL, 0, NULL, 0, 0);
    if (ok) { ok = !BCryptHashData(h, (PUCHAR)data, DATA, 0) && !BCryptFinishHash(h, hash, sizeof hash, 0); BCryptDestroyHash(h); }
    BCryptCloseAlgorithmProvider(alg, 0);
    for (int i = 0; ok && i < 20; i++) sprintf(text + 2 * i, "%02x", hash[i]);
    return ok && !strcmp(text, SHA) ? (BYTE *)data : NULL;
}

static BOOL take(const wchar_t *path)
{
    const BYTE *data = cartridge(path);
    if (!data) return FALSE;
    CreateDirectoryW(L"game", NULL);
    FILE *f = _wfopen(CARTRIDGE, L"wb");
    BOOL ok = f && fwrite(HEADER, 1, 16, f) == 16 && fwrite(data, 1, DATA, f) == DATA;
    if (f) ok = !fclose(f) && ok;
    if (!ok) { DeleteFileW(CARTRIDGE); box(SAY(L"لا يمكن الكتابة في مجلد " NAME L". انقله إلى مكان آخر، مثل سطح المكتب.", L"The " NAME L" folder cannot be written to. Move it, for example to the desktop."), MB_ICONERROR); ExitProcess(1); }
    return TRUE;
}

static BOOL choose(const wchar_t *dropped)
{
    if (there(CARTRIDGE) && cartridge(CARTRIDGE)) return TRUE;
    if (*dropped && take(dropped)) return TRUE;
    const wchar_t *say = SAY(L"أهلًا بك في " NAME L"!\n\nاختر ملف لعبتك الأصلية (nes):\nNekketsu Koukou Dodgeball-bu: Soccer-hen\nتختاره مرة واحدة فقط، ولا يغادر جهازك.",
        L"Welcome to " NAME L"! Choose your own copy of the original game (.nes). You do this once; it never leaves this computer.");
    for (;;) {
        wchar_t path[MAX_PATH] = L"";
        OPENFILENAMEW o = { sizeof o };
        if (box(say, MB_OKCANCEL | MB_ICONINFORMATION) != IDOK) return FALSE;
        o.lpstrFilter = L"NES (*.nes)\0*.nes\0*.*\0*.*\0"; o.lpstrFile = path; o.nMaxFile = MAX_PATH;
        o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
        if (!GetOpenFileNameW(&o)) return FALSE;
        if (take(path)) return TRUE;
        say = SAY(L"هذا الملف ليس اللعبة المطلوبة، أو ليس نسختها اليابانية الأصلية دون تعديل. اختر ملفًا آخر.",
              L"This file is not the game, or not its unmodified Japanese original. Choose another one.");
    }
}

/* Without a window; with `wait` at a priority nobody notices. Its exit code, or 0 when nobody waits. */
static DWORD run(const wchar_t *line, const wchar_t *dir, BOOL wait)
{
    wchar_t text[2048];
    STARTUPINFOW si = { sizeof si };
    PROCESS_INFORMATION pi;
    DWORD code = 0;
    wcscpy_s(text, 2048, line);
    if (!CreateProcessW(NULL, text, NULL, NULL, FALSE, CREATE_NO_WINDOW | (wait ? IDLE_PRIORITY_CLASS : 0), NULL, dir, &si, &pi)) return 1;
    if (wait) WaitForSingleObject(pi.hProcess, INFINITE), GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    return code;
}

static void clear(const wchar_t *pattern, const wchar_t *dir)
{
    wchar_t path[MAX_PATH];
    WIN32_FIND_DATAW fd;
    swprintf_s(path, MAX_PATH, L"%s\\%s", dir, pattern);
    HANDLE h = FindFirstFileW(path, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) { swprintf_s(path, MAX_PATH, L"%s\\%s", dir, fd.cFileName); DeleteFileW(path); } while (FindNextFileW(h, &fd));
    FindClose(h);
}

/* Compile the game: one part after another, each kept, so it goes on where it was left. */
static int prepare(void)
{
    wchar_t line[2048], part[MAX_PATH];
    WIN32_FIND_DATAW fd;
    if (there(NATIVE L"\\done") || !there(L"compiler\\clang.exe")) return 0;
    CreateMutexW(NULL, TRUE, NAME L" compiles " KUNZ_BUILD);
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    CreateDirectoryW(NATIVE, NULL);
    if (!there(NATIVE L"\\generated\\all")) {
        CreateDirectoryW(NATIVE L"\\generated", NULL);
        if (run(L"compiler\\NESRecomp.exe ..\\..\\" CARTRIDGE L" --game ..\\..\\compiler\\game.toml --cycle-accurate --output-prefix game --cycle-seed-file ..\\..\\compiler\\cycle_seeds.txt", NATIVE, TRUE)) return 1;
        fclose(_wfopen(NATIVE L"\\generated\\all", L"wb"));
    }
    HANDLE h = FindFirstFileW(NATIVE L"\\generated\\*.c", &fd);
    if (h == INVALID_HANDLE_VALUE) return 1;
    BOOL ok = TRUE;
    do {
        swprintf_s(part, MAX_PATH, NATIVE L"\\%s.o", fd.cFileName);
        if (there(part)) continue;
        swprintf_s(line, 2048, L"compiler\\clang.exe " KUNZ_FLAGS L" -Icompiler -c " NATIVE L"\\generated\\%s -o %s.part", fd.cFileName, part);
        ok = !run(line, NULL, TRUE);
        swprintf_s(line, 2048, L"%s.part", part);
        ok = ok && MoveFileW(line, part);
    } while (ok && FindNextFileW(h, &fd));
    FindClose(h);
    if (!ok) return 1;
    fclose(_wfopen(NATIVE L"\\done", L"wb"));
    clear(L"*", NATIVE L"\\generated");
    RemoveDirectoryW(NATIVE L"\\generated");
    return 0;
}

#ifdef KUNZ_GAME_ONLY
BOOL game_prepared(void) { return there(NATIVE L"\\done") || !there(L"compiler\\clang.exe"); }
static DWORD WINAPI prepare_thread(void *p) { (void)p; return (DWORD)prepare(); }
#endif

int WINAPI wWinMain(HINSTANCE a, HINSTANCE b, PWSTR args, int show)
{
    wchar_t dir[MAX_PATH];
    (void)a; (void)b; (void)args; (void)show;
    GetModuleFileNameW(NULL, dir, MAX_PATH);
    *wcsrchr(dir, L'\\') = 0;
    SetCurrentDirectoryW(dir);
    if (__argc > 2 && !wcscmp(__wargv[1], L"--prepare")) return take(__wargv[2]) ? prepare() : 2;
    if (!choose(__argc > 1 ? __wargv[1] : L"")) return 0;
#ifdef KUNZ_GAME_ONLY
    HANDLE compiling = CreateThread(NULL, 0, prepare_thread, NULL, 0, NULL);
    settings_window();
    WaitForSingleObject(compiling, INFINITE);               /* it ends by itself, unseen */
    return 0;
#else
    if (run(L"engine\\NekketsuSoccer.exe " CARTRIDGE OPTIONS, NULL, FALSE)) {
        box(SAY(L"لم يبدأ " NAME L". تأكد أنك استخرجت المجلد كاملًا من الملف المضغوط.", NAME L" did not start. Make sure you extracted the whole folder."), MB_ICONERROR);
        return 1;
    }
    return prepare();
#endif
}
