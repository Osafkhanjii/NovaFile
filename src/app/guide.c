// ============================================================
// The guide (included by settings_ui.c): rest the mouse on a shortcut or a
// setting and one small window acts out what it does.
//   guide_note()  - "the mouse is on this command" (Settings, F1 page)
//   gd_scene()    - what the small window looks like at one moment
//   gd_window()   - draws that window (one drawer for every command)
// No pictures, no video, no memory: a scene is a few numbers, drawn with
// the app's own boxes and text, only while the mouse rests there.  After
// GD_LOOPS rounds it stands still and costs nothing.
// ============================================================
enum { GV_ROWS, GV_LIST, GV_TREE, GV_ICONS, GV_XL };
enum { GB_NONE, GB_MENU, GB_SETTINGS, GB_KEYS, GB_DETAILS, GB_WHEEL };
#define GD_F      14
#define GD_WAIT   350                  // ms of rest before it opens
#define GD_FIRST  800                  // ms before the first key press
#define GD_LOOPS  4
typedef struct {
    int win, scale;                    // window size and interface size, %
    int tab_n, tab_on, tab_in, tab_at[4];      // last tab's width %, places %
    const char* tab[4];
    const char* path;  int path_n;     // letters shown (-1 all)
    bool path_edit, path_sel;
    const char* find;  int find_n;     // letters typed (-1: not used)
    bool find_hl;
    int nav;                           // lit arrow: 0 back, 1 forward, 2 up
    int side, side_new, bar;           // sidebar, its new line, buttons row, %
    int split, pane;                   // second side %, the used one
    int view, size, top;               // view, icon size %, rows scrolled x100
    const char* f[2][GD_F];            // "dTrip": kind letter, then the name
    int show[2][GD_F], n[2];
    unsigned sel[2], dim;
    bool plain, pic, star;  int loaded;
    const char* edit;  int edit_row, edit_n;   // renaming
    int box, box_p;
    const char* note;                  // a small label at the bottom
    int ptr_x, ptr_y;                  // the mouse, % of the stage (-1 none)
    const char* fly;  int fly_x, fly_y;
    bool other;                        // another app stands beside it
} Gd;

static const char* const GD_A[] = {"dTrip", "dWork", "pBeach.jpg", "pPhoto.jpg", "tNotes.txt", "pZoo.png", NULL};
static const char* const GD_B[] = {"pHill.jpg", "pSea.jpg", "vBoat.mp4", NULL};
static const char* const GD_H[] = {"dDesktop", "dDocuments", "dDownloads", "dMusic", "dPictures", NULL};
static const char* const GD_M[] = {"vSong 1.mp3", "vSong 2.mp3", "vSong 3.mp3", NULL};
static const char* const GD_T[] = {"dTrip", "p  Hill.jpg", "p  Sea.jpg", "dWork", "t  Plan.txt", "pBeach.jpg", NULL};
static const char* const GD_S[] = {"dPhotos", "pBeach.jpg", "pPhoto.jpg", "tNotes.txt", "pmy-photo.png", "pZoo.png", NULL};
static const char* const GD_N[] = {"pPhoto 1.jpg", "pphoto 2.jpg", "pmy-photo.png", "tTelephoto.txt", "pZoo.png", NULL};
static const char* const GD_L[] = {"pPhoto 1.jpg", "pPhoto 2.jpg", "pPhoto 3.jpg", "pPhoto 4.jpg", "pPhoto 5.jpg",
    "pPhoto 6.jpg", "pPhoto 7.jpg", "pPhoto 8.jpg", "pPhoto 9.jpg", "pPhoto 10.jpg", "pPhoto 11.jpg", "pPhoto 12.jpg", NULL};

static void gd_files(Gd* g, int pane, const char* const* f) {
    int n = 0;
    for (; f[n] && n < GD_F; n++) { g->f[pane][n] = f[n]; g->show[pane][n] = 100; }
    g->n[pane] = n;
}
static void gd_go(Gd* g, const char* path, const char* const* f) { g->path = path; gd_files(g, 0, f); }
static void gd_add(Gd* g, int pane, const char* f, int show) {
    if (g->n[pane] >= GD_F) return;
    g->f[pane][g->n[pane]] = f;
    g->show[pane][g->n[pane]++] = show;
}
static int gd_part(int t, int from, int len) {     // 0..100, soft at both ends
    if (t <= from) return 0;
    if (t >= from + len) return 100;
    float p = (float)(t - from) / (float)len;
    return (int)(p * p * (3.0f - 2.0f * p) * 100.0f);
}
static int gd_mix(int a, int b, int p) { return a + (b - a) * p / 100; }

// "Second key" commands do the same as the first one.
static int gd_same(int id) {
    switch (id) {
    case CMD_SEARCH2:   return CMD_FOCUS_SEARCH;
    case CMD_ADDR_SEL2: return CMD_ADDR_SEL;
    case CMD_OPEN2:     return CMD_OPEN;
    case CMD_UP2: case CMD_UP3: return CMD_UP;
    case CMD_SEL_LEFT:  return CMD_SEL_UP;
    case CMD_SEL_RIGHT: return CMD_SEL_DOWN;
    case CMD_CTX_MENU2: return CMD_CTX_MENU;
    case CMD_WHEEL2:    return CMD_WHEEL;
    case GD_WHEEL:      return CMD_ZOOM;
    case GD_ALTWHEEL:   return CMD_SCALE_UP;
    case GD_SIDEBTN:    return CMD_BACK;
    }
    return id;
}
// How often the key is pressed in one round, and the time between.
static void gd_plan(int id, int* count, int* gap, int* rest) {
    *count = 1; *gap = 900; *rest = 1900;
    switch (id) {
    case CMD_SIDEBAR: case CMD_VIEW: case CMD_WIN_MAX: case CMD_PANE_MAX: case CMD_ALTGEST:
        *count = 2; *gap = 1500; break;
    case CMD_SCALE_UP: case CMD_SCALE_DOWN: case CMD_CYCLE_TAB: *count = 2; break;
    case CMD_SEL_UP: case CMD_SEL_DOWN: case CMD_ZOOM_IN: case CMD_ZOOM_OUT:
        *count = 3; *gap = 600; break;
    case CMD_ZOOM: *count = 4; *gap = 600; break;
    case CMD_VIEW_1: *count = 4; break;
    case CMD_RESTORE_SESSION: case CMD_DEEP: case CMD_COPY: case CMD_CUT: *rest = 3000; break;
    }
}

// The small window at one moment: k = presses so far, el = ms since the
// last one, p = that press's change in %.  False: nothing to show.
static bool gd_scene(Gd* g, int id, int k, int el, int p) {
    memset(g, 0, sizeof *g);
    g->win = g->scale = g->side = g->size = g->tab_in = 100;
    g->tab_n = 2;
    g->tab[0] = "Files"; g->tab[1] = "Music"; g->tab[2] = "Home";
    for (int i = 0; i < 4; i++) g->tab_at[i] = i * 100;
    g->path_n = g->find_n = g->nav = g->ptr_x = g->edit_row = -1;
    g->loaded = GD_F;
    gd_go(g, "Files", GD_A);
    gd_files(g, 1, GD_H);
    bool on = k > 0;
    int n;
    switch (id) {
    // ---- the window ----
    case CMD_SET_OPEN: g->box = GB_SETTINGS; g->box_p = p; break;
    case CMD_HELP:     g->box = GB_KEYS; g->box_p = p; break;
    case CMD_ESCAPE:   g->box = GB_MENU; g->box_p = 100 - p; break;
    case CMD_QUIT:     g->win = 100 - p; g->note = p == 100 ? "Closed. Your tabs are saved" : NULL; break;
    case CMD_SIDEBAR:  g->side = k & 1 ? 100 - p : on ? p : 100; break;
    case CMD_EXMODE:   g->bar = p; break;
    case CMD_WIN_MAX:  g->win = k & 1 ? gd_mix(62, 100, p) : on ? gd_mix(100, 62, p) : 62; break;
    case CMD_REFRESH:
        gd_add(g, 0, "pNew photo.jpg", p);
        if (on) { g->sel[0] = 1u << 6; g->note = "A new file shows up"; }
        break;
    // ---- views ----
    case CMD_VIEW:   g->view = k & 1 ? GV_ICONS : GV_ROWS; break;
    case CMD_VIEW_1: g->view = k; if (k == GV_TREE) gd_files(g, 0, GD_T); break;
    case CMD_VIEW_2: g->view = on ? GV_LIST : GV_ROWS; break;
    case CMD_VIEW_3: if (on) { g->view = GV_TREE; gd_files(g, 0, GD_T); } break;
    case CMD_VIEW_4: g->view = on ? GV_ICONS : GV_ROWS; break;
    case CMD_VIEW_5: g->view = on ? GV_XL : GV_ROWS; break;
    case CMD_ZOOM_IN: case CMD_ZOOM_OUT: case CMD_ZOOM:
        n = id == CMD_ZOOM && k > 2 ? 200 - (k - 3) * 100 - p : on ? (k - 1) * 100 + p : 0;
        if (id == CMD_ZOOM_OUT) n = 300 - n;
        g->view = GV_ICONS;
        g->size = 70 + n * 30 / 100;
        break;
    case CMD_SCALE_UP: case CMD_SCALE_DOWN:
        n = on ? (k - 1) * 100 + p : 0;
        g->scale = 100 + (id == CMD_SCALE_UP ? n : 200 - n) * 17 / 100;
        break;
    case CMD_THUMBS: g->view = GV_ICONS; g->plain = !on; break;
    case CMD_CTDOC:  g->view = GV_XL; g->pic = on; break;
    case CMD_BURST:  g->view = GV_ICONS; g->loaded = on ? el / 70 : 0; break;
    // ---- tabs ----
    case CMD_NEW_TAB:
        if (on) { g->tab_n = 3; g->tab_in = p; g->tab_on = 2; gd_go(g, "Home", GD_H); }
        break;
    case CMD_CLOSE_TAB:
        g->tab_n = 3; g->tab_in = 100 - p; g->tab_on = on ? 1 : 2;
        gd_go(g, on ? "Music" : "Home", on ? GD_M : GD_H);
        break;
    case CMD_CYCLE_TAB:
        g->tab_n = 3; g->tab_on = k;
        gd_go(g, g->tab[k], k == 0 ? GD_A : k == 1 ? GD_M : GD_H);
        break;
    case CMD_SHIFT_TAB_L: case CMD_SHIFT_TAB_R:
        g->tab_n = 3; g->tab_on = 1;
        n = id == CMD_SHIFT_TAB_L ? 0 : 2;
        g->tab_at[1] += n ? p : -p;
        g->tab_at[n] += n ? -p : p;
        gd_go(g, "Music", GD_M);
        break;
    case CMD_RESTORE_SESSION:                      // close it, start it: all there
        g->tab_n = 3; g->tab_on = 1;
        gd_go(g, "Music", GD_M);
        if (el > 700) g->win = el < 1900 ? 100 - gd_part(el, 700, 300) : gd_part(el, 1900, 300);
        g->note = el <= 700 || !on ? NULL : el < 1900 ? "You close NovaFile..." : "Next start: all your tabs are back";
        break;
    // ---- search ----
    case CMD_FOCUS_SEARCH: case CMD_DEEP:
        gd_files(g, 0, GD_S);
        if (!on) break;
        g->find = "photo"; g->find_hl = true;
        g->find_n = el / 170 > 5 ? 5 : el / 170;
        if (g->find_n > 0)
            for (int i = 0; i < g->n[0]; i++)
                if (i != 0 && i != 2 && i != 4) g->show[0][i] = 100 - gd_part(el, 200, 250);
        if (id == CMD_DEEP) {
            gd_add(g, 0, "pTrip > photo 7.jpg", gd_part(el, 1300, 250));
            gd_add(g, 0, "pWork > photo 9.jpg", gd_part(el, 1500, 250));
            if (el > 1300) g->note = "Also found inside other folders";
        }
        break;
    case CMD_SEARCH_CASE: case CMD_SEARCH_BROAD: case CMD_SEARCH_WORD: case CMD_SEARCH_HL:
        gd_files(g, 0, GD_N);
        g->find = id == CMD_SEARCH_CASE ? "Photo" : "photo";
        g->find_n = 5;
        g->find_hl = id != CMD_SEARCH_HL || on;
        for (int i = 0; i < 5; i++) {
            bool a = i < 2, b = i < 4;             // found before, found after
            if (id == CMD_SEARCH_CASE) b = i == 0;
            if (id == CMD_SEARCH_WORD) b = i < 3;
            if (id == CMD_SEARCH_HL) a = b;
            g->show[0][i] = gd_mix(a ? 100 : 0, b ? 100 : 0, p);
        }
        break;
    // ---- the path ----
    case CMD_FOCUS_ADDR:
        if (on && el < 1500) { g->path = "C:\\Music"; g->path_edit = true; g->path_n = el / 130; }
        else if (on) gd_go(g, "Music", GD_M);
        break;
    case CMD_ADDR_SEL:
        if (on) { g->path = "C:\\Files"; g->path_edit = g->path_sel = true; }
        break;
    // ---- moving around ----
    case CMD_OPEN:
        if (on) gd_go(g, "Files > Trip", GD_B);
        g->sel[0] = 1;
        break;
    case CMD_UP:
        if (!on) gd_go(g, "Files > Trip", GD_B);
        else { g->nav = 2; g->sel[0] = 1; }
        break;
    case CMD_BACK:    if (!on) gd_go(g, "Music", GD_M); else g->nav = 0; break;
    case CMD_FORWARD: if (on) { gd_go(g, "Music", GD_M); g->nav = 1; } break;
    case CMD_HOME:    if (on) gd_go(g, "Home", GD_H); break;
    case CMD_SEL_UP:    g->sel[0] = 1u << (4 - k); break;
    case CMD_SEL_DOWN:  g->sel[0] = 1u << (1 + k); break;
    case CMD_SEL_FIRST: g->sel[0] = on ? 1u : 1u << 5; break;
    case CMD_SEL_LAST:  g->sel[0] = on ? 1u << 5 : 1u; break;
    case CMD_PAGE_UP: case CMD_PAGE_DOWN:
        gd_files(g, 0, GD_L);
        g->top = 600 * (id == CMD_PAGE_DOWN ? p : 100 - p) / 100;
        break;
    case GD_TYPE:
        g->sel[0] = on ? 1u << 5 : 1u;
        g->note = on ? "You typed Z" : NULL;
        break;
    // ---- files ----
    case CMD_RENAME:
        g->sel[0] = 1u << 2;
        if (on) {
            g->edit = "Sunset.jpg"; g->edit_row = 2;
            g->edit_n = el < 450 ? -1 : (el - 450) / 90;
        }
        break;
    case CMD_NEW_FOLDER:
        gd_add(g, 0, "dNew folder", p);
        if (on) g->sel[0] = 1u << 6;
        break;
    case CMD_DELETE: case CMD_DELETE_PERM:
        g->sel[0] = 1u << 2;
        g->show[0][2] = 100 - p;
        if (p == 100) g->sel[0] = 0;
        if (on) g->note = id == CMD_DELETE ? "It is in the Recycle Bin now" : "Gone forever. No way back";
        break;
    case CMD_UNDO:
        g->show[0][2] = p;
        g->note = on ? "It is back" : "Deleted by mistake...";
        if (on) g->sel[0] = 1u << 2;
        break;
    case CMD_COPY: case CMD_CUT: case CMD_PASTE:
        g->split = 100; g->side = 0;
        gd_files(g, 1, GD_B);
        g->sel[0] = 1u << 2;
        n = id == CMD_PASTE ? el : el - 1100;      // when it starts to move
        if (on) {
            int m = gd_part(n, 0, 600);
            if (id == CMD_CUT) g->dim = 1u << 2;
            g->note = id == CMD_PASTE ? "Here it is" : n < 0 ? (id == CMD_CUT ? "Ready to move" : "Copied")
                    : id == CMD_CUT ? "Paste moves it here" : "Paste puts a copy here";
            if (n > 0 && m < 100) { g->fly = "pBeach.jpg"; g->fly_x = gd_mix(8, 56, m); g->fly_y = gd_mix(56, 66, m); }
            if (m == 100) { gd_add(g, 1, "pBeach.jpg", 100); g->sel[1] = 1u << 3; g->pane = 1; }
            if (id == CMD_CUT && n > 0) g->show[0][2] = 100 - m;
        }
        break;
    case CMD_SELECT_ALL: g->sel[0] = on ? 0x3F : 1u << 1; break;
    case CMD_PROPS:    g->sel[0] = 1u << 2; g->box = GB_DETAILS; g->box_p = p; break;
    case CMD_CTX_MENU: g->sel[0] = 1u << 2; g->box = GB_MENU; g->box_p = p; break;
    case GD_MENU:
        g->sel[0] = 1u << 2; g->box = GB_MENU; g->box_p = 100;
        g->edit_n = on ? 1 : 0;                    // (its found line)
        g->note = on ? "You typed: ren" : NULL;
        break;
    // ---- two sides ----
    case CMD_SPLIT:      g->split = p; g->pane = on; break;
    case CMD_CLOSE_PANE: g->split = 100 - p; g->pane = !on; break;
    case CMD_PANE_MAX:   g->split = k & 1 ? 100 - p : on ? p : 100; break;
    case CMD_PANE_HOVER:
        g->split = 100;
        n = gd_part(el, 500, 700);
        g->ptr_x = gd_mix(35, 82, n); g->ptr_y = 72;
        g->pane = g->ptr_x > 60;
        break;
    // ---- stars and the mouse ----
    case CMD_BOOKMARK: gd_go(g, "Files > Trip", GD_B); g->side_new = p; break;
    case CMD_STARDOC:  g->star = on; g->ptr_x = 92; g->ptr_y = 34; break;
    case CMD_WHEEL:    g->ptr_x = 50; g->ptr_y = 50; g->box = GB_WHEEL; g->box_p = p; break;
    case CMD_ALTGEST:
        n = gd_part(el, 100, 450);
        g->ptr_x = !on ? 60 : k == 1 ? gd_mix(60, 35, n) : gd_mix(35, 60, n);
        g->ptr_y = 64;
        if (k == 0 || (k == 1 && n < 100) || (k == 2 && n == 100)) gd_go(g, "Music", GD_M);
        if (on && n == 100) { g->nav = k == 1 ? 0 : 1; g->note = k == 1 ? "Left: back" : "Right: forward"; }
        break;
    case GD_MIDDLE:
        g->ptr_x = 32; g->ptr_y = 36; g->sel[0] = 1;
        if (on) { g->tab_n = 3; g->tab[2] = "Trip"; g->tab_in = p; }
        break;
    case GD_OUT: case GD_IN:
        g->other = true; g->side = 0; g->win = 58;
        n = gd_part(el, 0, 900);
        if (id == GD_IN) n = 100 - n;
        g->ptr_x = gd_mix(14, 76, n); g->ptr_y = gd_mix(56, 60, n);
        if (on && n > 0 && n < 100) { g->fly = "pBeach.jpg"; g->fly_x = g->ptr_x + 2; g->fly_y = g->ptr_y + 4; }
        if (id == GD_IN) g->show[0][2] = on && n == 0 ? 100 : 0;
        g->pic = id == GD_IN ? n > 0 && (!on || n == 100) : n == 100;     // in the other app
        break;
    case GD_TAB:
        n = gd_part(el, 0, 700);
        g->ptr_x = gd_mix(24, 78, n); g->ptr_y = gd_mix(6, 62, n);
        if (on && n < 100) { g->fly = "tMusic"; g->fly_x = g->ptr_x - 6; g->fly_y = g->ptr_y - 3; }
        g->split = gd_part(el, 700, 300);
        gd_files(g, 1, GD_M);
        break;
    default: return false;
    }
    return true;
}
static bool guide_has(int id) {
    Gd g;
    return id >= 0 && gd_scene(&g, gd_same(id), 0, -1, 0);
}

// ---- drawing ----
static void gd_icon(char kind, int x, int y, int s, const Gd* g, bool first) {
    Color sun = {1.0f, 0.88f, 0.40f, 1}, edge = mixc(P->bg, P->text, 0.35f);
    int r = s / 8;
    if (kind == 'd') {
        rrect(x, y + s / 8, s / 2, s / 2, r, (Color){0.90f, 0.66f, 0.18f, 1}, COLOR_BLACK, 0.0f);
        rrect(x, y + s / 4, s, s * 5 / 8, r, (Color){1.0f, 0.80f, 0.32f, 1}, COLOR_BLACK, 0.0f);
        if (!g->pic || !first || g->other) return;
        x += s / 6; y += s / 3; s = s * 2 / 3; kind = 'p';
        rrect(x, y, s, s * 2 / 3, r, (Color){0.30f, 0.65f, 0.90f, 1}, COLOR_WHITE, 1.0f);
        rrect(x + s * 3 / 5, y + s / 8, s / 5, s / 5, s / 10, sun, COLOR_BLACK, 0.0f);
        fill(x + 1, y + s * 4 / 9, s - 2, s / 5, (Color){0.36f, 0.66f, 0.36f, 1});
        return;
    }
    if (kind == 'p' && !g->plain) {
        rrect(x, y, s, s, r, (Color){0.30f, 0.65f, 0.90f, 1}, edge, 1.0f);
        rrect(x + s * 3 / 5, y + s / 6, s / 4, s / 4, s / 8, sun, COLOR_BLACK, 0.0f);
        fill(x + 1, y + s * 5 / 8, s - 2, s * 3 / 8 - 1, (Color){0.36f, 0.66f, 0.36f, 1});
    } else if (kind == 'v') {
        rrect(x, y, s, s, r, (Color){0.24f, 0.26f, 0.34f, 1}, edge, 1.0f);
        sp_play_mark(x + s * 3 / 8, y + s / 4, s / 2, COLOR_WHITE);
    } else {
        rrect(x + s / 8, y, s * 3 / 4, s, r, (Color){0.97f, 0.97f, 0.97f, 1}, edge, 1.0f);
        for (int i = 0; i < 3; i++)
            fill(x + s / 4, y + s / 4 + i * s / 5, s / 2, s / 14 + 1, (Color){0.6f, 0.6f, 0.62f, 1});
    }
}
static void gd_text(const char* s, int x, int y, int h, int px, int w, Color c) {
    char b[80];
    if (w < px) return;
    fit_text(s, b, sizeof b, w, px);
    text_px(b, x, y + (h - px) / 2 - SP_UP / 2, px, c);
}
static void gd_pane(const Gd* g, int pane, RectI r, int px, int rh) {
    if (r.w < SC(20)) return;
    int m = px / 2, y = r.y + m / 2 - rh * g->top / 100, col = 0, x = r.x + m;
    bool grid = g->view >= GV_ICONS;
    int is = !grid ? rh * 3 / 4 : (g->view == GV_XL ? rh * 3 : rh * 3 / 2) * g->size / 100;
    int cw = grid ? is + px * 2 : r.w, ch = is + px + m * 2, cols = grid ? (r.w - m) / cw : 1;
    if (cols < 1) cols = 1;
    if (g->view == GV_LIST) cw = r.w / 2;
    for (int i = 0; i < g->n[pane]; i++) {
        const char* f = g->f[pane][i];
        const char* nm = f + 1;
        int show = g->show[pane][i];
        if (show <= 0) continue;
        bool sel = g->sel[pane] >> i & 1;
        Color tc = g->dim >> i & 1 && !pane ? P->dim : P->text;
        if (grid) {
            int cx = r.x + m + (col % cols) * cw, cy = r.y + m + (col / cols) * ch;
            col++;
            if (sel) rrect(cx, cy - m / 2, cw - m / 2, ch - m / 2, m / 2, P->selected, COLOR_BLACK, 0.0f);
            if (i >= g->loaded) rrect(cx + px, cy, is, is, SC(3), sp_line(), COLOR_BLACK, 0.0f);
            else gd_icon(f[0], cx + px - m / 2, cy, is, g, i == 0);
            char b[60];
            fit_text(nm, b, sizeof b, cw - m, px);
            text_px(b, cx + (cw - m / 2 - (int)measure_px(b, px)) / 2, cy + is + m / 2, px, tc);
            continue;
        }
        if (g->view == GV_LIST) {                  // names only, in two columns
            x = r.x + m + (col / 4) * cw;
            y = r.y + m / 2 + (col % 4) * rh;
            col++;
        }
        int in = 0;
        while (nm[in] == ' ') in++;
        nm += in;
        int h = rh * show / 100;
        if (y + h > r.y && y < r.y + r.h && show > 30) {
            int rw = g->view == GV_LIST ? cw - m : r.w - m, ix = x + m / 2 + in * px;
            if (sel) rrect(x - m / 2, y, rw, h, SC(3), P->selected, COLOR_BLACK, 0.0f);
            if (g->view == GV_TREE && f[0] == 'd') { gd_text("v", ix, y, h, px, px * 2, P->dim); ix += px; }
            gd_icon(f[0], ix, y + (h - is) / 2, is, g, i == 0);
            ix += is + m;
            int end = r.x + r.w - m;
            if (g->edit && i == g->edit_row) {     // the name is being typed
                char b[40];
                bool old = g->edit_n < 0;
                snprintf(b, sizeof b, "%.*s", old ? 30 : g->edit_n, old ? nm : g->edit);
                int w = (int)measure_px(b, px);
                rrect(ix - m / 2, y + 1, px * 9, h - 2, SC(2), P->field, P->accent, 1.0f);
                if (old) fill(ix, y + 3, w, h - 6, P->selected);
                else fill(ix + w + 1, y + 3, SC(1), h - 6, P->text);
                gd_text(b, ix, y, h, px, px * 9, P->text);
            } else {
                bool size = g->view == GV_ROWS && g->split < 40 && !g->other && r.w > px * 16;
                char b[60];
                fit_text(nm, b, sizeof b, end - ix - (size ? px * 4 : 0), px);
                text_px_hl(b, ix, y + (h - px) / 2 - SP_UP / 2, px, tc,
                           g->find_hl && g->find_n > 1 && g->find ? "photo" : NULL, false);
                if (size && g->star && i == 0) ex_glyph(0xE735, (RectI){end - px * 2, y, px * 2, h}, px, P->accent);
                else if (size && f[0] != 'd') gd_text(f[0] == 't' ? "4 KB" : "2 MB", end - px * 3, y, h, px, px * 4, P->dim);
            }
        }
        y += h;
    }
}
static void gd_box(const Gd* g, RectI a, int px) {     // a menu or page on top
    static const char* const MENU[] = {"Open", "Cut", "Copy", "Rename", "Delete"};
    static const char* const SETS[] = {"Look", "Files and tabs", "Shortcuts", "Mouse"};
    static const char* const KEYS[] = {"Copy", "Paste", "New tab", "Search"};
    static const char* const KN[] = {"Ctrl+C", "Ctrl+V", "Ctrl+T", "Ctrl+F"};
    static const char* const DET[] = {"Name", "Size", "Date", "Type"};
    static const char* const DV[] = {"Beach.jpg", "2 MB", "5 May", "Photo"};
    int b = g->box, rh = px * 17 / 10, n = b == GB_MENU ? 5 : 4, m = px / 2;
    if (g->box_p < 25) return;
    if (b == GB_WHEEL) {
        int R = a.h * 38 / 100 * g->box_p / 100, cx = a.x + a.w / 2, cy = a.y + a.h / 2, d = R * 53 / 100;
        rrect(cx - R, cy - R, 2 * R, 2 * R, R, P->panel, P->accent, 2.0f);
        line(cx - R, cy, cx + R, cy, P->accent, 1.4f);
        line(cx, cy - R, cx, cy + R, P->accent, 1.4f);
        for (int i = 0; i < 4 && g->box_p == 100; i++)
            gd_icon('d', cx + (i & 1 ? d : -d) - px * 3 / 4, cy + (i & 2 ? d : -d) - px * 3 / 4, px * 3 / 2, g, false);
        return;
    }
    int w = b == GB_MENU ? px * 9 : px * 19, h = n * rh + m * 2 + (b == GB_MENU ? 0 : rh);
    int x = b == GB_MENU ? a.x + a.w * 55 / 100 : a.x + (a.w - w) / 2, y = a.y + (a.h - h) / 2;
    if (y < a.y + 2) y = a.y + 2;
    h = h * g->box_p / 100;
    fill(x + SC(2), y + SC(3), w, h, (Color){0, 0, 0, 0.22f});
    rrect(x, y, w, h, SC(5), P->panel, P->accent, 1.0f);
    if (g->box_p < 100) return;
    y += m;
    if (b != GB_MENU) {
        gd_text(b == GB_SETTINGS ? "Settings" : b == GB_KEYS ? "Keyboard shortcuts" : "Details", x + px, y, rh, px, w - px, P->accent);
        y += rh;
    }
    for (int i = 0; i < n; i++, y += rh) {
        bool hit = b == GB_MENU && g->edit_n == 1;
        if (hit && i == 3) rrect(x + m / 2, y, w - m, rh, SC(3), P->selected, COLOR_BLACK, 0.0f);
        gd_text(b == GB_MENU ? MENU[i] : b == GB_SETTINGS ? SETS[i] : b == GB_KEYS ? KEYS[i] : DET[i],
                x + px, y, rh, px, w - px, hit && i != 3 ? P->dim : P->text);
        if (b == GB_SETTINGS) {
            RectI s = {x + w - px * 3, y + rh / 4, px * 2, rh / 2};
            rrect(s.x, s.y, s.w, s.h, s.h / 2, i & 1 ? sp_line() : P->accent, COLOR_BLACK, 0.0f);
            rrect(i & 1 ? s.x + 1 : s.x + s.w - s.h + 1, s.y + 1, s.h - 2, s.h - 2, s.h / 2 - 1, COLOR_WHITE, COLOR_BLACK, 0.0f);
        } else if (b != GB_MENU)
            gd_text(b == GB_KEYS ? KN[i] : DV[i], x + px * 10, y, rh, px, px * 9, sp_mute());
    }
}
static void gd_window(const Gd* g, RectI a) {
    int px = SC(11), lo = (int)(11 * g_hw_dpi);
    if (px < lo) px = lo;
    sp_clip(&a);
    fill(a.x, a.y, a.w, a.h, mixc(P->bg, P->text, 0.10f));      // the desktop
    if (g->other) {
        RectI o = {a.x + a.w * 63 / 100, a.y + SC(12), a.w * 34 / 100, a.h - SC(24)};
        rrect(o.x, o.y, o.w, o.h, SC(5), P->panel, sp_mute(), 1.0f);
        gd_text("Other app", o.x + px, o.y + px / 2, px * 3 / 2, px, o.w - px, sp_mute());
        if (g->pic) gd_icon('p', o.x + (o.w - px * 4) / 2, o.y + o.h / 2 - px, px * 4, &(Gd){0}, false);
    }
    int w = a.w * g->win / 100, h = g->other ? a.h - SC(8) : a.h * g->win / 100;
    RectI r = {g->other ? a.x + SC(4) : a.x + (a.w - w) / 2, a.y + (a.h - h) / 2, w, h};
    if (g->win >= 12) {
        RectI c = r;
        int u = px, th, bh;
        px = px * g->scale / 100;
        u = px; th = u * 17 / 10; bh = u * 19 / 10;
        rrect(r.x, r.y, r.w, r.h, g->win < 100 ? SC(5) : 0, P->bg, sp_mute(), 1.0f);
        c.x++; c.y++; c.w -= 2; c.h -= 2;
        sp_clip(&c);
        // tabs
        int y = r.y + 1, tw = u * 7;
        fill(c.x, y, c.w, th, P->toolbar);
        for (int pass = 0; pass < 2; pass++)       // the used tab lies on top
            for (int i = 0; i < g->tab_n; i++) {
                bool on = i == g->tab_on;
                if (on != (pass == 1)) continue;
                int iw = i == g->tab_n - 1 ? tw * g->tab_in / 100 : tw;
                int x = c.x + u / 2 + tw * g->tab_at[i] / 100;
                if (iw < u) continue;
                rrect(x, y + u / 4, iw - 2, th, SC(3), on ? P->bg : mixc(P->toolbar, P->text, 0.06f), COLOR_BLACK, 0.0f);
                if (on) fill(x + 2, y + u / 4, iw - 6, SC(2), P->accent);
                gd_text(g->tab[i], x + u / 2, y + u / 5, th, px, iw - u, on ? P->text : sp_mute());
            }
        y += th;
        // arrows, path, search
        fill(c.x, y, c.w, bh, P->bg);
        static const unsigned NG[] = {0xE72B, 0xE72A, 0xE74A};
        for (int i = 0; i < 3; i++) {
            RectI b = {c.x + u / 2 + i * bh, y + 1, bh - 2, bh - 2};
            if (g->nav == i) rrect(b.x, b.y, b.w, b.h, SC(3), P->accent, COLOR_BLACK, 0.0f);
            ex_glyph(NG[i], b, px, g->nav == i ? sp_on_accent() : sp_mute());
        }
        int px0 = c.x + u + 3 * bh, sw = c.w > u * 26 ? u * 8 : 0, pw = c.x + c.w - px0 - sw - u;
        rrect(px0, y + 2, pw, bh - 4, SC(3), P->field, g->path_edit ? P->accent : sp_line(), 1.0f);
        char s[48];
        snprintf(s, sizeof s, "%.*s", g->path_n < 0 ? 40 : g->path_n, g->path);
        int lw = (int)measure_px(s, px);
        if (g->path_sel) fill(px0 + u / 2, y + 4, lw + 2, bh - 8, P->selected);
        gd_text(s, px0 + u / 2, y, bh, px, pw - u / 2, P->text);
        if (g->path_edit && !g->path_sel) fill(px0 + u / 2 + lw + 1, y + 5, SC(1), bh - 10, P->text);
        if (sw) {
            int sx = c.x + c.w - sw - u / 2;
            bool f = g->find_n >= 0;
            rrect(sx, y + 2, sw, bh - 4, SC(3), P->field, f ? P->accent : sp_line(), 1.0f);
            snprintf(s, sizeof s, "%.*s", f ? g->find_n : 20, f ? g->find : "Search");
            gd_text(s, sx + u / 2, y, bh, px, sw - u / 2, f ? P->text : P->dim);
            if (f) fill(sx + u / 2 + (int)measure_px(s, px) + 1, y + 5, SC(1), bh - 10, P->text);
        }
        y += bh;
        if (g->bar > 30) {                         // File Explorer style: buttons
            static const char* const B[] = {"New", "Cut", "Copy", "Paste", "Sort", "View"};
            int x = c.x + u, h2 = bh * g->bar / 100;
            for (int i = 0; i < 6; i++) {
                gd_text(B[i], x, y, h2, px, u * 5, P->text);
                x += (int)measure_px(B[i], px) + u * 3 / 2;
            }
            y += h2;
        }
        hline(c.x, c.x + c.w, y, sp_line());
        // sidebar
        RectI b = {c.x, y + 1, c.w, r.y + r.h - y - 2};
        int sbw = u * 7 * g->side / 100, rh = u * 8 / 5;
        if (sbw > u) {
            static const char* const SB[] = {"Home", "Desktop", "Music", "Trip"};
            fill(b.x, b.y, sbw, b.h, P->panel);
            vline(b.x + sbw, b.y, b.y + b.h, sp_line());
            for (int i = 0; i < 4; i++) {
                if (g->side < 60 || (i == 3 && g->side_new < 40)) break;
                int ry = b.y + u / 3 + i * rh;
                if (i == 3) rrect(b.x + 2, ry, sbw - 4, rh, SC(3), P->selected, COLOR_BLACK, 0.0f);
                gd_text(SB[i], b.x + u * 3 / 4, ry, rh, px, sbw - u, P->text);
            }
            b.x += sbw + 1; b.w -= sbw + 1;
        }
        // the files, one or two sides
        int w2 = b.w * g->split / 200;
        RectI l = {b.x, b.y, b.w - w2, b.h}, q = {b.x + b.w - w2, b.y, w2, b.h};
        sp_clip(&l);
        gd_pane(g, 0, l, px, rh);
        if (w2 > u) {
            RectI v = q;
            if (v.x + v.w > a.x + a.w) v.w = a.x + a.w - v.x;
            sp_clip(&v);
            gd_pane(g, 1, q, px, rh);
            sp_clip(&c);
            vline(q.x, b.y, b.y + b.h, sp_mute());
            RectI o = g->pane ? q : l;
            rrect(o.x + 1, o.y, o.w - 2, o.h, 0, (Color){0, 0, 0, 0}, P->accent, 1.6f);
        }
        sp_clip(&c);
        if (g->box) gd_box(g, (RectI){r.x, r.y, r.w, r.h}, px);
    }
    sp_clip(&a);
    px = SC(11) < lo ? lo : SC(11);
    if (g->fly) {
        int fx = a.x + a.w * g->fly_x / 100, fy = a.y + a.h * g->fly_y / 100, fw = px * 8;
        rrect(fx, fy, fw, px * 2, SC(3), P->panel, P->accent, 1.0f);
        gd_icon(g->fly[0], fx + px / 3, fy + px / 3, px * 4 / 3, &(Gd){0}, false);
        gd_text(g->fly + 1, fx + px * 2, fy, px * 2, px, fw - px * 2, P->text);
    }
    if (g->note) {
        int nw = (int)measure_px(g->note, px) + px * 2, nh = px * 2;
        RectI n = {a.x + a.w - nw - SC(6), a.y + a.h - nh - SC(6), nw, nh};
        rrect(n.x, n.y, n.w, n.h, SC(4), P->accent, COLOR_BLACK, 0.0f);
        text_px(g->note, n.x + px, n.y + (nh - px) / 2 - SP_UP / 2, px, sp_on_accent());
    }
    if (g->ptr_x >= 0) sp_pointer(a.x + a.w * g->ptr_x / 100, a.y + a.h * g->ptr_y / 100);
    sp_clip(NULL);
}
// The keys as small caps ("Ctrl" "Shift" "N"); down: being pressed.
static void gd_caps(const char* keys, int x, int y, int h, int px, int right, bool down) {
    char b[64];
    snprintf(b, sizeof b, "%s", keys);
    for (char* s = b; s && *s;) {
        char* e = strchr(s + 1, '+');              // (the key "+" itself stays)
        if (e && !e[1]) e = NULL;
        if (e) *e = '\0';
        int w = (int)measure_px(s, px) + px * 3 / 2, d = down ? SC(2) : 0;
        if (w < h) w = h;
        if (x + w > right) w = right - x;
        if (w < px * 2) break;
        rrect(x, y + SC(2), w, h, SC(4), mixc(P->bg, P->text, 0.35f), COLOR_BLACK, 0.0f);
        rrect(x, y + d, w, h, SC(4), down ? P->accent : P->btn, down ? P->accent : mixc(P->border, P->text, 0.3f), 1.0f);
        sp_mid(s, (RectI){x, y + d, w, h}, px, down ? sp_on_accent() : P->text);
        x += w + SC(5);
        s = e ? e + 1 : NULL;
    }
}

// ---- what the mouse rests on ----
static int   s_gd_id = -1, s_gd_last = -1;     // this frame, the frame before
static RectI s_gd_r;                           // never covered
static char  s_gd_keys[64], s_gd_was[64], s_gd_name[128];
static DWORD s_gd_t0;                          // rests there since
static RectI s_gd_card;                        // where it was drawn (tests)
static void guide_begin(void) { s_gd_id = -1; s_gd_card = (RectI){0}; }
static void guide_note(int id, RectI r, const char* keys, const char* name, const InputState* in) {
    if (!inside(&r, in->x, in->y) || in->left_down || !guide_has(id)) return;
    s_gd_id = id;
    s_gd_r = r;
    s_gd_keys[0] = '\0';
    if (keys) snprintf(s_gd_keys, sizeof s_gd_keys, "%s", keys);
    else if (id < CMD_COUNT) set_binding_of(&g_ents[id], s_gd_keys, sizeof s_gd_keys);
    char* two = strstr(s_gd_keys, "  /  ");    // "F2  /  Ctrl+R": the first one
    if (two) *two = '\0';
    snprintf(s_gd_name, sizeof s_gd_name, "%s", name ? name : id < CMD_COUNT ? g_ents[id].name : "");
}
static void guide_draw(const Layout* L, RectI box) {
    int id = s_gd_id;
    DWORD now = GetTickCount();
    g_gd_on = false;
    if (id != s_gd_last || strcmp(s_gd_keys, s_gd_was)) {
        s_gd_last = id;
        s_gd_t0 = now;
        snprintf(s_gd_was, sizeof s_gd_was, "%s", s_gd_keys);
    }
    if (id < 0) return;
    if (now - s_gd_t0 < GD_WAIT) { g_gd_on = true; return; }
    int same = gd_same(id), count, gap, rest;
    gd_plan(same, &count, &gap, &rest);
    DWORD len = (DWORD)(GD_FIRST + (count - 1) * gap + rest), age = now - s_gd_t0 - GD_WAIT;
    bool live = age < len * GD_LOOPS;
    int t = live ? (int)(age % len) : (int)len - 1;            // rests on its last picture
    g_gd_on = live;
    int k = t < GD_FIRST ? 0 : 1 + (t - GD_FIRST) / gap;
    if (k > count) k = count;
    int el = k ? t - GD_FIRST - (k - 1) * gap : -1;
    Gd g;
    if (!gd_scene(&g, same, k, el, k ? gd_part(el, 60, 260) : 0)) return;

    // the words: what it does, then what else helps
    char say[400] = "", ln[3][192];
    if (same < CMD_COUNT) {
        const SetEnt* e = &g_ents[same];
        snprintf(say, sizeof say, "%s%s%s", e->desc ? e->desc : "", e->how && e->how[0] ? ". " : "", e->how ? e->how : "");
    }
    int px = L->text_small, lh = px + SC(4), w = SC(384), pad = SC(12);
    if (w > box.w - SC(12)) w = box.w - SC(12);
    bool more = false;
    int n = say[0] ? set_wrap_lines(say, px, w - 2 * pad, ln, 3, &more) : 0;
    int top = pad + L->text_med + SC(6) + n * lh + SC(4), low = SC(44), stage = SC(164);
    // below it, above it, beside it - where there is room
    RectI a = s_gd_r;
    int by = box.y + SC(6), bb = box.y + box.h - SC(6), gapy = SC(8);
    int below = bb - (a.y + a.h) - gapy, above = a.y - by - gapy, h = top + stage + low;
    int left = a.x - box.x - SC(14), right = box.x + box.w - a.x - a.w - SC(14), x, y;
    x = a.w > w ? a.x + (a.w - w) * 2 / 3 : a.x + a.w / 2 - w / 2;
    if (h > below && h > above && (right >= w || left >= w)) {
        if (h > bb - by) h = bb - by;
        x = right >= w ? a.x + a.w + SC(8) : a.x - SC(8) - w;
        y = a.y + a.h / 2 - h / 2;
    } else {
        int room = below >= h || below >= above ? below : above;
        if (h > room) h = room;
        y = room == below ? a.y + a.h + gapy : a.y - gapy - h;
    }
    stage = h - top - low;
    if (stage < SC(84)) return;                // no room to show anything useful
    if (x > box.x + box.w - w - SC(6)) x = box.x + box.w - w - SC(6);
    if (x < box.x + SC(6)) x = box.x + SC(6);
    if (y + h > bb) y = bb - h;
    if (y < by) y = by;
    s_gd_card = (RectI){x, y, w, h};
    fill(x + SC(4), y + SC(6), w, h, (Color){0, 0, 0, 0.16f});
    rrect(x, y, w, h, SC(10), P->panel, P->accent, 1.5f);
    sp_fit(s_gd_name, x + pad, y + pad - SP_UP, L->text_med, w - 2 * pad, P->accent);
    for (int i = 0; i < n; i++)
        text_px(ln[i], x + pad, y + pad + L->text_med + SC(6) + i * lh, px, P->text);
    RectI in = {x + pad, y + top, w - 2 * pad, stage};
    gd_window(&g, in);
    // the key (or the switch) that does it
    int ky = y + h - low + SC(8), kh = SC(26);
    bool down = k && el < 260, sw = !s_gd_keys[0] && id < CMD_COUNT && g_ents[id].kind == EK_OPTION;
    if (sw) {
        InputState off = {0};
        off.x = off.y = -1;
        RectI r = {x + pad, ky + SC(1), SC(44), SC(24)};
        set_draw_switch(&r, k > 0, true, &off);
        gd_text(k ? "On" : "Off", r.x + r.w + SC(8), ky, kh, px, SC(60), P->text);
    } else {
        const char* s = s_gd_keys[0] ? s_gd_keys : same == CMD_ZOOM ? "Ctrl+Mouse wheel"
                      : same == CMD_DEEP ? "Enter" : same == CMD_CTDOC ? "Right-click"
                      : same == CMD_STARDOC ? "Click the star" : "";
        if (s[0]) gd_caps(s, x + pad, ky, kh, px, x + w - pad, down);
        else gd_text("No key yet. Click it in the list to choose one", x + pad, ky, kh, px, w - 2 * pad, sp_mute());
    }
}
