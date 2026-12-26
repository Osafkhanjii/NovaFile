// explorer_mode.c - "File Explorer" interface style (#included by main.c).
//
// The same app, panes, tabs, shortcuts and file operations as the NovaFile
// style; only the chrome differs: Windows 11 Explorer tabs, address row,
// command bar, navigation pane, columns, status bar and short context menu.
// g_exm is the switch (Settings row CMD_EXMODE, the pill in the tab row and
// the first-start chooser).  Not available here: per-pane name language.

// ---- glyphs: Windows' own icon font, centred in a box ----
#define EX_HOME    "::{f874310e-b6b7-47dc-bc84-b9e6b38f5903}"
#define EX_GALLERY "::{e88865ea-0e1c-4e20-9aa6-edcd0212c87c}"
#define EX_NETWORK "::{F02C1A0D-BE21-4350-88B0-7367FC96EF3C}"
static void ex_glyph(unsigned cp, RectI r, int px, Color c) {
    renderer_draw_glyph(g_app.renderer, cp, (float)(r.x + r.w / 2.0f),
                        (float)(r.y + r.h / 2.0f), px, c);
}
static void ex_text(const char* s, int x, RectI r, int px, Color c) {
    int lh = renderer_text_height(g_app.renderer, (float)px);
    text_px(s, x, r.y + (r.h - lh) / 2, px, c);
}

static bool ex_icon(int cmd, int x, int y, int s, Color c) {
    unsigned g = 0;
    switch (cmd) {
    case CTX_CMD_OPEN: case CTX_CMD_SIDE_OPEN:           g = 0xE838; break;
    case CTX_CMD_OPEN_TAB: case CTX_CMD_SIDE_OPEN_TAB:   g = 0xE8A7; break;
    case CTX_CMD_OPEN_PANE: case CTX_CMD_SIDE_OPEN_PANE:
    case CTX_CMD_EX_SPLIT:                               g = 0xE89F; break;
    case CTX_CMD_CUT:                                    g = 0xE8C6; break;
    case CTX_CMD_COPY: case CTX_CMD_COPY_PATH:           g = 0xE8C8; break;
    case CTX_CMD_PASTE: case CTX_CMD_PASTE_SHORTCUT:     g = 0xE77F; break;
    case CTX_CMD_RENAME: case CTX_CMD_TAB_RENAME:        g = 0xE8AC; break;
    case CTX_CMD_DELETE:                                 g = 0xE74D; break;
    case CTX_CMD_BOOKMARK: case CTX_CMD_SIDE_PIN:        g = 0xE718; break;
    case CTX_CMD_EX_STAR: case CTX_CMD_SIDE_STAR:        g = 0xE734; break;
    case CTX_CMD_PROPERTIES:                             g = 0xE90F; break;
    case CTX_CMD_SHELL_MENU:                             g = 0xE712; break;
    case CTX_CMD_TERMINAL:                               g = 0xE756; break;
    case CTX_CMD_REFRESH:                                g = 0xE72C; break;
    case CTX_CMD_NEW:                                    g = 0xE710; break;
    case CTX_CMD_NEW_FOLDER:                             g = 0xE8F4; break;
    case CTX_CMD_NEW_TEXT:                               g = 0xE8A5; break;
    case CTX_CMD_SORT_BY:                                g = 0xE8CB; break;
    case CTX_CMD_VIEW: case CTX_CMD_VIEW_DETAILS:        g = 0xE8FD; break;
    case CTX_CMD_VIEW_XL: case CTX_CMD_VIEW_ICONS:       g = 0xE91B; break;
    case CTX_CMD_VIEW_MEDIUM: case CTX_CMD_VIEW_SMALL:   g = 0xE80A; break;
    case CTX_CMD_VIEW_LIST:                              g = 0xEA37; break;
    case CTX_CMD_EX_TILES:                               g = 0xE8A9; break;
    case CTX_CMD_BIN_RESTORE:                            g = 0xE7A7; break;
    case CTX_CMD_BIN_EMPTY:                              g = 0xE74D; break;
    case CTX_CMD_EX_MAXPANE:                             g = 0xE740; break;
    case CTX_CMD_EX_CLOSEPANE: case CTX_CMD_TAB_CLOSE:   g = 0xE711; break;
    case CTX_CMD_EX_NEWWIN: case CTX_CMD_TAB_DUP_WIN:    g = 0xE78B; break;
    case CTX_CMD_TAB_DUP: case CTX_CMD_EX_ADDRCOPY:      g = 0xE8C8; break;
    case CTX_CMD_EX_ADDREDIT:                            g = 0xE70F; break;
    case CTX_CMD_EX_PIN:                                 g = 0xE718; break;
    case CTX_CMD_EX_PASTEIN:                             g = 0xE77F; break;
    case CTX_CMD_EX_SHARE:                               g = 0xE72D; break;
    case CTX_CMD_EX_COMPRESS:                            g = 0xE8B7; break;
    case CTX_CMD_EX_ZIP: case CTX_CMD_EX_7Z: case CTX_CMD_EX_TAR:
    case CTX_CMD_EX_ZIPMORE: case CTX_CMD_TAB_CLOSE_OTHERS:
    case CTX_CMD_TAB_CLOSE_RIGHT: case CTX_CMD_TAB_SHIFT_L:
    case CTX_CMD_TAB_SHIFT_R:                            return true;   // text only
    default: return false;
    }
    ex_glyph(g, (RectI){x, y + SC(2), s, s}, SC(14), c);   // level with the label
    return true;
}
// The shadow x, y, w, h of the solid panel r: only what sticks out is drawn.
static void drop_shadow(const RectI* r, int x, int y, int w, int h, float a) {
    Color c = {0, 0, 0, a};
    int m = SC(8), l = r->x + m, rt = r->x + r->w - m, t = r->y + m, b = r->y + r->h - m;
    if (rt <= l || b <= t || l < x || t < y || rt > x + w || b > y + h) {
        fill(x, y, w, h, c);
        return;
    }
    fill(x, y, w, t - y, c);
    fill(x, b, w, y + h - b, c);
    fill(x, t, l - x, b - t, c);
    fill(rt, t, x + w - rt, b - t, c);
}
static void ex_shadow(const RectI* r) {          // soft, fading outwards
    for (int i = 6; i >= 1; i--)
        drop_shadow(r, r->x - SC(i) + SC(1), r->y - SC(i) + SC(3), r->w + SC(2 * i - 2),
              r->h + SC(2 * i - 2), 0.022f);
}

// ---- theme: follows Windows' own app theme unless the user picked one ----
static bool ex_windows_dark(void) {
    HKEY k;
    DWORD v = 1, n = sizeof v, t = 0;
    if (RegOpenKeyExA(HKEY_CURRENT_USER,
                      "Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_READ, &k) != ERROR_SUCCESS)
        return false;
    if (RegQueryValueExA(k, "AppsUseLightTheme", NULL, &t, (BYTE*)&v, &n) !=
            ERROR_SUCCESS || t != REG_DWORD)
        v = 1;
    RegCloseKey(k);
    return v == 0;
}
static const Palette* ex_palette(void) {
    bool dark = g_ex_theme == 1 || (g_ex_theme == 0 && ex_windows_dark());
    return dark ? &PAL_EX_DARK : &PAL_EX_LIGHT;
}
static void ex_theme_tick(void) {          // Windows theme changed meanwhile?
    ex_qa_pump();
    static DWORD last = 0;
    DWORD now = GetTickCount();
    if (g_ex_theme != 0 || now - last < 1000) return;
    last = now;
    P = ex_palette();
}
static Color ex_band(void) {               // active tab + address + commands
    return P == &PAL_EX_DARK ? (Color){0.173f, 0.173f, 0.173f, 1.0f}
                             : (Color){0.976f, 0.980f, 0.988f, 1.0f};
}

static bool g_qa_asked = false;
static void ex_resort(bool style);
// Settings row / pill / chooser all end here (opt_set -> apply).
static void ex_apply(bool on) {
    (void)on;
    pal_apply();
    g_app.menu_open = g_app.view_menu_open = false;
    g_view_menu_lang = false;
    g_ctx_open = false;
    g_addr_popup_open = g_search_popup_open = false;
    g_addr_popup_pane = g_search_popup_pane = NULL;
    g_zoom_pop_until = 0;
    if (g_side_n > 0) {                    // (not while settings first load)
        g_side_scroll = 0;
        blur_fields();
        g_qa_asked = false;                // ask Windows for its list again
        build_sidebar();
        ex_resort(true);
    }
}
static void ex_set_mode(bool on) {
    if (g_exm == on) return;
    if (g_xm_open) xm_close();
    opt_set(CMD_EXMODE, on);
    set_status(on ? "File Explorer style" : "NovaFile style");
}

// ---- layout ----
static void ex_pill_layout(Layout* L, int w, int y1, int bh) {
    L->mode_sw[0] = L->mode_sw[1] = (RectI){0, 0, 0, 0};
    if (w < SC(760)) return;               // Settings still has the switch
    int a = SC(94), b = SC(74), h = SC(24);
    int x = L->cap_min.x - SC(12) - a - b;
    int y = y1 + (bh - h) / 2;
    L->mode_sw[0] = (RectI){x, y, a, h};
    L->mode_sw[1] = (RectI){x + a, y, b, h};
}
static void ex_cmdbar_layout(Layout* L, int w) {
    int y = SC(TAB_H) + SC(NAV_H), h = L->toolbar_h - y;
    int bh = SC(34), by = y + (h - bh) / 2 - SC(1), x = SC(8);
    for (int i = 0; i < EXB_N; i++) {
        bool wide = i == EXB_NEW || i == EXB_SORT || i == EXB_VIEW || i == EXB_SPLIT;
        int bw = wide ? SC(84) : SC(38);
        if (i == EXB_CUT || i == EXB_SORT) x += SC(13);    // divider
        if (x + bw > w - SC(46)) { L->exb[i] = (RectI){0, 0, 0, 0}; continue; }
        L->exb[i] = (RectI){x, by, bw, bh};
        x += bw + SC(2);
    }
    L->menu_btn = (RectI){x, by, SC(38), bh};              // the "..." button
}

// ---- tab row ----
static void ex_draw_caps(const Layout* L, const InputState* in) {
    const RectI* caps[3] = {&L->cap_min, &L->cap_max, &L->cap_close};
    unsigned g[3] = {0xE921, platform_window_maximized() ? 0xE923 : 0xE922, 0xE8BB};
    for (int k = 0; k < 3; k++) {
        bool hv = inside(caps[k], in->x, in->y);
        if (hv) fill(caps[k]->x, caps[k]->y, caps[k]->w, caps[k]->h,
                     k == 2 ? CAP_CLOSE_HOV : P->btn_hover);
        ex_glyph(g[k], *caps[k], SC(10), k == 2 && hv ? COLOR_WHITE : P->text);
    }
}
static void ex_draw_pill(const Layout* L, const InputState* in) {
    const RectI* a = &L->mode_sw[0];
    const RectI* b = &L->mode_sw[1];
    if (a->w <= 0) return;
    Color track = g_exm ? mixc(P->toolbar, P->text, 0.10f) : P->btn;
    rrect(a->x - SC(2), a->y - SC(2), a->w + b->w + SC(4), a->h + SC(4),
          (a->h + SC(4)) / 2, track, P->border, 1.0f);
    const RectI* on = g_exm ? a : b;
    rrect(on->x, on->y, on->w, on->h, on->h / 2, P->accent, P->accent, 1.0f);
    static const char* nm[2] = {"File Explorer", "NovaFile"};
    for (int i = 0; i < 2; i++) {
        const RectI* r = &L->mode_sw[i];
        bool cur = (i == 0) == g_exm;
        int px = SC(12), tw = (int)measure_px(nm[i], px);
        Color ink = P == &PAL_EX_DARK ? COLOR_BLACK : COLOR_WHITE;
        ex_text(nm[i], r->x + (r->w - tw) / 2, *r, px,
                cur ? ink : (inside(r, in->x, in->y) ? P->text : P->dim));
    }
}
static void ex_draw_tabs(const Layout* L, const InputState* in) {
    int band_y = SC(TAB_H);
    fill(0, band_y, L->toolbar.w, L->toolbar_h - band_y, ex_band());
    hline(0, L->toolbar.w, L->toolbar_h - 1, P->border);
    int hot = tab_hit_at(L, in->x, in->y);
    for (int i = 0; i < L->tab_drawn; i++) {
        const RectI* r = &L->tab_rects[i];
        if (r->w <= 0) continue;
        bool cur = i == g_ws_cur;
        if (cur) {
            rrect(r->x, r->y, r->w, r->h, SC(8), ex_band(), ex_band(), 1.0f);
            fill(r->x, r->y + r->h / 2, r->w, band_y - r->y - r->h / 2, ex_band());
        } else if (hot == i) {
            rrect(r->x, r->y + SC(2), r->w, r->h - SC(5), SC(6),
                  mixc(P->toolbar, ex_band(), 0.6f), COLOR_BLACK, 0.0f);
        } else if (i + 1 != g_ws_cur) {
            vline(r->x + r->w + SC(1), r->y + SC(9), r->y + r->h - SC(9), P->border);
        }
        const char* tp = ws_path(i);
        if (tp[0]) draw_item_image(tp, true, r->x + SC(10), r->y + (r->h - SC(16)) / 2,
                                   SC(16), SC(16));
        char raw[128], nm[256];
        ws_title(i, raw, sizeof raw);
        fit_text(raw, nm, sizeof nm, r->w - SC(62), SC(12));
        ex_text(nm, r->x + SC(34), *r, SC(12), P->text);
        // same cross box handle_mouse() tests
        RectI xr = {r->x + r->w - SC(19), r->y + (r->h - SC(10)) / 2 - SC(3), SC(16), SC(16)};
        if (inside(&xr, in->x, in->y))
            rrect(xr.x - SC(2), xr.y - SC(2), SC(20), SC(20), SC(4), P->btn_hover,
                  COLOR_BLACK, 0.0f);
        ex_glyph(0xE711, xr, SC(10), P->text);
    }
    const RectI* n = &L->new_tab_btn;
    if (inside(n, in->x, in->y))
        rrect(n->x + SC(2), n->y + SC(3), n->w - SC(4), n->h - SC(7), SC(4),
              mixc(P->toolbar, P->text, 0.08f), COLOR_BLACK, 0.0f);
    ex_glyph(0xE710, *n, SC(12), P->text);
    ex_draw_caps(L, in);
}

// ---- command bar ----
static bool ex_enabled(int i) {
    switch (i) {
    case EXB_COPY: return g_sel_n > 0 && !is_bin(g_app.current_path) &&
                          !is_net(g_app.current_path);
    case EXB_DELETE: if (is_bin(g_app.current_path)) return g_sel_n > 0;   // fall through
    case EXB_CUT: return g_sel_n > 0 && !sel_lock();
    case EXB_RENAME: return g_sel_n == 1 && !sel_lock();
    case EXB_PASTE: return !no_create(g_app.current_path) && clip_can_paste();
    case EXB_NEW: return !no_create(g_app.current_path);
    default: return true;
    }
}
static void ex_draw_cmdbar(const Layout* L, const InputState* in) {
    static const unsigned g[EXB_N] = {0xECC8, 0xE8C6, 0xE8C8, 0xE77F, 0xE8AC, 0xE74D,
                                      0xE8CB, 0xE8FD, 0xE89F};
    static const char* nm[EXB_N] = {"New", NULL, NULL, NULL, NULL, NULL,
                                    "Sort", "View", "Split"};
    for (int i = 0; i < EXB_N; i++) {
        const RectI* r = &L->exb[i];
        if (r->w <= 0) continue;
        bool en = ex_enabled(i);
        Color c = en ? P->text : mixc(ex_band(), P->text, 0.35f);
        if (i == EXB_CUT || i == EXB_SORT)
            vline(r->x - SC(8), r->y + SC(6), r->y + r->h - SC(6), P->border);
        if (en && inside(r, in->x, in->y))
            rrect(r->x, r->y, r->w, r->h, SC(4), P->btn_hover, COLOR_BLACK, 0.0f);
        if (nm[i]) {
            ex_glyph(g[i], (RectI){r->x + SC(6), r->y, SC(20), r->h}, SC(16), c);
            ex_text(nm[i], r->x + SC(31), *r, SC(12), c);
            ex_glyph(0xE70D, (RectI){r->x + r->w - SC(18), r->y, SC(12), r->h}, SC(8),
                     en ? P->dim : c);
        } else {
            ex_glyph(g[i], *r, SC(16), c);
        }
    }
    const RectI* m = &L->menu_btn;
    if (inside(m, in->x, in->y) || g_app.menu_open)
        rrect(m->x, m->y, m->w, m->h, SC(4), P->btn_hover, COLOR_BLACK, 0.0f);
    ex_glyph(0xE712, *m, SC(16), P->text);
}

// A command-bar dropdown: the classic menu engine, anchored to the button.
static void ex_dropdown(int which, int x, int y) {
    static char h[4][48];
    g_ctx_view = -1;
    g_ctx_bg = true;
    g_ctx_tab = -1;
    g_ctx_x = x;
    g_ctx_y = y;
    g_ctx_focus = g_ctx_sub_focus = -1;
    g_m_open = -1;
    g_m_n = 0;
    g_sub_open = -1;
    if (which == EXB_NEW) {
        ctx_add("Folder", CTX_CMD_NEW_FOLDER, true);
        ctx_add("Text Document", CTX_CMD_NEW_TEXT, true);
    } else if (which == EXB_SORT) {
        ctx_add("Name", CTX_CMD_SORT_NAME, true);
        ctx_add("Date modified", CTX_CMD_SORT_DATE, true);
        ctx_add("Type", CTX_CMD_SORT_TYPE, true);
        ctx_add("Size", CTX_CMD_SORT_SIZE, true);
        ctx_add_sep();
        bool on = ex_groupable(g_app.current_path);
        ctx_add(on ? "Ungroup" : "Group by date",
                on ? CTX_CMD_GROUP_NONE : CTX_CMD_GROUP_DATE,
                !is_this_pc(g_app.current_path));
    } else if (which == EXB_VIEW) {
        ctx_add("Extra large icons", CTX_CMD_VIEW_XL, true);
        ctx_add("Large icons", CTX_CMD_VIEW_ICONS, true);
        ctx_add("Medium icons", CTX_CMD_VIEW_MEDIUM, true);
        ctx_add("Small icons", CTX_CMD_VIEW_SMALL, true);
        ctx_add("List", CTX_CMD_VIEW_LIST, true);
        ctx_add("Details", CTX_CMD_VIEW_DETAILS, true);
        if (is_this_pc(g_app.current_path)) ctx_add("Tiles", CTX_CMD_EX_TILES, true);
        ctx_add("Tree", CTX_CMD_EX_TREE, true);
        ctx_add_sep();
        snprintf(h[0], sizeof h[0], "%s", kb(CMD_SIDEBAR));
        ctx_add_h(g_opt_sidebar ? "Hide navigation pane" : "Show navigation pane",
                  CTX_CMD_EX_SIDEBAR, true, h[0]);
    } else {
        bool many = pane_count(g_pane_root) > 1;
        snprintf(h[1], sizeof h[1], "%s", kb(CMD_SPLIT));
        snprintf(h[2], sizeof h[2], "%s", kb(CMD_PANE_MAX));
        snprintf(h[3], sizeof h[3], "%s", kb(CMD_CLOSE_PANE));
        ctx_add_h("Split", CTX_CMD_EX_SPLIT, true, h[1]);
        ctx_add_h(g_pane_max ? "Restore" : "Maximize", CTX_CMD_EX_MAXPANE,
                  many, h[2]);
        ctx_add_h("Close pane", CTX_CMD_EX_CLOSEPANE, many, h[3]);
    }
    ctx_map_roots();
    g_ctx_open = g_m_n > 0;
}

// ---- "Compress to...": Windows' own tar.exe writes zip, 7z and tar ----
static struct {
    wchar_t cmd[32000];
    char out[2048], dir[1024];
    DWORD code;
} *g_zip = NULL;
static volatile LONG g_zip_state = 0;                  // 1 running, 2 done

static bool ex_tar_path(char* out, size_t cap) {
    char sys[MAX_PATH];
    if (!GetSystemDirectoryA(sys, sizeof sys)) return false;
    snprintf(out, cap, "%s\\tar.exe", sys);
    return GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES;
}
static DWORD WINAPI ex_zip_thread(void* arg) {
    (void)arg;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si);
    memset(&pi, 0, sizeof pi);
    si.cb = sizeof si;
    g_zip->code = 1;
    if (CreateProcessW(NULL, g_zip->cmd, NULL, NULL, FALSE,
                       CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, NULL, NULL, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &g_zip->code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    if (g_zip->code != 0) DeleteFileA(g_zip->out);     // our own half file
    InterlockedExchange(&g_zip_state, 2);
    platform_wake();
    return 0;
}
static void ex_compress(int fmt) {
    static const char* ext[3] = {"zip", "7z", "tar"};
    static const char* opt[3] = {"--format zip --options zip:hdrcharset=UTF-8",
                                 "--format 7zip", "--format pax"};
    char tar[MAX_PATH + 16], base[300], dir[1024] = "", cur[1024] = "";
    if (g_zip_state != 0) { set_status("Another compression is still running"); return; }
    if (!ex_tar_path(tar, sizeof tar)) { set_status("This Windows has no compress tool"); return; }
    if (!g_zip) g_zip = calloc(1, sizeof *g_zip);
    size_t cap = 31000, o = 0;
    char* cmd = malloc(cap + 4200);
    int n = 0;
    char** ps = sel_paths(&n);
    bool ok = g_zip && cmd && n > 0 && parent_path(ps[0], dir, sizeof dir) && !is_this_pc(dir);
    if (ok) {
        DWORD at = GetFileAttributesA(ps[0]);
        const char* nm = file_name_of(ps[0]);
        int bl = at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_DIRECTORY)
                     ? 0 : name_body_len(nm);
        snprintf(base, sizeof base, "%.*s", bl > 0 ? bl : (int)strlen(nm), nm);
        for (int k = 1; k < 1000; k++) {               // never over a file
            if (k == 1) snprintf(g_zip->out, sizeof g_zip->out, "%s%s%s.%s", dir,
                                 path_sep(dir), base, ext[fmt]);
            else snprintf(g_zip->out, sizeof g_zip->out, "%s%s%s (%d).%s", dir,
                          path_sep(dir), base, k, ext[fmt]);
            if (GetFileAttributesA(g_zip->out) == INVALID_FILE_ATTRIBUTES) break;
            if (k == 999) ok = false;
        }
        o = (size_t)snprintf(cmd, cap, "\"%s\" -c -f \"%s\" %s", tar, g_zip->out, opt[fmt]);
    }
    for (int i = 0; ok && i < n; i++) {
        char pd[1024];
        if (!parent_path(ps[i], pd, sizeof pd) || is_this_pc(pd) || o + 4200 > cap) {
            ok = false;
            break;
        }
        if (_stricmp(pd, cur) != 0) {                  // ("E:\." : no \" at the end)
            size_t l = strlen(pd);
            o += (size_t)snprintf(cmd + o, 1100, " -C \"%s%s\"", pd,
                                  l && pd[l - 1] == '\\' ? "." : "");
            snprintf(cur, sizeof cur, "%s", pd);
        }
        const char* nm = file_name_of(ps[i]);
        o += (size_t)snprintf(cmd + o, 1100, " \"%s%s\"",
                              nm[0] == '-' || nm[0] == '@' ? "./" : "", nm);
    }
    sel_paths_free(ps, n);
    if (ok) ok = MultiByteToWideChar(CP_ACP, 0, cmd, -1, g_zip->cmd, 32000) > 0;
    free(cmd);
    if (!ok) { set_status("These items cannot be compressed together"); return; }
    snprintf(g_zip->dir, sizeof g_zip->dir, "%s", dir);
    InterlockedExchange(&g_zip_state, 1);
    HANDLE t = CreateThread(NULL, 0, ex_zip_thread, NULL, 0, NULL);
    if (!t) { InterlockedExchange(&g_zip_state, 0); set_status("Could not compress"); return; }
    CloseHandle(t);
    set_status("Compressing to %s...", file_name_of(g_zip->out));
}
static void ex_zip_pump(void) {                        // UI thread, every frame
    if (g_zip_state != 2) return;
    InterlockedExchange(&g_zip_state, 0);
    if (g_zip->code != 0) {
        set_status("Could not compress (is a file in use?)");
        return;
    }
    if (_stricmp(g_zip->dir, g_app.current_path) == 0) {
        load_dir(g_app.current_path);
        for (size_t vi = 0; vi < g_app.view_count; vi++)
            if (_stricmp(g_app.entries[g_app.view[vi]].path, g_zip->out) == 0) {
                sel_clear();
                sel_add((int)vi);
                g_app.selected = (int)vi;
                g_scroll_to_sel = true;
                break;
            }
    }
    set_status("Created %s", file_name_of(g_zip->out));
}


static void ex_run(int cmd, const DirEntry* e) {
    switch (cmd) {
    case CTX_CMD_EX_STAR:
        if (!e) break;
        if (fav_toggle(e->path, e->is_directory))
            set_status("Added to Star: %s  (%s opens the wheel)", e->name, kb(CMD_WHEEL2));
        else
            set_status("Removed from Star: %s", e->name);
        break;
    case CTX_CMD_EX_SPLIT: pane_split_right(); break;
    case CTX_CMD_EX_CLOSEPANE: pane_close_active(); break;
    case CTX_CMD_EX_MAXPANE: pane_max_toggle(); break;
    case CTX_CMD_EX_SIDEBAR: opt_set(CMD_SIDEBAR, !g_opt_sidebar); break;
    case CTX_CMD_EX_TREE: set_view_mode(MODE_TREE, true); break;
    case CTX_CMD_EX_TILES:
        if (g_app.view_mode == MODE_TREE) set_view_mode(MODE_DETAILS, true);
        ex_view_level(-1);
        break;
    case CTX_CMD_EX_NEWWIN:
        if (e && !launch_new_window(e->path)) set_status("Cannot open a new window");
        break;
    case CTX_CMD_EX_PIN: if (e) ex_pin(e->path); break;
    case CTX_CMD_EX_PASTEIN: {                         // into the folder itself
        if (!e) break;
        clip_sync_system();
        if (!clip_has()) { set_status("Clipboard is empty"); break; }
        bool mv = g_clip.mode == CLIP_CUT;
        if (paste_start(g_clip.paths, g_clip.count, mv, e->path) && mv) clip_consume_cut();
        break;
    }
    case CTX_CMD_EX_ZIP: ex_compress(0); break;
    case CTX_CMD_EX_7Z:  ex_compress(1); break;
    case CTX_CMD_EX_TAR: ex_compress(2); break;
    case CTX_CMD_EX_ADDRCOPY:
        text_clip_set(g_app.current_path);
        set_status("Address copied");
        break;
    case CTX_CMD_EX_ADDREDIT: focus_address(); break;
    default: break;
    }
}

// A press on the style switch (both styles) or the command bar.
static bool ex_click(const Layout* L, InputState* in) {
    for (int i = 0; i < 2; i++)
        if (inside(&L->mode_sw[i], in->x, in->y)) {
            ex_set_mode(i == 0);
            return true;
        }
    if (!g_exm) return false;
    if (in->y < SC(TAB_H) + SC(NAV_H) || in->y >= L->toolbar_h) return false;
    if (inside(&L->menu_btn, in->x, in->y)) return false;     // the caller's
    blur_fields();
    for (int i = 0; i < EXB_N; i++) {
        const RectI* r = &L->exb[i];
        if (!inside(r, in->x, in->y)) continue;
        if (!ex_enabled(i)) break;
        g_ctx_bg = false;
        g_ctx_view = g_app.selected;
        switch (i) {
        case EXB_CUT:    ctx_run(CTX_CMD_CUT); break;
        case EXB_COPY:   ctx_run(CTX_CMD_COPY); break;
        case EXB_PASTE:  ctx_run(CTX_CMD_PASTE); break;
        case EXB_RENAME: ctx_run(CTX_CMD_RENAME); break;
        case EXB_DELETE: ctx_run(CTX_CMD_DELETE); break;
        default: ex_dropdown(i, r->x, r->y + r->h + SC(3)); break;
        }
        break;
    }
    return true;                           // the bar is never a drag strip
}

// ---- navigation pane: Home | Quick access | This PC, like Windows ----

// Windows' own Quick access list, asked on a worker thread (the shell can
// take half a second, or longer with a sleeping network folder).
#define QA_MAX 24
static ShellQuick g_qa[QA_MAX], g_qa_tmp[QA_MAX];
static int  g_qa_n = -1, g_qa_tmp_n = 0;              // -1 = no answer yet
static bool g_qa_gallery = false, g_qa_tmp_gallery = false;
static volatile LONG g_qa_state = 0;                  // 1 running, 2 ready
static int  g_qa_job = 0;                             // 1 pin, 2 unpin
static bool g_qa_job_ok = false;
static char g_qa_job_path[1024];

static DWORD WINAPI ex_qa_thread(void* arg) {
    (void)arg;
    if (SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED))) {
        if (g_qa_job) {                               // pin / unpin first
            g_qa_job_ok = shell_quick_pin(g_qa_job_path, g_qa_job == 1);
            Sleep(250);                               // Windows saves its list
        }
        g_qa_tmp_n = shell_quick_access(g_qa_tmp, QA_MAX, &g_qa_tmp_gallery);
        CoUninitialize();
    }
    InterlockedExchange(&g_qa_state, 2);
    platform_wake();
    return 0;
}
static void ex_qa_ask(void) {
    if (g_qa_asked) return;
    if (InterlockedCompareExchange(&g_qa_state, 1, 0) != 0) return;
    g_qa_asked = true;
    HANDLE t = CreateThread(NULL, 0, ex_qa_thread, NULL, 0, NULL);
    if (t) CloseHandle(t);
    else InterlockedExchange(&g_qa_state, 0);
}
static void ex_qa_pump(void) {                        // UI thread, per paint
    if (g_qa_state != 2) return;
    memcpy(g_qa, g_qa_tmp, sizeof g_qa);
    g_qa_n = g_qa_tmp_n;
    g_qa_gallery = g_qa_tmp_gallery;
    if (g_qa_job)
        set_status(!g_qa_job_ok ? "Windows did not change Quick access"
                   : g_qa_job == 1 ? "Pinned to Quick access"
                                   : "Unpinned from Quick access");
    g_qa_job = 0;
    InterlockedExchange(&g_qa_state, 0);
    build_sidebar();
}
// Is it in Quick access already (Windows' list or NovaFile's own pins)?
static bool ex_pinned(const char* p) {
    for (int i = 0; i < g_qa_n; i++)
        if (g_qa[i].pinned && _stricmp(g_qa[i].path, p) == 0) return true;
    return bookmark_find(p) >= 0;
}
// Pin / unpin in Windows itself, so the real Explorer shows the same list.
static void ex_pin(const char* p) {
    bool on = ex_pinned(p), win = false;
    for (int i = 0; i < g_qa_n; i++)
        win |= g_qa[i].pinned && _stricmp(g_qa[i].path, p) == 0;
    if (on && bookmark_find(p) >= 0) {
        bookmark_toggle(p, file_name_of(p));
        if (!win) { set_status("Unpinned from Quick access"); return; }
    }
    if (InterlockedCompareExchange(&g_qa_state, 0, 0) != 0) {
        set_status("Quick access is still loading - try again");
        return;
    }
    g_qa_job = on ? 2 : 1;
    snprintf(g_qa_job_path, sizeof g_qa_job_path, "%s", p);
    g_qa_asked = false;
    ex_qa_ask();
    // shown at once; Windows' own answer replaces it a moment later
    for (int i = 0; on && i < g_qa_n; i++)
        if (_stricmp(g_qa[i].path, p) == 0) {
            memmove(&g_qa[i], &g_qa[i + 1], sizeof g_qa[0] * (size_t)(g_qa_n - i - 1));
            g_qa_n--;
            break;
        }
    if (!on && g_qa_n >= 0 && g_qa_n < QA_MAX) {
        int at = 0;
        while (at < g_qa_n && g_qa[at].pinned) at++;
        memmove(&g_qa[at + 1], &g_qa[at], sizeof g_qa[0] * (size_t)(g_qa_n - at));
        memset(&g_qa[at], 0, sizeof g_qa[0]);
        snprintf(g_qa[at].label, sizeof g_qa[at].label, "%s", path_name(p));
        snprintf(g_qa[at].path, sizeof g_qa[at].path, "%s", p);
        g_qa[at].pinned = true;
        g_qa_n++;
    }
    build_sidebar();
}

// Rows opened / closed with their chevron.  This PC starts open, the rest
// closed; the list holds the paths that differ from that.
#define SX_MAX 24
static char g_sx[SX_MAX][1024];
static int  g_sx_n = 0;
static int sx_find(const char* p) {
    for (int i = 0; i < g_sx_n; i++)
        if (_stricmp(g_sx[i], p) == 0) return i;
    return -1;
}
static bool sx_open(const char* p) { return (sx_find(p) >= 0) != is_this_pc(p); }
static void sx_toggle(const char* p) {
    int i = sx_find(p);
    if (i >= 0) {
        g_sx_n--;
        memmove(g_sx[i], g_sx[i + 1], (size_t)(g_sx_n - i) * sizeof g_sx[0]);
    } else if (g_sx_n < SX_MAX) {
        snprintf(g_sx[g_sx_n++], sizeof g_sx[0], "%s", p);
    }
}
// One row; a row with a chevron brings its open sub-folders along.
static void ex_side_row(const char* label, const char* path, int depth, bool chev,
                        bool pinned) {
    int at = g_side_n;
    side_add(SIDE_ITEM, label, path, false);
    if (at == g_side_n) return;                        // full
    g_side[at].depth = (unsigned char)depth;
    g_side[at].pinned = pinned;
    if (!chev) return;
    bool open = sx_open(path);
    g_side[at].exp = open ? 2 : 1;
    if (!open || is_this_pc(path) || depth > 8) return;
    size_t pl = strlen(path);
    const char* sep = pl && path[pl - 1] == '\\' ? "" : "\\";
    char pat[1100], kid[1400];
    snprintf(pat, sizeof pat, "%s%s*", path, sep);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileExA(pat, FindExInfoBasic, &fd, FindExSearchLimitToDirectories,
                                NULL, 0);
    if (h == INVALID_HANDLE_VALUE) return;
    int n = 0;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) ||
            fd.cFileName[0] == '.')
            continue;
        snprintf(kid, sizeof kid, "%s%s%s", path, sep, fd.cFileName);
        if (strlen(kid) < sizeof g_side[0].path)
            ex_side_row(fd.cFileName, kid, depth + 1, true, false);
    } while (++n < 100 && FindNextFileA(h, &fd));
    FindClose(h);
}
// A shell page without a folder path: is_file keeps "open in new tab" away.
static void ex_side_page(const char* label, const char* clsid) {
    side_add(SIDE_ITEM, label, clsid, true);
}
static void ex_side_drive(const char* label, const char* root) {
    char lb[96];
    if (strncmp(label, "Drive (", 7) == 0)             // unnamed volume
        snprintf(lb, sizeof lb, "Local Disk (%s", label + 7);
    else
        snprintf(lb, sizeof lb, "%s", label);
    ex_side_row(lb, root, 1, true, false);
}

// What is pinned: in Windows, then in NovaFile alone.
static void ex_quick_rows(const char* home, bool demo) {
    int from = g_side_n;
    if (g_qa_n > 0 && !demo) {
        for (int i = 0; i < g_qa_n; i++)
            if (g_qa[i].pinned) ex_side_row(g_qa[i].label, g_qa[i].path, 0, false, true);
    } else {                            // no answer yet: Windows' defaults
        static const char* sub[] = {"Desktop", "Downloads", "Documents", "Pictures",
                                    "Music", "Videos"};
        char p[1100];
        for (int i = 0; i < 6; i++) {
            snprintf(p, sizeof p, "%s\\%s", home, sub[i]);
            if (dir_exists(p)) ex_side_row(sub[i], p, 0, false, true);
        }
    }
    int first = g_side_n;
    for (int i = 0; i < g_bookmark_n; i++) {            // pinned in NovaFile
        bool dup = false;
        for (int k = from; k < first && !dup; k++)
            dup = _stricmp(g_side[k].path, g_bookmarks[i]) == 0;
        if (dup) continue;
        int at = g_side_n;
        side_add(SIDE_ITEM, g_bookmark_labels[i], g_bookmarks[i],
                 !side_ok(g_bookmarks[i]));
        if (at < g_side_n) g_side[at].pinned = 1;
    }
}

static void ex_build_sidebar(void) {
    const char* home = platform_get_home_directory();
    bool demo = false;
#ifdef NOVA_DEMO
    if (getenv("NOVA_DEMO_HOME")) { home = getenv("NOVA_DEMO_HOME"); demo = true; }
#endif
    if (!demo) ex_qa_ask();
    side_add(SIDE_ITEM, "Home", home, false);
    if (g_qa_gallery || demo) ex_side_page("Gallery", EX_GALLERY);
    const char* od = demo ? NULL : getenv("OneDrive");
    if (od && od[0] && dir_exists(od)) ex_side_row("OneDrive", od, 0, true, false);
    side_add(SIDE_SPACER, "-", NULL, false);
    ex_quick_rows(home, demo);
    for (int i = 0; i < g_qa_n && !demo; i++)           // frequent, not pinned
        if (!g_qa[i].pinned && bookmark_find(g_qa[i].path) < 0)
            ex_side_row(g_qa[i].label, g_qa[i].path, 0, false, false);
    side_add(SIDE_SPACER, "-", NULL, false);

    ex_side_row("This PC", THIS_PC, 0, true, false);
    if (sx_open(THIS_PC)) {
        char drives[512];
        DWORD n = 0;
#ifdef NOVA_DEMO
        const char* dd = getenv("NOVA_DEMO_DRIVES");
        if (dd && dd[0]) {
            char buf[512];
            snprintf(buf, sizeof buf, "%s", dd);
            for (char* t = strtok(buf, ";"); t; t = strtok(NULL, ";")) {
                char* eq = strchr(t, '=');
                if (eq) { *eq = 0; ex_side_drive(eq + 1, t); }
            }
        } else
#endif
        n = GetLogicalDriveStringsA((DWORD)sizeof drives, drives);
        if (n > 0 && n < sizeof drives)
            for (char* d = drives; *d; d += strlen(d) + 1) {
                UINT t = GetDriveTypeA(d);
                if (t != DRIVE_FIXED && t != DRIVE_REMOVABLE && t != DRIVE_REMOTE) continue;
                char label[64];
                drive_label(d, label, sizeof label);
                ex_side_drive(label, d);
            }
    }
    ex_side_page("Network", EX_NETWORK);
}

static RectI ex_side_chev(const SideRow* s) {
    int x = s->rect.x + SC(4) + s->depth * SC(8);
    return (RectI){x, s->rect.y, SC(20), s->rect.h};
}
// Left press on a row: its chevron, or a page that is not a folder.
static bool ex_side_click(int row, const InputState* in) {
    const SideRow* s = &g_side[row];
    RectI c = ex_side_chev(s);
    if (s->exp && inside(&c, in->x, in->y)) {
        char p[1024];
        snprintf(p, sizeof p, "%s", s->path);          // the rebuild moves rows
        sx_toggle(p);
        build_sidebar();
        return true;
    }
    if (_stricmp(s->path, EX_GALLERY) == 0) {          // its pictures' folder
        char p[1100];
        snprintf(p, sizeof p, "%s\\Pictures", platform_get_home_directory());
        navigate(p, true);
        return true;
    }
    if (_stricmp(s->path, EX_NETWORK) == 0) {          // our own list (places.c)
        navigate(NET_PATH, true);
        return true;
    }
    return false;
}

// ---- address row: commands, like the real one ----
// "cmd", "notepad a.txt", "%appdata%", "shell:startup", "ms-settings:",
// "www.site.com", "Downloads": Enter runs it in the open folder.
static struct { bool on, ran; char file[1100], args[1100], dir[1024]; } g_ex_run;   // selftest

static bool ex_start(const char* file, const char* args) {
    const char* cwd = g_app.current_path;
    if (!cwd[0] || no_create(cwd) || !dir_exists(cwd)) cwd = platform_get_home_directory();
    char push[1100];
    if (is_unc(cwd) && !args[0] && _stricmp(path_name(file), "cmd.exe") == 0) {
        // cmd cannot start in a network folder: give that folder a letter
        snprintf(push, sizeof push, "/k pushd \"%s\"", cwd);
        args = push;
    }
    if (g_ex_run.on) {
        g_ex_run.ran = true;
        snprintf(g_ex_run.file, sizeof g_ex_run.file, "%s", file);
        snprintf(g_ex_run.args, sizeof g_ex_run.args, "%s", args);
        snprintf(g_ex_run.dir, sizeof g_ex_run.dir, "%s", cwd);
        return true;
    }
    SHELLEXECUTEINFOA sei;
    memset(&sei, 0, sizeof sei);
    sei.cbSize = sizeof sei;
    sei.fMask = SEE_MASK_FLAG_NO_UI;
    sei.hwnd = (HWND)g_app.hwnd;
    sei.lpFile = file;
    sei.lpParameters = args[0] ? args : NULL;
    sei.lpDirectory = cwd;
    sei.nShow = g_st_running ? SW_HIDE : SW_SHOWNORMAL;
    if (ShellExecuteExA(&sei)) return true;
    return GetLastError() == ERROR_CANCELLED;          // "No" to Windows' question
}
static bool ex_is_file(const char* p) {
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
// The program or file a typed name means; false = Windows may still know it.
static bool ex_find(const char* name, char* out, size_t cap) {
    if (name[0] == '\\' || (name[0] && name[1] == ':')) {
        snprintf(out, cap, "%s", name);
        return ex_is_file(out);
    }
    // programs of Windows come first: a "cmd.exe" lying in a download
    // folder must never be started in place of the real one
    static const char* const ext[] = {".exe", ".com", ".bat", ".cmd", ".msc", ".cpl"};
    static char env[32768];
    DWORD n = GetEnvironmentVariableA("PATH", env, sizeof env);
    if (n && n < sizeof env && !strpbrk(name, "\\/"))
        for (int i = 0; i < 6; i++) {
            n = SearchPathA(env, name, ext[i], (DWORD)cap, out, NULL);
            if (n && n < cap && ex_is_file(out)) return true;
        }
    if (!g_app.current_path[0] || is_this_pc(g_app.current_path) || is_virt(g_app.current_path))
        return false;
    path_join(g_app.current_path, name, out, cap);     // a file of this folder
    return ex_is_file(out);
}
// Open a folder Windows knows by name ("shell:startup").
static bool ex_open_known(const char* nm) {
    wchar_t w[600];
    char p[MAX_PATH] = "";
    void* pidl = NULL;
    if (MultiByteToWideChar(CP_ACP, 0, nm, -1, w, 600) <= 0 ||
        SHParseDisplayName(w, NULL, &pidl, 0, NULL) < 0 || !pidl) return false;
    bool ok = SHGetPathFromIDListA(pidl, p) && p[0] && dir_exists(p);
    CoTaskMemFree(pidl);
    if (!ok) return false;
    blur_fields();
    navigate(p, true);
    return true;
}
// Enter in the address row.  True = done (or its message is shown); false =
// a plain path, for commit_address() to open.
static bool ex_addr_run(const char* typed) {
    char t[1024], x[1100], f[1100];
    snprintf(t, sizeof t, "%s", typed);
    if (strchr(t, '%')) {                              // %appdata%, %temp%\x
        DWORD n = ExpandEnvironmentStringsA(typed, x, sizeof x);
        if (n && n <= sizeof t) snprintf(t, sizeof t, "%s", x);
    }
    size_t n = strlen(t);
    if (n > 2 && t[0] == '"' && strchr(t + 1, '"') == t + n - 1) {   // "a path"
        memmove(t, t + 1, n);
        t[n - 2] = '\0';
        n -= 2;
    }
    if (is_this_pc(t) || is_virt(t)) return false;
    bool abs = t[0] == '\\' || t[0] == '/' || t[1] == ':';
    if (abs && dir_exists(t)) {
        if (strcmp(t, typed) == 0) return false;
        for (char* c = t; *c; c++) if (*c == '/') *c = '\\';
        blur_fields();
        navigate(t, true);
        return true;
    }
    if (!abs && t[0] != '"' && !no_create(g_app.current_path)) {     // a folder in here
        path_join(g_app.current_path, t, x, sizeof x);
        for (char* c = x; *c; c++) if (*c == '/') *c = '\\';
        if (!strchr(t, ':') && dir_exists(x)) {
            GetFullPathNameA(x, sizeof f, f, NULL);
            blur_fields();
            navigate(f, true);
            return true;
        }
    }
    static const char* const known[][2] = {
        {"Desktop", "shell:Desktop"}, {"Downloads", "shell:Downloads"},
        {"Documents", "shell:Personal"}, {"Pictures", "shell:My Pictures"},
        {"Music", "shell:My Music"}, {"Videos", "shell:My Video"},
        {"Control Panel", "shell:ControlPanelFolder"}};
    for (int i = 0; i < 7; i++)
        if (_stricmp(t, known[i][0]) == 0) snprintf(t, sizeof t, "%s", known[i][1]);
    const char* own = _stricmp(t, "shell:RecycleBinFolder") == 0 ? BIN_PATH
                    : _stricmp(t, "shell:NetworkPlacesFolder") == 0 ? NET_PATH
                    : _stricmp(t, "shell:MyComputerFolder") == 0 ? THIS_PC : NULL;
    if (own) { blur_fields(); navigate(own, true); return true; }
    bool shell = _strnicmp(t, "shell:", 6) == 0 || strncmp(t, "::{", 3) == 0;
    if (shell && ex_open_known(t)) return true;

    const char* args = "";
    char word[1100];
    snprintf(word, sizeof word, "%s", t);
    size_t sch = strspn(t, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+-.");
    bool link = sch > 1 && t[sch] == ':';              // https:, mailto:, ms-settings:
    bool found = true;
    if (_strnicmp(t, "www.", 4) == 0 && !strchr(t, ' ')) {
        snprintf(f, sizeof f, "https://%s", t);
    } else if (link || shell) {
        snprintf(f, sizeof f, "%s", t);
    } else if (t[0] == '"') {                          // "C:\a b\c.exe" -x
        char* q = strchr(word + 1, '"');
        if (q) { *q = '\0'; args = t + (q - word) + 1; }
        memmove(word, word + 1, strlen(word));
        found = ex_find(word, f, sizeof f);
    } else {                                           // longest name first is
        found = ex_find(word, f, sizeof f);            // a file with spaces
        for (size_t i = 0; !found && t[i]; i++) {
            if (t[i] != ' ' || i == 0) continue;
            snprintf(word, sizeof word, "%.*s", (int)i, t);
            if ((found = ex_find(word, f, sizeof f))) args = t + i;
        }
        if (!found) {                                  // "chrome x": first word
            size_t i = strcspn(t, " ");
            snprintf(word, sizeof word, "%.*s", (int)i, t);
            args = t + i;
        }
    }
    while (*args == ' ') args++;
    if (!found) snprintf(f, sizeof f, "%s", word);     // Windows' own list (chrome)
    if (!found && (abs || strpbrk(word, "\\/"))) {
        set_status("Path not found: %s", t);
        return true;
    }
    if (!f[0] || !ex_start(f, args)) {
        set_status("Windows cannot find \"%s\". Check the name and try again.", t);
        return true;                                   // still there to correct
    }
    blur_fields();
    set_status("Opened: %s", typed);
    return true;
}

static void ex_draw_sidebar(const Layout* L, const InputState* in) {
    const RectI* sp = &L->side_panel;
    if (sp->w <= 0) return;
    fill(L->sidebar.x, L->sidebar.y, L->sidebar.w, L->sidebar.h, P->bg);
    vline(L->sidebar.x + L->sidebar.w - 1, L->sidebar.y, L->sidebar.y + L->sidebar.h,
          P->border);
    renderer_set_scissor(g_app.renderer, (Rect){(float)sp->x, (float)sp->y,
                                                (float)sp->w, (float)sp->h});
    bool over = inside(sp, in->x, in->y), marked = false;
    for (int i = 0; i < g_side_n; i++) {
        const SideRow* s = &g_side[i];
        const RectI* r = &s->rect;
        if (r->y + r->h < sp->y || r->y > sp->y + sp->h) continue;
        if (s->kind == SIDE_SPACER) {
            hline(r->x + SC(6), r->x + r->w - SC(6), r->y + r->h / 2, P->border);
            continue;
        }
        bool act = !marked && (s->is_file ? is_net(g_app.current_path) && !strcmp(s->path, EX_NETWORK)
                                          : _stricmp(s->path, g_app.current_path) == 0);
        marked |= act;                     // the first match only, as Windows
        bool hov = over && inside(r, in->x, in->y);
        if (act)
            rrect(r->x, r->y, r->w, r->h, SC(2), P->selected,
                  mixc(P->selected, P == &PAL_EX_DARK ? P->text : P->accent, 0.30f), 1.0f);
        else if (hov)
            rrect(r->x, r->y, r->w, r->h, SC(2), P->row_hover, COLOR_BLACK, 0.0f);
        if (s->exp) {
            RectI c = ex_side_chev(s);
            bool hc = over && inside(&c, in->x, in->y);
            ex_glyph(s->exp == 2 ? 0xE70D : 0xE76C, c, SC(8), hc ? P->text : P->dim);
        }
        int ix = r->x + SC(28) + s->depth * SC(8), iy = r->y + (r->h - SC(16)) / 2;
        if (i == 0) {
            if (!draw_hicon_at(EX_HOME, true, ix, iy, SC(16), SC(16)))
                ex_glyph(0xE80F, (RectI){ix, r->y, SC(16), r->h}, SC(16), P->accent);
        } else if (s->path[0] == ':') {
            if (!draw_hicon_at(s->path, true, ix, iy, SC(16), SC(16)))
                ex_glyph(0xE774, (RectI){ix, r->y, SC(16), r->h}, SC(16), P->accent);
        } else if (s->path[0] == '\\' && !s->is_file) {
            // a network folder: the plain folder icon.  Asking a sleeping
            // computer for it would block the icon worker for seconds.
            static char plain[MAX_PATH];
            if (!plain[0]) {
                GetWindowsDirectoryA(plain, MAX_PATH - 10);
                strcat(plain, "\\System32");
            }
            draw_item_image(plain, true, ix, iy, SC(16), SC(16));
        } else {
            draw_item_image(s->path, !s->is_file, ix, iy, SC(16), SC(16));
        }
        int tx = ix + SC(22);
        char lb[96];
        fit_text(s->label, lb, sizeof lb, r->x + r->w - tx - (s->pinned ? SC(28) : SC(6)),
                 SC(12));
        ex_text(lb, tx, *r, SC(12), P->text);
        if (s->pinned) {                   // outline with the needle + its filling
            RectI pr = {r->x + r->w - SC(L->side_scroll_max > 0 ? 24 : 18), r->y - SC(1), SC(16), r->h};
            Color pc = P == &PAL_EX_DARK ? (Color){0.58f, 0.64f, 0.67f, 1.0f}
                                         : (Color){0.38f, 0.44f, 0.48f, 1.0f};
            ex_glyph(0xE840, pr, SC(11), pc);
            ex_glyph(0xE840, pr, SC(11), pc);      // twice: a solid needle
            ex_glyph(0xE841, pr, SC(11), pc);
        }
    }
    renderer_reset_scissor(g_app.renderer);
    if (L->side_scroll_max > 0 && over) {
        int vis = sp->h - SC(8);
        int th = vis * vis / (vis + L->side_scroll_max);
        if (th < SC(24)) th = SC(24);
        int y = sp->y + SC(4) + (vis - th) * g_side_scroll / L->side_scroll_max;
        rrect(sp->x + sp->w - SC(6), y, SC(4), th, SC(2), P->scroll, COLOR_BLACK, 0.0f);
    }
}

// ---- grouped by date: "Today", "Yesterday", "Last week"... ----
// Windows shows Downloads this way; any other folder can be switched with
// Group by > Date modified.  Only the order of the listing and the LINES of
// the layout change - items keep their view index, so selection, menus,
// drag and every file operation work on exactly the same data.
static const char* EXG_NAME[10] = {"Today", "Yesterday", "Earlier this week", "Last week",
                                  "Earlier this month", "Last month", "Earlier this year",
                                  "A long time ago",
                                  "Devices and drives", "Network locations"};   // This PC
static char g_exg_path[16][1024];          // other grouped folders (session)
static int  g_exg_n = 0;
static unsigned g_exg_closed = 0;          // headings folded shut, by bucket

static const char* ex_downloads(void) {
    static char d[1024] = "";
    static bool done = false;
    if (done) return d;
    done = true;
#ifdef NOVA_DEMO
    if (getenv("NOVA_DEMO_HOME")) {
        snprintf(d, sizeof d, "%s\\Downloads", getenv("NOVA_DEMO_HOME"));
        return d;
    }
#endif
    // the real place, also when the user moved it to another drive
    static const GUID fid = {0x374DE290, 0x123F, 0x4565,
                             {0x91, 0x64, 0x39, 0xC4, 0x92, 0x5E, 0x46, 0x7B}};
    typedef HRESULT (WINAPI *KnownFn)(const GUID*, DWORD, HANDLE, wchar_t**);
    KnownFn fn = (KnownFn)(void*)GetProcAddress(GetModuleHandleA("shell32.dll"),
                                                "SHGetKnownFolderPath");
    wchar_t* w = NULL;
    if (fn && SUCCEEDED(fn(&fid, 0, NULL, &w)) && w)
        WideCharToMultiByte(CP_ACP, 0, w, -1, d, sizeof d, NULL, NULL);
    CoTaskMemFree(w);
    d[sizeof d - 1] = '\0';
    return d;
}
static bool ex_path_is(const char* a, size_t n, const char* b) {
    while (n > 3 && a[n - 1] == '\\') n--;
    return n > 0 && strlen(b) == n && _strnicmp(a, b, n) == 0;
}
static bool ex_groupable_n(const char* p, size_t n) {
    if (!n) return false;
    if (g_exg_dl && ex_path_is(p, n, ex_downloads())) return true;   // both styles
    if (!g_exm) return false;
    for (int i = 0; i < g_exg_n; i++)
        if (ex_path_is(p, n, g_exg_path[i])) return true;
    return false;
}
static bool ex_is_downloads(const char* p) { return ex_path_is(p, strlen(p), ex_downloads()); }
static bool ex_groupable(const char* path) { return ex_groupable_n(path, strlen(path)); }

// A listing about to be sorted: is it the content of a grouped folder?
static bool ex_sort_grouped(const DirEntry* a, size_t n) {
    for (int k = 0; k < 2; k++) {
        const char* p = a[k ? n - 1 : 0].path;
        const char* s = strrchr(p, '\\');
        if (!s || !ex_groupable_n(p, (size_t)(s - p))) return false;
    }
    return true;
}

// Where each heading starts, as file times, newest first.  Recomputed when
// the local day changes.
static uint64_t ex_day(SYSTEMTIME st, int back) {      // local midnight
    FILETIME lf, ft;
    st.wHour = st.wMinute = st.wSecond = st.wMilliseconds = 0;
    if (!SystemTimeToFileTime(&st, &lf)) return 0;
    uint64_t v = ((uint64_t)lf.dwHighDateTime << 32 | lf.dwLowDateTime) -
                 (uint64_t)back * 864000000000ULL;
    lf.dwLowDateTime = (DWORD)v;
    lf.dwHighDateTime = (DWORD)(v >> 32);
    if (!LocalFileTimeToFileTime(&lf, &ft)) return 0;
    return (uint64_t)ft.dwHighDateTime << 32 | ft.dwLowDateTime;
}
static const uint64_t* ex_marks(void) {
    static uint64_t t[8];
    static WORD day = 0, mon = 0;
    SYSTEMTIME st;
    GetLocalTime(&st);
    if (st.wDay == day && st.wMonth == mon) return t;
    day = st.wDay;
    mon = st.wMonth;
    char fd[4] = "6";                                  // 0 = Monday ... 6 = Sunday
    GetLocaleInfoA(LOCALE_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK, fd, sizeof fd);
    int first = (atoi(fd) + 1) % 7, into = (st.wDayOfWeek - first + 7) % 7;
    t[0] = ex_day(st, 0);
    t[1] = ex_day(st, 1);
    t[2] = ex_day(st, into);
    t[3] = ex_day(st, into + 7);
    SYSTEMTIME m = st;
    m.wDay = 1;
    t[4] = ex_day(m, 0);
    if (m.wMonth == 1) { m.wMonth = 12; m.wYear--; }
    else m.wMonth--;
    t[5] = ex_day(m, 0);
    st.wDay = 1;
    st.wMonth = 1;
    t[6] = ex_day(st, 0);
    t[7] = 0;
    for (int i = 1; i < 8; i++) if (t[i] > t[i - 1]) t[i] = t[i - 1];
    return t;
}
static int ex_bucket(uint64_t modified) {
    const uint64_t* t = ex_marks();
    int b = 0;
    while (b < 7 && modified < t[b]) b++;
    return b;
}

// Newest group first; inside it by date files and folders mix (as Windows
// does), by any other key folders lead.
static int ex_cmp(const DirEntry* x, const DirEntry* y) {
    int bx = ex_bucket(x->modified), by = ex_bucket(y->modified), r = 0;
    if (bx != by) return bx - by;
    if (g_exg_key != SORT_DATE && x->is_directory != y->is_directory)
        return x->is_directory ? -1 : 1;
    if (g_exg_key == SORT_DATE)
        r = x->modified < y->modified ? -1 : x->modified > y->modified;
    else if (g_exg_key == SORT_SIZE)
        r = x->size < y->size ? -1 : x->size > y->size;
    else if (g_exg_key == SORT_TYPE)
        r = _stricmp(get_file_extension(x->name), get_file_extension(y->name));
    if (r == 0) r = _stricmp(x->name, y->name);
    return r * g_exg_dir;
}

// The style or a folder's grouping changed: put every open listing of such
// a folder (all tabs, all panes) into its new order.
static bool ex_maybe_grouped(const char* p) {
    size_t n = strlen(p);
    if (is_this_pc(p)) return true;
    if (ex_path_is(p, n, ex_downloads())) return true;
    for (int i = 0; i < g_exg_n; i++) if (ex_path_is(p, n, g_exg_path[i])) return true;
    return false;
}
static void pane_reload_bg(Pane* p);
// style: only the style changed.  Downloads is grouped in both styles, so it
// keeps its rows, its place and its pictures.
static void ex_resort(bool style) {
    for (int t = 0; t < g_ws_n; t++) {
        Pane* ps[64];
        int n = pane_leaves(t == g_ws_cur ? g_pane_root : g_ws[t].root, ps, 0, 64);
        for (int i = 0; i < n; i++)
            if (ps[i] != g_active_pane && ps[i]->folder.entries &&
                ex_maybe_grouped(ps[i]->folder.current_path) &&
                !(style && ex_is_downloads(ps[i]->folder.current_path))) {
                pane_reload_bg(ps[i]);
                ps[i]->folder.scroll = 0;
            }
    }
    if (g_app.entries && g_app.current_path[0] && ex_maybe_grouped(g_app.current_path) &&
        !(style && ex_is_downloads(g_app.current_path))) {
        folder_refresh_keep();
        g_app.scroll = 0;
    }
}
// Group by in this style.  True = handled; by name / type / size stays the
// plain sort it is in the NovaFile style.
static bool ex_set_group(int g) {
    const char* p = g_app.current_path;
    if (!p[0] || is_this_pc(p)) return false;
    bool dl = ex_path_is(p, strlen(p), ex_downloads()), on = g == 2;
    int at = -1;
    for (int i = 0; i < g_exg_n; i++)
        if (ex_path_is(p, strlen(p), g_exg_path[i])) at = i;
    if (dl) g_exg_dl = on;
    else if (on && at < 0) {
        if (g_exg_n == 16) memmove(g_exg_path[0], g_exg_path[1], sizeof g_exg_path[0] * --g_exg_n);
        snprintf(g_exg_path[g_exg_n++], sizeof g_exg_path[0], "%s", p);
    }
    if (on) { g_exg_key = SORT_DATE; g_exg_dir = -1; }
    g_exg_closed = 0;
    if (!dl && !on && at >= 0) {               // reorder first, then forget it
        char gone[1024];
        snprintf(gone, sizeof gone, "%s", g_exg_path[at]);
        g_exg_n--;
        memmove(g_exg_path[at], g_exg_path[at + 1], sizeof g_exg_path[0] * (size_t)(g_exg_n - at));
        folder_refresh_keep();
        g_app.scroll = 0;
    } else {
        ex_resort(false);
    }
    settings_save();
    if (g != 0 && g != 2) return false;        // + the plain sort by that key
    set_status(on ? "Grouped by date" : "Grouping cleared");
    return true;
}

// -- lines ------------------------------------------------------------
static int ex_unit(const Layout* L) { return mode_is_grid() ? L->cell_h : L->row_h; }
static int ex_rows(const Layout* L, int g) {           // item rows shown
    return g_exg_closed >> L->grp[g].bucket & 1 ? 0 : (L->grp[g].n + L->cols - 1) / L->cols;
}
static int ex_line_group(const Layout* L, int line) {
    int g = 0;
    while (g + 1 < L->grp_n && L->grp[g + 1].line <= line) g++;
    return g;
}
static int ex_line_y(const Layout* L, int line) {      // content pixels
    if (line >= L->grp_lines)
        return L->grp[L->grp_n - 1].y + L->grp_head_h +
               ex_rows(L, L->grp_n - 1) * ex_unit(L);
    int g = ex_line_group(L, line < 0 ? 0 : line), k = line - L->grp[g].line;
    return L->grp[g].y + (k > 0 ? L->grp_head_h + (k - 1) * ex_unit(L) : 0);
}
static int ex_body(const Layout* L) {                  // usable pixels
    return L->list.h - L->list_head_h - (mode_is_grid() ? 2 * L->pad_y : 0);
}
static int ex_off(const Layout* L) {                   // content y -> screen y
    return L->list.y + L->list_head_h + (mode_is_grid() ? L->pad_y : 0) -
           ex_line_y(L, g_app.scroll);
}
// Fills the group part of a layout whose rows / cells are already known.
// Returns the length of the list in "rows" for the scrollbar's proportions.
static int ex_group_of(const DirEntry* e) {            // its heading
    if (!is_drive_root(e->path)) return ex_bucket(e->modified);
    return GetDriveTypeA(e->path) == DRIVE_REMOTE ? 9 : 8;
}
static bool ex_grouped_now(void) {
    return g_app.view_count > 0 && g_app.view && g_app.view_mode != MODE_TREE &&
           !g_app.search_buf[0] && !g_res_show_path &&
           ((g_exm && is_this_pc(g_app.current_path)) || ex_groupable(g_app.current_path));
}
static size_t ex_group_layout(Layout* L, int body_h, size_t rows) {
    L->grp_n = 0;
    if (!ex_grouped_now()) return rows;
    L->grp_head_h = SC(32);
    int n = (int)g_app.view_count, at = 0, y = 0, line = 0;
    while (at < n && L->grp_n < 8) {
        int b = ex_group_of(&g_app.entries[g_app.view[at]]);
        int lo = at + 1, hi = n;                       // first item past b
        while (lo < hi) {
            int mid = lo + (hi - lo) / 2;
            if (ex_group_of(&g_app.entries[g_app.view[mid]]) > b) hi = mid;
            else lo = mid + 1;
        }
        int g = L->grp_n++;
        if (g == 7) lo = n;
        L->grp[g].bucket = b;
        L->grp[g].first = at;
        L->grp[g].n = lo - at;
        L->grp[g].line = line;
        L->grp[g].y = y;
        int rw = ex_rows(L, g);
        line += 1 + rw;
        y += L->grp_head_h + rw * ex_unit(L);
        at = lo;
    }
    L->grp_lines = line;
    int body = ex_body(L), lo = 0, hi = line - 1;      // last useful top line
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (y - ex_line_y(L, mid) <= body) hi = mid;
        else lo = mid + 1;
    }
    L->max_scroll = lo;
    L->has_scroll = lo > 0;
    int top = g_app.scroll < lo ? g_app.scroll : lo, seen = 0;
    if (top < 0) top = 0;
    while (top + seen < line && ex_line_y(L, top + seen) - ex_line_y(L, top) < body_h) seen++;
    L->rows_visible = seen > 1 ? seen - 1 : 1;         // loops run to <= this
    if (y < 1 || body < 1) return (size_t)line;
    long long eq = (long long)y * L->rows_visible / body;
    return eq < L->rows_visible ? (size_t)L->rows_visible : (size_t)eq;
}
// First item of a line and its screen y; -1 = a heading, -2 = past the end.
static int ex_line(const Layout* L, int line, int* y, int* n) {
    if (line < 0 || line >= L->grp_lines) return -2;
    int g = ex_line_group(L, line), k = line - L->grp[g].line;
    *y = ex_line_y(L, line) + ex_off(L);
    if (k == 0) return -1;
    int at = (k - 1) * L->cols, left = L->grp[g].n - at;
    if (n) *n = left < L->cols ? left : L->cols;
    return L->grp[g].first + at;
}
static int ex_vi_group(const Layout* L, int vi) {
    for (int g = 0; g < L->grp_n; g++)
        if (vi >= L->grp[g].first && vi < L->grp[g].first + L->grp[g].n) return g;
    return -1;
}
// An item's box: x from the list's left edge, y in content pixels.
static bool ex_cell(const Layout* L, int vi, RectI* r) {
    *r = (RectI){0, -100000, 0, 0};
    int g = ex_vi_group(L, vi);
    if (g < 0 || ex_rows(L, g) == 0) return false;
    int k = vi - L->grp[g].first, y = L->grp[g].y + L->grp_head_h + k / L->cols * ex_unit(L);
    if (mode_is_grid())
        *r = (RectI){L->pad_x + k % L->cols * L->cell_w, y, L->cell_w, L->cell_h};
    else
        *r = (RectI){0, y, L->list.w, L->row_h};
    return true;
}
static int ex_item_at(const Layout* L, int x, int y) {
    int g = L->grp_n - 1;
    y -= ex_off(L);
    while (g > 0 && y < L->grp[g].y) g--;
    y -= L->grp[g].y + L->grp_head_h;
    int c = 0, row = y / ex_unit(L);
    if (y < 0 || row >= ex_rows(L, g)) return -1;
    if (mode_is_grid()) {
        x -= L->list.x + L->pad_x;
        c = x / L->cell_w;
        if (x < 0 || c >= L->cols) return -1;
    }
    int k = row * L->cols + c;
    return k < L->grp[g].n ? L->grp[g].first + k : -1;
}
static void ex_show(const Layout* L, int vi) {         // scroll into view
    int g = ex_vi_group(L, vi);
    if (g < 0) return;
    if (ex_rows(L, g) == 0) {                          // folded: open it
        g_exg_closed &= ~(1u << L->grp[g].bucket);
        g_scroll_to_sel = true;                        // with the new lines
        return;
    }
    int line = L->grp[g].line + 1 + (vi - L->grp[g].first) / L->cols;
    int top = line == L->grp[g].line + 1 ? line - 1 : line;   // + its heading
    if (top < g_app.scroll) g_app.scroll = top;
    while (g_app.scroll < line &&
           ex_line_y(L, line + 1) - ex_line_y(L, g_app.scroll) > ex_body(L))
        g_app.scroll++;
}
static int ex_skip(const Layout* L, int vi, int dir) { // past folded groups
    int g = ex_vi_group(L, vi);
    while (g >= 0 && g < L->grp_n && ex_rows(L, g) == 0) {
        g += dir;
        if (g < 0 || g >= L->grp_n) return g_app.selected < 0 ? vi : g_app.selected;
        vi = dir > 0 ? L->grp[g].first : L->grp[g].first + L->grp[g].n - 1;
    }
    return vi;
}

// -- Small icons and List: a 16 px icon with the name beside it ---------
// Both use the grid's line / column math.  In List (ungrouped) a line is a
// COLUMN of L->cols names, so the same scroll code moves it sideways.
static bool ex_compact(void) {
    return g_exm && !ex_tiles() && (g_app.view_mode == MODE_LIST ||
                     (g_app.view_mode == MODE_ICONS && g_app.zoom < 0.5f));
}
// Width of the longest name, measured again only when the listing changes.
static int ex_name_w(int px) {
    static struct { const void* e; size_t n; int px, w; DWORD t; } c[4];
    static int next = 0;
    DWORD now = GetTickCount();
    int k = -1;
    for (int i = 0; i < 4; i++)
        if (c[i].e == g_app.entries && c[i].n == g_app.count && c[i].px == px) k = i;
    if (k >= 0 && now - c[k].t < 2000) return c[k].w;
    if (k < 0) k = next = (next + 1) % 4;
    size_t top[6] = {0}, len[6] = {0};                 // the six longest
    for (size_t i = 0; i < g_app.count; i++) {
        size_t l = strlen(g_app.entries[i].name);
        int at = 6;
        while (at > 0 && l > len[at - 1]) at--;
        if (at == 6) continue;
        for (int j = 5; j > at; j--) { len[j] = len[j - 1]; top[j] = top[j - 1]; }
        len[at] = l;
        top[at] = i;
    }
    int w = 0;
    for (int j = 0; j < 6 && len[j]; j++) {
        int m = (int)measure_px(g_app.entries[top[j]].name, px);
        if (m > w) w = m;
    }
    c[k].e = g_app.entries;
    c[k].n = g_app.count;
    c[k].px = px;
    c[k].w = w;
    c[k].t = now;
    return w;
}
// -- This PC: drives as tiles with a usage bar, Windows' own look -------
static bool ex_tiles(void) {
    return g_exm && !g_ex_pc_plain && is_this_pc(g_app.current_path) &&
           g_app.view_mode != MODE_TREE && !g_app.search_buf[0] && !g_res_show_path;
}
static int ex_cmp_drive(const DirEntry* x, const DirEntry* y) {
    int g = ex_group_of(x) - ex_group_of(y), r = 0;
    if (g) return g;
    if (g_sort_key == SORT_SIZE || g_sort_key == SORT_DATE) {
        uint64_t a = g_sort_key == SORT_SIZE ? x->size : x->modified;
        uint64_t b = g_sort_key == SORT_SIZE ? y->size : y->modified;
        r = a < b ? -1 : a > b;
    }
    if (r == 0) r = _stricmp(x->path, y->path);        // by letter
    return r * g_sort_dir;
}
// Windows' wording: three digits, cut off and not rounded ("1.00 TB").
static void ex_bytes(uint64_t v, char* out, size_t cap) {
    static const char* u[] = {"bytes", "KB", "MB", "GB", "TB", "PB"};
    double d = (double)v;
    int k = 0;
    while (d >= 1000.0 && k < 5) { d /= 1024.0; k++; }
    int dec = k == 0 || d >= 100.0 ? 0 : d >= 10.0 ? 1 : 2, m = dec == 2 ? 100 : dec ? 10 : 1;
    snprintf(out, cap, "%.*f %s", dec, (double)(uint64_t)(d * m) / m, u[k]);
}
// The shell's 48 px icon WITH its marks (Windows logo, shared arrow...),
// read on a thread: a sleeping drive must not hold the window up.
static HICON g_tile_ic[26], g_tile_ov[26];            // icon, shared arrow
static volatile LONG g_tile_st[26];                    // 0 new, 1 asked, 2 done
static DWORD WINAPI ex_tile_thread(void* arg) {
    int i = (int)(INT_PTR)arg;
    char root[4] = {(char)('A' + i), ':', '\\', 0};
    void* il = NULL;
    if (SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED))) {
        SHFILEINFOA fi;
        memset(&fi, 0, sizeof fi);
        if (g_sh_get_image_list &&
            SHGetFileInfoA(root, 0, &fi, sizeof fi,
                           SHGFI_ICON | SHGFI_SYSICONINDEX | 0x40 /* OVERLAYINDEX */) &&
            SUCCEEDED(g_sh_get_image_list(2 /* 48 px */, &IID_XImageList, &il)) && il) {
            IlGetIconFn get = (IlGetIconFn)(*(void***)il)[10];
            int ov = fi.iIcon >> 24 & 15, at = -1;
            get(il, fi.iIcon & 0xFFFFFF, ILD_TRANSPARENT_VALUE, &g_tile_ic[i]);
            if (ov && SUCCEEDED(((HRESULT (WINAPI*)(void*, int, int*))   // GetOverlayImage
                                     (*(void***)il)[31])(il, ov, &at)) && at >= 0)
                get(il, at, ILD_TRANSPARENT_VALUE, &g_tile_ov[i]);
            ((ULONG (WINAPI*)(void*))(*(void***)il)[2])(il);
        }
        if (fi.hIcon) DestroyIcon(fi.hIcon);
        CoUninitialize();
    }
    InterlockedExchange(&g_tile_st[i], 2);
    platform_wake();
    return 0;
}
static HICON ex_tile_icon(const char* root) {
    int i = (root[0] & ~32) - 'A';
    if (i < 0 || i > 25) return NULL;
    if (InterlockedCompareExchange(&g_tile_st[i], 1, 0) == 0) {
        HANDLE t = CreateThread(NULL, 0, ex_tile_thread, (void*)(INT_PTR)i, 0, NULL);
        if (t) CloseHandle(t);
        else InterlockedExchange(&g_tile_st[i], 2);
    }
    return g_tile_st[i] == 2 ? g_tile_ic[i] : NULL;
}
static void ex_draw_tiles(const Layout* L, const InputState* in) {
    for (int vi = 0; vi < (int)g_app.view_count; vi++) {
        RectI b;
        if (!ex_pos(L, vi, &b) || b.y + b.h < L->list.y || b.y > L->list.y + L->list.h) continue;
        DirEntry* e = &g_app.entries[g_app.view[vi]];
        RectI r = {b.x, b.y, b.w - SC(4), b.h - SC(3)};
        bool sel = vi == g_app.selected || sel_contains(vi);
        if (sel || (inside(&r, in->x, in->y) && in->y >= L->list.y + L->list_head_h))
            rrect(r.x, r.y, r.w, r.h, SC(4), sel ? P->selected : P->row_hover,
                  COLOR_BLACK, 0.0f);
        else if (vi == 0 && g_app.selected < 0)        // only the focus frame
            rrect(r.x, r.y, r.w, r.h, SC(2), P->bg,
                  mixc(P->bg, P->text, 0.4f), 1.0f);
        int s = L->thumb, iy = r.y + (r.h - s) / 2, x = r.x + SC(56), w = r.w - SC(56) - SC(6);
        HICON ic = ex_tile_icon(e->path);
        if (ic) DrawIconEx((HDC)renderer_paint_dc(g_app.renderer), r.x + SC(4), iy,
                           ic, s, s, 0, NULL, DI_NORMAL);
        else draw_item_icon(e, r.x + SC(4), iy, s, s);
        if (!ic) hp_note(e, r.x + SC(4), s, iy, s, in);    // hover preview
        HICON ov = ic ? g_tile_ov[(e->path[0] & ~32) - 'A'] : NULL;
        int os = s * 2 / 3;                            // small, in the corner
        if (ov) DrawIconEx((HDC)renderer_paint_dc(g_app.renderer), r.x + SC(4), iy + s - os,
                           ov, os, os, 0, NULL, DI_NORMAL);
        char f[300], fb[32], tb[32];
        fit_text(e->name, f, sizeof f, w, SC(12));
        if (e->size == 0) {                            // no disc, or a network drive
            ex_text(f, x, r, SC(12), P->text);
            continue;
        }
        ex_text(f, x, (RectI){x, r.y + SC(1), w, SC(18)}, SC(12), P->text);
        double used = 1.0 - (double)e->modified / (double)e->size;
        used = used < 0 ? 0 : used > 1 ? 1 : used;
        RectI q = {x, r.y + SC(20), w, SC(12)};
        fill(q.x, q.y, q.w, q.h, (Color){0.902f, 0.902f, 0.902f, 1.0f});
        fill(q.x, q.y, (int)(q.w * used + 0.5), q.h,
             used > 0.9 ? (Color){0.855f, 0.149f, 0.149f, 1.0f}
                        : (Color){0.149f, 0.627f, 0.855f, 1.0f});
        box(q.x, q.y, q.w, q.h, (Color){0.737f, 0.737f, 0.737f, 1.0f});
        ex_bytes(e->modified, fb, sizeof fb);
        ex_bytes(e->size, tb, sizeof tb);
        char t[80];
        snprintf(t, sizeof t, "%s free of %s", fb, tb);
        fit_text(t, f, sizeof f, w, SC(12));
        ex_text(f, x, (RectI){x, r.y + SC(33), w, SC(18)}, SC(12), P->text);
    }
}
static void ex_cells(Layout* L, int list_w, int body_h) {
    L->hlist = false;
    if (ex_tiles()) {
        int room = list_w - L->scroll_w - 2 * L->pad_x;
        L->cell_w = SC(254) < room ? SC(254) : room > SC(120) ? room : SC(120);
        L->cell_h = SC(56);
        L->thumb = SC(48);
        return;
    }
    if (!ex_compact()) return;
    bool list = g_app.view_mode == MODE_LIST;
    int avail = list_w - L->scroll_w - 2 * L->pad_x;
    int w = ex_name_w(L->text_h) + SC(46), most = SC(list ? 420 : 280);
    if (w > most) w = most;
    if (w < SC(120)) w = SC(120);
    if (w > avail) w = avail;
    if (w < SC(48)) w = SC(48);
    L->cell_w = w;
    L->cell_h = SC(26);
    L->thumb = SC(16);
    if (!list || (g_app.view_count > 0 && ex_grouped_now())) return;
    L->hlist = true;
    L->cols = (body_h - 2 * L->pad_y - L->scroll_w) / L->cell_h;
    if (L->cols < 1) L->cols = 1;
    L->rows_visible = (list_w - L->pad_x) / L->cell_w;
}
static void ex_hbar(Layout* L, size_t lines) {         // the bar at the bottom
    L->scroll_track = (RectI){L->list.x, L->list.y + L->list.h - L->scroll_w,
                              L->list.w, L->scroll_w};
    int w = L->list.w;
    if (lines > (size_t)L->rows_visible)
        w = (int)((long long)w * L->rows_visible / (long long)lines);
    if (w < SC(30)) w = SC(30);
    if (w > L->list.w) w = L->list.w;
    int x = L->list.x;
    if (L->max_scroll > 0) {
        int top = g_app.scroll < L->max_scroll ? g_app.scroll : L->max_scroll;
        x += (int)((long long)(L->list.w - w) * (top < 0 ? 0 : top) / L->max_scroll);
    }
    L->scroll_thumb = (RectI){x, L->scroll_track.y, w, L->scroll_w};
}
// An item's cell on the screen (icon views, Small icons, List).
static bool ex_pos(const Layout* L, int vi, RectI* r) {
    if (L->grp_n) {
        bool ok = ex_cell(L, vi, r);
        r->x += L->list.x;
        r->y += ex_off(L);
        return ok;
    }
    int line = vi / L->cols - g_app.scroll, c = vi % L->cols;
    if (L->hlist) { int t = line; line = c; c = t; }
    *r = (RectI){L->list.x + L->pad_x + c * L->cell_w,
                 L->list.y + L->list_head_h + L->pad_y + line * L->cell_h,
                 L->cell_w, L->cell_h};
    return true;
}
static int ex_compact_at(const Layout* L, int x, int y) {       // List only
    x -= L->list.x + L->pad_x;
    y -= L->list.y + L->list_head_h + L->pad_y;
    if (x < 0 || y < 0 || y / L->cell_h >= L->cols) return -1;
    int vi = (g_app.scroll + x / L->cell_w) * L->cols + y / L->cell_h;
    return vi >= 0 && (size_t)vi < g_app.view_count ? vi : -1;
}
static void ex_draw_compact(const Layout* L, const InputState* in) {
    for (int r = 0; r <= L->rows_visible; r++) {
        int at = (g_app.scroll + r) * L->cols, n = L->cols, y;
        if (L->grp_n) {
            at = ex_line(L, g_app.scroll + r, &y, &n);
            if (at == -2) break;
            if (at < 0) continue;
        }
        for (int vi = at; vi < at + n && (size_t)vi < g_app.view_count; vi++) {
            DirEntry* e = &g_app.entries[g_app.view[vi]];
            RectI b;
            if (!ex_pos(L, vi, &b)) continue;
            bool sel = vi == g_app.selected || sel_contains(vi);
            if (sel || (inside(&b, in->x, in->y) && in->y >= L->list.y + L->list_head_h))
                rrect(b.x, b.y + 1, b.w - SC(4), b.h - 2, SC(4),
                      sel ? P->selected : P->row_hover, COLOR_BLACK, 0.0f);
            int s = L->thumb, iy = b.y + (b.h - s) / 2;
            draw_item_icon(e, b.x + SC(5), iy, s, s);
            hp_note(e, b.x + SC(5), s, iy, s, in);          // hover preview
            bool cut = clip_cut_path(e->path);
            if (cut) fill(b.x + SC(5), iy, s, s, (Color){0, 0, 0, 0.45f});
            char nm[512];
            fit_text(e->name, nm, sizeof nm, b.w - SC(34), L->text_h);
            int ty = b.y + (b.h - renderer_text_height(g_app.renderer, (float)L->text_h)) / 2;
            const char* q = search_hl_active() ? g_app.search_buf : tts_row_query(vi);
            if (q && *q)
                text_px_hl(nm, b.x + SC(26), ty, L->text_h, cut ? P->dim : P->text, q,
                           search_hl_active() ? g_search_case : false);
            else
                text_px(nm, b.x + SC(26), ty, L->text_h, cut ? P->dim : P->text);
            ren_note(vi, b.x + SC(26), b.y + b.h / 2, L->text_h,
                     (int)measure_px(nm, L->text_h) + SC(12),
                     b.w - SC(26), false);        // stays in its own column
        }
    }
}

// -- Ctrl+wheel: the size walks through the views, like Windows ---------
typedef struct { int mode; float zoom; const char* name; } ViewStage;
static const ViewStage EX_VIEW[8] = {
    {MODE_DETAILS, 0.60f, "Details"},      {MODE_LIST, 0.60f, "List"},
    {MODE_ICONS, 0.45f, "Small icons"},    {MODE_ICONS, 0.60f, "Medium icons"},
    {MODE_ICONS, 1.20f, "Large icons"},    {MODE_ICONS, 1.80f, "Large icons"},
    {MODE_ICONS, 2.40f, "Extra large icons"}, {MODE_XL, 3.00f, "Extra large icons"}};
// The NovaFile style walks the same way, in finer stages.
static const ViewStage NV_VIEW[9] = {
    {MODE_DETAILS, 0.60f, "Details"},      {MODE_LIST, 0.60f, "List"},
    {MODE_LIST, 1.50f, "Large list"},      {MODE_ICONS, 0.60f, "Small icons"},
    {MODE_ICONS, 1.05f, "Medium icons"},   {MODE_ICONS, 1.50f, "Medium icons"},
    {MODE_ICONS, 1.95f, "Large icons"},    {MODE_ICONS, 2.40f, "Large icons"},
    {MODE_XL, 3.00f, "XL icons"}};
static int  g_ex_top_vi = 0;                           // first item on screen
static bool g_ex_sel_seen = false, g_ex_hold = false;

static int ex_view_now(void) {
    if (ex_tiles()) return -1;
    if (g_app.view_mode == MODE_DETAILS || g_app.view_mode == MODE_TREE) return 0;
    if (g_app.view_mode == MODE_LIST) return !g_exm && g_zoom_target > 1.0f ? 2 : 1;
    const ViewStage* v = g_exm ? EX_VIEW : NV_VIEW;
    int lv = g_exm ? 2 : 3, top = g_exm ? 7 : 8;
    while (lv < top && g_zoom_target > v[lv].zoom + 0.07f) lv++;
    return lv;
}
// Another view at once: same rows, same selection, same place in the list.
static void ex_view_put(int mode, float zoom) {
    g_zoom = g_zoom_target = g_app.zoom = quantize_zoom(zoom);
    if ((g_app.view_mode == MODE_TREE) != (mode == MODE_TREE)) {
        set_view_mode(mode, false);                    // builds / drops the tree's rows
        return;
    }
    g_app.view_mode = mode;
    g_app.view_menu_open = false;
    g_icon_starved = true;
    g_ex_hold = true;
}
static void ex_view_level(int lv) {
    if (g_exm && is_this_pc(g_app.current_path) && (lv < 0) == g_ex_pc_plain) {
        g_ex_pc_plain = lv >= 0;                       // into / out of Tiles
        g_app.view_menu_open = false;
        g_icon_starved = true;
        g_ex_hold = true;
        settings_save();
        if (lv < 0) set_status("Tiles");
    }
    if (lv < 0 && ex_tiles()) return;
    if (lv < 0) lv = 0;
    if (lv > (g_exm ? 7 : 8)) lv = g_exm ? 7 : 8;
    const ViewStage* v = (g_exm ? EX_VIEW : NV_VIEW) + lv;
    if (!g_exm) g_zoom_pop_until = tick_in(1700);      // the slider shows where we are
    if (g_app.view_mode != v->mode || g_zoom_target != quantize_zoom(v->zoom))
        ex_view_put(v->mode, v->zoom);
    set_status("%s", v->name);
}
// Alt+1 again and again: the next view (File Explorer style has no Tree).
static void nv_view_next(void) {
    if (ex_tiles()) { ex_view_level(0); return; }      // This PC: out of Tiles
    int m = (g_app.view_mode + 1) % VIEW_MENU_MAX;
    if (g_exm && m == MODE_TREE) m = MODE_ICONS;
    ex_view_put(m, m == MODE_XL ? 3.00f : 0.60f);
    set_status("%s view", MODE_NAMES[m]);
}
// The slider: Details and List at the bottom, the icon sizes above them.
static void nv_slider(const Layout* L, int y) {
    const RectI* tr = &L->zoom_pop_track;
    int span = tr->h - SC(12), up = tr->y + tr->h - SC(6) - y;
    float t = span > 0 ? (float)up / (float)span : 0.0f;
    float was = g_zoom_target;
    int vm = g_app.view_mode;
    if (t < ZOOM_LISTS) {
        int lv = t < ZOOM_LISTS * 0.25f ? 0 : t < ZOOM_LISTS * 0.65f ? 1 : 2;
        if (ex_view_now() != lv) ex_view_level(lv);
        g_zoom_pop_until = tick_in(1700);
        return;
    }
    float z = zoom_at_y(L, y);
    int m = z >= ZOOM_MAX ? MODE_XL : MODE_ICONS;
    if (g_app.view_mode == MODE_ICONS || g_app.view_mode == MODE_XL) {
        g_app.view_mode = m;
        set_zoom_target(z);                            // eases, as before
    } else {
        ex_view_put(m, z);
    }
    if (was != g_zoom_target || vm != g_app.view_mode) {
        g_size_moved = GetTickCount();
        set_status("%s", m == MODE_XL ? "XL icons" : z < 0.9f ? "Small icons" :
                         z < 1.8f ? "Medium icons" : "Large icons");
    }
    g_zoom_pop_until = tick_in(1700);
}
static int nv_knob_y(const Layout* L) {
    if (g_app.view_mode == MODE_ICONS || g_app.view_mode == MODE_XL)
        return y_for_zoom(L, g_zoom);
    const RectI* tr = &L->zoom_pop_track;
    return tr->y + tr->h - SC(6) -
           (int)((tr->h - SC(12)) * ZOOM_LISTS * 0.4f * ex_view_now() + 0.5f);
}
static void ex_view_step(int d) {
    if (d) ex_view_level(ex_view_now() + d);
}
static int ex_line_of(const Layout* L, int vi) {
    int g = L->grp_n ? ex_vi_group(L, vi) : -1;
    if (g < 0) return vi / (L->cols > 0 ? L->cols : 1);
    if (ex_rows(L, g) == 0 || vi == L->grp[g].first) return L->grp[g].line;
    return L->grp[g].line + 1 + (vi - L->grp[g].first) / L->cols;
}
// Every frame of the active pane: remembers what is on screen; right after
// a view change it puts the same items back.  True = the scroll changed.
static bool ex_anchor(const Layout* L) {
    int was = g_app.scroll, n = (int)g_app.view_count;
    if (n == 0) { g_ex_hold = false; return false; }
    if (g_ex_hold) {
        g_ex_hold = false;
        int sel = g_app.selected;
        g_app.scroll = ex_line_of(L, g_ex_top_vi < n ? g_ex_top_vi : n - 1);
        clamp_scroll(L);
        if (g_ex_sel_seen && sel >= 0 && sel < n) {
            if (L->grp_n) ex_show(L, sel);
            else {
                int line = ex_line_of(L, sel);
                if (line < g_app.scroll) g_app.scroll = line;
                if (line >= g_app.scroll + L->rows_visible)
                    g_app.scroll = line - L->rows_visible + 1;
            }
            clamp_scroll(L);
        }
    }
    int top = g_app.scroll * L->cols, y, line = g_app.scroll;
    if (L->grp_n)
        while ((top = ex_line(L, line, &y, NULL)) == -1) line++;
    g_ex_top_vi = top < 0 ? 0 : top;
    int sl = g_app.selected >= 0 && g_app.selected < n ? ex_line_of(L, g_app.selected) : -1;
    g_ex_sel_seen = sl >= g_app.scroll && sl <= g_app.scroll + L->rows_visible;
    return was != g_app.scroll;
}

static RectI ex_head_rect(const Layout* L, int g) {
    return (RectI){L->list.x + SC(3), L->grp[g].y + ex_off(L),
                   L->list.w - SC(6) - (L->has_scroll ? L->scroll_w : 0), L->grp_head_h};
}
static void ex_draw_groups(const Layout* L, const InputState* in) {
    for (int g = 0; g < L->grp_n; g++) {
        RectI r = ex_head_rect(L, g);
        if (r.y + r.h < L->list.y || r.y > L->list.y + L->list.h) continue;
        if (inside(&r, in->x, in->y) && in->y >= L->list.y + L->list_head_h)
            rrect(r.x, r.y + SC(2), r.w, r.h - SC(4), SC(4), P->row_hover, COLOR_BLACK, 0.0f);
        ex_glyph(ex_rows(L, g) ? 0xE70D : 0xE76C, (RectI){r.x + SC(1), r.y, SC(18), r.h},
                 SC(9), P->dim);
        ex_text(EXG_NAME[L->grp[g].bucket], r.x + SC(20), r, g_exm ? SC(14) : L->text_h, P->text);
    }
}
// The chevron (or a double-click) folds a group, the name selects it.
static bool ex_group_click(const Layout* L, const InputState* in) {
    if (in->y < L->list.y + L->list_head_h || in->y >= L->list.y + L->list.h) return false;
    for (int g = 0; g < L->grp_n; g++) {
        RectI r = ex_head_rect(L, g);
        if (!inside(&r, in->x, in->y)) continue;
        blur_fields();
        if (in->x < r.x + SC(20) || in->double_click) {
            g_exg_closed ^= 1u << L->grp[g].bucket;
            return true;
        }
        sel_clear();
        if (ex_rows(L, g))
            for (int k = 0; k < L->grp[g].n; k++) sel_add(L->grp[g].first + k);
        g_app.selected = ex_rows(L, g) ? L->grp[g].first : -1;
        return true;
    }
    return false;
}

// An icon's name: up to three centred lines, like Explorer.
static void ex_wrap_name(const char* s, int x, int y, int w, int px, Color c) {
    int lh = renderer_text_height(g_app.renderer, (float)px);
    for (int k = 0; k < 3 && *s; k++, y += lh) {
        char b[600];
        int len = (int)strlen(s), n = renderer_text_fit(g_app.renderer, s, (float)px, w);
        if (n < len && k < 2 && n > 0) {
            int sp = n;                                // break at a space
            while (sp > 0 && s[sp] != ' ') sp--;
            if (sp > 0) n = sp;
            if (n > (int)sizeof b - 1) n = (int)sizeof b - 1;
            memcpy(b, s, (size_t)n);
            b[n] = '\0';
            s += n;
            while (*s == ' ') s++;
        } else {
            fit_text(s, b, sizeof b, w, px);
            s += len;
        }
        text_px(b, x + (w - (int)measure_px(b, px)) / 2, y, px, c);
    }
}

// ---- Details columns, worded like Explorer ----
static void ex_date(uint64_t filetime, char* out, size_t cap) {
    FILETIME ft = {(DWORD)filetime, (DWORD)(filetime >> 32)}, lf;
    SYSTEMTIME st;
    wchar_t d[64], t[64], all[132];
    out[0] = '\0';
    if (!filetime || !FileTimeToLocalFileTime(&ft, &lf) || !FileTimeToSystemTime(&lf, &st))
        return;
    if (!GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &st, NULL, d, 64) ||
        !GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, &st, NULL, t, 64))
        return;
    lstrcpyW(all, d);
    lstrcatW(all, L" ");
    lstrcatW(all, t);
    if (!WideCharToMultiByte(CP_UTF8, 0, all, -1, out, (int)cap, NULL, NULL)) out[0] = '\0';
}
static void ex_size(uint64_t bytes, char* out, size_t cap) {      // "1,234 KB"
    char raw[32];
    int n = snprintf(raw, sizeof raw, "%llu", (unsigned long long)((bytes + 1023) / 1024));
    size_t o = 0;
    for (int i = 0; i < n && o + 6 < cap; i++) {
        if (i && (n - i) % 3 == 0) out[o++] = ',';
        out[o++] = raw[i];
    }
    snprintf(out + o, cap - o, " KB");
}
// Windows' registered type name, asked once per extension (no file access).
static const char* ex_type(const DirEntry* e) {
    static struct { char ext[24]; char name[80]; } c[128];
    static int n = 0, next = 0;
    if (e->is_directory) return "File folder";
    const char* ext = get_file_extension(e->name);
    if (!ext[0] || strlen(ext) >= sizeof c[0].ext) return "File";
    for (int i = 0; i < n; i++)
        if (_stricmp(c[i].ext, ext) == 0) return c[i].name;
    int k = n < 128 ? n++ : (next = (next + 1) % 128);
    char probe[40];
    SHFILEINFOA fi;
    memset(&fi, 0, sizeof fi);
    snprintf(probe, sizeof probe, "x.%s", ext);
    snprintf(c[k].ext, sizeof c[k].ext, "%s", ext);
    if (SHGetFileInfoA(probe, FILE_ATTRIBUTE_NORMAL, &fi, sizeof fi,
                       SHGFI_TYPENAME | SHGFI_USEFILEATTRIBUTES) && fi.szTypeName[0])
        snprintf(c[k].name, sizeof c[k].name, "%s", fi.szTypeName);
    else
        snprintf(c[k].name, sizeof c[k].name, "%s File", ext);
    return c[k].name;
}

static void ex_draw_header(const Layout* L, const InputState* in) {
    fill(L->list.x, L->list.y, L->list.w, L->list_head_h, P->bg);
    if (mode_is_grid()) return;
    static const char* nm[4] = {"Name", "Size", "Date modified", "Type"};
    if (is_bin(g_app.current_path)) nm[2] = "Date deleted";
    else nm[2] = "Date modified";
    for (int i = 0; i < L->hdr_count; i++) {
        if (i > 0 && !col_shown(L, i)) continue;
        RectI h = L->hdr[i];
        if (inside(&h, in->x, in->y))
            fill(h.x - (i ? SC(6) : 0), h.y, h.w + SC(6), h.h, P->row_hover);
        char f[48];
        fit_text(nm[i], f, sizeof f, h.w, SC(12));
        int x = i == 1 ? L->col_size_right - (int)measure_px(f, SC(12)) : h.x;
        ex_text(f, x, h, SC(12), P->dim);
        bool own = ex_groupable(g_app.current_path);
        if ((own ? g_exg_key : g_app.sort_key) == i)   // small arrow on top
            ex_glyph((own ? g_exg_dir : g_app.sort_dir) > 0 ? 0xE70E : 0xE70D,
                     (RectI){h.x, h.y, h.w, SC(9)}, SC(7), P->dim);
        if (i > 0) {
            int k = g_col_drag >= 0 ? g_col_drag : col_divider_at(L, in->x, in->y);
            vline(h.x - SC(6), h.y + SC(6), h.y + h.h - SC(6),
                  k == i - 1 ? P->accent : P->border);
        }
    }
}

// ---- status bar: "16 items | 1 item selected 32.0 KB" + view buttons ----
static void ex_draw_status(const Layout* L, const InputState* in, bool active) {
    fill(L->status.x, L->status.y, L->status.w, L->status_h, P->bg);
    char t[700];
    Color c = P->dim;
    if (active && g_app.status_msg[0] && tick_before(g_status_until)) {
        snprintf(t, sizeof t, "%s", g_app.status_msg);
        c = P->text;
    } else {
        unsigned n = (unsigned)g_app.view_count;
        int len = snprintf(t, sizeof t, "%u item%s", n, n == 1 ? "" : "s");
        if (g_sel_n > 0 && n > 0) {
            unsigned long long bytes = 0;
            int files = 0;
            for (int i = 0; i < g_sel_n; i++) {
                int vi = g_sel[i];
                if (vi < 0 || (size_t)vi >= g_app.view_count) continue;
                int ei = g_app.view[vi];
                if (ei < 0 || (size_t)ei >= g_app.count) continue;
                if (g_app.entries[ei].is_directory) continue;
                bytes += g_app.entries[ei].size;
                files++;
            }
            len += snprintf(t + len, sizeof t - len, "    |    %d item%s selected", g_sel_n,
                            g_sel_n == 1 ? "" : "s");
            if (files == g_sel_n) {
                char sz[32];
                format_size(bytes, sz, sizeof sz);
                snprintf(t + len, sizeof t - len, "  %s", sz);
            }
        }
    }
    char f[700];
    fit_text(t, f, sizeof f, L->count_lbl.w, SC(12));
    ex_text(f, L->count_lbl.x, L->status, SC(12), c);
    for (int i = 0; i < 2; i++) {
        RectI b = {L->view_btn.x + i * L->view_btn.w / 2, L->view_btn.y,
                   L->view_btn.w / 2, L->view_btn.h};
        bool cur = !ex_tiles() && (i == 0 ? g_app.view_mode == MODE_DETAILS
                                          : mode_is_grid() && !ex_compact());
        if (b.w <= 0) break;
        if (cur || (active && inside(&b, in->x, in->y)))
            rrect(b.x, b.y, b.w, b.h, SC(3), cur ? P->btn_hover : P->btn, COLOR_BLACK, 0.0f);
        ex_glyph(i == 0 ? 0xE8FD : 0xE91B, b, SC(14), P->text);
    }
}

// ---- right-click: Windows 11's short menu ----
// "Show more options" re-opens the full system menu at the same spot.
static char g_side_shell[1024];       // the side row's name for the shell

static bool ex_side_virtual(void) {   // This PC, Gallery, Network: no folder
    return g_ctx_onside && (g_side_shell[0] == ':') && strcmp(g_side_shell, EX_HOME) != 0;
}
static void ex_build_short(bool is_dir, bool multi) {
    static char star[64];
    char tar[MAX_PATH + 16];
    g_m_n = 0;
    g_sub_open = -1;
    DirEntry* e = ctx_target();
    const char* p = e ? e->path : "";
    bool virt = g_ctx_onside && g_side_shell[0] == ':';      // shell pages
    bool net = g_ctx_onside && strcmp(g_side_shell, EX_NETWORK) == 0;
    bool drive = is_drive_root(p);
    if (!multi) {
        if (!g_ctx_onside) ctx_add_h("Open", CTX_CMD_OPEN, true, "Enter");
        if (is_dir && !net) {
            ctx_add("Open in new tab", CTX_CMD_OPEN_TAB, g_ws_n < TAB_MAX);
            ctx_add("Open in new window", CTX_CMD_EX_NEWWIN, true);
            ctx_add("Open in split", CTX_CMD_OPEN_PANE, true);
        }
        if (is_dir && p[0] && !virt)
            ctx_add(ex_pinned(p) ? "Unpin from Quick access" : "Pin to Quick access",
                    CTX_CMD_EX_PIN, true);
        if (p[0] && !virt) {
            snprintf(star, sizeof star, "%s wheel", kb(CMD_WHEEL2));
            ctx_add_h(fav_has(p) ? "Remove from Star" : "Add to Star", CTX_CMD_EX_STAR,
                      true, star);
        }
    }
    if (!virt) {
        if (!drive) {
            ctx_add_sub("Compress to...", ex_tar_path(tar, sizeof tar));
            ctx_sub_add("ZIP File", CTX_CMD_EX_ZIP, true);
            ctx_sub_add("7z File", CTX_CMD_EX_7Z, true);
            ctx_sub_add("TAR File", CTX_CMD_EX_TAR, true);
            ctx_sub_add("Additional options", CTX_CMD_EX_ZIPMORE, true);
            ctx_sub_end();
        }
        ctx_add_h("Copy as path", CTX_CMD_COPY_PATH, true, "Ctrl+Shift+C");
        ctx_add_h("Properties", CTX_CMD_PROPERTIES, true, "Alt+Enter");
        ctx_add_sep();
        if (is_dir && !multi) ctx_add("Open in Terminal", CTX_CMD_TERMINAL, true);
        ctx_add_sep();
    }
    ctx_add("Show more options", CTX_CMD_SHELL_MENU, true);
    ctx_map_roots();
}

// -- the rows in Windows 11's order: ours, plus the system's own ones ---
static int ex_sys(const char* verb) {                  // by verb, -1 = none
    if (g_ex_base < 0 || !g_xm_shell) return -1;
    for (int i = 0; i < g_xm_shell_n && g_ex_base + i < g_xn_n; i++)
        if (g_xm_shell[i].parent < 0 && _stricmp(g_xm_shell[i].verb, verb) == 0)
            return g_ex_base + i;
    return -1;
}
static void ex_put(int node, unsigned glyph) {
    if (node < 0) return;
    if (glyph) g_xn[node].glyph = glyph;
    xm_root_push(node);
}
static void ex_row(int cmd) { ex_put(xm_app_row(cmd), 0); }
static void ex_sep(void) { xm_root_push(xm_add(NULL, XK_SEP, XA_APP, -1, 0, true, -1)); }
// A row the system will fill in a moment: greyed, so nothing jumps.
static void ex_wait(const char* label, unsigned glyph) {
    if (g_ex_base >= 0 || !g_xm_gen || g_xm_ver < 0) return;
    ex_put(xm_add(label, XK_ITEM, XA_APP, -1, 0, false, -1), glyph);
}
static bool ex_is_tool(const char* label) {            // the lower section
    return strstr(label, "File Locksmith") || strstr(label, "PowerRename") ||
           strstr(label, "Image Resizer");
}
static void ex_tools(bool rename) {
    char seen[8][128];                                 // Windows may list one twice
    int ns = 0;
    for (int i = g_ex_base; i >= 0 && i < g_xn_n && i < g_ex_base + g_xm_shell_n; i++) {
        if (g_xn[i].parent != -1 || g_xn[i].kind != XK_ITEM || !ex_is_tool(g_xn[i].label) ||
            (!rename && strstr(g_xn[i].label, "PowerRename")))
            continue;
        bool dup = false;
        for (int k = 0; k < ns; k++) dup |= strcmp(seen[k], g_xn[i].label) == 0;
        if (dup) continue;
        if (ns < 8) snprintf(seen[ns++], sizeof seen[0], "%s", g_xn[i].label);
        ex_put(i, g_xn[i].icon ? 0 : strstr(g_xn[i].label, "Locksmith") ? 0xE72E
                  : strstr(g_xn[i].label, "Resizer") ? 0xE799 : 0xE8AC);
    }
}
static void ex_start_pin(void) {
    ex_wait("Pin to Start", 0xE718);
    ex_put(ex_sys("PinToStartScreen"), 0xE718);
    ex_put(ex_sys("UnpinFromStartScreen"), 0xE77A);
}
static void ex_compose(void) {
    if (g_xm_bg) {
        static const char* sub[3] = {"View", "Sort by", "Group by"};
        for (int i = 0; i < 3; i++) ex_put(xm_app_sub(sub[i]), 0);
        ex_row(CTX_CMD_REFRESH);
        ex_sep();
        ex_row(CTX_CMD_PASTE);
        ex_row(CTX_CMD_PASTE_SHORTCUT);
        ex_sep();
        int nw = -1;
        for (int i = g_ex_base; i >= 0 && i < g_xn_n; i++)
            if (g_xn[i].parent == -1 && g_xn[i].kind == XK_SUB &&
                _stricmp(g_xn[i].label, "New") == 0) { nw = i; break; }
        ex_put(nw >= 0 ? nw : xm_app_sub("New"), 0xE710);
        ex_row(CTX_CMD_PROPERTIES);
        ex_sep();
        ex_row(CTX_CMD_TERMINAL);
        ex_tools(true);
        ex_sep();
        ex_row(CTX_CMD_SHELL_MENU);
        xm_root_trim();
        return;
    }
    bool multi = g_sel_n > 1 && !g_ctx_onside, file = !multi && !g_xm_dir;
    DirEntry* e = ctx_target();
    ex_row(CTX_CMD_OPEN);
    if (file) {
        int ow = -1;
        for (int i = g_ex_base; i >= 0 && i < g_xn_n; i++)
            if (g_xn[i].parent == -1 && g_xn[i].kind == XK_SUB &&
                _stricmp(g_xn[i].label, "Open with") == 0) { ow = i; break; }
        ex_wait("Open with", 0xE7AC);
        ex_put(ow >= 0 ? ow : ex_sys("openas"), 0xE7AC);
        ex_put(ex_sys("extract"), 0xE8B7);
        // the modern commands of apps (Edit in Notepad, Edit with Paint...)
        for (int i = 0; g_ex_base >= 0 && i < g_xm_shell_n && g_ex_base + i < g_xn_n; i++)
            if (g_xm_shell[i].parent < 0 && g_xm_shell[i].verb[0] == '{' &&
                g_xm_shell[i].kind == SHM_ITEM && !ex_is_tool(g_xm_shell[i].text))
                ex_put(g_ex_base + i, g_xn[g_ex_base + i].icon ? 0 : 0xE70F);
        ex_put(ex_sys("setdesktopwallpaper"), 0xE7F4);
        ex_put(ex_sys("rotate90"), 0xE7AD);
        ex_put(ex_sys("rotate270"), 0xE7A7);
        ex_put(ex_sys("pintohomefile"), 0xE728);
    }
    ex_row(CTX_CMD_OPEN_TAB);
    ex_row(CTX_CMD_EX_NEWWIN);
    ex_row(CTX_CMD_OPEN_PANE);
    if (!multi && !file) {
        ex_put(xm_app_row(CTX_CMD_EX_PIN), e && ex_pinned(e->path) ? 0xE77A : 0xE718);
        ex_start_pin();
    }
    if (e && !multi && is_drive_root(e->path)) ex_put(ex_sys("format"), 0xEDA2);
    ex_row(CTX_CMD_EX_STAR);
    if (ex_side_virtual()) {
        ex_put(ex_sys("Manage"), 0xE90F);
        ex_put(ex_sys("connectNetworkDrive"), 0xE8CE);
        ex_put(ex_sys("disconnectNetworkDrive"), 0xE8CD);
        ex_put(ex_sys("properties"), 0xE946);
    }
    ex_put(xm_app_sub("Compress to..."), 0);
    ex_row(CTX_CMD_COPY_PATH);
    ex_row(CTX_CMD_PROPERTIES);
    ex_sep();
    ex_tools(!g_ctx_onside);
    ex_row(CTX_CMD_TERMINAL);
    ex_sep();
    ex_row(CTX_CMD_SHELL_MENU);
    xm_root_trim();
}

// Right-click on a row of the navigation pane (row -1 = the same row again,
// for "Show more options").
static void ex_open_side(int row, int x, int y) {
    xm_close();
    if (row >= 0 && row < g_side_n) {
        const SideRow* s = &g_side[row];
        memset(&g_side_ent, 0, sizeof g_side_ent);
        g_side_ent.is_directory = true;
        g_side_ent.icon_idx = g_side_ent.tbmp_idx = g_side_ent.ct_tbmp_idx = -1;
        snprintf(g_side_ent.name, sizeof g_side_ent.name, "%s", s->label);
        snprintf(g_side_ent.path, sizeof g_side_ent.path, "%s", s->path);
        snprintf(g_side_shell, sizeof g_side_shell, "%s",
                 row == 0 ? EX_HOME : is_this_pc(s->path)
                     ? "::{20D04FE0-3AEA-1069-A2D8-08002B30309D}" : s->path);
        if (_stricmp(s->path, EX_GALLERY) == 0)        // opens as its folder
            snprintf(g_side_ent.path, sizeof g_side_ent.path, "%s\\Pictures",
                     platform_get_home_directory());
    }
    g_ex_more = g_ex_more_next;
    g_ex_more_next = false;
    g_xm_bg = false;
    g_xm_view = -1;
    g_xm_dir = true;
    g_ctx_onside = true;
    char* one[1] = {g_side_shell};
    xm_ask(one, 1, false, (GetKeyState(VK_SHIFT) & 0x8000) != 0, true);
    xm_open_common(x, y);
}

// Right-click on the address bar.
static void ex_open_addr(int x, int y) {
    xm_close();
    g_ctx_view = -1;
    g_ctx_bg = true;
    g_ctx_tab = -1;
    g_ctx_x = x;
    g_ctx_y = y;
    g_ctx_focus = g_ctx_sub_focus = -1;
    g_m_open = g_sub_open = -1;
    g_m_n = 0;
    ctx_add("Copy address", CTX_CMD_EX_ADDRCOPY, true);
    ctx_add("Edit address", CTX_CMD_EX_ADDREDIT, true);
    ctx_map_roots();
    g_ctx_open = true;
}

// The icon strip on top of the menu (instead of the search box; typing
// still searches and brings the box back).
static int ex_strip_cmds(int* c) {
    int n = 0;
    if (!g_exm || g_xm_bg) return 0;
    if (g_ctx_onside) {                                // Windows: only Copy
        if (g_side_shell[0] != ':') c[n++] = CTX_CMD_COPY;
        return n;
    }
    c[n++] = CTX_CMD_CUT;
    c[n++] = CTX_CMD_COPY;
    if (g_sel_n <= 1 && g_xm_dir) c[n++] = CTX_CMD_EX_PASTEIN;
    c[n++] = CTX_CMD_RENAME;
    if (!g_xm_dir) c[n++] = CTX_CMD_EX_SHARE;
    c[n++] = CTX_CMD_DELETE;
    return n;
}
static int ex_strip_n(void) { int c[6]; return ex_strip_cmds(c); }
static bool ex_strip_on(void) { return g_exm && !g_xm_q[0]; }
static RectI ex_strip_rect(int i) {
    const RectI* r = &g_xp[0].r;
    int w = (r->w - SC(12)) / 5;
    if (w > SC(58)) w = SC(58);
    return (RectI){r->x + SC(6) + i * w, r->y + SC(5), w, SC(30)};
}
static bool ex_strip_enabled(int cmd) {
    switch (cmd) {
    case CTX_CMD_COPY: return true;
    case CTX_CMD_EX_PASTEIN: {
        DirEntry* e = ctx_target();
        return e && !is_drive_root(e->path) && clip_can_paste();
    }
    case CTX_CMD_EX_SHARE: return ex_sys("Windows.ModernShare") >= 0;
    case CTX_CMD_RENAME: return g_sel_n <= 1 && !sel_lock();
    default: return !sel_lock();
    }
}
static void ex_draw_strip(void) {
    int c[6], n = ex_strip_cmds(c);
    if (n == 0) return;
    InputState* in = platform_get_input();
    for (int i = 0; i < n; i++) {
        RectI r = ex_strip_rect(i);
        bool en = ex_strip_enabled(c[i]);
        if (en && inside(&r, in->x, in->y))
            rrect(r.x + SC(4), r.y, r.w - SC(8), r.h, SC(4), P->btn_hover, COLOR_BLACK, 0.0f);
        ex_icon(c[i], r.x + (r.w - SC(16)) / 2, r.y + (r.h - SC(16)) / 2, SC(16),
                en ? P->text : mixc(P->panel, P->text, 0.35f));
    }
    hline(g_xp[0].r.x + 1, g_xp[0].r.x + g_xp[0].r.w - 1, g_xp[0].r.y + SC(38), P->border);
}
static bool ex_strip_click(int x, int y) {
    int c[6], n = ex_strip_cmds(c);
    for (int i = 0; i < n; i++) {
        RectI r = ex_strip_rect(i);
        if (!inside(&r, x, y)) continue;
        if (!ex_strip_enabled(c[i])) return true;
        if (c[i] == CTX_CMD_EX_SHARE) {                // Windows' share sheet
            xm_run(ex_sys("Windows.ModernShare"));
            return true;
        }
        int view = g_xm_view;
        bool side = g_ctx_onside;
        xm_close();
        g_ctx_view = view;
        g_ctx_bg = false;
        g_ctx_onside = side;
        ctx_run(c[i]);
        g_ctx_onside = false;
        return true;
    }
    return false;
}

// ---- first start: which style? (before the welcome tour) ----
static RectI g_exc_card[2];
static int g_exc_sel = 0;
static void ex_choose(int i) {
    ex_set_mode(i == 0);
    g_welcome_step = 0;                    // on to the tour: the keyboard
    tour_keys();
}
static void ex_draw_chooser(const Layout* L, const InputState* in) {
    int ww = 0, hh = 0;
    platform_window_size(&ww, &hh);
    fill(0, 0, ww, hh, (Color){0, 0, 0, 0.55f});
    int pw = SC(720), ph = SC(390);
    if (pw > ww - SC(24)) pw = ww - SC(24);
    int px = (ww - pw) / 2, py = (hh - ph) / 2;
    rrect(px, py, pw, ph, SC(12), P->panel, P->border, 1.0f);
    RectI t = {px, py + SC(24), pw, SC(28)};
    text_centered_px("Choose your style", &t, SC(22), P->text);
    t.y += SC(36);
    t.h = L->text_med;
    text_centered_px("Same features and shortcuts. Switch any time at the top of the window.",
                     &t, L->text_med, P->dim);
    static const char* nm[2] = {"File Explorer", "NovaFile"};
    static const char* ds[2] = {"The look you already know", "The original NovaFile look"};
    int cw = (pw - SC(72)) / 2;
    for (int i = 0; i < 2; i++) {
        RectI c = {px + SC(24) + i * (cw + SC(24)), py + SC(96), cw, SC(264)};
        g_exc_card[i] = c;
        if (inside(&c, in->x, in->y)) g_exc_sel = i;
    }
    for (int i = 0; i < 2; i++) {
        RectI c = g_exc_card[i];
        bool hot = g_exc_sel == i;
        rrect(c.x, c.y, c.w, c.h, SC(10), hot ? P->btn : P->panel,
              hot ? P->accent : P->border, hot ? 2.0f : 1.0f);
        // a small drawing of the window in that style's own colours
        const Palette* q = i == 0 ? ex_palette() : pal_at(g_pal_idx);
        RectI m = {c.x + SC(14), c.y + SC(14), c.w - SC(28), SC(176)};
        rrect(m.x, m.y, m.w, m.h, SC(6), q->bg, q->border, 1.0f);
        int bar = i == 0 ? SC(46) : SC(30), side = m.w / 4;
        fill(m.x + 1, m.y + SC(3), m.w - 2, bar, q->toolbar);
        rrect(m.x + SC(8), m.y + SC(5), SC(60), SC(9), SC(3), q->selected, q->selected, 1.0f);
        rrect(m.x + SC(40), m.y + SC(18), m.w - SC(110), SC(9), SC(3), q->field, q->border, 1.0f);
        rrect(m.x + m.w - SC(62), m.y + SC(18), SC(54), SC(9), SC(3), q->field, q->border, 1.0f);
        if (i == 0)
            for (int k = 0; k < 8; k++)
                fill(m.x + SC(10) + k * SC(18), m.y + SC(35), SC(9), SC(7), q->dim);
        else
            rrect(m.x + SC(4), m.y + bar + SC(6), side - SC(6), m.h - bar - SC(12), SC(4),
                  q->panel, q->border, 1.0f);
        for (int k = 0; k < 8; k++) {
            int y = m.y + bar + SC(13) + k * SC(14);
            fill(m.x + SC(12), y, SC(7), SC(6), q->folder);
            fill(m.x + SC(23), y + SC(1), side - SC(40), SC(4), q->dim);
            if (k == 2) fill(m.x + side + SC(4), y - SC(4), m.w - side - SC(8), SC(13), q->selected);
            fill(m.x + side + SC(12), y, SC(7), SC(6), q->folder);
            fill(m.x + side + SC(24), y + SC(1), SC(54) + (k * 7 % 4) * SC(9), SC(4), q->text);
            fill(m.x + m.w - SC(60), y + SC(1), SC(44), SC(4), q->dim);
        }
        RectI n = {c.x, c.y + SC(202), c.w, SC(20)};
        text_centered_px(nm[i], &n, SC(16), P->text);
        n.y += SC(27);
        text_centered_px(ds[i], &n, L->text_small, P->dim);
    }
}
static void ex_chooser_key(int k) {
    if (k == VK_LEFT) g_exc_sel = 0;
    else if (k == VK_RIGHT) g_exc_sel = 1;
    else if (k == VK_RETURN || k == VK_SPACE) ex_choose(g_exc_sel);
    else if (k == VK_ESCAPE) ex_choose(g_exm ? 0 : 1);       // keep as it is
}
static void ex_chooser_mouse(const InputState* in) {
    for (int i = 0; i < 2; i++)
        if (inside(&g_exc_card[i], in->x, in->y)) { ex_choose(i); return; }
}
