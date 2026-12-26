// NovaFile looks after itself while it runs.  Included by main.c.
//  - Pictures and icons nobody looks at are let go, least recently drawn
//    first; far more of them once the window is hidden or the PC runs short
//    of memory.  Whatever is needed again comes back by itself.
//  - A small thread sees when the window stops answering and notes where in
//    hang.log (code addresses only), next to crash.log.  Afterwards the
//    caches are cut down, so a full memory cannot cause the next one.
// (A shell add-on that blocks the right-click menu: see shmsvc_request.)
static HANDLE         g_care_ui = NULL;
static char*          g_care_base = NULL;      // end of the UI thread's stack
static volatile DWORD g_care_beat = 0;         // last turn of the main loop
static volatile LONG  g_care_hung = 0;         // it hung and is back
static char           g_care_log[1100];

static void care_note(DWORD ms, const DWORD64* st, int n) {
    HMODULE me = GetModuleHandleA(NULL);
    DWORD64 lo = (DWORD64)me;
    DWORD64 hi = lo + ((IMAGE_NT_HEADERS*)((char*)me + ((IMAGE_DOS_HEADER*)me)->e_lfanew))
                          ->OptionalHeader.SizeOfImage;
    WIN32_FILE_ATTRIBUTE_DATA a;
    bool big = GetFileAttributesExA(g_care_log, GetFileExInfoStandard, &a) &&
               a.nFileSizeLow > 64 * 1024;
    FILE* f = g_care_log[0] ? fopen(g_care_log, big ? "w" : "a") : NULL;
    if (!f) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d  %s  no answer for %lu ms at", t.wYear, t.wMonth,
            t.wDay, t.wHour, t.wMinute, t.wSecond, NOVA_VERSION, (unsigned long)ms);
    for (int i = 0, k = 0; i < n && k < 24; i++)
        if (st[i] >= lo && st[i] < hi) { fprintf(f, " %lX", (unsigned long)(st[i] - lo)); k++; }
    fputc('\n', f);
    fclose(f);
}
static DWORD WINAPI care_thread(void* arg) {
    static DWORD64 st[1024];
    HWND h = (HWND)arg;
    for (;;) {
        Sleep(1000);
        DWORD beat = g_care_beat;
        if (GetTickCount() - beat < 2000) continue;
        // no turn for a while: resting, in a dialog or a drag - or stuck?
        DWORD_PTR r = 0;
        if (SendMessageTimeoutA(h, WM_NULL, 0, 0, SMTO_NORMAL, 2000, &r)) continue;
        if (GetLastError() != ERROR_TIMEOUT || g_care_beat != beat) continue;
        CONTEXT c;
        memset(&c, 0, sizeof c);
        c.ContextFlags = CONTEXT_CONTROL;
        int n = 0;
        // while it is stopped only plain memory is copied: no call that
        // could wait for something the stopped thread holds
        if (SuspendThread(g_care_ui) != (DWORD)-1) {
            if (GetThreadContext(g_care_ui, &c)) {
                st[n++] = c.Rip;
                for (DWORD64* p = (DWORD64*)c.Rsp; n < 1024 && (char*)(p + 1) <= g_care_base; p++)
                    st[n++] = *p;
            }
            ResumeThread(g_care_ui);
        }
        while (g_care_beat == beat && !SendMessageTimeoutA(h, WM_NULL, 0, 0, SMTO_NORMAL, 1000, &r))
            if (GetLastError() != ERROR_TIMEOUT) return 0;      // the window is gone
        care_note(GetTickCount() - beat, st, n);
        InterlockedExchange(&g_care_hung, 1);
    }
}

// Let go of the oldest until `cap` bytes are left; nothing drawn since
// `seen` goes.  A few at a time: never a hitch.
static void care_trim(unsigned long long icap, unsigned long long tcap, unsigned iseen,
                      unsigned tseen) {
    unsigned long long it = 0, tt = 0;
    for (int i = 0; i < ICON_CACHE; i++) it += g_icons[i].bmpBig ? 256 * 256 * 4 : 0;
    for (int i = 0; i < THUMB_BMP_CACHE; i++) tt += g_tbmps[i].hbm ? g_tbmps[i].bytes : 0;
    for (int n = 0; n < 48 && it > icap; n++) {
        int v = -1;
        for (int i = 0; i < ICON_CACHE; i++)
            if (g_icons[i].bmpBig && !g_icons[i].pending && g_icons[i].stamp <= iseen &&
                (v < 0 || g_icons[i].stamp < g_icons[v].stamp)) v = i;
        if (v < 0) break;
        IconEnt* e = &g_icons[v];
        if (e->icon) { spr_drop(e->icon); DestroyIcon(e->icon); }
        if (e->bmp32) { smooth_drop(e->bmp32); DeleteObject(e->bmp32); }
        smooth_drop(e->bmpBig);
        DeleteObject(e->bmpBig);
        memset(e, 0, sizeof *e);
        it -= 256 * 256 * 4;
    }
    for (int n = 0; n < 48 && tt > tcap; n++) {
        int v = -1;
        for (int i = 0; i < THUMB_BMP_CACHE; i++)
            if (g_tbmps[i].hbm && g_tbmps[i].bytes && !g_tbmps[i].pending && !g_tbmps[i].queued &&
                g_tbmps[i].stamp <= tseen && (v < 0 || g_tbmps[i].stamp < g_tbmps[v].stamp)) v = i;
        if (v < 0) break;
        ThumbBmp* t = &g_tbmps[v];
        tt -= t->bytes;
        smooth_drop(t->hbm);
        DeleteObject(t->hbm);
        memset(t, 0, sizeof *t);
    }
}

// Once per turn of the main loop.
static void care_tick(void) {
    static DWORD next = 0, hid = 0, deep_till = 0;
    static unsigned iseen = 0, tseen = 0, frame = 0;
    DWORD now = GetTickCount();
    g_care_beat = now;
    if (!g_care_ui && g_app.hwnd) {
        g_care_base = (char*)((NT_TIB*)NtCurrentTeb())->StackBase;
        char dir[1024];
        if (ct_app_dir(dir, sizeof dir)) snprintf(g_care_log, sizeof g_care_log, "%s\\hang.log", dir);
        if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(),
                            &g_care_ui, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
            HANDLE t = CreateThread(NULL, 64 * 1024, care_thread, (void*)g_app.hwnd, 0, NULL);
            if (t) CloseHandle(t);
        }
    }
    if ((int)(now - next) < 0) return;
    next = now + 2000;
    video_play_rest();
    if (InterlockedExchange(&g_care_hung, 0)) deep_till = now + 20000;
    bool gone = platform_window_minimized() || g_bg_hidden;
    if (!gone) hid = 0;
    else if (!hid) hid = now | 1;
    MEMORYSTATUSEX ms;
    ms.dwLength = sizeof ms;
    bool low = GlobalMemoryStatusEx(&ms) && ms.dwMemoryLoad >= 92;
    bool away = hid && now - hid > 60000;
    bool deep = low || away || (int)(deep_till - now) > 0;
    // "drawn lately" needs frames in between, unless the window is hidden
    if (away) { iseen = g_icon_stamp; tseen = g_tbmp_stamp; }
    if (away || g_app.frame - frame >= 2)
        care_trim(deep ? 16u << 20 : 64u << 20, deep ? 24u << 20 : 96u << 20, iseen, tseen);
    if (g_app.frame - frame >= 2) {
        iseen = g_icon_stamp;
        tseen = g_tbmp_stamp;
        frame = g_app.frame;
    }
}
