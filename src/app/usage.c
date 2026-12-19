// usage.c - anonymous usage count (see usage.h).
//
// One low-priority thread that sleeps almost all the time:
//   - %LOCALAPPDATA%\NovaFile\usage.id holds "<32 hex id> <yyyymmdd> <ver>".
//     The ID is random (not derived from the PC or the user).  Updates and
//     reinstalls keep that folder, so one person stays ONE user.
//   - The ID is saved BEFORE the first send.  If it cannot be saved nothing
//     is sent: a new ID on every start would count one person many times.
//   - At most one successful send per UTC day (one more after an update, so
//     the version list stays right).  Offline = try again an hour later.
//
// Every failure is silent.  The thread is never joined: it holds nothing
// that needs cleaning up, so it can never delay closing the app.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "version.h"
#include "usage.h"

#define US_HOST        L"novafile-website.netlify.app"
#define US_PATH        L"/api/usage"
#define US_FIRST_MS    20000u               // stay out of the way of startup
#define US_RETRY_MS    (60u * 60u * 1000u)
#define US_TIMEOUT_MS  8000

static const volatile bool* g_us_enabled = NULL;
static volatile LONG g_us_started = 0;

// Test rig: NOVA_USAGE_TEST_PORT=<port> sends to http://127.0.0.1:<port>
// instead of the website, and starts after 1 second.
static int us_test_port(void) {
    wchar_t v[16];
    DWORD n = GetEnvironmentVariableW(L"NOVA_USAGE_TEST_PORT", v, 16);
    if (n == 0 || n >= 16) return 0;
    int p = _wtoi(v);
    return (p > 0 && p < 65536) ? p : 0;
}

static bool us_file(wchar_t* out, size_t cap) {
    wchar_t base[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    if (n == 0 || n >= MAX_PATH || n + 24 >= cap) return false;
    wcscpy(out, base);
    wcscat(out, L"\\NovaFile");
    CreateDirectoryW(out, NULL);             // normally there already
    wcscat(out, L"\\usage.id");
    return true;
}

static bool us_id_ok(const char* id) {
    if (strlen(id) != 32) return false;
    return strspn(id, "0123456789abcdef") == 32;
}

// 1 = loaded, 0 = no usable file (make a new ID), -1 = could not read it now
// (locked, access denied): do nothing, the ID in it may be fine.
static int us_load(const wchar_t* path, char id[33], char day[9], char ver[32]) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        return (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? 0 : -1;
    }
    char text[128];
    DWORD got = 0;
    BOOL ok = ReadFile(f, text, sizeof text - 1, &got, NULL);
    CloseHandle(f);
    if (!ok) return -1;
    text[got] = '\0';
    id[0] = day[0] = ver[0] = '\0';
    if (sscanf(text, "%32s %8s %31s", id, day, ver) < 1 || !us_id_ok(id))
        return 0;
    return 1;
}

static bool us_save(const wchar_t* path, const char* id, const char* day,
                    const char* ver) {
    wchar_t tmp[MAX_PATH + 40];
    if (wcslen(path) + 5 > sizeof tmp / sizeof tmp[0]) return false;
    wcscpy(tmp, path);
    wcscat(tmp, L".tmp");
    char text[128];
    int len = snprintf(text, sizeof text, "%s %s %s\n", id, day, ver);
    if (len <= 0 || len >= (int)sizeof text) return false;
    HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    BOOL ok = WriteFile(f, text, (DWORD)len, &put, NULL) && put == (DWORD)len;
    CloseHandle(f);
    if (!ok || !MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING |
                                       MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp);
        return false;
    }
    return true;
}

static bool us_new_id(char id[33]) {
    unsigned char r[16];
    if (BCryptGenRandom(NULL, r, sizeof r, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
        return false;
    for (int i = 0; i < 16; i++) snprintf(id + i * 2, 3, "%02x", r[i]);
    return true;
}

static bool us_post(const char* id, int port) {
    char body[128];
    int len = snprintf(body, sizeof body, "{\"id\":\"%s\",\"v\":\"%s\"}",
                       id, NOVA_VERSION);
    if (len <= 0 || len >= (int)sizeof body) return false;

    bool ok = false;
    HINTERNET con = NULL, req = NULL;
    HINTERNET ses = WinHttpOpen(L"NovaFile", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                WINHTTP_NO_PROXY_NAME,
                                WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) return false;
    WinHttpSetTimeouts(ses, US_TIMEOUT_MS, US_TIMEOUT_MS,
                       US_TIMEOUT_MS, US_TIMEOUT_MS);
    con = WinHttpConnect(ses, port ? L"127.0.0.1" : US_HOST,
                         port ? (INTERNET_PORT)port
                              : INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (con)
        req = WinHttpOpenRequest(con, L"POST", US_PATH, NULL,
                                 WINHTTP_NO_REFERER,
                                 WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 port ? 0 : WINHTTP_FLAG_SECURE);
    if (req &&
        WinHttpSendRequest(req, L"Content-Type: application/json\r\n",
                           (DWORD)-1, body, (DWORD)len, (DWORD)len, 0) &&
        WinHttpReceiveResponse(req, NULL)) {
        DWORD status = 0, sl = sizeof status;
        WinHttpQueryHeaders(req,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &sl,
            WINHTTP_NO_HEADER_INDEX);
        ok = (status == 200);
    }
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return ok;
}

static void us_tick(int port) {
    wchar_t path[MAX_PATH + 32];
    char id[33], day[9], ver[32], today[9];
    if (!us_file(path, sizeof path / sizeof path[0])) return;

    SYSTEMTIME st;
    GetSystemTime(&st);
    snprintf(today, sizeof today, "%04u%02u%02u", st.wYear % 10000u,
             st.wMonth % 100u, st.wDay % 100u);

    int have = us_load(path, id, day, ver);
    if (have < 0) return;
    if (have == 0) {
        strcpy(day, "0");
        strcpy(ver, "0");
        if (!us_new_id(id) || !us_save(path, id, day, ver)) return;
    }
    if (strcmp(day, today) == 0 && strcmp(ver, NOVA_VERSION) == 0) return;
    if (us_post(id, port)) us_save(path, id, today, NOVA_VERSION);
}

static DWORD WINAPI us_thread(LPVOID arg) {
    (void)arg;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    int port = us_test_port();
    Sleep(port ? 1000u : US_FIRST_MS);
    for (;;) {
        if (*g_us_enabled) us_tick(port);
        Sleep(US_RETRY_MS);
    }
    return 0;
}

void usage_start(const volatile bool* enabled) {
    if (!enabled || InterlockedExchange(&g_us_started, 1)) return;
    g_us_enabled = enabled;
    HANDLE t = CreateThread(NULL, 64 * 1024, us_thread, NULL,
                            STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (t) CloseHandle(t);
}
