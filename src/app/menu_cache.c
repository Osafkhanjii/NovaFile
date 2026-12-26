// The right-click menu, remembered.  Asking Windows for its rows takes
// 0.2 - 3 s, so the rows of the last menu of each KIND of item (a .png, a
// folder, a folder's background...) are kept with their icons: the next
// menu of that kind is there at once, complete.  Windows is still asked
// every time and its answer replaces the kept rows; a click that comes
// first is run by name on the real menu (shmsvc_invoke_named).
// Included by main.c.
#define XC_N 16
typedef struct {
    char key[300];
    char name[260];          // the item it was made for: rows such as
                             // Add to "holiday.zip" get the new name
    ShmNode* n;              // icons are copies owned by this entry
    int cnt;
    DWORD used;
} XCache;
static XCache g_xc[XC_N];
static DWORD  g_xc_tick = 0;
static char   g_xm_key[300], g_xm_name[260];   // of the menu being opened

static void xc_stem(const char* name, char* out, size_t cap) {
    snprintf(out, cap, "%s", name);
    char* dot = strrchr(out, '.');
    if (dot && dot != out) *dot = 0;
}
// What kind of menu is it?  Folders Windows treats in a special way (the
// ones in the user's own folder, drives) are remembered one by one.
static void xc_key(char** ps, int n, bool bg, bool ext, bool dir, char* key, size_t kc,
                   char* name, size_t nc) {
    const char* p = ps[0];
    char par[1024];
    snprintf(par, sizeof par, "%s", p);
    char* s = strrchr(par, '\\');
    if (s) *s = 0;
    char kind = bg ? 'B' : n > 1 ? 'M' : dir ? 'D' : 'F';
    const char* d = "";
    if (n > 1) {                                   // all of one type?
        d = get_file_extension(p);
        for (int i = 1; i < n; i++)
            if (_stricmp(get_file_extension(ps[i]), d) != 0) { d = "*"; break; }
    } else if (!bg && !dir) d = get_file_extension(p);
    else if (p[0] == ':' || strlen(p) <= 3 || !s ||
             _stricmp(par, platform_get_home_directory()) == 0) d = p;
    snprintf(key, kc, "%c%d%d%d|%s", kind, ext, is_unc(p), dir, d ? d : "");
    snprintf(name, nc, "%s", file_name_of(n > 1 ? par : p));
}

static XCache* xc_find(const char* key) {
    for (int i = 0; i < XC_N; i++)
        if (g_xc[i].n && _stricmp(g_xc[i].key, key) == 0) return &g_xc[i];
    return NULL;
}
static void xc_store(const char* key, const char* name, const ShmNode* n, int cnt) {
    if (!key[0] || cnt <= 0) return;
    ShmNode* c = (ShmNode*)malloc(sizeof *c * (size_t)cnt);
    if (!c) return;
    memcpy(c, n, sizeof *c * (size_t)cnt);
    for (int i = 0; i < cnt; i++)
        if (c[i].icon)
            c[i].icon = CopyImage((HBITMAP)c[i].icon, IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
    XCache* e = xc_find(key);
    if (!e) {
        e = &g_xc[0];                              // a free one, else the oldest
        for (int i = 1; i < XC_N && e->n; i++)
            if (!g_xc[i].n || g_xc[i].used < e->used) e = &g_xc[i];
    }
    for (int i = 0; e->n && i < e->cnt; i++)
        if (e->n[i].icon) DeleteObject((HBITMAP)e->n[i].icon);
    free(e->n);
    snprintf(e->key, sizeof e->key, "%s", key);
    snprintf(e->name, sizeof e->name, "%s", name);
    e->n = c;
    e->cnt = cnt;
    e->used = ++g_xc_tick;
}

// `text` was made for `was`: write it for `now`.
static bool xc_swap(char* text, size_t cap, const char* was, const char* now) {
    size_t l = strlen(was);
    for (char* s = l ? strstr(text, was) : NULL; s; s = strstr(s + 1, was)) {
        bool q = s > text && s[-1] == '"', to = s - text >= 3 && !strncmp(s - 3, "to ", 3);
        if (!q && !(to && l >= 4)) continue;
        char t[600];
        snprintf(t, sizeof t, "%.*s%s%s", (int)(s - text), text, now, s + l);
        snprintf(text, cap, "%s", t);
        return true;
    }
    return false;
}
// The kept rows for this kind, written for `name` (caller frees; the icons
// stay the cache's).  NULL = never seen.
static ShmNode* xc_get(const char* key, const char* name, int* cnt) {
    XCache* e = xc_find(key);
    if (!e) return NULL;
    ShmNode* c = (ShmNode*)malloc(sizeof *c * (size_t)e->cnt);
    if (!c) return NULL;
    memcpy(c, e->n, sizeof *c * (size_t)e->cnt);
    char s0[260], s1[260];
    xc_stem(e->name, s0, sizeof s0);
    xc_stem(name, s1, sizeof s1);
    for (int i = 0; i < e->cnt; i++) {
        char* t = c[i].text;
        if (!xc_swap(t, sizeof c[i].text, e->name, name) &&
            !xc_swap(t, sizeof c[i].text, s0, s1) && strchr(t, '"'))
            c[i].disabled = true;                  // a name we cannot tell yet
    }
    e->used = ++g_xc_tick;
    *cnt = e->cnt;
    return c;
}

// While nothing else goes on, learn the menus of what is on screen: the
// folder's background, a folder, one file of each type.  One at a time on
// the menu thread, each kind once.
static void xc_warm(bool may) {
    static int gen = 0, tries = 0, at = -1;
    static bool cold = true;
    static char key[300], name[260], seen[1024];
    static size_t seen_n = 0;
    static DWORD t0 = 0, rest = 0;
    DWORD now = GetTickCount();
    if (!t0) { t0 = now; rest = now + 1500; }      // let the window come up
    if (gen) {
        // a real right-click goes first; this one is asked again later.  So
        // is the very first: Windows' answer is not complete until warm.
        bool again = g_xm_open || cold;
        int v = g_xm_open ? -1 : shmsvc_version(gen);
        if (v == 2 && !cold) {
            ShmNode* n = NULL;
            int cnt = 0;
            if (shmsvc_snapshot(gen, &n, &cnt) == 2) xc_store(key, name, n, cnt);
            free(n);
        }
        if (v == 2 || v < 0 || now - t0 > 8000) {
            shmsvc_release(gen);
            gen = 0;
            if (again) at--;
            if (v == 2) cold = false;
            rest = now + (v == 2 ? 60 : again ? 700 : 3000);
        }
        return;
    }
    if (!may || g_xm_open || (int)(now - rest) < 0 || tries >= 40 || g_xc[XC_N - 1].n) return;
    if (strcmp(seen, g_app.current_path) != 0 || seen_n != g_app.view_count) {
        snprintf(seen, sizeof seen, "%s", g_app.current_path);
        seen_n = g_app.view_count;
        at = -1;
    }
    if (!seen[0] || is_virt(seen) || !g_app.entries || !g_app.view) return;
    for (; at < (int)seen_n && at < 200; at++) {
        bool dir = false;
        char* p = (char*)shell_name(g_app.current_path);
        if (at >= 0) {
            int ei = g_app.view[at];
            if (ei < 0 || (size_t)ei >= g_app.count) continue;
            p = g_app.entries[ei].path;
            dir = g_app.entries[ei].is_directory;
        }
        xc_key(&p, 1, at < 0, false, dir, key, sizeof key, name, sizeof name);
        if (xc_find(key)) continue;
        gen = shmsvc_request(&p, 1, at < 0, false);
        shmsvc_hurry(false);                       // the window comes first
        t0 = now;
        tries++;
        at++;                                      // never the same one twice
        return;
    }
}
