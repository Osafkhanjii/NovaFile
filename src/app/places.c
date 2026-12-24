// places.c - the Recycle Bin and Network as folders INSIDE NovaFile.
// (#included by main.c)
//
// Neither is a folder on a disk: "Recycle Bin", "Network" and "\\COMPUTER"
// are lists built by a worker thread.  Opening one never waits: it shows the
// last known list at once (kept in memory and in %LOCALAPPDATA%\NovaFile) and
// the worker's fresh list replaces it when it differs.

// ---- one list = one slot ----
enum { VL_BIN = 0, VL_NET = 1, VL_SRV = 2, VL_N = 6 };
typedef struct {
    char path[300];
    DirEntry* e;  size_t n;            // what panes get a copy of (UI thread)
    DirEntry* ne; size_t nn;           // the worker's result
    volatile LONG state;               // 0 idle, 1 running, 2 finished
    DWORD at;                          // when the last run ended
    bool have, again, show;            // show: panes must be re-read
    DWORD err;                         // server: why its list is empty
    bool ask;                          // server: may ask for a sign-in
    HANDLE th;
} VList;
static VList g_vl[VL_N];
static volatile LONG g_bin_read = 0, g_bin_total = 0;   // progress

// ---- Recycle Bin records ----
typedef struct {
    char* r;                           // X:\$Recycle.Bin\<SID>\$Rxxxx
    char* orig;                        // where it was deleted from
    unsigned long long size, t, wt;    // t = deleted at, wt = record's time
    bool dir, gone;
} BinRec;
static BinRec *g_bin = NULL, *g_bin_new = NULL;
static int g_bin_n = 0, g_bin_new_n = 0;
static bool g_bin_loaded = false;

static int bin_cmp(const void* a, const void* b) {
    return _stricmp(((const BinRec*)a)->r, ((const BinRec*)b)->r);
}
static BinRec* bin_find(const char* r) {
    BinRec k = {.r = (char*)r};
    return g_bin_n ? (BinRec*)bsearch(&k, g_bin, (size_t)g_bin_n, sizeof k, bin_cmp) : NULL;
}
static void bin_free(BinRec* b, int n) {
    for (int i = 0; i < n; i++) { free(b[i].r); free(b[i].orig); }
    free(b);
}
static bool vl_file(const char* name, char* out, size_t cap) {
    char d[600];
    if (g_st_running || !ct_app_dir(d, sizeof d)) return false;
    return snprintf(out, cap, "%s\\%s", d, name) < (int)cap;
}
// "...\$Rabc.png" -> "...\$Iabc.png": the record that belongs to an item.
static bool bin_record_path(const char* r, char* out, size_t cap) {
    if (!in_bin(r)) return false;
    snprintf(out, cap, "%s", r);
    char* s = strrchr(out, '\\');
    if (!s || s[1] != '$' || (s[2] != 'R' && s[2] != 'r')) return false;
    s[2] = 'I';
    return true;
}

static void bin_save(const BinRec* b, int n) {
    char p[700], tmp[710];
    if (!vl_file("bin.txt", p, sizeof p)) return;
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    FILE* f = fopen(tmp, "wb");
    if (!f) return;
    for (int i = 0; i < n; i++)
        fprintf(f, "%s\t%I64u\t%I64u\t%I64u\t%d\t%s\n", b[i].r, b[i].wt, b[i].t,
                b[i].size, (int)b[i].dir, b[i].orig);
    if (fclose(f) == 0) MoveFileExA(tmp, p, MOVEFILE_REPLACE_EXISTING);
}
static void bin_load(void) {
    if (g_bin_loaded) return;
    g_bin_loaded = true;
    char p[700];
    static char line[2600];
    if (!vl_file("bin.txt", p, sizeof p)) return;
    FILE* f = fopen(p, "rb");
    if (!f) return;
    int cap = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        char* c[6];
        int k = 0;
        c[k++] = line;
        for (char* q = line; *q && k < 6; q++) if (*q == '\t') { *q = '\0'; c[k++] = q + 1; }
        if (k < 6 || !in_bin(c[0]) || !c[5][0]) continue;
        if (g_bin_n == cap) {
            cap = cap ? cap * 2 : 256;
            BinRec* g = (BinRec*)realloc(g_bin, sizeof *g * (size_t)cap);
            if (!g) break;
            g_bin = g;
        }
        BinRec* b = &g_bin[g_bin_n];
        memset(b, 0, sizeof *b);
        b->r = _strdup(c[0]);
        b->orig = _strdup(c[5]);
        b->wt = strtoull(c[1], NULL, 10);
        b->t = strtoull(c[2], NULL, 10);
        b->size = strtoull(c[3], NULL, 10);
        b->dir = c[4][0] == '1';
        if (!b->r || !b->orig) { free(b->r); free(b->orig); break; }
        g_bin_n++;
    }
    fclose(f);
    qsort(g_bin, (size_t)g_bin_n, sizeof *g_bin, bin_cmp);
}

static bool bin_sid(char* out, int cap) {
    HANDLE tok = NULL;
    bool ok = false;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    union { TOKEN_USER tu; BYTE b[512]; } ub;
    DWORD got = 0;
    LPWSTR w = NULL;
    if (GetTokenInformation(tok, TokenUser, &ub, sizeof ub, &got) &&
        ConvertSidToStringSidW(ub.tu.User.Sid, &w)) {
        ok = WideCharToMultiByte(CP_ACP, 0, w, -1, out, cap, NULL, NULL) > 0;
        LocalFree(w);
    }
    CloseHandle(tok);
    return ok;
}
// Read one "$I" record (see fs_unrecycle_many for its layout).
static bool bin_read(BinRec* b) {
    char ip[1100];
    if (!bin_record_path(b->r, ip, sizeof ip)) return false;
    HANDLE f = CreateFileA(ip, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    BYTE rec[24 + 4 + 2 * 1024 + 2];
    DWORD rd = 0;
    ReadFile(f, rec, sizeof rec - 2, &rd, NULL);
    CloseHandle(f);
    if (rd < 30) return false;
    rec[rd] = rec[rd + 1] = 0;
    unsigned long long ver;
    memcpy(&ver, rec, 8);
    memcpy(&b->size, rec + 8, 8);
    memcpy(&b->t, rec + 16, 8);
    wchar_t w[1024];
    const BYTE* pp = ver >= 2 ? rec + 28 : rec + 24;
    size_t room = (size_t)(rec + rd - pp) / 2;
    if (room > 1023) room = 1023;
    memcpy(w, pp, room * 2);
    w[room] = 0;
    char o[1024];
    if (!w[0] || WideCharToMultiByte(CP_ACP, 0, w, -1, o, sizeof o, NULL, NULL) <= 0 ||
        strpbrk(o, "\t\r\n")) return false;
    b->orig = _strdup(o);
    return b->orig != NULL;
}
typedef struct { BinRec* b; int n; volatile LONG next; } BinRead;
static DWORD WINAPI bin_read_worker(LPVOID arg) {
    BinRead* j = (BinRead*)arg;
    for (;;) {
        int i = (int)InterlockedIncrement(&j->next) - 1;
        if (i >= j->n) return 0;
        if (j->b[i].orig) continue;
        bin_read(&j->b[i]);
        if (InterlockedIncrement(&g_bin_read) % 25 == 0) platform_wake();
    }
}
static int bin_name_cmp(const void* a, const void* b) {
    return _stricmp(*(char* const*)a, *(char* const*)b);
}
// Worker: list the bin of every drive.  Only records never seen before are
// opened - the first look at a big bin on a slow disk takes seconds, every
// later one a few milliseconds.
static void bin_scan(void) {
    char sid[256];
    BinRec* v = NULL;
    int n = 0, cap = 0, fresh = 0;
    g_bin_read = g_bin_total = 0;
    DWORD drives = bin_sid(sid, sizeof sid) ? GetLogicalDrives() : 0;
    for (int d = 0; d < 26; d++) {
        char root[4] = {(char)('A' + d), ':', '\\', 0}, dir[400], pat[410];
        if (!(drives & (1u << d))) continue;
        UINT ty = GetDriveTypeA(root);
        if (ty != DRIVE_FIXED && ty != DRIVE_REMOVABLE) continue;
        snprintf(dir, sizeof dir, "%s$Recycle.Bin\\%s", root, sid);
        snprintf(pat, sizeof pat, "%s\\$*", dir);
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileExA(pat, FindExInfoBasic, &fd, FindExSearchNameMatch,
                                    NULL, 2 /* LARGE_FETCH */);
        if (h == INVALID_HANDLE_VALUE) continue;
        char** items = NULL;           // the "$I" names: an item needs one
        int in = 0, ic = 0, from = n;
        do {
            const char* nm = fd.cFileName;
            bool dir_e = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (nm[1] == 'I' && !dir_e) {
                if (in == ic) {
                    ic = ic ? ic * 2 : 256;
                    char** g = (char**)realloc(items, sizeof *g * (size_t)ic);
                    if (!g) break;
                    items = g;
                }
                char keyed[MAX_PATH + 30];     // name + its time
                snprintf(keyed, sizeof keyed, "%s\t%llu", nm + 2,
                         ((unsigned long long)fd.ftLastWriteTime.dwHighDateTime << 32) |
                             fd.ftLastWriteTime.dwLowDateTime);
                if ((items[in] = _strdup(keyed))) in++;
            } else if (nm[1] == 'R') {
                if (n == cap) {
                    cap = cap ? cap * 2 : 256;
                    BinRec* g = (BinRec*)realloc(v, sizeof *g * (size_t)cap);
                    if (!g) break;
                    v = g;
                }
                char full[800];
                snprintf(full, sizeof full, "%s\\%s", dir, nm);
                memset(&v[n], 0, sizeof v[n]);
                v[n].dir = dir_e;
                if ((v[n].r = _strdup(full))) n++;
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
        for (int i = 0; i < in; i++) *strchr(items[i], '\t') = '\0';
        if (in) qsort(items, (size_t)in, sizeof *items, bin_name_cmp);
        size_t dl = strlen(dir) + 3;           // "\$R"
        int k = from;
        for (int i = from; i < n; i++) {
            char* key = v[i].r + dl;
            char** hit = in ? (char**)bsearch(&key, items, (size_t)in, sizeof *items,
                                              bin_name_cmp) : NULL;
            if (!hit) { free(v[i].r); continue; }     // no record: not listed
            v[i].wt = strtoull(*hit + strlen(*hit) + 1, NULL, 10);
            const BinRec* old = bin_find(v[i].r);     // known since last time?
            if (old && old->wt == v[i].wt) {
                v[i].orig = _strdup(old->orig);
                v[i].size = old->size;
                v[i].t = old->t;
            } else {
                fresh++;
            }
            v[k++] = v[i];
        }
        n = k;
        for (int i = 0; i < in; i++) free(items[i]);
        free(items);
    }
    if (fresh) {
        InterlockedExchange(&g_bin_total, fresh);
        BinRead j = {v, n, 0};
        HANDLE th[4];
        int tn = 0;
        for (int i = 0; fresh > 16 && i < 4; i++)
            if ((th[tn] = CreateThread(NULL, 0, bin_read_worker, &j, 0, NULL))) tn++;
        bin_read_worker(&j);
        for (int i = 0; i < tn; i++) { WaitForSingleObject(th[i], INFINITE); CloseHandle(th[i]); }
    }
    int k = 0;
    for (int i = 0; i < n; i++) {
        if (v[i].orig) v[k++] = v[i];
        else free(v[i].r);
    }
    if (k) qsort(v, (size_t)k, sizeof *v, bin_cmp);
    if (fresh || k != g_bin_n) bin_save(v, k);
    g_bin_new = v;
    g_bin_new_n = k;
}

// ---- rows ----
static void vl_row(DirEntry* e, const char* name, const char* path, bool dir) {
    memset(e, 0, sizeof *e);
    snprintf(e->name, sizeof e->name, "%s", name);
    snprintf(e->path, sizeof e->path, "%s", path);
    e->is_directory = dir;
    e->attributes = dir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    e->icon_idx = e->tbmp_idx = e->ct_tbmp_idx = -1;
}
static void bin_rows(void) {                   // g_bin -> the slot's rows
    VList* s = &g_vl[VL_BIN];
    DirEntry* e = (DirEntry*)malloc(sizeof *e * (size_t)(g_bin_n + 1));
    if (!e) return;
    size_t n = 0;
    for (int i = 0; i < g_bin_n; i++) {
        if (g_bin[i].gone) continue;
        vl_row(&e[n], path_name(g_bin[i].orig), g_bin[i].r, g_bin[i].dir);
        e[n].size = g_bin[i].size;
        e[n++].modified = g_bin[i].t;          // "Deleted"
    }
    free(s->e);
    s->e = e;
    s->n = n;
}

// ---- Network: computers ----
typedef struct { char v[64][80]; int n; } NetNames;
static NetNames g_net_seen;                    // UI thread fills, worker copies
static void net_add(NetNames* l, const char* p) {      // from "\\NAME\..."
    char nm[80];
    if (!p || p[0] != '\\' || p[1] != '\\' || p[2] == '?' || p[2] == '.') return;
    size_t k = strcspn(p + 2, "\\/@");
    if (k == 0 || k >= sizeof nm) return;
    memcpy(nm, p + 2, k);
    nm[k] = '\0';
    for (int i = 0; i < l->n; i++) if (_stricmp(l->v[i], nm) == 0) return;
    if (l->n < 64) strcpy(l->v[l->n++], nm);
}
static void net_load(void) {
    static bool done;
    if (done) return;
    done = true;
    char p[700], line[200], u[210];
    FILE* f = vl_file("network.txt", p, sizeof p) ? fopen(p, "rb") : NULL;
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        snprintf(u, sizeof u, "\\\\%s", line);
        net_add(&g_net_seen, u);
    }
    fclose(f);
}
static void net_save(const NetNames* l) {
    char p[700];
    FILE* f = vl_file("network.txt", p, sizeof p) ? fopen(p, "wb") : NULL;
    if (!f) return;
    for (int i = 0; i < l->n; i++) fprintf(f, "%s\n", l->v[i]);
    fclose(f);
}
static void net_known(void) {                  // computers NovaFile already met
    net_load();
    char me[80] = "\\\\";
    DWORD k = sizeof me - 2;
    if (GetComputerNameA(me + 2, &k)) net_add(&g_net_seen, me);
    char exe[MAX_PATH];                        // NovaFile may run from a share
    if (GetModuleFileNameA(NULL, exe, sizeof exe)) net_add(&g_net_seen, exe);
    for (int i = 0; i < g_recent_n; i++) net_add(&g_net_seen, g_recents[i]);
    for (int i = 0; i < g_bookmark_n; i++) net_add(&g_net_seen, g_bookmarks[i]);
    for (int i = 0; i < g_app.history_count; i++) net_add(&g_net_seen, g_app.history[i]);
    for (int i = 0; i < g_qa_n; i++) net_add(&g_net_seen, g_qa[i].path);
}
static void net_rows(const NetNames* l, DirEntry** out, size_t* on) {
    DirEntry* e = (DirEntry*)malloc(sizeof *e * (size_t)(l->n + 1));
    *on = 0;
    *out = e;
    if (!e) return;
    for (int i = 0; i < l->n; i++) {
        char p[100];
        snprintf(p, sizeof p, "\\\\%s", l->v[i]);
        vl_row(&e[(*on)++], l->v[i], p, true);
    }
}
static NetNames g_net_job;
static void net_scan(void) {
    HMODULE m = LoadLibraryA("mpr.dll");       // sessions and mapped drives
    typedef DWORD (WINAPI *OpenFn)(DWORD, DWORD, DWORD, LPNETRESOURCEA, LPHANDLE);
    typedef DWORD (WINAPI *EnumFn)(HANDLE, LPDWORD, LPVOID, LPDWORD);
    typedef DWORD (WINAPI *CloseFn)(HANDLE);
    OpenFn op = m ? (OpenFn)(void*)GetProcAddress(m, "WNetOpenEnumA") : NULL;
    EnumFn en = m ? (EnumFn)(void*)GetProcAddress(m, "WNetEnumResourceA") : NULL;
    CloseFn cl = m ? (CloseFn)(void*)GetProcAddress(m, "WNetCloseEnum") : NULL;
    static const DWORD scope[2] = {RESOURCE_CONNECTED, RESOURCE_REMEMBERED};
    for (int i = 0; op && en && cl && i < 2; i++) {
        HANDLE h;
        if (op(scope[i], RESOURCETYPE_ANY, 0, NULL, &h) != NO_ERROR) continue;
        static NETRESOURCEA buf[512];
        for (;;) {
            DWORD c = (DWORD)-1, sz = sizeof buf;
            if (en(h, &c, buf, &sz) != NO_ERROR || c == 0) break;
            for (DWORD k = 0; k < c; k++) net_add(&g_net_job, buf[k].lpRemoteName);
        }
        cl(h);
    }
    if (!g_st_running) {                       // what Windows finds (~2 s)
        static char found[64][300];
        int n = shell_net_computers(found, 64);
        for (int i = 0; i < n; i++) net_add(&g_net_job, found[i]);
        net_save(&g_net_job);
    }
}

// ---- Network: the shared folders of one computer ----
typedef struct { LPWSTR name; DWORD type; LPWSTR remark; } VlShare;    // SHARE_INFO_1
static void srv_scan(VList* s) {
    typedef DWORD (WINAPI *EnumFn)(LPWSTR, DWORD, LPBYTE*, DWORD, LPDWORD, LPDWORD, LPDWORD);
    typedef DWORD (WINAPI *FreeFn)(LPVOID);
    typedef DWORD (WINAPI *AddFn)(HWND, LPNETRESOURCEW, LPCWSTR, LPCWSTR, DWORD);
    HMODULE m = LoadLibraryA("netapi32.dll");
    EnumFn en = m ? (EnumFn)(void*)GetProcAddress(m, "NetShareEnum") : NULL;
    FreeFn fr = m ? (FreeFn)(void*)GetProcAddress(m, "NetApiBufferFree") : NULL;
    s->ne = NULL;
    s->nn = 0;
    s->err = ERROR_NOT_SUPPORTED;
    wchar_t w[300], ipc[310];
    if (!en || !fr || MultiByteToWideChar(CP_ACP, 0, s->path, -1, w, 300) <= 0) return;
    LPBYTE buf = NULL;
    DWORD got = 0, total = 0, r = en(w, 1, &buf, (DWORD)-1, &got, &total, NULL);
    if (s->ask && (r == ERROR_ACCESS_DENIED || r == ERROR_LOGON_FAILURE ||
                   r == ERROR_INVALID_PASSWORD || r == ERROR_NO_SUCH_LOGON_SESSION ||
                   r == ERROR_ACCOUNT_RESTRICTION)) {
        // the computer wants a name and password: Windows' own dialog
        HMODULE mp = LoadLibraryA("mpr.dll");
        AddFn add = mp ? (AddFn)(void*)GetProcAddress(mp, "WNetAddConnection3W") : NULL;
        _snwprintf(ipc, 310, L"%ls\\IPC$", w);
        ipc[309] = 0;
        NETRESOURCEW nr;
        memset(&nr, 0, sizeof nr);
        nr.dwType = RESOURCETYPE_ANY;
        nr.lpRemoteName = ipc;
        if (add && add((HWND)g_app.hwnd, &nr, NULL, NULL,
                       CONNECT_INTERACTIVE | CONNECT_PROMPT) == NO_ERROR)
            r = en(w, 1, &buf, (DWORD)-1, &got, &total, NULL);
    }
    s->err = r;
    if (r != NO_ERROR || !buf) return;
    const VlShare* v = (const VlShare*)buf;
    s->ne = (DirEntry*)malloc(sizeof(DirEntry) * (size_t)(got + 1));
    for (DWORD i = 0; s->ne && i < got; i++) {
        char nm[256], p[600];
        if (v[i].type != 0) continue;          // folders only: no printers, no C$
        if (WideCharToMultiByte(CP_ACP, 0, v[i].name, -1, nm, sizeof nm, NULL, NULL) <= 0 ||
            (nm[0] && nm[strlen(nm) - 1] == '$')) continue;
        snprintf(p, sizeof p, "%s\\%s", s->path, nm);
        vl_row(&s->ne[s->nn++], nm, p, true);
    }
    fr(buf);
}

// ---- running and landing ----
static DWORD WINAPI vl_worker(LPVOID arg) {
    VList* s = (VList*)arg;
    int k = (int)(s - g_vl);
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (k == VL_BIN) bin_scan();
    else if (k == VL_NET) net_scan();
    else srv_scan(s);
    if (SUCCEEDED(hr)) CoUninitialize();
    InterlockedExchange(&s->state, 2);
    platform_wake();
    return 0;
}
static bool vl_differs(const DirEntry* a, size_t an, const DirEntry* b, size_t bn) {
    if (an != bn) return true;
    for (size_t i = 0; i < an; i++)
        if (strcmp(a[i].path, b[i].path) || strcmp(a[i].name, b[i].name) ||
            a[i].modified != b[i].modified) return true;
    return false;
}
static void vl_land(VList* s) {                // UI thread, state == 2
    if (s->th) { WaitForSingleObject(s->th, INFINITE); CloseHandle(s->th); s->th = NULL; }
    int k = (int)(s - g_vl);
    DirEntry* old = s->e;
    size_t old_n = s->n;
    if (k == VL_BIN && s->again && s->have) {  // already out of date: the next one
        bin_free(g_bin_new, g_bin_new_n);
        g_bin_new = NULL;
        g_bin_new_n = 0;
        InterlockedExchange(&s->state, 0);
        return;
    }
    if (k == VL_BIN) {
        bin_free(g_bin, g_bin_n);
        g_bin = g_bin_new;
        g_bin_n = g_bin_new_n;
        g_bin_new = NULL;
        g_bin_new_n = 0;
        s->e = NULL;
        s->n = 0;
        bin_rows();
    } else {
        if (k == VL_NET) {
            g_net_seen = g_net_job;
            net_rows(&g_net_seen, &s->ne, &s->nn);
        } else if (s->err == NO_ERROR) {
            net_add(&g_net_seen, s->path);     // it answers: remember it
        }
        s->e = s->ne;
        s->n = s->nn;
        s->ne = NULL;
        s->nn = 0;
    }
    s->show = !s->have || s->n == 0 || vl_differs(old, old_n, s->e, s->n);
    free(old);
    s->have = true;
    s->at = GetTickCount();
    InterlockedExchange(&s->state, 0);
}
static void vl_start(VList* s) {
    if (s->state != 0) { s->again = true; return; }
    s->again = false;
    if (s == &g_vl[VL_NET]) { net_known(); g_net_job = g_net_seen; }
    InterlockedExchange(&s->state, 1);
    if (!g_st_running) s->th = CreateThread(NULL, 0, vl_worker, s, 0, NULL);
    if (!s->th) { vl_worker(s); vl_land(s); }  // selftest: at once
}
static VList* vl_slot(const char* path, bool make) {
    if (is_bin(path)) return &g_vl[VL_BIN];
    if (is_net(path)) return &g_vl[VL_NET];
    VList* best = NULL;
    for (int i = VL_SRV; i < VL_N; i++) {
        if (_stricmp(g_vl[i].path, path) == 0) return &g_vl[i];
        if (g_vl[i].state == 0 && (!best || g_vl[i].at < best->at)) best = &g_vl[i];
    }
    if (!make || !best) return NULL;
    free(best->e);
    memset(best, 0, sizeof *best);
    snprintf(best->path, sizeof best->path, "%s", path);
    return best;
}
// load_dir()'s source for these places: a copy of what is known right now.
static DirEntry* virt_entries(const char* path, size_t* count) {
    *count = 0;
    VList* s = vl_slot(path, true);
    if (!s) return NULL;
    if (!s->have && !s->e) {
        if (s == &g_vl[VL_BIN]) { bin_load(); bin_rows(); }
        if (s == &g_vl[VL_NET]) { net_known(); net_rows(&g_net_seen, &s->e, &s->n); }
    }
    if (s->state == 0 && (!s->have || GetTickCount() - s->at > 2500)) {
        s->ask = !s->have || s->err == ERROR_ACCESS_DENIED || s->err == ERROR_LOGON_FAILURE;
        vl_start(s);
    }
    DirEntry* e = (DirEntry*)malloc(sizeof *e * (s->n + 1));
    if (!e) return NULL;
    if (s->n) memcpy(e, s->e, sizeof *e * s->n);
    *count = s->n;
    return e;
}
static void fw_reload_bg(Pane* p, const char* path);
static bool paste_view_quiet(void);
static void virt_pump(void) {
    static DWORD born;
    if (g_st_running || g_smoke) return;
    if (!born) born = GetTickCount() | 1;
    // once, a little after the start: so the first click is instant too
    if (born != 1 && GetTickCount() - born > 4000) {
        born = 1;
        if (!g_vl[VL_BIN].have && g_vl[VL_BIN].state == 0) {
            bin_load();
            vl_start(&g_vl[VL_BIN]);
            if (g_vl[VL_BIN].th) SetThreadPriority(g_vl[VL_BIN].th, THREAD_PRIORITY_LOWEST);
        }
    }
    for (int i = 0; i < VL_N; i++) {
        VList* s = &g_vl[i];
        if (InterlockedCompareExchange(&s->state, 0, 0) == 2) {
            vl_land(s);
            if (s->again) vl_start(s);
        }
        if (!s->show) continue;
        const char* p = i == VL_BIN ? BIN_PATH : i == VL_NET ? NET_PATH : s->path;
        bool mine = _stricmp(g_app.current_path, p) == 0;
        if (mine && (!paste_view_quiet() || g_ctx_open || g_xm_open || del_busy()))
            continue;                          // not under the user's hands
        s->show = false;
        for (int t = 0; t < g_ws_n; t++)
            fw_reload_bg(t == g_ws_cur ? g_pane_root : ws_root(t), p);
        if (mine) folder_refresh_keep();
    }
}
// The line shown while such a list has no rows (NULL = not one of them).
static const char* virt_empty_text(const char* path) {
    static char t[120];
    if (!is_virt(path)) return NULL;
    VList* s = vl_slot(path, false);
    bool run = s && s->state != 0;
    if (is_bin(path)) {
        if (!run) return "The Recycle Bin is empty";
        if (g_bin_total > 0) {
            snprintf(t, sizeof t, "Reading the Recycle Bin for the first time... %ld of %ld",
                     (long)g_bin_read, (long)g_bin_total);
            return t;
        }
        return "Reading the Recycle Bin...";
    }
    if (is_net(path)) return run ? "Looking for computers..." : "No computers found";
    if (run) return "Connecting...";
    if (!s || s->err == NO_ERROR) return "This computer shares no folders";
    if (s->err == ERROR_ACCESS_DENIED || s->err == ERROR_LOGON_FAILURE)
        return "This computer did not let you in - check the name and password";
    return "Cannot reach this computer - is it on?";
}
static const char* bin_orig(const char* r) {
    const BinRec* b = bin_find(r);
    return b ? b->orig : NULL;
}

// ---- Recycle Bin actions ----
static void bin_changed(const char* r) {       // desktop icon and Explorer
    wchar_t w[1024];
    char d[1024];
    snprintf(d, sizeof d, "%s", r);
    char* c = strrchr(d, '\\');
    if (c) *c = '\0';
    if (MultiByteToWideChar(CP_ACP, 0, d, -1, w, 1024) > 0)
        SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW, w, NULL);
}
static void bin_mark_gone(const char* r) {
    BinRec* b = bin_find(r);
    if (b && GetFileAttributesA(r) == INVALID_FILE_ATTRIBUTES) b->gone = true;
}
static void bin_relist(void) {                 // rows at once, truth right after
    bin_load();
    bin_rows();
    vl_start(&g_vl[VL_BIN]);
    if (is_bin(g_app.current_path)) folder_refresh_keep();
}
static bool bin_mkdirs(const char* dir) {
    if (dir_exists(dir)) return true;
    char p[1024];
    snprintf(p, sizeof p, "%s", dir);
    for (char* c = p + 3; ; c++) {
        if (*c != '\\' && *c) continue;
        char k = *c;
        *c = '\0';
        CreateDirectoryA(p, NULL);
        *c = k;
        if (!k) break;
    }
    return dir_exists(dir);
}
// Put one item back where it was deleted from.  A name that is in use there
// now is never overwritten: the item comes back as "name (2)".
static bool bin_restore_one(const char* r, char* err, size_t en) {
    const BinRec* b = bin_find(r);
    char dst[1100], dir[1024], rec[1100];
    if (!b) { snprintf(err, en, "This item is no longer in the Recycle Bin"); return false; }
    snprintf(dir, sizeof dir, "%s", b->orig);
    char* cut = strrchr(dir, '\\');
    if (!cut || dir[1] != ':' || dir[2] != '\\') {
        snprintf(err, en, "Could not restore \"%s\"", path_name(b->orig));
        return false;
    }
    if (cut == dir + 2) cut[1] = '\0';         // straight in "C:\"
    else *cut = '\0';
    if (!bin_mkdirs(dir) ||
        !fs_unique_dst(dir, path_name(b->orig), b->dir, false, dst, sizeof dst) ||
        !MoveFileExA(r, dst, 0)) {
        snprintf(err, en, "Could not restore \"%s\"", path_name(b->orig));
        return false;
    }
    if (bin_record_path(r, rec, sizeof rec)) DeleteFileA(rec);
    bin_changed(r);
    bin_mark_gone(r);
    return true;
}
static void bin_restore(void) {
    int n = 0, done = 0;
    char err[300] = "", where[1024] = "";
    char** ps = sel_paths(&n);
    for (int i = 0; i < n; i++) {
        const char* o = bin_orig(ps[i]);
        if (o) snprintf(where, sizeof where, "%s", o);
        if (bin_restore_one(ps[i], err, sizeof err)) done++;
    }
    sel_paths_free(ps, n);
    if (n <= 0) return;
    bin_relist();
    if (err[0]) set_status("%s", err);
    else if (done == 1) set_status("Restored: %s", where);
    else set_status("Restored %d items", done);
}
static void bin_empty_confirm(void) {
    if (g_vl[VL_BIN].n == 0) { set_status("The Recycle Bin is empty"); return; }
    for (int i = 0; i < g_del_n; i++) free(g_del_paths[i]);
    free(g_del_paths);
    g_del_paths = (char**)calloc(1, sizeof(char*));
    g_del_n = g_del_paths ? 1 : 0;             // (one stand-in: "the bin")
    if (!g_del_n) return;
    g_del_paths[0] = _strdup(BIN_PATH);
    g_del_permanent = g_del_empty = true;
    g_app.menu_open = false;
    g_confirm_kind = CONFIRM_DELETE;
    g_modal_click_latch = true;
}
static void bin_all_gone(void) {
    for (int i = 0; i < g_bin_n; i++) bin_mark_gone(g_bin[i].r);
}

// Their right-click menus (the shell's own would act on the hidden files).
static void virt_menu(bool bg) {
    g_m_n = 0;
    g_sub_open = -1;
    if (is_bin(g_app.current_path)) {
        if (!bg) {
            ctx_add("Restore", CTX_CMD_BIN_RESTORE, true);
            ctx_add("Delete forever", CTX_CMD_DELETE, true);
            ctx_add_sep();
        }
        ctx_add("Empty Recycle Bin", CTX_CMD_BIN_EMPTY, g_vl[VL_BIN].n > 0);
    } else {
        DirEntry* e = ctx_target();
        ctx_add("Open", CTX_CMD_OPEN, e != NULL);
        ctx_add("Open in New Tab", CTX_CMD_OPEN_TAB, e && g_ws_n < TAB_MAX);
        ctx_add("Open in New Pane", CTX_CMD_OPEN_PANE, e != NULL);
        ctx_add_sep();
        ctx_add("Copy path", CTX_CMD_COPY_PATH, true);
    }
    ctx_add("Refresh", CTX_CMD_REFRESH, true);
    DirEntry* pe = bg ? NULL : ctx_target();
    if (!is_server(pe ? pe->path : g_app.current_path)) {
        ctx_add_sep();
        ctx_add("Properties", CTX_CMD_PROPERTIES, true);
    }
    ctx_map_roots();
}
