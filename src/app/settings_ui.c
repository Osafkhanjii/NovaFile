// ============================================================
// Settings (included by main.c): six pages, each with a live example.
//   Look | Files and tabs | Search | Shortcuts | Mouse | Updates
// Everything is drawn with the app's own primitives - no pictures, no
// extra memory, nothing runs while the panel is closed.  Every setting of
// the registry (g_ents) stays reachable: typing in "Find a setting" lists
// all matches, and Shortcuts > List has every command.
// ============================================================
enum { SP_LOOK = 0, SP_FILES, SP_SEARCH, SP_KEYS, SP_MOUSE, SP_UPD, SP_ABOUT, SP_N };
enum { SA_NONE = 0, SA_PAGE, SA_SWITCH, SA_STYLE, SA_THEME, SA_SCALE,
       SA_SCALE_RST, SA_LANG, SA_MOD, SA_KEY, SA_KEYVIEW, SA_REBIND, SA_RESET,
       SA_RUN, SA_RESETALL, SA_TRY, SA_LINK, SA_NEWS, SA_DELAY };
typedef struct { RectI r; int act, arg; } SpHit;
static SpHit s_sp_hit[128];            // this frame's controls, in Tab order
static int   s_sp_n = 0;
static int   g_sp_focus = -1;          // keyboard focus in s_sp_hit (-1 none)
static bool  g_sp_fire = false;        // Enter / Space: run the focused one
static int   g_sp_scroll = 0, s_sp_max = 0;
static RectI s_sp_area;                // the page's visible part
static int   g_sp_scale = 0;           // size being dragged (0 = none)
static unsigned g_sp_mod = 0;          // Ctrl / Alt / Shift clicked on
static int   g_sp_key = VK_F2;         // the key picked on the keyboard
static int   g_sp_tour = 0;            // the first-start tour draws it: height of a key
static char  g_sp_try[40] = "photo";   // the Search page's example field
static int   g_sp_try_c = 5, g_sp_try_a = 5;
static bool  g_sp_try_on = false;
static RectI s_sp_try;
static RectI s_sp_lang;                // the language button (its list hangs here)

static const struct { const char* name; unsigned glyph; } SP_PAGES[SP_N] = {
    {"Look", 0xE790}, {"Files and tabs", 0xE8B7}, {"Search", 0xE721},
    {"Shortcuts", 0xE765}, {"Mouse", 0xE962}, {"Updates and privacy", 0xE895},
    {"About", 0xE946},
};

static void sp_go(int page) {
    g_sp_page = (page + SP_N) % SP_N;
    g_sp_scroll = 0;
    g_sp_focus = -1;
    g_sp_try_on = g_sp_find_on = false;
    g_set_dd_open = false;
    g_set_msg[0] = '\0';
    set_filter_clear();
    g_set_focus = g_set_scroll = 0;
    set_build_rows();
}
static bool sp_listing(void) {         // rows instead of a drawn page
    return g_set_filter[0] || (g_sp_page == SP_KEYS && g_sp_list);
}

// ---- colours: from the live palette only ----
static bool  sp_light(void) { return P->bg.r + P->bg.g + P->bg.b > 1.5f; }
static Color sp_card(void) {
    return sp_light() ? mixc(P->bg, COLOR_WHITE, 0.75f) : mixc(P->bg, COLOR_WHITE, 0.055f);
}
static Color sp_line(void) { return mixc(P->bg, P->text, sp_light() ? 0.14f : 0.16f); }
static Color sp_soft(void) { return mixc(P->bg, P->accent, sp_light() ? 0.18f : 0.30f); }
static Color sp_mute(void) { return mixc(P->dim, P->text, 0.25f); }

// Registers a control; true while the pointer is on it.
static bool sp_hit(const RectI* r, int act, int arg, const InputState* in) {
    bool page = act == SA_PAGE;
    if (s_sp_n < (int)(sizeof s_sp_hit / sizeof s_sp_hit[0]))
        s_sp_hit[s_sp_n++] = (SpHit){*r, act, arg};
    if (g_sp_focus == s_sp_n - 1)
        rrect(r->x - SC(3), r->y - SC(3), r->w + SC(6), r->h + SC(6), SC(9),
              P->bg, P->text, 1.6f);
    return inside(r, in->x, in->y) && g_set_cap < 0 && !g_set_dd_open &&
           (page || inside(&s_sp_area, in->x, in->y));
}
#define SP_UP (g_exm ? 0 : SC(2))     // NovaFile style's bigger text sits lower
static void sp_mid(const char* s, RectI r, int px, Color c) {
    r.y -= SP_UP;
    text_centered_px(s, &r, px, c);
}
static void sp_clip(const RectI* r) {
    renderer_reset_scissor(g_app.renderer);
    if (r) renderer_set_scissor(g_app.renderer, (Rect){(float)r->x, (float)r->y,
                                                       (float)r->w, (float)r->h});
}
static void sp_box(int x, int y, int w, int h) {
    rrect(x, y, w, h, SC(10), sp_card(), sp_line(), 1.0f);
}
static void sp_fit(const char* s, int x, int y, int px, int w, Color c) {
    char b[300];
    if (w < SC(20)) return;
    fit_text(s, b, sizeof b, w, px);
    text_px(b, x, y, px, c);
}
static void sp_name(const Layout* L, const char* n, const char* d, int x, int y,
                    int h, int w) {
    int ty = y + (h - L->text_med - L->text_small - SC(4)) / 2;
    sp_fit(n, x, ty, L->text_med, w, P->text);
    sp_fit(d, x, ty + L->text_med + SC(4), L->text_small, w, sp_mute());
}
static void sp_button(const Layout* L, RectI r, const char* s, bool main,
                      int act, int arg, const InputState* in) {
    bool hv = sp_hit(&r, act, arg, in);
    Color bg = main ? P->accent : hv ? P->btn_hover : sp_card();
    if (main && hv) bg = mixc(P->accent, P->text, 0.12f);
    Color on = P->accent.r * 0.3f + P->accent.g * 0.59f + P->accent.b * 0.11f > 0.5f
                   ? (Color){0.02f, 0.08f, 0.14f, 1.0f} : COLOR_WHITE;
    rrect(r.x, r.y, r.w, r.h, SC(6), bg, main ? P->accent : mixc(sp_line(), P->text, 0.25f), 1.0f);
    char b[64];
    fit_text(s, b, sizeof b, r.w - SC(12), L->text_med);
    sp_mid(b, r, L->text_med, main ? on : P->text);
}
// A card that can be chosen (style, colour, Keyboard / List).
static void sp_choice(const Layout* L, RectI r, const char* n, const char* d,
                      bool on, int act, int arg, const InputState* in) {
    bool hv = sp_hit(&r, act, arg, in);
    rrect(r.x, r.y, r.w, r.h, SC(8), on ? sp_soft() : hv ? P->btn_hover : sp_card(),
          on ? P->accent : sp_line(), on ? 2.0f : 1.0f);
    if (d) sp_name(L, n, d, r.x + SC(14), r.y + r.h - SC(56), SC(56), r.w - SC(24));
    else sp_mid(n, r, L->text_med, P->text);
}
// One on/off setting: name, what it does, switch.
#define SP_ROW SC(56)
static void sp_switch(const Layout* L, int id, int x, int y, int w, bool line, const InputState* in) {
    if (line) hline(x + 1, x + w - 1, y, sp_line());
    sp_name(L, g_ents[id].name, g_ents[id].desc, x + SC(16), y, SP_ROW, w - SC(100));
    if (inside(&s_sp_area, in->x, in->y) && g_set_cap < 0 && !g_set_dd_open)
        guide_note(id, (RectI){x, y, w, SP_ROW}, NULL, NULL, in);
    RectI sw = {x + w - SC(16) - SC(44), y + (SP_ROW - SC(24)) / 2, SC(44), SC(24)};
    sp_hit(&sw, SA_SWITCH, id, in);
    set_draw_switch(&sw, *g_ents[id].var, true, in);
}
static int sp_group(const Layout* L, const short* a, int n, int x, int y, int w,
                    const InputState* in) {
    sp_box(x, y, w, n * SP_ROW);
    for (int i = 0; i < n; i++)
        sp_switch(L, a[i], x, y + i * SP_ROW, w, i > 0, in);
    return y + n * SP_ROW + SC(14);
}

// ---- Look: a small window that shows every choice at once ----
static void sp_preview(int x, int y, int w, int h) {
    rrect(x, y, w, h, SC(10), mixc(P->bg, P->text, 0.05f), sp_line(), 1.0f);
    RectI in = {x + SC(18), y + SC(16), w - SC(36), h - SC(17)};
    RectI vis = in;
    if (vis.y < s_sp_area.y) { vis.h -= s_sp_area.y - vis.y; vis.y = s_sp_area.y; }
    if (vis.y + vis.h > s_sp_area.y + s_sp_area.h) vis.h = s_sp_area.y + s_sp_area.h - vis.y;
    if (vis.h <= 0) return;
    sp_clip(&vis);
    int pct = g_sp_scale ? g_sp_scale : g_ui_scale;
#define PV(v) (SC(v) * pct / g_ui_scale)
    int px = PV(12), cy = in.y;
    rrect(in.x, in.y, in.w, in.h + SC(20), SC(8), P->bg, sp_line(), 1.0f);
    fill(in.x + 1, cy + SC(6), in.w - 2, PV(28) - SC(6), P->toolbar);
    rrect(in.x + PV(8), cy + PV(5), PV(96), PV(23), PV(5), P->bg, P->bg, 1.0f);
    text_px("Pictures", in.x + PV(20), cy + PV(10), px, P->text);
    text_px("+", in.x + PV(116), cy + PV(10), px, P->dim);
    cy += PV(28);
    if (g_exm) {
        static const char* const C[] = {"New", "Cut", "Copy", "Paste", "Sort", "View"};
        int bx = in.x + PV(14);
        for (int i = 0; i < 6; i++) {
            text_px(C[i], bx, cy + PV(8), px, P->text);
            bx += (int)measure_px(C[i], px) + PV(22);
        }
        cy += PV(30);
    } else {
        text_px("This PC  >  C:  >  Pictures", in.x + PV(14), cy + PV(6), px, P->dim);
        cy += PV(25);
    }
    hline(in.x + 1, in.x + in.w - 1, cy, sp_line());
    int lx = in.x + PV(6);
    if (g_opt_sidebar) {
        static const char* const S[] = {"Desktop", "Downloads", "Pictures", "Music"};
        fill(in.x + 1, cy + 1, PV(130), in.h, P->panel);
        for (int i = 0; i < 4; i++)
            text_px(S[i], in.x + PV(16), cy + PV(10 + i * 24), px, i == 2 ? P->accent : P->text);
        lx += PV(130);
    }
    static const char* const F[][2] = {{"Beach.jpg", "2.4 MB"}, {"Family photo.jpg", "3.1 MB"},
        {"Notes.txt", "4 KB"}, {"Trip video.mp4", "318 MB"}, {"Zoo.png", "1.2 MB"}};
    int rh = PV(g_exm ? 29 : 22), rw = in.x + in.w - PV(6) - lx;
    for (int i = 0; i < 5; i++) {
        int ry = cy + PV(5) + i * rh;
        if (ry > in.y + in.h) break;
        if (i == 1) rrect(lx, ry, rw, rh, g_exm ? PV(4) : 0, P->selected, P->selected, 1.0f);
        text_px(F[i][0], lx + PV(10), ry + (rh - px) / 2, px, P->text);
        text_right_px(F[i][1], lx + rw, ry + (rh - px) / 2, px, i == 1 ? P->text : P->dim);
    }
#undef PV
    sp_clip(&s_sp_area);
}
static int sp_look(const Layout* L, int x, int y, int w, const InputState* in) {
    sp_preview(x, y, w, SC(196));
    y += SC(208);
    int g = SC(10), hw = (w - g) / 2;
    sp_choice(L, (RectI){x, y, hw, SC(60)}, "NovaFile style",
              "Small rows, so you see more files", !g_exm, SA_STYLE, 0, in);
    sp_choice(L, (RectI){x + hw + g, y, w - hw - g, SC(60)}, "File Explorer style",
              "Looks like Windows", g_exm, SA_STYLE, 1, in);
    y += SC(76);
    text_px("Colors", x, y, L->text_h, P->text);
    y += L->text_h + SC(10);
    int tw = (w - 2 * g) / 3;
    for (int k = 0; k < PAL_COUNT_N; k++) {
        const Palette* q = g_exm ? (k == 2 || (k == 0 && !ex_windows_dark()) ? &PAL_EX_LIGHT
                                                                            : &PAL_EX_DARK)
                                 : pal_at(k);
        RectI r = {x + k * (tw + g), y, tw, SC(88)};
        const char* d = g_exm ? (k == 0 ? "Changes with your PC" : k == 1 ? "Easy on the eyes at night"
                                                                        : "Clear in a bright room")
                              : (k == 0 ? "Soft dark grey" : k == 1 ? "Almost black" : "Clear in a bright room");
        sp_choice(L, r, theme_name(k), d, theme_idx() == k, SA_THEME, k, in);
        int bx = r.x + SC(14), bw = r.w - SC(28), by = r.y + SC(12), bh = SC(22);
        fill(bx - 1, by - 1, bw + 2, bh + 2, mixc(sp_line(), P->text, 0.2f));
        fill(bx, by, bw, bh, q->bg);
        fill(bx, by, bw / 3, bh, q->panel);
        fill(bx + bw - bw / 6, by, bw / 6, bh, q->accent);
    }
    y += SC(102);

    sp_box(x, y, w, 2 * SP_ROW);
    int pct = g_sp_scale ? g_sp_scale : g_ui_scale;
    int tk = SC(170), tx = x + w - SC(66) - tk, ty = y + SP_ROW / 2;
    sp_name(L, "Size of everything", "Text, icons and buttons. Also Alt + mouse wheel",
            x + SC(16), y, SP_ROW, tx - x - SC(60));
    s_scale_track = (RectI){tx, ty - SC(3), tk, SC(6)};
    RectI th = {tx - SC(6), ty - SC(14), tk + SC(12), SC(28)};
    sp_hit(&th, SA_SCALE, 0, in);
    int fw = (tk - SC(14)) * (pct - UI_SCALE_MIN) / (UI_SCALE_MAX - UI_SCALE_MIN) + SC(7);
    rrect(tx, ty - SC(3), tk, SC(6), SC(3), mixc(sp_card(), P->text, 0.22f), COLOR_BLACK, 0.0f);
    rrect(tx, ty - SC(3), fw, SC(6), SC(3), P->accent, COLOR_BLACK, 0.0f);
    rrect(tx + fw - SC(8), ty - SC(8), SC(16), SC(16), SC(8), P->accent, sp_card(), 2.0f);
    char b[16];
    snprintf(b, sizeof b, "%d%%", pct);
    text_right_px(b, x + w - SC(8), ty - L->text_med / 2, L->text_med, P->text);
    if (pct != 100 && !g_sp_scale) {
        RectI rb = {tx - SC(42), ty - SC(13), SC(26), SC(26)};
        sp_hit(&rb, SA_SCALE_RST, 0, in);
        set_draw_reset_icon(&rb, in);
    }
    sp_switch(L, CMD_SIDEBAR, x, y + SP_ROW, w, true, in);
    return y + 2 * SP_ROW;
}

// ---- Preview on hover: the wait, and a moving example of what it does ----
static RectI s_dm_a;                   // the rows it explains (never covered)
static bool  s_dm_hot = false;         // the mouse is on one of them
static int   s_dm_secs = 0;            // the wait it shows
static void sp_demo_note(RectI r, const InputState* in) {
    if (!s_dm_a.w) s_dm_a = r;
    else {
        int y1 = s_dm_a.y + s_dm_a.h > r.y + r.h ? s_dm_a.y + s_dm_a.h : r.y + r.h;
        if (r.y < s_dm_a.y) s_dm_a.y = r.y;
        s_dm_a.h = y1 - s_dm_a.y;
    }
    if (inside(&r, in->x, in->y) && inside(&s_sp_area, in->x, in->y) && g_set_cap < 0 && !g_set_dd_open)
        s_dm_hot = true;
}
static Color sp_on_accent(void) {
    return P->accent.r * 0.3f + P->accent.g * 0.59f + P->accent.b * 0.11f > 0.5f
               ? (Color){0.02f, 0.08f, 0.14f, 1.0f} : COLOR_WHITE;
}
// One strip of choices; returns its left edge.
static int sp_delay(const Layout* L, int right, int y, int h, bool small, const InputState* in) {
    int c0 = small ? SC(54) : SC(64), cw = small ? SC(34) : SC(50);
    int w = c0 + (HP_SECS_N - 1) * cw, x = right - w;
    rrect(x, y, w, h, SC(6), P->field, mixc(sp_line(), P->text, 0.25f), 1.0f);
    for (int i = 0; i < HP_SECS_N; i++) {
        RectI c = {i ? x + c0 + (i - 1) * cw : x, y, i ? cw : c0, h};
        bool on = HP_SECS[i] == g_hp_delay, hv = sp_hit(&c, SA_DELAY, HP_SECS[i], in);
        if (hv) s_dm_secs = HP_SECS[i];
        if (on || hv)
            rrect(c.x + SC(2), c.y + SC(2), c.w - SC(4), c.h - SC(4), SC(5),
                  on ? P->accent : P->btn_hover, COLOR_BLACK, 0.0f);
        char b[16];
        snprintf(b, sizeof b, !i ? "Instant" : small ? "%ds" : "%d sec", HP_SECS[i]);
        sp_mid(b, c, L->text_small, on ? sp_on_accent() : P->text);
    }
    return x;
}
static void sp_play_mark(int x, int y, int s, Color c) {     // a triangle
    for (int i = 0; i < s; i++) {
        int d = i < s / 2 ? i : s - 1 - i;
        fill(x, y + i, d * 2 * 9 / 10 + 1, 1, c);
    }
}
static void sp_pointer(int x, int y) {                       // the mouse arrow
    static const char* const A[] = {
        "X", "XX", "X.X", "X..X", "X...X", "X....X", "X.....X", "X......X", "X.......X",
        "X........X", "X.....XXXXX", "X..X..X", "X.X X..X", "XX  X..X", "X    X..X",
        "     X..X", "      XX"};
    for (int r = 0; r < (int)(sizeof A / sizeof A[0]); r++)
        for (int c = 0; A[r][c]; c++)
            if (A[r][c] != ' ')
                fill(x + SC(c), y + SC(r), SC(c + 1) - SC(c), SC(r + 1) - SC(r),
                     A[r][c] == 'X' ? COLOR_BLACK : COLOR_WHITE);
}
static void sp_demo_video(RectI r, int t, int len) {         // a car drives past hills
    sp_clip(&r);
    fill(r.x, r.y, r.w, r.h, (Color){0.53f, 0.80f, 0.96f, 1});
    int s = r.h / 5, gy = r.y + r.h * 3 / 4;
    rrect(r.x + r.w * 3 / 4, r.y + s / 2, s, s, s / 2, (Color){1.0f, 0.85f, 0.30f, 1}, COLOR_BLACK, 0.0f);
    for (int i = 0; i < 4; i++) {
        int d = r.h * (i & 1 ? 9 : 7) / 10, hx = r.x + i * r.w * 2 / 5 - r.w * t / len / 3;
        rrect(hx, gy - d / 2, d * 3 / 2, d * 3 / 2, d * 3 / 4,
              i & 1 ? (Color){0.36f, 0.66f, 0.36f, 1} : (Color){0.45f, 0.74f, 0.42f, 1}, COLOR_BLACK, 0.0f);
    }
    fill(r.x, gy, r.w, r.h, (Color){0.33f, 0.35f, 0.39f, 1});
    for (int i = 0; i < 9; i++)
        fill(r.x + i * r.w / 6 - r.w * t / len, gy + r.h / 9, r.w / 12, r.h / 40 + 1, (Color){0.9f, 0.9f, 0.9f, 1});
    int cw = r.w / 4, ch = r.h / 9, cx = r.x + r.w / 10 + (r.w * 6 / 10) * t / len, cy = gy - ch / 2;
    Color red = {0.86f, 0.22f, 0.20f, 1};
    rrect(cx + cw / 5, cy - ch, cw / 2, ch * 3 / 2, ch / 2, red, COLOR_BLACK, 0.0f);
    rrect(cx, cy, cw, ch, ch / 3, red, COLOR_BLACK, 0.0f);
    for (int i = 0; i < 2; i++)
        rrect(cx + cw / 8 + i * cw / 2, cy + ch / 2, ch, ch, ch / 2, (Color){0.10f, 0.10f, 0.12f, 1}, COLOR_WHITE, 1.0f);
    fill(r.x, r.y + r.h - SC(3), r.w, SC(3), (Color){0, 0, 0, 0.35f});
    fill(r.x, r.y + r.h - SC(3), r.w * t / len, SC(3), red);
    sp_clip(NULL);
}
static void sp_demo_draw(const Layout* L) {
    static DWORD t0;
    static int secs = -1;
    bool was = g_sp_demo_on;
    DWORD now = GetTickCount();
    g_sp_demo_on = s_dm_hot;
    if (!s_dm_hot) return;
    if (!was || secs != s_dm_secs) { t0 = now; secs = s_dm_secs; }   // from the start
    int w = SC(348), h = SC(214), x = s_dm_a.x + s_dm_a.w - w, y = s_dm_a.y + s_dm_a.h + SC(8);
    if (y + h > s_set_panel.y + s_set_panel.h - SC(6)) y = s_dm_a.y - SC(8) - h;
    if (y < s_set_panel.y + SC(6)) y = s_set_panel.y + SC(6);
    fill(x + SC(4), y + SC(6), w, h, (Color){0, 0, 0, 0.16f});
    rrect(x, y, w, h, SC(10), P->panel, P->accent, 1.5f);
    char cap[80];
    if (!g_opt_hover_prev) snprintf(cap, sizeof cap, "It is off now. Turn it on to get this");
    else if (!secs) snprintf(cap, sizeof cap, "Point at an icon: it opens big at once");
    else snprintf(cap, sizeof cap, "Point at an icon: it opens big after %d second%s", secs, secs == 1 ? "" : "s");
    sp_fit(cap, x + SC(14), y + SC(11), L->text_small, w - SC(28), P->text);
    RectI in = {x + SC(12), y + SC(34), w - SC(24), h - SC(46)};
    rrect(in.x, in.y, in.w, in.h, SC(6), P->bg, sp_line(), 1.0f);

    // move, wait, play, a short rest - and again
    int mv = 900, wt = secs ? 1500 : 60, pl = 3000, t = (int)((now - t0) % (DWORD)(mv + wt + pl + 300));
    static const char* const N[] = {"Beach.jpg", "Trip.mp4", "Notes.txt", "Zoo.png"};
    int rh = in.h / 4, is = SC(22);
    for (int i = 0; i < 4; i++) {
        int ry = in.y + i * rh, ix = in.x + SC(12), iy = ry + (rh - is) / 2;
        if (i == 1 && t >= mv) rrect(in.x + SC(4), ry + SC(3), in.w - SC(8), rh - SC(6), SC(4), P->row_hover, COLOR_BLACK, 0.0f);
        Color c = i == 0 ? (Color){0.30f, 0.65f, 0.90f, 1} : i == 1 ? (Color){0.20f, 0.22f, 0.28f, 1}
                : i == 2 ? (Color){0.96f, 0.96f, 0.96f, 1} : (Color){0.45f, 0.72f, 0.42f, 1};
        rrect(ix, iy, is, is, SC(3), c, sp_mute(), 1.0f);
        if (i == 1) sp_play_mark(ix + SC(8), iy + SC(6), SC(11), COLOR_WHITE);
        else if (i == 2)
            for (int k = 0; k < 3; k++) fill(ix + SC(5), iy + SC(6) + k * SC(4), SC(12), SC(1), (Color){0.5f, 0.5f, 0.5f, 1});
        else rrect(ix + SC(12), iy + SC(4), SC(6), SC(6), SC(3), (Color){1.0f, 0.88f, 0.40f, 1}, COLOR_BLACK, 0.0f);
        text_px(N[i], ix + is + SC(10), ry + (rh - L->text_small) / 2, L->text_small, P->text);
    }
    int px1 = in.x + SC(24), py1 = in.y + rh + rh / 2, px0 = in.x + in.w * 3 / 5, py0 = in.y + in.h - SC(26);
    float p = t < mv ? (float)t / (float)mv : 1.0f;
    p = p * p * (3.0f - 2.0f * p);
    int px = px0 + (int)((float)(px1 - px0) * p), py = py0 + (int)((float)(py1 - py0) * p);
    int left = t - mv - wt;
    if (t >= mv && left < 0 && secs) {                       // the wait, counted
        RectI b = {px + SC(20), py + SC(12), SC(92), SC(26)};
        rrect(b.x, b.y, b.w, b.h, SC(6), P->panel, P->accent, 1.0f);
        char s[24];
        snprintf(s, sizeof s, "%d of %d sec", 1 + (secs * (t - mv)) / (wt + 1), secs);
        sp_mid(s, (RectI){b.x, b.y, b.w, b.h - SC(4)}, L->text_small, P->text);
        fill(b.x + SC(6), b.y + b.h - SC(5), (b.w - SC(12)) * (t - mv) / wt, SC(2), P->accent);
    }
    if (left >= 0 && left < pl) {                            // the preview, playing
        int g = left < 180 ? 60 + 40 * left / 180 : 100;
        int cw = SC(180) * g / 100, ch = SC(136) * g / 100, cx = in.x + SC(118), cy = in.y + (in.h - ch) / 2;
        fill(cx + SC(3), cy + SC(4), cw, ch, (Color){0, 0, 0, 0.28f});
        rrect(cx, cy, cw, ch, SC(6), P->btn, P->border, 1.0f);
        sp_demo_video((RectI){cx + SC(6), cy + SC(6), cw - SC(12), ch - SC(30)}, left, pl);
        if (g == 100) sp_mid(N[1], (RectI){cx, cy + ch - SC(22), cw, SC(20)}, L->text_small, P->text);
    }
    sp_pointer(px, py);
}
#include "guide.c"

// The option on the "Files and tabs" page: the switch, then its wait.
static int sp_hover(const Layout* L, int x, int y, int w, const InputState* in) {
    bool on = g_opt_hover_prev, low = w < SC(620);          // narrow: the strip goes below
    int dh = !on ? 0 : low ? SP_ROW + SC(38) : SP_ROW;
    sp_box(x, y, w, SP_ROW + dh);
    sp_switch(L, CMD_HOVER_PREV, x, y, w, false, in);
    if (on) {
        int dy = y + SP_ROW, sh = SC(30), k = srow_index(SROW_DELAY);
        hline(x + 1, x + w - 1, dy, sp_line());
        int left = sp_delay(L, x + w - SC(16), low ? dy + SP_ROW - SC(4) : dy + (SP_ROW - sh) / 2, sh,
                            w < SC(400), in);
        sp_name(L, SROWS[k].name, SROWS[k].desc, x + SC(16), dy, SP_ROW, (low ? x + w : left) - x - SC(28));
    }
    sp_demo_note((RectI){x, y, w, SP_ROW + dh}, in);
    return y + SP_ROW + dh + SC(14);
}

static int sp_files(const Layout* L, int x, int y, int w, const InputState* in) {
    static const short R[] = {
        CMD_RESTORE_SESSION,
        CMD_THUMBS,
        CMD_BURST,
        CMD_PANE_HOVER,
    };
    y = sp_hover(L, x, y, w, in);
    y = sp_group(L, R, 4, x, y, w, in);
    if (!g_exm) {                              // (NovaFile style only)
        sp_box(x, y, w, SP_ROW);
        sp_name(L, "File name language", "Shows names translated. The real names on disk never change",
                x + SC(16), y, SP_ROW, w - SC(210));
        s_sp_lang = (RectI){x + w - SC(16) - SC(160), y + (SP_ROW - SC(30)) / 2, SC(160), SC(30)};
        sp_hit(&s_sp_lang, SA_LANG, 0, in);
        set_draw_dropdown(L, &s_sp_lang, TR_LANGS[pane_name_lang()].name, g_set_dd_open, in);
        y += SP_ROW;
    }
    return y;
}

// ---- Search: the REAL matcher runs on five sample names ----
static int sp_search(const Layout* L, int x, int y, int w, const InputState* in) {
    static const char* const N[] = {"Photo album", "photo 01.jpg", "my-photo.png",
                                    "Telephoto lens.pdf", "Budget.xlsx"};
    int rh = SC(26), h = SC(92) + 5 * rh;
    sp_box(x, y, w, h);
    text_px("Try a search", x + SC(16), y + SC(14), L->text_med, P->text);
    s_sp_try = (RectI){x + SC(16), y + SC(38), w - SC(32), SC(34)};
    sp_hit(&s_sp_try, SA_TRY, 0, in);
    rrect(s_sp_try.x, s_sp_try.y, s_sp_try.w, s_sp_try.h, SC(6), P->field,
          g_sp_try_on ? P->accent : mixc(sp_line(), P->text, 0.25f), g_sp_try_on ? 1.6f : 1.0f);
    int tx = s_sp_try.x + SC(12), ty = field_ty(&s_sp_try, L->text_h);
    int lh = renderer_text_height(g_app.renderer, (float)L->text_h);
    int mx = s_sp_try.x + s_sp_try.w - SC(8);
    if (g_sp_try_on)
        field_selection(g_sp_try, g_sp_try_c, g_sp_try_a, tx, ty, L->text_h, lh, mx);
    text_px(g_sp_try[0] ? g_sp_try : "Type a word", tx, ty, L->text_h,
            g_sp_try[0] ? P->text : sp_mute());
    field_caret(g_sp_try, g_sp_try_c, g_sp_try_on, tx, ty, L->text_h, lh, mx);
    for (int i = 0; i < 5; i++) {
        int ry = y + SC(82) + i * rh + (rh - L->text_med) / 2;
        bool ok = g_sp_try[0] && search_rank(N[i], g_sp_try, g_search_case,
                                             g_search_broad, g_search_word) > SRCH_NONE;
        text_px_hl(N[i], x + SC(20), ry, L->text_med, ok ? P->text : sp_mute(),
                   ok && g_search_hl ? g_sp_try : NULL, g_search_case);
        text_right_px(ok ? "Found" : "Not found", x + w - SC(10), ry, L->text_small,
                      ok ? P->accent : sp_mute());
    }
    static const short R[] = {
        CMD_SEARCH_BROAD,
        CMD_SEARCH_WORD,
        CMD_SEARCH_CASE,
        CMD_SEARCH_HL,
    };
    return sp_group(L, R, 4, x, y + h + SC(14), w, in) - SC(14);
}

// ---- Shortcuts: the whole keyboard, read live from the registry ----
static const char* const SP_SHORT[CMD_COUNT] = {   // the words on the keys
    [CMD_SET_OPEN] = "Settings",
    [CMD_HELP] = "Help",
    [CMD_SIDEBAR] = "Sidebar",
    [CMD_REFRESH] = "Refresh",
    [CMD_ESCAPE] = "Close",
    [CMD_VIEW] = "Icons",
    [CMD_VIEW_1] = "Next view",
    [CMD_VIEW_2] = "List",
    [CMD_VIEW_3] = "Tree",
    [CMD_VIEW_4] = "Icons",
    [CMD_VIEW_5] = "Big icons",
    [CMD_WIN_MAX] = "Full screen",
    [CMD_QUIT] = "Close app",
    [CMD_NEW_TAB] = "New tab",
    [CMD_CLOSE_TAB] = "Close tab",
    [CMD_CYCLE_TAB] = "Next tab",
    [CMD_SHIFT_TAB_L] = "Tab left",
    [CMD_SHIFT_TAB_R] = "Tab right",
    [CMD_FOCUS_SEARCH] = "Search",
    [CMD_SEARCH2] = "Search",
    [CMD_FOCUS_ADDR] = "Type path",
    [CMD_ADDR_SEL] = "Copy path",
    [CMD_ADDR_SEL2] = "Copy path",
    [CMD_OPEN] = "Open",
    [CMD_OPEN2] = "Open",
    [CMD_UP] = "Folder up",
    [CMD_UP2] = "Folder up",
    [CMD_UP3] = "Folder up",
    [CMD_HOME] = "Home",
    [CMD_SEL_UP] = "Item up",
    [CMD_SEL_DOWN] = "Item down",
    [CMD_SEL_LEFT] = "Item left",
    [CMD_SEL_RIGHT] = "Item right",
    [CMD_SEL_FIRST] = "First item",
    [CMD_SEL_LAST] = "Last item",
    [CMD_DELETE_PERM] = "Forever",
    [CMD_CTX_MENU] = "Right-click",
    [CMD_CTX_MENU2] = "Right-click",
    [CMD_PROPS] = "Details",
    [CMD_SPLIT] = "Split view",
    [CMD_CLOSE_PANE] = "Close side",
    [CMD_PANE_MAX] = "Show one side only",
    [CMD_BOOKMARK] = "Quick access",
    [CMD_WHEEL] = "Stars",
    [CMD_WHEEL2] = "Stars",
};
typedef struct { unsigned char vk, w; } SpKey;    // w: width in tenths of a key
static const SpKey SP_KB[6][15] = {
    {{VK_ESCAPE,10},{VK_F1,10},{VK_F2,10},{VK_F3,10},{VK_F4,10},{VK_F5,10},{VK_F6,10},{VK_F7,10},
     {VK_F8,10},{VK_F9,10},{VK_F10,10},{VK_F11,10},{VK_F12,10},{VK_DELETE,10}},
    {{VK_OEM_3,10},{'1',10},{'2',10},{'3',10},{'4',10},{'5',10},{'6',10},{'7',10},{'8',10},{'9',10},
     {'0',10},{VK_OEM_MINUS,10},{VK_OEM_PLUS,10},{VK_BACK,15}},
    {{VK_TAB,14},{'Q',10},{'W',10},{'E',10},{'R',10},{'T',10},{'Y',10},{'U',10},{'I',10},{'O',10},
     {'P',10},{VK_OEM_4,10},{VK_OEM_6,10},{VK_OEM_5,11}},
    {{VK_CAPITAL,16},{'A',10},{'S',10},{'D',10},{'F',10},{'G',10},{'H',10},{'J',10},{'K',10},{'L',10},
     {VK_OEM_1,10},{VK_OEM_7,10},{VK_RETURN,19}},
    {{VK_SHIFT,20},{'Z',10},{'X',10},{'C',10},{'V',10},{'B',10},{'N',10},{'M',10},{VK_OEM_COMMA,10},
     {VK_OEM_PERIOD,10},{VK_OEM_2,10},{VK_UP,10},{VK_APPS,15}},
    {{VK_CONTROL,14},{VK_MENU,14},{VK_SPACE,37},{VK_LEFT,10},{VK_DOWN,10},{VK_RIGHT,10},{VK_HOME,10},
     {VK_END,10},{VK_PRIOR,10},{VK_NEXT,10}},
};
static unsigned sp_mod_of(int vk) {
    return vk == VK_CONTROL ? M_CTRL : vk == VK_MENU ? M_ALT : vk == VK_SHIFT ? M_SHIFT : 0;
}
static int sp_ent_at(int vk, unsigned mods) {     // which command owns this key
    for (int i = 0; vk && i < CMD_COUNT; i++) {
        const SetEnt* e = &g_ents[i];
        if (e->hidden || (e->kind == EK_DOC && i != CMD_ESCAPE)) continue;
        if ((e->key == vk && (unsigned)e->mods == mods) ||
            (e->akey == vk && (unsigned)e->amods == mods)) return i;
    }
    return -1;
}
static bool sp_on_board(int vk) {
    for (int r = 0; r < 6; r++)
        for (int k = 0; k < 15 && SP_KB[r][k].vk; k++)
            if (SP_KB[r][k].vk == vk) return true;
    return false;
}
static bool sp_dead(const SetEnt* e) {            // its shortcut is switched off
    return e->kind == EK_ACTION ? !e->on : e->kind == EK_OPTION && e->key_gated && e->var && !*e->var;
}
static unsigned sp_mods_now(const InputState* in) {
    unsigned m = g_sp_mod;                        // clicked, or really held down
    if (in && g_set_cap < 0)
        m |= (in->ctrl_pressed ? M_CTRL : 0) | (in->alt_pressed ? M_ALT : 0) |
             (in->shift_pressed ? M_SHIFT : 0);
    return m;
}
static void sp_views(const Layout* L, int right, int y, const InputState* in) {
    RectI a = {right - SC(160), y, SC(96), SC(32)}, b = {right - SC(58), y, SC(58), SC(32)};
    sp_choice(L, a, "Keyboard", NULL, !g_sp_list, SA_KEYVIEW, 0, in);
    sp_choice(L, b, "List", NULL, g_sp_list, SA_KEYVIEW, 1, in);
}
static int sp_keys_page(const Layout* L, int x, int y, int w, const InputState* in) {
    unsigned mods = sp_mods_now(in);
    int pad = SC(10), g = SC(4), kh = g_sp_tour ? g_sp_tour : SC(50), rows = 6;
    // The labels follow the KEY's width, so a big interface size on a small
    // window still shows whole words.
    int unit = (w - 2 * pad - 13 * g) / 14, lo = (int)(11 * g_hw_dpi);
    int cap = unit * 22 / 100, sub = unit * 20 / 100;
    if (cap < lo + 1) cap = lo + 1;
    if (cap > L->text_small) cap = L->text_small;
    if (sub < lo) sub = lo;
    if (sub > SC(11)) sub = SC(11);
    int in6 = unit < SC(48) ? SC(3) : SC(6);
    rrect(x, y, w, rows * (kh + g) - g + 2 * pad, SC(10), mixc(P->bg, P->text, 0.05f), sp_line(), 1.0f);
    for (int r = 0; r < rows; r++) {
        int n = 0, tot = 0, at = 0, room;
        while (n < 15 && SP_KB[r][n].vk) tot += SP_KB[r][n++].w;
        room = w - 2 * pad - (n - 1) * g;
        for (int k = 0; k < n; k++) {
            int vk = SP_KB[r][k].vk;
            int x0 = room * at / tot, x1 = room * (at + SP_KB[r][k].w) / tot;
            at += SP_KB[r][k].w;
            RectI c = {x + pad + x0 + k * g, y + pad + r * (kh + g), x1 - x0, kh};
            unsigned mb = sp_mod_of(vk);
            int id = mb ? -1 : sp_ent_at(vk, mods);
            bool held = mb && (mods & mb), sel = !mb && vk == g_sp_key;
            bool dead = id >= 0 && sp_dead(&g_ents[id]);
            bool hv = sp_hit(&c, mb ? SA_MOD : SA_KEY, mb ? (int)mb : vk, in);
            Color bg = held ? P->accent : id >= 0 && !dead ? sp_soft() : sp_card();
            if (hv && !held) bg = mixc(bg, P->text, 0.10f);
            if (hv && id >= 0 && !g_sp_tour) {
                char gk[24], gm[24], gb[56];
                set_keyname(vk, gk, sizeof gk);
                set_mods_str(mods, gm, sizeof gm);
                snprintf(gb, sizeof gb, "%s%s", gm, gk);
                guide_note(id, c, gb, NULL, in);
            }
            Color tc = held ? mixc(P->accent, P->accent.g > 0.55f ? COLOR_BLACK : COLOR_WHITE, 0.92f)
                            : id >= 0 || mb ? P->text : sp_mute();
            rrect(c.x, c.y, c.w, c.h, SC(5), bg, sel ? P->accent : mb ? sp_mute() : sp_line(),
                  sel ? 2.0f : 1.0f);
            char kn[24], lb[40];
            if (mb) snprintf(kn, sizeof kn, "%s", mb == M_CTRL ? "Ctrl" : mb == M_ALT ? "Alt" : "Shift");
            else if (vk == VK_CAPITAL) snprintf(kn, sizeof kn, "Caps");
            else set_keyname(vk, kn, sizeof kn);
            bool tight = kh < cap + sub + SC(12);       // a low window: the name only
            sp_fit(kn, c.x + in6, tight ? c.y + (kh - cap) / 2 - SC(1) : c.y + SC(6), cap,
                   c.w - in6 - SC(1), tc);
            const char* s = mb ? (held ? "On" : "Click me") : id < 0 ? "" : dead ? "Off"
                          : SP_SHORT[id] ? SP_SHORT[id] : g_ents[id].name;
            if (s[0] && !tight) {
                fit_text(s, lb, sizeof lb, c.w - in6 - SC(1), sub);
                text_px(lb, c.x + in6, c.y + c.h - sub - SC(7), sub, tc);
            }
        }
    }
    y += rows * (kh + g) - g + 2 * pad + SC(12);

    // the picked key: what it does, and its buttons
    int h = SC(66), bx = x + w - SC(14), id = sp_ent_at(g_sp_key, mods);
    sp_box(x, y, w, h);
    char kn[24], m[24], cb[56];
    set_keyname(g_sp_key, kn, sizeof kn);
    set_mods_str(mods, m, sizeof m);
    snprintf(cb, sizeof cb, "%s%s", m, kn);
    if (g_sp_tour) ;                              // the tour only shows
    else if (id >= 0) {
        const SetEnt* e = &g_ents[id];
        int by = y + (h - SC(32)) / 2;
        if (e->kind == EK_ACTION && e->has_sw) {
            bx -= SC(88);
            sp_button(L, (RectI){bx, by, SC(88), SC(32)}, e->on ? "Turn off" : "Turn on", false, SA_SWITCH, id, in);
            bx -= SC(8);
        }
        if (e->rebindable) {
            bx -= SC(104);
            sp_button(L, (RectI){bx, by, SC(104), SC(32)}, "Change key", false, SA_REBIND, id, in);
            bx -= SC(8);
            if (e->key != e->dkey || e->mods != e->dmods) {
                bx -= SC(92);
                sp_button(L, (RectI){bx, by, SC(92), SC(32)}, "Undo change", false, SA_RESET, id, in);
                bx -= SC(8);
            }
        }
    } else {
        bx -= SC(130);
        sp_button(L, (RectI){bx, y + (h - SC(32)) / 2, SC(130), SC(32)}, "Open the list", false, SA_KEYVIEW, 1, in);
        bx -= SC(8);
    }
    int cw = (int)measure_px(cb, SC(17));
    text_px(cb, x + SC(16), y + (h - SC(17)) / 2, SC(17), P->accent);
    int nx = x + SC(16) + (cw < SC(110) ? SC(110) : cw) + SC(20);
    sp_name(L, id >= 0 ? g_ents[id].name : "This key does nothing yet",
            id >= 0 ? g_ents[id].desc : g_sp_tour ? "Blue keys do something. Try one of them"
                                             : "Open the list and choose what it should do",
            nx, y, h, bx - nx - SC(8));
    return y + h;
}

// ---- Mouse: the two gestures, drawn ----
static void sp_arrow(int x0, int y0, int x1, int y1) {
    int dx = x1 > x0 ? 1 : x1 < x0 ? -1 : 0, dy = y1 > y0 ? 1 : y1 < y0 ? -1 : 0, a = SC(8);
    line(x0, y0, x1, y1, P->accent, 2.0f * g_dpi);
    line(x1, y1, x1 - dx * a + dy * a, y1 - dy * a + dx * a, P->accent, 2.0f * g_dpi);
    line(x1, y1, x1 - dx * a - dy * a, y1 - dy * a - dx * a, P->accent, 2.0f * g_dpi);
}
static int sp_mouse(const Layout* L, int x, int y, int w, const InputState* in) {
    static const short R[] = {
        CMD_ALTGEST,
        CMD_WHEEL,
    };
    bool two = w >= SC(600);
    int g = SC(12), cw = two ? (w - g) / 2 : w, ah = SC(170);
    for (int i = 0; i < 2; i++) {
        int cx = x + (two ? i * (cw + g) : 0), cy = y + (two ? 0 : i * (ah + SP_ROW + g));
        sp_box(cx, cy, cw, ah + SP_ROW);
        int mx = cx + cw / 2, my = cy + ah / 2;
        if (i == 0) {
            my += SC(12);
            rrect(mx - SC(13), my - SC(21), SC(26), SC(42), SC(13), sp_card(), P->text, 2.0f * g_dpi);
            line(mx, my - SC(13), mx, my - SC(5), P->text, 2.0f * g_dpi);
            sp_arrow(mx - SC(28), my, mx - SC(72), my);
            sp_arrow(mx + SC(28), my, mx + SC(72), my);
            sp_arrow(mx, my - SC(34), mx, my - SC(66));
            text_right_px("Back", mx - SC(76), my - L->text_med / 2, L->text_med, P->text);
            text_px("Forward", mx + SC(84), my - L->text_med / 2, L->text_med, P->text);
            text_px("Up", mx + SC(18), my - SC(62), L->text_med, P->text);
        } else {
            int R0 = SC(66), r1 = SC(27), d = SC(35);
            Color lc = P->accent;
            rrect(mx - R0, my - R0, 2 * R0, 2 * R0, R0, sp_card(), lc, 2.0f * g_dpi);
            line(mx - R0, my, mx + R0, my, lc, 1.6f * g_dpi);
            line(mx, my - R0, mx, my + R0, lc, 1.6f * g_dpi);
            rrect(mx - r1, my - r1, 2 * r1, 2 * r1, r1, sp_card(), P->text, 2.0f * g_dpi);
            char b[40];
            set_binding_of(&g_ents[g_ents[CMD_WHEEL2].key ? CMD_WHEEL2 : CMD_WHEEL], b, sizeof b);
            text_centered_px(b[0] ? b : "-", &(RectI){mx - r1, my - r1, 2 * r1, 2 * r1}, L->text_med, P->text);
            for (int k = 0; k < 4; k++)
                ex_glyph(0xE8B7, (RectI){mx + (k & 1 ? d : -d) - SC(10), my + (k & 2 ? d : -d) - SC(10),
                                         SC(20), SC(20)}, SC(16), P->text);
        }
        sp_switch(L, R[i], cx, cy + ah, cw, true, in);
    }
    return y + (two ? 1 : 2) * (ah + SP_ROW + g) - g;
}

static int sp_updates(const Layout* L, int x, int y, int w, const InputState* in) {
    char b[80];
    bool ready = update_ready();
    int h = SC(66), by;
    sp_box(x, y, w, h);
    snprintf(b, sizeof b, "NovaFile %s", g_ents[CMD_UPD_VER].how);
    sp_name(L, b, g_ents[CMD_UPD_STATUS].how, x + SC(16), y, h, w - SC(340));
    sp_button(L, (RectI){x + w - SC(16) - SC(290), y + (h - SC(34)) / 2, SC(120), SC(34)},
              "What's new", false, SA_NEWS, 0, in);
    by = y + (h - SC(34)) / 2;
    sp_button(L, (RectI){x + w - SC(16) - SC(160), by, SC(160), SC(34)},
              ready ? "Update now" : "Check for updates", true, SA_RUN, CMD_UPD_CHECK, in);
    y += h + SC(14);
    static const short R[] = {CMD_USAGE};
    y = sp_group(L, R, 1, x, y, w, in);
    sp_box(x, y, w, h);
    sp_name(L, "Your settings file", g_set_file[0] ? g_set_file : "Kept in memory only",
            x + SC(16), y, h, w - SC(32));
    y += h + SC(14);
    bool armed = tick_before(g_set_reset_arm);
    sp_box(x, y, w, h);
    sp_name(L, "Start again", "Puts every setting and key back to how it was at first",
            x + SC(16), y, h, w - SC(220));
    sp_button(L, (RectI){x + w - SC(16) - SC(170), y + (h - SC(34)) / 2, SC(170), SC(34)},
              armed ? "Click again to reset" : "Reset all settings", armed, SA_RESETALL, 0, in);
    return y + h;
}

// ---- About: links open in the user's browser ----
#define LINK_REELS     "https://www.instagram.com/the_muhammad_osaf/reels/"
#define LINK_PORTFOLIO "https://muhammad-osaf-portfolio.vercel.app/"
#define LINK_SITE      "https://novafile-website.netlify.app/"
static const char* const SP_LINKS[] = {        // SA_LINK's arg
    LINK_REELS, LINK_PORTFOLIO, LINK_SITE};
static const char* g_sp_opened = NULL;         // the last link opened (tests)
static void sp_open_link(int i) {
    const char* u = SP_LINKS[i];
    g_sp_opened = u;
    if (g_st_running) return;                  // tests never open a browser
    if ((INT_PTR)ShellExecuteA((HWND)g_app.hwnd, "open", u, NULL, NULL, SW_SHOWNORMAL) <= 32)
        snprintf(g_set_msg, sizeof g_set_msg, "Could not open your browser. The link is %.100s", u);
}
static int sp_about(const Layout* L, int x, int y, int w, const InputState* in) {
    int h = SC(116), d = SC(64);
    sp_box(x, y, w, h);
    RectI a = {x + SC(22), y + (h - d) / 2, d, d};
    rrect(a.x, a.y, d, d, d / 2, sp_soft(), P->accent, 2.0f * g_dpi);
    text_px("MO", a.x + (d - (int)measure_px("MO", SC(22))) / 2, field_ty(&a, SC(22)), SC(22), P->text);
    int tx = a.x + d + SC(20), tw = x + w - SC(16) - tx;
    sp_fit("MUHAMMAD OSAF", tx, y + SC(20), SC(20), tw, P->text);
    sp_fit("Software Engineer", tx, y + SC(48), L->text_med, tw, P->accent);
    sp_fit("I like solving hard problems and turning ideas into clean software that people enjoy using",
           tx, y + SC(74), L->text_med, tw, sp_mute());
    y += h + SC(14);
    static const char* const F[3][2] = {
        {"3+ years", "of building software"},
        {"Python, C, Java, JavaScript", "and full stack development"},
        {"Open for work", "freelance projects, worldwide"}};
    int g = SC(12), cw = (w - 2 * g) / 3;
    h = SC(66);
    for (int i = 0; i < 3; i++) {
        sp_box(x + i * (cw + g), y, cw, h);
        sp_name(L, F[i][0], F[i][1], x + i * (cw + g) + SC(16), y, h, cw - SC(28));
    }
    y += h + SC(14);
    sp_box(x, y, w, h);
    sp_name(L, "Why NovaFile?", "I made NovaFile so that everyday work with files is easy and fast",
            x + SC(16), y, h, w - SC(32));
    y += h + SC(14);
    static const struct { const char* s; int to; } R[] = {
        {"Portfolio", 1}, {"Instagram", 0}, {"NovaFile website", 2}};
    int bw = SC(150);
    if (bw > (w - 2 * g) / 3) bw = (w - 2 * g) / 3;
    for (int i = 0; i < 3; i++)
        sp_button(L, (RectI){x + i * (bw + g), y, bw, SC(34)}, R[i].s, false, SA_LINK, R[i].to, in);
    return y + SC(34);
}

// ---- one control was used (click, Enter or Space) ----
static void sp_run(int act, int arg) {
    if (act != SA_RESETALL) g_set_msg[0] = '\0';
    if (act != SA_TRY) g_sp_try_on = false;
    g_sp_find_on = false;
    switch (act) {
    case SA_PAGE:      sp_go(arg); break;
    case SA_SWITCH:    set_toggle(arg); break;
    case SA_STYLE:     ex_set_mode(arg != 0); set_build_rows(); break;
    case SA_THEME:     theme_select(arg); break;
    case SA_SCALE:     break;                       // dragged / arrow keys
    case SA_SCALE_RST: ui_scale_set(100); settings_save(); break;
    case SA_LANG:      srow_activate(SROW_LANG); break;
    case SA_MOD:       g_sp_mod ^= (unsigned)arg; break;
    case SA_KEY:       g_sp_key = arg; break;
    case SA_NEWS:      g_set_open = false; news_open(); break;
    case SA_KEYVIEW:   sp_go(SP_KEYS); g_sp_list = arg != 0; set_build_rows(); break;
    case SA_REBIND:    set_capture_id(arg); break;
    case SA_RESET: {
        SetEnt* e = &g_ents[arg];
        char err[160];
        if (!set_rebind(arg, e->dkey, (unsigned)e->dmods, err, sizeof err))
            snprintf(g_set_msg, sizeof g_set_msg, "%.120s", err);
        break;
    }
    case SA_RUN:       cmd_run(arg); break;
    case SA_TRY:       g_sp_try_on = true; break;
    case SA_RESETALL:  set_reset_all_click(); break;
    case SA_LINK:      sp_open_link(arg); break;
    case SA_DELAY:     g_hp_delay = arg; settings_save(); break;
    }
}

// Keys on a drawn page.  False = not mine (the list / filter code runs).
static bool sp_key_input(const InputState* in) {
    int k = in->key_code;
    if (g_sp_try_on && !g_set_filter[0]) {        // the example field
        int rk = k ? k : in->key_repeat;
        if (k == VK_ESCAPE || k == VK_RETURN) { g_sp_try_on = false; return true; }
        if (rk == VK_BACK) { text_backspace(g_sp_try, &g_sp_try_c, &g_sp_try_a); return true; }
        if (rk == VK_LEFT || rk == VK_RIGHT) {
            text_move(g_sp_try, &g_sp_try_c, &g_sp_try_a, rk == VK_RIGHT ? 1 : -1, in->shift_pressed);
            return true;
        }
        if (k == 'A' && in->ctrl_pressed) {
            text_select_all(g_sp_try, &g_sp_try_c, &g_sp_try_a);
            return true;
        }
        if (in->char_pressed >= 32 && !in->ctrl_pressed) {
            unsigned int cq[32];
            int cn = tts_frame_chars(in, cq, 32);
            for (int i = 0; i < cn; i++)
                if (cq[i] >= 32) text_insert(g_sp_try, sizeof g_sp_try, &g_sp_try_c, &g_sp_try_a, cq[i]);
            return true;
        }
        if (k != VK_TAB && k != VK_UP && k != VK_DOWN) return true;
        g_sp_try_on = false;
    }
    if (k == VK_TAB && in->ctrl_pressed) { sp_go(g_sp_page + (in->shift_pressed ? -1 : 1)); return true; }
    if (sp_listing() || !k) return false;
    if (g_sp_find_on) {                           // clicked: keys are typing
        if (k == VK_TAB) g_sp_find_on = false;
        else if (k != VK_UP && k != VK_DOWN && k != VK_PRIOR && k != VK_NEXT) return false;
    }
    if (g_sp_page == SP_KEYS && k != VK_ESCAPE && sp_on_board(k) &&
        ((k >= VK_F1 && k <= VK_F12) || in->ctrl_pressed || in->alt_pressed)) {
        g_sp_key = k;                             // press a shortcut: see what it does
        g_sp_mod = sp_mods_now(in);
        return true;
    }
    int act = g_sp_focus >= 0 && g_sp_focus < s_sp_n ? s_sp_hit[g_sp_focus].act : SA_NONE;
    switch (k) {
    case VK_UP:    sp_go(g_sp_page - 1); return true;
    case VK_DOWN:  sp_go(g_sp_page + 1); return true;
    case VK_PRIOR: g_sp_scroll -= s_sp_area.h / 2; return true;
    case VK_NEXT:  g_sp_scroll += s_sp_area.h / 2; return true;
    case VK_TAB: {
        int n = s_sp_n > 0 ? s_sp_n : 1, d = in->shift_pressed ? -1 : 1;
        g_sp_focus = g_sp_focus < 0 ? (d > 0 ? SP_N : n - 1) : (g_sp_focus + d + n) % n;
        if (g_sp_focus >= n) g_sp_focus = 0;
        const RectI* r = &s_sp_hit[g_sp_focus].r;  // keep it on the screen
        if (s_sp_hit[g_sp_focus].act != SA_PAGE) {
            if (r->y + r->h > s_sp_area.y + s_sp_area.h - SC(8))
                g_sp_scroll += r->y + r->h - s_sp_area.y - s_sp_area.h + SC(20);
            if (r->y < s_sp_area.y + SC(8)) g_sp_scroll -= s_sp_area.y - r->y + SC(20);
        }
        return true;
    }
    case VK_RETURN: g_sp_fire = act != SA_NONE; return true;
    case VK_SPACE:  g_sp_fire = act != SA_NONE; return true;
    case VK_DELETE: return true;                  // (rebinds only in the list)
    case VK_LEFT: case VK_RIGHT:
        if (act == SA_SCALE) {
            ui_scale_set(g_ui_scale + (k == VK_RIGHT ? 5 : -5));
            settings_save();
        }
        return true;
    }
    return false;                                 // typing: the search field
}

static bool sp_text_hover(const InputState* in) {
    return inside(&s_set_filter, in->x, in->y) ||
           (!sp_listing() && g_sp_page == SP_SEARCH && inside(&s_sp_try, in->x, in->y) &&
            inside(&s_sp_area, in->x, in->y));
}

// ---- the list: search results and Shortcuts > List ----
static void sp_list(const Layout* L, const InputState* in, bool click_ok,
                    int x, int y, int w, int h, RectI* lang_out) {
    RectI lang_chip = {0};
    int top_h = 0;
    // ---- list geometry ----
    int foot_h = SC(36);
    int fy2 = y + h - foot_h;
    int cx = x + SC(6);
    int cw = w - SC(12);
    int ry0 = y + top_h + SC(4);
    int list_h = fy2 - SC(4) - ry0;
    if (list_h < SC(40)) list_h = SC(40);
    int rh = SC(42);
    s_set_vis = list_h / rh;
    if (s_set_vis < 1) s_set_vis = 1;
    if (s_set_vis > CMD_COUNT) s_set_vis = CMD_COUNT;
    if (g_set_focus < g_set_scroll) g_set_scroll = g_set_focus;
    if (g_set_focus >= g_set_scroll + s_set_vis)
        g_set_scroll = g_set_focus - s_set_vis + 1;
    if (g_set_scroll < 0) g_set_scroll = 0;

    // ---- scrollbar: thin track + thumb; drag the thumb, click pages ----
    s_set_sb_track = (RectI){0};
    s_set_sb_thumb = (RectI){0};
    if (g_set_row_n > s_set_vis) {
        s_set_sb_track = (RectI){x + w - SC(10), ry0, SC(5), list_h};
        int maxs = g_set_row_n - s_set_vis;
        int th = list_h * s_set_vis / g_set_row_n;
        if (th < SC(24)) th = SC(24);
        int ty = ry0 + (list_h - th) * g_set_scroll / (maxs ? maxs : 1);
        s_set_sb_thumb = (RectI){s_set_sb_track.x, ty, SC(5), th};
        rrect(s_set_sb_thumb.x, s_set_sb_thumb.y, s_set_sb_thumb.w,
              s_set_sb_thumb.h, SC(3),
              (inside(&s_set_sb_thumb, in->x, in->y) || g_set_sb_drag)
                  ? mixc(P->scroll, P->text, 0.25f) : P->scroll,
              COLOR_BLACK, 0.0f);
        cw -= SC(10);                        // rows stay clear of the bar
        if (g_set_cap < 0 && !g_set_dd_open) {
            if (click_ok && inside(&s_set_sb_thumb, in->x, in->y)) {
                g_set_sb_drag = true;
                g_set_sb_grab = in->y - s_set_sb_thumb.y;
            } else if (g_set_sb_drag) {
                if (in->left_down) {
                    int span = list_h - s_set_sb_thumb.h;
                    if (span > 0) {
                        int t = in->y - g_set_sb_grab - ry0;
                        g_set_scroll = (int)((long long)maxs * t / span);
                        if (g_set_scroll > maxs) g_set_scroll = maxs;
                        if (g_set_scroll < 0) g_set_scroll = 0;
                        if (g_set_focus < g_set_scroll)
                            g_set_focus = g_set_scroll;
                        if (g_set_focus >= g_set_scroll + s_set_vis)
                            g_set_focus = g_set_scroll + s_set_vis - 1;
                    }
                } else g_set_sb_drag = false;
            } else if (click_ok && inside(&s_set_sb_track, in->x, in->y)) {
                g_set_scroll += (in->y < s_set_sb_thumb.y)
                                    ? -(s_set_vis - 1) : (s_set_vis - 1);
                if (g_set_scroll > maxs) g_set_scroll = maxs;
                if (g_set_scroll < 0) g_set_scroll = 0;
                if (g_set_focus < g_set_scroll) g_set_focus = g_set_scroll;
                if (g_set_focus >= g_set_scroll + s_set_vis)
                    g_set_focus = g_set_scroll + s_set_vis - 1;
            }
        }
    }

    // ---- empty state ----
    if (g_set_row_n == 0) {
        char t1[160], t2[160];
        snprintf(t1, sizeof t1, "No settings match \"%s\"", g_set_filter);
        fit_text(t1, t2, sizeof t2, cw - SC(40), L->text_med);
        int ccy = ry0 + list_h / 2 - SC(40);
        text_centered_px(t2, &(RectI){cx, ccy, cw, L->text_med}, L->text_med,
                         P->text);
        s_set_empty_clear = (RectI){cx + cw / 2 - SC(70),
                                    ccy + L->text_med + SC(14), SC(140),
                                    SC(28)};
        set_draw_button(L, &s_set_empty_clear, "Clear search", false, true,
                        in);
    }

    // ---- live drag of the Interface Size slider (one save on release) ----
    if (g_scale_drag && !in->left_down) {
        g_scale_drag = false;
        settings_save();
    }

    // ---- rows ----
    char tip_buf[400] = "";
    for (int v = 0; v < s_set_vis; v++) {
        int ri = g_set_scroll + v;
        s_set_row[v] = s_set_chip[v] = s_set_sw[v] = s_set_rst[v] = (RectI){0};
        if (ri >= g_set_row_n) break;
        int id = g_set_rows[ri];
        const SetEnt* e = (id >= 0) ? &g_ents[id] : NULL;
        RectI r = {cx, ry0 + v * rh, cw, rh - SC(2)};
        s_set_row[v] = r;
        bool row_hov = inside(&r, in->x, in->y) && !g_set_dd_open;
        bool foc = (ri == g_set_focus);
        if (foc)
            rrect(r.x, r.y, r.w, r.h, SC(5), mixc(P->panel, P->btn, 0.6f),
                  P->accent, 1.0f);
        else if (row_hov)
            rrect(r.x, r.y, r.w, r.h, SC(5), P->btn, COLOR_BLACK, 0.0f);

        // ---- controls, right to left ----
        int ch = SC(24);
        int cy = r.y + (r.h - ch) / 2;
        int cxr = r.x + r.w - SC(10);
        if (id == SROW_THEME) {
            RectI dd = {cxr - SC(150), cy, SC(150), ch};
            s_set_chip[v] = dd;
            set_draw_dropdown(L, &dd, theme_name(theme_idx()), false, in);
            cxr = dd.x - SC(8);
        } else if (id == SROW_LANG) {
            RectI dd = {cxr - SC(150), cy, SC(150), ch};
            s_set_chip[v] = dd;
            lang_chip = dd;
            set_draw_dropdown(L, &dd, TR_LANGS[pane_name_lang()].name,
                              g_set_dd_open, in);
            cxr = dd.x - SC(8);
        } else if (id == SROW_DELAY) {
            cxr = sp_delay(L, cxr, cy, ch, cw < SC(640), in) - SC(8);
            sp_demo_note(r, in);
        } else if (id == SROW_SCALE) {
            RectI tr = {cxr - SC(150), cy + ch / 2 - SC(3), SC(150), SC(6)};
            s_scale_track = tr;
            s_set_chip[v] = (RectI){tr.x - SC(4), cy, tr.w + SC(8), ch};
            if (g_scale_drag && in->left_down) {
                int t = in->x - (tr.x + SC(7));
                int span = tr.w - SC(14);
                int pct = span > 0
                    ? UI_SCALE_MIN + (int)((long long)(UI_SCALE_MAX -
                                                       UI_SCALE_MIN) * t / span)
                    : 100;
                ui_scale_set(pct);
            }
            rrect(tr.x, tr.y, tr.w, tr.h, SC(3), P->field, COLOR_BLACK, 0.0f);
            int fw = (int)((long long)(g_ui_scale - UI_SCALE_MIN) *
                           (tr.w - SC(14)) / (UI_SCALE_MAX - UI_SCALE_MIN)) +
                     SC(7);
            rrect(tr.x, tr.y, fw, tr.h, SC(3), P->accent, COLOR_BLACK, 0.0f);
            bool th = inside(&s_set_chip[v], in->x, in->y) || g_scale_drag;
            rrect(tr.x + fw - SC(7), tr.y - SC(4), SC(14), SC(14), SC(7),
                  th ? P->paper : P->accent, COLOR_BLACK, 0.0f);
            char pv[16];
            snprintf(pv, sizeof pv, "%d%%", g_ui_scale);
            text_right_px(pv, tr.x - SC(10), r.y + (r.h - L->text_small) / 2,
                          L->text_small, P->text);
            cxr = tr.x - SC(10) - SC(40);
            if (g_ui_scale != 100) {
                RectI rb = {cxr - SC(26), cy, SC(26), ch};
                s_set_rst[v] = rb;
                s_scale_rst = rb;
                set_draw_reset_icon(&rb, in);
                cxr = rb.x - SC(6);
            }
        } else {
            bool is_btn = (e->kind == EK_ACTION && !e->rebindable &&
                           e->key == 0);
            bool val_row = (id == CMD_UPD_SOURCE || id == CMD_UPD_VER ||
                            id == CMD_UPD_STATUS || id == CMD_STORE);
            if (e->has_sw) {
                RectI sw = {cxr - SC(42), cy, SC(42), ch};
                s_set_sw[v] = sw;
                set_draw_switch(&sw,
                                (e->kind == EK_OPTION && e->var) ? *e->var
                                                                 : e->on,
                                true, in);
                cxr = sw.x - SC(8);
            }
            char b[40];
            set_binding_of(e, b, sizeof b);
            if (is_btn) {
                const char* lbl = "Run";
                bool primary = false, ready = true;
                if (id == CMD_UPD_CHECK) {
                    bool up_ready = update_ready();
                    lbl = up_ready ? "Update Now" : "Check for updates";
                    primary = up_ready;
                } else if (id == CMD_UPD_RESTART) {
                    lbl = "Restart to update";
                    ready = update_ready();
                    primary = ready;
                } else if (id == CMD_UPD_NOTES) lbl = "Open notes";
                RectI bb = {cxr - SC(150), cy, SC(150), ch};
                s_set_chip[v] = bb;
                set_draw_button(L, &bb, lbl, primary, ready, in);
                cxr = bb.x - SC(8);
            } else if (val_row) {
                char vb[300];
                if (!e->how)
                    snprintf(vb, sizeof vb, "%s",
                             g_set_file[0] ? g_set_file : "memory only");
                else
                    snprintf(vb, sizeof vb, "%s", e->how);
                char vf[300];
                int vw = cw / 2;
                fit_text(vb, vf, sizeof vf, vw, L->text_small);
                text_right_px(vf, cxr, r.y + (r.h - L->text_small) / 2,
                              L->text_small, mixc(P->dim, P->text, 0.5f));
                cxr -= (int)measure_px(vf, L->text_small) + SC(8);
                if (row_hov && (int)measure_px(vb, L->text_small) > vw)
                    snprintf(tip_buf, sizeof tip_buf, "%s", vb);
            } else if (b[0] || (e->rebindable && !set_keyless(e))) {
                char recb[40];
                const char* chip;
                if (g_set_cap == id) {
                    rec_pending_text(recb, sizeof recb);
                    chip = recb[0] ? recb : "Press keys...";
                } else {
                    chip = b[0] ? b : (e->rebindable ? "No key" : "-");
                }
                RectI cr = {cxr - SC(120), cy, SC(120), ch};
                s_set_chip[v] = cr;
                set_draw_chip(L, &cr, chip, g_set_cap == id, !e->rebindable,
                              in);
                cxr = cr.x - SC(8);
            }
            if (e->kind != EK_DOC && !is_btn) {   // back-to-default icon
                bool mod = false;
                if (e->kind == EK_OPTION && e->var) mod = (*e->var != e->dval);
                if (e->kind == EK_ACTION && e->has_sw)
                    mod = mod || (e->on != e->don);
                if (e->rebindable)
                    mod = mod || e->key != e->dkey || e->mods != e->dmods;
                if (mod) {
                    RectI rb = {cxr - SC(26), cy, SC(26), ch};
                    s_set_rst[v] = rb;
                    set_draw_reset_icon(&rb, in);
                    cxr = rb.x - SC(6);
                }
            }
        }

        if (id == CMD_HOVER_PREV) sp_demo_note(r, in);
        else if (g_set_cap < 0 && !g_set_dd_open) guide_note(id, r, NULL, NULL, in);
        // ---- name + one-line description ----
        const char* nm = e ? e->name : SROWS[srow_index(id)].name;
        const char* ds = e ? e->desc : SROWS[srow_index(id)].desc;
        int tx0 = r.x + SC(10);
        int tw = cxr - SC(8) - tx0;
        if (tw < SC(60)) tw = SC(60);
        int ny = r.y + (r.h - (L->text_med + SC(2) + L->text_small)) / 2;
        char nb[128], db[300];
        fit_text(nm, nb, sizeof nb, tw, L->text_med);
        text_px(nb, tx0, ny, L->text_med, P->text);
        fit_text(ds ? ds : "", db, sizeof db, tw, L->text_small);
        text_px(db, tx0, ny + L->text_med + SC(2), L->text_small, P->dim);
        // the full text on hover when the line had to be cut (or there is
        // a usage note to add)
        if (row_hov && in->x < tx0 + tw && !tip_buf[0] && ds &&
            id != CMD_HOVER_PREV && id != SROW_DELAY && !guide_has(id)) {   // (these show an example)
            bool cut = (int)measure_px(ds, L->text_small) > tw;
            const char* how = (e && e->how && !(id == CMD_UPD_SOURCE ||
                               id == CMD_UPD_VER || id == CMD_UPD_STATUS))
                                  ? e->how : NULL;
            if (cut || how)
                snprintf(tip_buf, sizeof tip_buf, "%s%s%s", ds,
                         how ? "  " : "", how ? how : "");
        }
    }
    if (tip_buf[0] && !g_set_dd_open) {
        RectI body = {cx, ry0, cw, list_h};
        set_tooltip(tip_buf, L->text_small, in->x, in->y, &body);
    }
    *lang_out = lang_chip;
}
static void sp_list_wheel(const InputState* in) {
    // ---- wheel scrolls the rows (not while a modal part is open) ----
    if (in->wheel != 0 && g_set_cap < 0 && !g_set_dd_open) {
        g_set_scroll -= in->wheel * 3;
        int maxs = g_set_row_n - s_set_vis;
        if (maxs < 0) maxs = 0;
        if (g_set_scroll > maxs) g_set_scroll = maxs;
        if (g_set_scroll < 0) g_set_scroll = 0;
        if (g_set_focus < g_set_scroll) g_set_focus = g_set_scroll;
        if (g_set_focus >= g_set_scroll + s_set_vis)
            g_set_focus = g_set_scroll + s_set_vis - 1;
        if (g_set_focus < 0) g_set_focus = 0;
    }
}
static void sp_list_click(const InputState* in) {
    if (s_set_sb_thumb.w > 0 &&
        (inside(&s_set_sb_thumb, in->x, in->y) ||
         inside(&s_set_sb_track, in->x, in->y)))
        return;                              // handled in the draw section
    for (int v = 0; v < s_set_vis; v++) {
        int ri = g_set_scroll + v;
        if (ri >= g_set_row_n) break;
        int id = g_set_rows[ri];
        if (s_set_rst[v].w > 0 && inside(&s_set_rst[v], in->x, in->y)) {
            g_set_focus = ri;
            if (id == SROW_SCALE) {
                ui_scale_set(100);
                settings_save();
                snprintf(g_set_msg, sizeof(g_set_msg),
                         "Interface size is back to 100%% (Default).");
            } else if (id >= 0) {
                set_reset(id);
                snprintf(g_set_msg, sizeof(g_set_msg),
                         "%s reset to its default.", g_ents[id].name);
            }
            return;
        }
        if (s_set_sw[v].w > 0 && inside(&s_set_sw[v], in->x, in->y)) {
            g_set_focus = ri;
            set_toggle(id);
            g_set_msg[0] = '\0';
            return;
        }
        if (s_set_chip[v].w > 0 && inside(&s_set_chip[v], in->x, in->y)) {
            g_set_focus = ri;
            if (id == SROW_SCALE) { g_scale_drag = true; return; }
            if (id < 0) {
                srow_activate(id);
                if (id == SROW_THEME)
                    snprintf(g_set_msg, sizeof(g_set_msg), "Color scheme: %s",
                             theme_name(theme_idx()));
                return;
            }
            const SetEnt* e = &g_ents[id];
            if (e->kind == EK_ACTION && !e->rebindable && e->key == 0) {
                if (id == CMD_UPD_RESTART && !update_ready()) {
                    snprintf(g_set_msg, sizeof(g_set_msg),
                             "No verified update is downloaded yet.");
                    return;
                }
                if (!cmd_run(id))
                    snprintf(g_set_msg, sizeof(g_set_msg),
                             "No release notes are available for this version.");
                else
                    g_set_msg[0] = '\0';
                return;
            }
            set_start_capture();
            return;
        }
        if (inside(&s_set_row[v], in->x, in->y)) {
            g_set_focus = ri;
            return;
        }
    }
}
static void sp_lang_list(const Layout* L, const InputState* in, RectI lang_chip, int y, int h) {
    // ---- language dropdown (over the rows) ----
    s_set_dd_panel = (RectI){0};
    for (int i = 0; i < 16; i++) s_set_dd_item[i] = (RectI){0};
    if (g_set_dd_open && lang_chip.w > 0) {
        int n = TR_LANG_COUNT < 16 ? TR_LANG_COUNT : 16;
        int ih = SC(26), pw = SC(200), ph = n * ih + SC(8);
        int px = lang_chip.x + lang_chip.w - pw;
        int py = lang_chip.y + lang_chip.h + SC(4);
        if (py + ph > y + h - SC(6)) py = lang_chip.y - SC(4) - ph;
        if (py < y + SC(6)) py = y + SC(6);
        s_set_dd_panel = (RectI){px, py, pw, ph};
        rrect(px, py, pw, ph, SC(6), P->panel, P->border, 1.0f);
        for (int i = 0; i < n; i++) {
            RectI it = {px + SC(4), py + SC(4) + i * ih, pw - SC(8), ih};
            s_set_dd_item[i] = it;
            bool cur = (i == pane_name_lang());
            bool hv = inside(&it, in->x, in->y);
            if (hv || i == g_set_dd_sel)
                rrect(it.x, it.y, it.w, it.h, SC(4), P->btn_hover,
                      COLOR_BLACK, 0.0f);
            if (cur) fill(it.x, it.y + SC(5), SC(3), it.h - SC(10), P->accent);
            text_px(TR_LANGS[i].name, it.x + SC(12),
                    it.y + (it.h - L->text_med) / 2, L->text_med, P->text);
            if (i != TR_LANG_ORIGINAL)
                text_right_px(TR_LANGS[i].tag, it.x + it.w - SC(8),
                              it.y + (it.h - L->text_small) / 2,
                              L->text_small, P->dim);
        }
    }
}

static void draw_settings(const Layout* L, const InputState* in) {
    int ww = 0, hh = 0;
    platform_window_size(&ww, &hh);
    if (ww <= 0 || hh <= 0) return;
    // One frame of clicks is ignored while the opener's latch is live -
    // consumed HERE so no interaction below can eat it first.
    bool click_ok = in->left_click;
    if (g_modal_click_latch) { g_modal_click_latch = false; click_ok = false; }
    s_set_empty_clear = s_set_clear = s_sp_lang = (RectI){0};
    s_set_sb_track = s_set_sb_thumb = (RectI){0};
    s_sp_n = 0;
    s_dm_a = (RectI){0};
    s_dm_hot = false;
    guide_begin();
    s_dm_secs = g_hp_delay;
    if (!tick_before(g_set_reset_arm)) g_set_reset_arm = 0;

    int mg = SC(12), x = mg, y = mg, w = ww - 2 * mg, h = hh - 2 * mg;
    if (w > SC(1240)) { w = SC(1240); x = (ww - w) / 2; }
    if (h > SC(860)) { h = SC(860); y = (hh - h) / 2; }
    s_set_panel = (RectI){x, y, w, h};
    {   // dim backdrop: only the part the panel does not cover (blending the
        // whole window was most of the frame's cost)
        Color dim = {0, 0, 0, 0.5f};
        int c = SC(10), ix = x + c, iy = y + c, iw = w - 2 * c, ih = h - 2 * c;
        fill(0, 0, ww, iy, dim);
        fill(0, iy + ih, ww, hh - iy - ih, dim);
        fill(0, iy, ix, ih, dim);
        fill(ix + iw, iy, ww - ix - iw, ih, dim);
    }
    rrect(x, y, w, h, SC(10), P->bg, P->border, 1.0f);

    // ---- left: search field + the six pages ----
    int nw = w >= SC(760) ? SC(214) : SC(170);
    rrect(x + 1, y + 1, nw, h - 2, SC(10), P->panel, P->panel, 1.0f);
    fill(x + nw - SC(10), y + 1, SC(11), h - 2, P->panel);
    vline(x + nw, y + 1, y + h - 1, sp_line());
    text_px("Settings", x + SC(20), y + SC(18), SC(19), P->text);
    s_set_filter = (RectI){x + SC(12), y + SC(50), nw - SC(24), SC(34)};
    if (g_set_filter[0]) g_sp_find_on = !g_sp_try_on;      // typing goes here
    bool find = g_sp_find_on && g_set_cap < 0 && !g_set_dd_open;
    bool find_hv = inside(&s_set_filter, in->x, in->y) && g_set_cap < 0;
    if (find)                                  // clicked: a soft glow around it
        rrect(s_set_filter.x - SC(3), s_set_filter.y - SC(3), s_set_filter.w + SC(6),
              s_set_filter.h + SC(6), SC(9), mixc(P->panel, P->accent, 0.35f), COLOR_BLACK, 0.0f);
    rrect(s_set_filter.x, s_set_filter.y, s_set_filter.w, s_set_filter.h, SC(6), P->field,
          find ? P->accent : mixc(sp_line(), P->text, find_hv ? 0.5f : 0.2f), find ? 2.0f : 1.0f);
    ex_glyph(0xE721, (RectI){s_set_filter.x + SC(6), s_set_filter.y, SC(22), s_set_filter.h}, SC(13), find ? P->accent : sp_mute());
    s_set_filter_tx = s_set_filter.x + SC(32);
    int fty = field_ty(&s_set_filter, L->text_h);
    int flh = renderer_text_height(g_app.renderer, (float)L->text_h);
    int fmax = s_set_filter.x + s_set_filter.w - SC(6);
    if (g_set_filter[0]) {
        s_set_clear = (RectI){fmax - SC(20), s_set_filter.y + SC(7), SC(20), SC(20)};
        fmax = s_set_clear.x - SC(4);
        if (inside(&s_set_clear, in->x, in->y))
            rrect(s_set_clear.x, s_set_clear.y, SC(20), SC(20), SC(4), P->btn_hover, COLOR_BLACK, 0.0f);
        ex_glyph(0xE8BB, s_set_clear, SC(9), P->text);
        field_selection(g_set_filter, g_set_caret, g_set_anchor, s_set_filter_tx, fty, L->text_h, flh, fmax);
    }
    sp_fit(g_set_filter[0] ? g_set_filter : "Find a setting", s_set_filter_tx, fty, L->text_h,
           fmax - s_set_filter_tx, g_set_filter[0] ? P->text : sp_mute());
    field_caret(g_set_filter, g_set_caret, find,
                s_set_filter_tx, fty, L->text_h, flh, fmax);
    for (int i = 0; i < SP_N; i++) {
        int step = (h - SC(104)) / SP_N;                // all fit in a low window
        if (step > SC(40)) step = SC(40);
        RectI r = {x + SC(12), y + SC(96) + i * step, nw - SC(24), step - SC(4)};
        bool on = !g_set_filter[0] && i == g_sp_page;
        bool hv = sp_hit(&r, SA_PAGE, i, in);
        if (on || hv)
            rrect(r.x, r.y, r.w, r.h, SC(6), on ? sp_soft() : P->btn_hover, COLOR_BLACK, 0.0f);
        ex_glyph(SP_PAGES[i].glyph, (RectI){r.x + SC(8), r.y, SC(22), r.h}, SC(16), on ? P->accent : sp_mute());
        sp_fit(SP_PAGES[i].name, r.x + SC(40), r.y + (r.h - L->text_med) / 2 - SP_UP, L->text_med, r.w - SC(44), P->text);
    }

    // ---- right: title, close, the page ----
    static const char* const SUB[SP_N] = {
        "Choose how NovaFile looks. The small window shows it",
        "What you see in a folder, and what opens first",
        "Type a word below and see what each switch finds",
        "Point at a colored key to see what it does. Click Ctrl, Alt or Shift for more",
        "Two fast ways to move around",
        "Get the newest version, or start again",
        "Who made NovaFile",
    };
    bool lst = sp_listing();
    int cx = x + nw + SC(28), cw = x + w - SC(28) - cx, foot = SC(30);
    s_set_close = (RectI){x + w - SC(42), y + SC(10), SC(32), SC(32)};
    if (inside(&s_set_close, in->x, in->y))
        rrect(s_set_close.x, s_set_close.y, s_set_close.w, s_set_close.h, SC(5), P->btn_hover, COLOR_BLACK, 0.0f);
    ex_glyph(0xE8BB, s_set_close, SC(12), P->text);
    char t[80];
    if (g_set_near) snprintf(t, sizeof t, "Nothing with exactly these words. These are close");
    else snprintf(t, sizeof t, "%d setting%s found", g_set_row_n, g_set_row_n == 1 ? "" : "s");
    text_px(g_set_filter[0] ? "Results" : SP_PAGES[g_sp_page].name, cx, y + SC(16), SC(22), P->text);
    bool views = !g_set_filter[0] && g_sp_page == SP_KEYS;
    sp_fit(g_set_filter[0] ? t : lst ? "Rest the mouse on a line to see what it does. Click a key to change it" : SUB[g_sp_page],
           cx, y + SC(46), L->text_med, cw - (views ? SC(190) : 0), sp_mute());
    s_sp_area = (RectI){cx - SC(6), y + SC(74), cw + SC(12), h - SC(74) - foot};
    RectI lang = {0};
    if (views) {                                    // (outside the scrolled part)
        RectI keep = s_sp_area;
        s_sp_area = s_set_panel;
        sp_views(L, s_set_close.x - SC(12), y + SC(30), in);
        s_sp_area = keep;
    }
    int fixed_n = s_sp_n;                           // these ignore the page's clip
    if (lst) {
        sp_list(L, in, click_ok, cx - SC(6), y + SC(70), cw + SC(12), h - SC(70), &lang);
    } else {
        if (g_sp_scale) {                           // size: applied on release
            int span = s_scale_track.w - SC(14);
            int v = span > 0 ? UI_SCALE_MIN + (UI_SCALE_MAX - UI_SCALE_MIN) *
                                   (in->x - s_scale_track.x - SC(7)) / span : 100;
            v = (v + 2) / 5 * 5;
            g_sp_scale = v < UI_SCALE_MIN ? UI_SCALE_MIN : v > UI_SCALE_MAX ? UI_SCALE_MAX : v;
            if (!in->left_down) {
                ui_scale_set(g_sp_scale);
                settings_save();
                g_sp_scale = 0;
                click_ok = false;
            }
        }
        if (in->wheel && g_set_cap < 0 && !g_set_dd_open) g_sp_scroll -= in->wheel * SC(60);
        if (g_sp_scroll > s_sp_max) g_sp_scroll = s_sp_max;
        if (g_sp_scroll < 0) g_sp_scroll = 0;
        sp_clip(&s_sp_area);
        int top = s_sp_area.y + SC(6) - g_sp_scroll, pw = cw > SC(980) ? SC(980) : cw, end = top;
        switch (g_sp_page) {
        case SP_LOOK:   end = sp_look(L, cx, top, pw, in); break;
        case SP_FILES:  end = sp_files(L, cx, top, pw, in); break;
        case SP_SEARCH: end = sp_search(L, cx, top, pw, in); break;
        case SP_KEYS:   end = sp_keys_page(L, cx, top, pw, in); break;
        case SP_MOUSE:  end = sp_mouse(L, cx, top, pw, in); break;
        case SP_UPD:    end = sp_updates(L, cx, top, pw, in); break;
        case SP_ABOUT:  end = sp_about(L, cx, top, pw, in); break;
        }
        sp_clip(NULL);
        s_sp_max = end - top + SC(12) - s_sp_area.h;
        if (s_sp_max < 0) s_sp_max = 0;
        if (s_sp_max > 0) {                         // more below: a thin bar
            int th = s_sp_area.h * s_sp_area.h / (s_sp_area.h + s_sp_max);
            rrect(x + w - SC(10), s_sp_area.y + (s_sp_area.h - th) * g_sp_scroll / s_sp_max, SC(4), th,
                  SC(2), P->scroll, COLOR_BLACK, 0.0f);
        }
        lang = s_sp_lang;
    }
    sp_lang_list(L, in, lang, y, h);
    sp_demo_draw(L);
    guide_draw(L, s_set_panel);
    sp_fit(g_set_msg[0] ? g_set_msg : "Esc closes this page",
           cx, y + h - foot + (foot - L->text_small) / 2, L->text_small, cw,
           g_set_msg[0] ? P->accent : sp_mute());
    if (lst) sp_list_wheel(in);
    draw_recorder(L, in);

    if (g_sp_fire) {                                // Enter / Space
        g_sp_fire = false;
        if (g_set_cap < 0 && g_sp_focus >= 0 && g_sp_focus < s_sp_n) {
            sp_run(s_sp_hit[g_sp_focus].act, s_sp_hit[g_sp_focus].arg);
            return;
        }
    }
    // ---- clicks ----
    if (!click_ok) return;
    // The recorder is MODAL inside the panel: only its own four buttons act.
    if (g_set_cap >= 0) {
        if (inside(&s_rec_btn[REC_BTN_CANCEL], in->x, in->y)) {
            rec_cancel();
            return;
        }
        if (inside(&s_rec_btn[REC_BTN_CLEAR], in->x, in->y) ||
            inside(&s_rec_btn[REC_BTN_RECORD], in->x, in->y)) {
            rec_clear();
            return;
        }
        if (inside(&s_rec_btn[REC_BTN_SAVE], in->x, in->y)) {
            rec_save();
            return;
        }
        return;
    }
    // The language dropdown: a pick, or any other click just closes it.
    if (g_set_dd_open) {
        for (int i = 0; i < 16; i++)
            if (s_set_dd_item[i].w > 0 &&
                inside(&s_set_dd_item[i], in->x, in->y)) {
                name_lang_set(i);
                snprintf(g_set_msg, sizeof(g_set_msg), "File names: %s",
                         TR_LANGS[i].name);
                break;
            }
        g_set_dd_open = false;
        return;
    }
    if (!inside(&s_set_panel, in->x, in->y) || inside(&s_set_close, in->x, in->y)) {
        g_set_open = false;
        return;
    }
    if ((s_set_clear.w > 0 && inside(&s_set_clear, in->x, in->y)) ||
        (s_set_empty_clear.w > 0 && inside(&s_set_empty_clear, in->x, in->y))) {
        set_filter_clear();
        g_sp_find_on = true;                       // ready for the next word
        set_build_rows();
        return;
    }
    if (inside(&s_set_filter, in->x, in->y)) {
        g_sp_try_on = false;
        g_sp_find_on = true;
        g_sp_focus = -1;
        field_click_caret(&s_set_filter, in, g_set_filter, &g_set_caret,
                          &g_set_anchor, s_set_filter_tx, L->text_h);
        g_text_drag = in->double_click ? 0 : 3;    // a double click keeps its word
        return;
    }
    g_sp_focus = -1;
    for (int i = 0; i < s_sp_n; i++) {
        SpHit c = s_sp_hit[i];
        if (!inside(&c.r, in->x, in->y) || (i >= fixed_n && !inside(&s_sp_area, in->x, in->y))) continue;
        if (c.act == SA_SCALE) g_sp_scale = g_ui_scale;
        if (c.act == SA_TRY) {
            field_click_caret(&s_sp_try, in, g_sp_try, &g_sp_try_c, &g_sp_try_a,
                              s_sp_try.x + SC(12), L->text_h);
            g_text_drag = in->double_click ? 0 : 4;
        }
        sp_run(c.act, c.arg);
        return;
    }
    g_sp_try_on = g_sp_find_on = false;
    if (lst) sp_list_click(in);
}

#ifdef NOVA_TESTS
// Every page in both styles: real clicks and keys through paint().
static const SpHit* sp_t_find(int act, int arg) {
    for (int i = 0; i < s_sp_n; i++)
        if (s_sp_hit[i].act == act && s_sp_hit[i].arg == arg) return &s_sp_hit[i];
    return NULL;
}
static bool sp_t_click(int act, int arg) {
    InputState* in = platform_get_input();
    memset(in, 0, sizeof *in);
    paint();
    const SpHit* h = sp_t_find(act, arg);
    if (!h) return false;
    in->x = h->r.x + h->r.w / 2;
    in->y = h->r.y + h->r.h / 2;
    in->left_click = true;
    paint();
    in->left_click = false;
    paint();
    return true;
}
static void sp_t_key(int k, bool ctrl) {
    InputState f;
    memset(&f, 0, sizeof f);
    f.key_code = k;
    f.ctrl_pressed = ctrl;
    settings_keys(&f);
    paint();
}
static void handle_mouse(const Layout* L, InputState* in);
static void selftest_settings_pages(void) {
    int r = 0, f = 0;
#define P_EXP(c, what) do { r++; if (!(c)) { f++; \
        printf("[selftest] FAIL: settings page: %s (style %d)\n", what, (int)g_exm); } } while (0)
    InputState* in = platform_get_input();
    InputState save = *in;
    char file[sizeof g_set_file];
    snprintf(file, sizeof file, "%s", g_set_file);
    g_set_file[0] = '\0';                          // nothing is written
    bool style = g_exm;
    int th[2] = {g_pal_idx, g_ex_theme}, scale = g_ui_scale;
    SetEnt keep[CMD_COUNT];
    memcpy(keep, g_ents, sizeof keep);
    for (int m = 0; m < 2; m++) {
        settings_open();
        paint();
        P_EXP(sp_t_click(SA_STYLE, m) && g_exm == (m == 1) && g_set_open, "the style card switches");
        for (int k = 0; k < PAL_COUNT_N; k++)
            P_EXP(sp_t_click(SA_THEME, k) && theme_idx() == k, "a colour card is applied");
        static const struct { int page, id; } SW[] = {
            {SP_LOOK, CMD_SIDEBAR}, {SP_FILES, CMD_RESTORE_SESSION}, {SP_FILES, CMD_THUMBS},
            {SP_FILES, CMD_BURST}, {SP_FILES, CMD_HOVER_PREV}, {SP_FILES, CMD_PANE_HOVER}, {SP_SEARCH, CMD_SEARCH_BROAD},
            {SP_SEARCH, CMD_SEARCH_WORD}, {SP_SEARCH, CMD_SEARCH_CASE}, {SP_SEARCH, CMD_SEARCH_HL},
            {SP_MOUSE, CMD_ALTGEST}, {SP_MOUSE, CMD_WHEEL}, {SP_UPD, CMD_USAGE}};
        for (int i = 0; i < (int)(sizeof SW / sizeof SW[0]); i++) {
            sp_t_click(SA_PAGE, SW[i].page);
            bool v = *g_ents[SW[i].id].var;
            bool a = sp_t_click(SA_SWITCH, SW[i].id) && *g_ents[SW[i].id].var == !v;
            bool b = sp_t_click(SA_SWITCH, SW[i].id) && *g_ents[SW[i].id].var == v;
            P_EXP(a && b, g_ents[SW[i].id].name);
        }
        // every enabled option has its switch on some page
        for (int i = 0; i < CMD_COUNT; i++) {
            if (g_ents[i].kind != EK_OPTION || g_ents[i].hidden || i == CMD_EXMODE) continue;
            bool have = false;
            for (int k = 0; k < (int)(sizeof SW / sizeof SW[0]); k++) have = have || SW[k].id == i;
            P_EXP(have, g_ents[i].name);
        }
        // The guide: every command acts itself out, beside what it explains
        for (int i = 0; i < GD_TAB + 1; i++) {
            if (i < CMD_COUNT && (g_ents[i].hidden || i == CMD_HOVER_PREV || i == CMD_GESTDOC || i == CMD_STORE ||
                                  i == CMD_USAGE || g_ents[i].cat == SCAT_UPDATE)) continue;
            P_EXP(guide_has(i), i < CMD_COUNT ? g_ents[i].name : "a mouse row of the F1 page");
        }
        g_opt_hover_prev = true;
        sp_t_click(SA_PAGE, SP_KEYS);
        sp_t_click(SA_KEYVIEW, 1);
        for (int i = 0; i < g_set_row_n; i++) {
            int id = g_set_rows[i];
            g_set_scroll = g_set_focus = i;
            paint();
            int v = i - g_set_scroll;
            in->x = s_set_row[v].x + SC(40); in->y = s_set_row[v].y + SC(20);
            paint();
            if (!guide_has(id)) continue;
            P_EXP(g_gd_on && !s_gd_card.w, "it waits a moment first");
            for (int k = 0; k < 8; k++) { s_gd_t0 -= k ? 450 : GD_WAIT + 100; paint(); }
            RectI q = s_gd_card, o = s_set_row[v], b = s_set_panel;
            bool apart = q.y >= o.y + o.h || q.y + q.h <= o.y || q.x >= o.x + o.w || q.x + q.w <= o.x;
            P_EXP(q.w && apart && q.x >= b.x && q.y >= b.y && q.x + q.w <= b.x + b.w && q.y + q.h <= b.y + b.h,
                  g_ents[id].name);
        }
        s_gd_t0 -= 60000;
        paint();
        P_EXP(!g_gd_on && s_gd_card.w, "after some rounds it stands still");
        in->x = in->y = 2;
        paint();
        P_EXP(!g_gd_on && !s_gd_card.w, "it goes when the mouse leaves");
        sp_t_click(SA_KEYVIEW, 0);
        const SpHit* kt = sp_t_find(SA_KEY, VK_F2);
        if (kt) { in->x = kt->r.x + 5; in->y = kt->r.y + 5; }
        paint();
        s_gd_t0 -= 1500;
        paint();
        P_EXP(kt && s_gd_id == CMD_RENAME && s_gd_card.w, "a key of the keyboard shows it");
        {
            LARGE_INTEGER q0, q1, qf;
            QueryPerformanceFrequency(&qf);
            double ms[2];
            for (int k = 0; k < 2; k++) {
                if (k) in->x = in->y = 2;
                paint();
                QueryPerformanceCounter(&q0);
                for (int j = 0; j < 30; j++) paint();
                QueryPerformanceCounter(&q1);
                ms[k] = (double)(q1.QuadPart - q0.QuadPart) * 1000.0 / (double)qf.QuadPart / 30.0;
            }
            printf("[selftest] guide frame: %.2f ms with it, %.2f ms without (style %d)\n", ms[0], ms[1], (int)g_exm);
        }
        g_set_open = false;
        help_open();
        paint();
        P_EXP(g_help_n > 40, "the F1 page has its rows");
        in->x = g_help_panel.x + SC(60); in->y = g_help_panel.y + SC(118) + SC(45);
        paint();
        s_gd_t0 -= 1500;
        paint();
        P_EXP(s_gd_id >= 0 && s_gd_card.w, "a line of the F1 page shows it");
        g_help_open = false;
        in->x = in->y = 2;
        settings_open();
        paint();
        // Preview on hover: the waits, the moving example, the forgiving search
        int hd = g_hp_delay;
        g_opt_hover_prev = true;
        sp_t_click(SA_PAGE, SP_FILES);
        for (int k = HP_SECS_N - 1; k >= 0; k--)
            P_EXP(sp_t_click(SA_DELAY, HP_SECS[k]) && g_hp_delay == HP_SECS[k] && g_sp_demo_on,
                  "a wait is chosen and its example plays");
        in->x = in->y = 2;
        paint();
        P_EXP(!g_sp_demo_on, "the example goes when the mouse leaves");
        sp_t_click(SA_SWITCH, CMD_HOVER_PREV);
        P_EXP(!g_opt_hover_prev && !sp_t_find(SA_DELAY, 5), "off: no wait to choose");
        sp_t_click(SA_SWITCH, CMD_HOVER_PREV);
        static const char* const Q[] = {
            "preview", "Preview ", "previw", "priview", "perview", "hover", "hovr", "hoover",
            "popup", "quick look", "video", "vidoe", "delay", "dealy", "seconds",
            "turn off preview", "stop video preview", "preview band karo", "photo big",
            "disable hover preveiw", "autoplay video"};
        for (int k = 0; k < (int)(sizeof Q / sizeof Q[0]); k++) {
            snprintf(g_set_filter, sizeof g_set_filter, "%s", Q[k]);
            set_filter_apply();
            char what[80];
            snprintf(what, sizeof what, "searching '%s' (first: %s)", Q[k],
                     g_set_row_n < 1 ? "none" : g_set_rows[0] < 0 ? "value row" : g_ents[g_set_rows[0]].name);
            P_EXP(g_set_row_n >= 2 && g_set_rows[0] == CMD_HOVER_PREV && g_set_rows[1] == SROW_DELAY, what);
        }
        P_EXP(sp_t_click(SA_DELAY, 10) && g_hp_delay == 10 && g_sp_demo_on, "the wait works in the results too");
        int rn = g_set_row_n;
        set_toggle(CMD_HOVER_PREV);
        P_EXP(g_set_row_n == rn - 1 && g_set_rows[0] == CMD_HOVER_PREV, "off in the results: the wait row goes");
        set_toggle(CMD_HOVER_PREV);
        static const struct { const char* q; int id; } Q2[] = {
            {"them", SROW_THEME}, {"colour", SROW_THEME}, {"siderbar", CMD_SIDEBAR}, {"updaet", CMD_UPD_CHECK},
            {"thumbnial", CMD_THUMBS}, {"privacy", CMD_USAGE}, {"zoom", SROW_SCALE}, {"copy", CMD_COPY},
            {"Ctrl+C", CMD_COPY}, {"gestur", CMD_ALTGEST}};
        for (int k = 0; k < (int)(sizeof Q2 / sizeof Q2[0]); k++) {
            snprintf(g_set_filter, sizeof g_set_filter, "%s", Q2[k].q);
            set_filter_apply();
            bool have = false;
            for (int i = 0; i < g_set_row_n && i < 5; i++) have = have || g_set_rows[i] == Q2[k].id;
            P_EXP(have, Q2[k].q);
        }
        snprintf(g_set_filter, sizeof g_set_filter, "qzxvkj");
        set_filter_apply();
        P_EXP(g_set_row_n == 0, "nonsense finds nothing");
        // the wait itself, on a made-up clock
        g_hp_delay = 0;
        P_EXP(hp_due("a", 1000), "Instant opens at once");
        hp_due(NULL, 1000);
        g_hp_delay = 5;
        P_EXP(!hp_due("a", 1000) && !hp_due("a", 5900) && g_hp_soon && hp_due("a", 6000), "5 seconds are 5 seconds");
        P_EXP(!hp_due("b", 6100) && !hp_due("b", 11000) && hp_due("b", 11100), "the next file waits again");
        hp_due(NULL, 12000);
        P_EXP(!hp_due("b", 12001), "coming back waits again");
        hp_due(NULL, 0);
        {   // saved and loaded; a strange number in the file is ignored
            char td[400];
            GetTempPathA(sizeof td, td);
            snprintf(g_set_file, sizeof g_set_file, "%snova_hover_test.txt", td);
            g_hp_delay = 15; g_opt_hover_prev = false;
            settings_save();
            g_hp_delay = 0; g_opt_hover_prev = true;
            settings_load();
            P_EXP(g_hp_delay == 15 && !g_opt_hover_prev, "the choice is remembered");
            FILE* sf = fopen(g_set_file, "ab");
            if (sf) { fputs("hover_delay\t9999\t0\t1\n", sf); fclose(sf); }
            settings_load();
            P_EXP(g_hp_delay == 15, "a broken number is ignored");
            DeleteFileA(g_set_file);
            g_set_file[0] = '\0';
        }
        g_hp_delay = hd;
        g_opt_hover_prev = true;
        set_filter_clear();
        set_filter_apply();
        // the keyboard: Ctrl, then C = Copy; every default key is on it
        sp_t_click(SA_PAGE, SP_KEYS);
        P_EXP(sp_t_click(SA_MOD, M_CTRL) && sp_t_click(SA_KEY, 'C') &&
              sp_t_find(SA_REBIND, CMD_COPY) != NULL, "Ctrl then C shows Copy");
        P_EXP(sp_t_click(SA_SWITCH, CMD_COPY) && !g_ents[CMD_COPY].on &&
              sp_t_click(SA_SWITCH, CMD_COPY) && g_ents[CMD_COPY].on, "a shortcut turns off and on");
        sp_t_key('V', true);
        P_EXP(sp_t_find(SA_REBIND, CMD_PASTE) != NULL && !g_set_filter[0], "pressing Ctrl+V shows Paste");
        P_EXP(sp_t_click(SA_REBIND, CMD_PASTE) && g_set_cap == CMD_PASTE, "Change key opens the recorder");
        sp_t_key(VK_ESCAPE, false);
        P_EXP(g_set_cap < 0 && g_set_open, "Esc leaves the recorder only");
        // the search field: a click selects it, typing goes in, a page leaves it
        memset(in, 0, sizeof *in);
        in->x = s_set_filter.x + s_set_filter.w / 2;
        in->y = s_set_filter.y + s_set_filter.h / 2;
        in->left_click = true;
        paint();
        in->left_click = false;
        paint();
        P_EXP(g_sp_find_on && !g_set_filter[0], "a click selects the search field");
        sp_t_key('A', true);
        P_EXP(g_sp_find_on && g_sp_key != 'A', "keys belong to the clicked search field");
        sp_t_click(SA_PAGE, SP_KEYS);
        P_EXP(!g_sp_find_on, "a page button leaves the search field");
        // a held double click keeps its word selected; a drag selects letters
        sp_t_click(SA_PAGE, SP_SEARCH);
        for (int dbl = 1; dbl >= 0; dbl--) {
            Layout TL;
            int tw = 0, th2 = 0;
            platform_window_size(&tw, &th2);
            compute_layout(&TL, tw, th2);
            memset(in, 0, sizeof *in);
            in->x = s_sp_try.x + SC(12);
            in->y = s_sp_try.y + s_sp_try.h / 2;
            in->left_click = in->left_down = true;
            in->double_click = dbl != 0;
            paint();
            in->left_click = in->double_click = false;
            if (!dbl) in->x += (int)measure_px("pho", TL.text_h);
            handle_mouse(&TL, in);
            P_EXP(g_sp_try_a == 0 && g_sp_try_c == (dbl ? 5 : 3),
                  dbl ? "a double click selects the word" : "a drag selects letters");
            in->left_down = false;
            handle_mouse(&TL, in);
        }
        sp_t_click(SA_PAGE, SP_KEYS);
        g_sp_mod = 0;
        for (int i = 0; i < CMD_COUNT; i++) {
            const SetEnt* e = &g_ents[i];
            if (e->hidden || !e->dkey || e->kind == EK_DOC) continue;
            P_EXP(sp_on_board(e->dkey), e->name);
        }
        P_EXP(sp_t_click(SA_KEYVIEW, 1) && sp_listing() && g_set_row_n > 40, "the list of shortcuts");
        bool only = true;
        for (int i = 0; i < g_set_row_n; i++) only = only && g_set_rows[i] >= 0 && g_ents[g_set_rows[i]].rebindable;
        P_EXP(only, "the list holds shortcuts only");
        bool keyed = true;
        for (int i = 0; i < g_set_row_n; i++) keyed = keyed && !set_keyless(&g_ents[g_set_rows[i]]);
        P_EXP(keyed, "the list has no row without a key");
        {
            SetEnt cp = g_ents[CMD_COPY];                  // the user removed this key
            g_ents[CMD_COPY].key = g_ents[CMD_COPY].mods = 0;
            set_build_rows();
            bool back = false;
            for (int i = 0; i < g_set_row_n; i++) back = back || g_set_rows[i] == CMD_COPY;
            P_EXP(back, "a shortcut whose key was removed can get one again");
            g_ents[CMD_COPY] = cp;
            set_build_rows();
        }
        // About: every button has its own web link
        sp_t_click(SA_PAGE, SP_ABOUT);
        for (int i = 0; i < 3; i++) {
            g_sp_opened = NULL;
            P_EXP(sp_t_click(SA_LINK, i) && g_sp_opened && strncmp(g_sp_opened, "https://", 8) == 0,
                  "an About button opens its link");
        }
        // keyboard only: Tab to a control, Enter uses it
        sp_t_click(SA_PAGE, SP_LOOK);
        for (int i = 0; i < 64 && !(g_sp_focus >= 0 && s_sp_hit[g_sp_focus].act == SA_SWITCH); i++)
            sp_t_key(VK_TAB, false);
        bool v = g_opt_sidebar;
        sp_t_key(VK_RETURN, false);
        P_EXP(g_opt_sidebar == !v, "Tab and Enter flip a switch");
        sp_t_key(VK_RETURN, false);
        P_EXP(g_opt_sidebar == v, "Enter flips it back");
        // the size slider: the panel stays still, the size lands on release
        sp_t_click(SA_PAGE, SP_LOOK);
        g_sp_scale = g_ui_scale;
        in->left_down = true;
        in->x = s_scale_track.x + s_scale_track.w;
        paint();
        P_EXP(g_ui_scale == scale && g_sp_scale == UI_SCALE_MAX, "dragging only previews the size");
        in->left_down = false;
        paint();
        P_EXP(g_ui_scale == UI_SCALE_MAX && !g_sp_scale, "the size is applied on release");
        for (int k = 0; k < SP_N; k++) { sp_go(k); paint(); }     // paints at 150%
        ui_scale_set(scale);
        sp_go(SP_UPD);
        P_EXP(sp_t_click(SA_RESETALL, 0) && g_set_reset_arm != 0, "reset asks first");
        g_set_reset_arm = 0;
        sp_t_key(VK_ESCAPE, false);
        P_EXP(!g_set_open, "Esc closes the panel");
    }
    settings_open();                               // cost of one frame
    LARGE_INTEGER pf, a, b;
    double ms[SP_N + 1];
    QueryPerformanceFrequency(&pf);
    for (int k = 0; k <= SP_N; k++) {
        if (k < SP_N) sp_go(k); else g_set_open = false;
        paint();
        QueryPerformanceCounter(&a);
        for (int i = 0; i < 20; i++) paint();
        QueryPerformanceCounter(&b);
        ms[k] = (double)(b.QuadPart - a.QuadPart) * 50.0 / (double)pf.QuadPart;
    }
    printf("[selftest] settings frame ms: look %.1f files %.1f search %.1f keys %.1f mouse %.1f "
           "updates %.1f | closed %.1f\n", ms[0], ms[1], ms[2], ms[3], ms[4], ms[5], ms[6]);
    if (g_exm != style) ex_set_mode(style);
    g_pal_idx = th[0];
    g_ex_theme = th[1];
    pal_apply();
    memcpy(g_ents, keep, sizeof keep);
    snprintf(g_set_file, sizeof g_set_file, "%s", file);
    g_set_open = false;
    g_sp_key = VK_F2;
    *in = save;
#undef P_EXP
    printf("[selftest] settings pages: %d/%d check(s) %s\n", r - f, r, f ? "FAILED" : "ok");
}
#endif
