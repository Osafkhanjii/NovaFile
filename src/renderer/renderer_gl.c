// ============================================
// File Pilot Clone - GDI Renderer (Windows)
// Double-buffered drawing: renderer_begin_paint() opens a BeginPaint
// block and draws into an off-screen bitmap, renderer_end_paint() blits
// it to the screen. That gives flicker-free redraws with no OpenGL.
// SAFETY: every draw call is a no-op outside a begin/end paint block,
//         and every GDI object we create is deleted again.
// ============================================
#include "renderer.h"
#include "core.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <intrin.h>
#include <emmintrin.h>

static Theme g_current_theme;

// ---- paint block state ----
static bool g_in_paint = false;
static HWND g_paint_hwnd = NULL;
static HDC g_paint_dc = NULL;
static HDC g_mem_dc = NULL;
static HBITMAP g_mem_bmp = NULL;
static HBITMAP g_old_bmp = NULL;
// Persistent back buffer (reused every frame, rebuilt on resize).
static HDC g_bb_dc = NULL;
static HBITMAP g_bb_bmp = NULL;
static HBITMAP g_bb_old = NULL;
static int g_bb_w = 0, g_bb_h = 0;
static DWORD* g_bb_bits = NULL;    // the back buffer's pixels (a DIB)
static PAINTSTRUCT g_ps;
static int g_paint_w = 0;
static int g_paint_h = 0;

// ---- fonts ----
static HFONT g_font = NULL;
static HFONT g_old_font = NULL;

// ---- cached brushes (GDI handles are a limited resource) ----
#define BRUSH_CACHE 64
static COLORREF g_brush_key[BRUSH_CACHE];
static HBRUSH g_brush_val[BRUSH_CACHE];
static int g_brush_count = 0;

// The frame's clip rectangle as last set here, so that no shape or text has
// to ask GDI for it.  Code that takes the frame's DC to set a clip of its own
// makes it unknown until the next reset.
static RECT g_clip;
static bool g_clip_known = false;
static bool g_gdi_owed = false;    // GDI drew: flush before touching the pixels

static COLORREF to_colorref(Color c) {
    int r = (int)(c.r * 255.0f); if (r < 0) r = 0; if (r > 255) r = 255;
    int g = (int)(c.g * 255.0f); if (g < 0) g = 0; if (g > 255) g = 255;
    int b = (int)(c.b * 255.0f); if (b < 0) b = 0; if (b > 255) b = 255;
    return RGB(r, g, b);
}

// Returns a brush for the colour. *cached tells the caller whether the
// brush belongs to the cache (do not delete it) or is a one-off.
static HBRUSH acquire_brush(COLORREF key, bool* cached) {
    for (int i = 0; i < g_brush_count; i++) {
        if (g_brush_key[i] == key) {
            *cached = true;
            return g_brush_val[i];
        }
    }
    HBRUSH b = CreateSolidBrush(key);
    if (!b) {
        *cached = true;
        return (HBRUSH)GetStockObject(BLACK_BRUSH);
    }
    if (g_brush_count < BRUSH_CACHE) {
        g_brush_key[g_brush_count] = key;
        g_brush_val[g_brush_count] = b;
        g_brush_count++;
        *cached = true;
        return b;
    }
    *cached = false;   // cache full: caller must delete it
    return b;
}

static void free_brush_cache(void) {
    for (int i = 0; i < g_brush_count; i++) {
        if (g_brush_val[i]) DeleteObject(g_brush_val[i]);
        g_brush_val[i] = NULL;
    }
    g_brush_count = 0;
}

// ---- translucent fill state (see rect_fill_alpha below) ---------------
// One grow-only flat 32bpp DIB in a source DC, shared by every fill with
// alpha < 1; g_af_old is the DC's stock bitmap, kept to deselect before
// the DIB is deleted (NULL_BITMAP is not in the MinGW headers).
static HDC g_af_dc = NULL;        // source DC (lives with the renderer)
static HBITMAP g_af_bmp = NULL;   // flat-colour DIB, selected in g_af_dc
static HGDIOBJ g_af_old = NULL;   // stock bitmap that was in g_af_dc
static DWORD* g_af_bits = NULL;
static int g_af_w = 0, g_af_h = 0;
static COLORREF g_af_key = 0;     // colour currently stored in the DIB
static bool g_af_filled = false;

// ---- app strings -> UTF-16 for GDI -------------------------------------
// Every string the app hands the renderer is in the process code page,
// which the manifest sets to UTF-8 (activeCodePage).  The *A GDI text
// calls do NOT honour that setting: GDI converts with its own ANSI page
// (e.g. Windows-1252), so a Chinese, Urdu, Russian... file name came out
// as mojibake (three Latin-1 letters per Chinese character).  Converting here with CP_ACP (UTF-8 under the
// manifest, the classic ANSI page on Windows that ignore it) and calling
// the *W functions draws every script; GDI's font linking and the
// complex-script layer then pick fallback fonts, join Arabic/Urdu
// letters and order right-to-left runs.  Invalid bytes (an old ANSI name
// that is not UTF-8) fall back to the user's legacy page, never "?".
typedef struct {
    WCHAR* w;
    int n;
    WCHAR stack[512];
} WideText;

static bool wide_text(const char* s, WideText* out) {
    out->w = out->stack;
    out->n = 0;
    if (!s || !s[0]) return false;
    int len = (int)strlen(s);
    static UINT legacy = 0;               // user's classic ANSI page
    if (!legacy) {
        char cpn[8] = "";
        legacy = 1252;
        if (GetLocaleInfoA(LOCALE_USER_DEFAULT, LOCALE_IDEFAULTANSICODEPAGE,
                           cpn, sizeof cpn) > 0 && atoi(cpn) > 0)
            legacy = (UINT)atoi(cpn);
    }
    bool utf8 = GetACP() == CP_UTF8;
    UINT cps[2] = {CP_ACP, utf8 ? legacy : CP_ACP};
    for (int k = 0; k < 2; k++) {
        DWORD fl = (k == 0 && utf8) ? MB_ERR_INVALID_CHARS : 0;
        int need = MultiByteToWideChar(cps[k], fl, s, len, NULL, 0);
        if (need <= 0) continue;
        WCHAR* buf = out->stack;
        if (need > (int)(sizeof(out->stack) / sizeof(WCHAR))) {
            buf = (WCHAR*)malloc(sizeof(WCHAR) * (size_t)need);
            if (!buf) return false;
        }
        int n = MultiByteToWideChar(cps[k], fl, s, len, buf, need);
        if (n <= 0) {
            if (buf != out->stack) free(buf);
            continue;
        }
        out->w = buf;
        out->n = n;
        return true;
    }
    return false;
}

static void wide_text_free(WideText* t) {
    if (t->w && t->w != t->stack) free(t->w);
    t->w = t->stack;
    t->n = 0;
}

// ---- font cache: one HFONT per pixel size (DPI scaling needs this) ----
// 16 slots: DPI steps x the Interface Scaling slider (75-150%) produce
// more distinct pixel sizes than the fixed DPI steps used to.
#define FONT_CACHE 16
static HFONT g_font_cache[FONT_CACHE];
static int g_font_px[FONT_CACHE];
static int g_font_cache_n = 0;

static HFONT font_for(int px) {
    if (px <= 0) px = 16;
    if (px > 256) px = 256;

    for (int i = 0; i < g_font_cache_n; i++) {
        if (g_font_px[i] == px) return g_font_cache[i];
    }

    HFONT f = CreateFontA(-px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                          CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                          "Segoe UI");
    if (!f) return (HFONT)GetStockObject(DEFAULT_GUI_FONT);

    if (g_font_cache_n < FONT_CACHE) {
        g_font_px[g_font_cache_n] = px;
        g_font_cache[g_font_cache_n] = f;
        g_font_cache_n++;
    } else {
        // Cache full: recycle a slot round robin. Fonts are only selected
        // inside a single draw call and deselected again, never live in
        // a DC when we delete them here.
        static int rr = 0;
        int slot = rr % FONT_CACHE;
        rr++;
        if (g_font_cache[slot] && g_font_cache[slot] != g_font)
            DeleteObject(g_font_cache[slot]);
        g_font_px[slot] = px;
        g_font_cache[slot] = f;
    }
    return f;
}

static void free_font_cache(void) {
    for (int i = 0; i < g_font_cache_n; i++) {
        if (g_font_cache[i] && g_font_cache[i] != g_font)
            DeleteObject(g_font_cache[i]);
        g_font_cache[i] = NULL;
    }
    g_font_cache_n = 0;
}

// ---------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------
RendererContext* renderer_init(void* window_handle, int width, int height) {
    RendererContext* ctx = (RendererContext*)mem_zero(sizeof(RendererContext));
    if (!ctx) return NULL;

    ctx->window_handle = window_handle;
    ctx->window_width = width;
    ctx->window_height = height;
    ctx->vsync = true;
    ctx->background_r = 0.10f;
    ctx->background_g = 0.10f;
    ctx->background_b = 0.12f;
    ctx->background_a = 1.0f;

    if (!g_font) {
        g_font = CreateFontA(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                             "Segoe UI");
        if (!g_font) {
            g_font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        }
    }
    return ctx;
}

static HDC g_text_dc = NULL;    // text MEASUREMENT DC (created in text_dc)

void renderer_destroy(RendererContext* ctx) {
    if (g_in_paint) renderer_end_paint();
    if (g_bb_dc) {                      // the cached back buffer
        if (g_bb_old) SelectObject(g_bb_dc, g_bb_old);
        DeleteDC(g_bb_dc);
        g_bb_dc = NULL;
    }
    if (g_bb_bmp) { DeleteObject(g_bb_bmp); g_bb_bmp = NULL; }
    g_bb_old = NULL;
    g_bb_w = g_bb_h = 0;
    g_bb_bits = NULL;
    if (g_text_dc) {                    // measurement DC: a real GDI handle
        DeleteDC(g_text_dc);            // (HDCs are a limited resource)
        g_text_dc = NULL;
    }
    free_font_cache();
    if (g_font) {
        HFONT stock = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        if (g_font != stock) DeleteObject(g_font);
        g_font = NULL;
    }
    free_brush_cache();
    if (g_af_dc) {                    // translucent-fill source DC
        if (g_af_old) SelectObject(g_af_dc, g_af_old);
        DeleteDC(g_af_dc);
        g_af_dc = NULL;
    }
    if (g_af_bmp) { DeleteObject(g_af_bmp); g_af_bmp = NULL; }
    g_af_old = NULL;
    g_af_bits = NULL;
    g_af_w = g_af_h = 0;
    g_af_filled = false;
    if (ctx) mem_free(ctx);
}

bool renderer_is_painting(void) { return g_in_paint; }

// Copy the last finished frame into another DC (WM_PRINT / WM_PRINTCLIENT:
// PrintWindow, screenshot tools, the Alt+Tab / taskbar thumbnails).
bool renderer_blit_last(void* hdc) {
    if (!hdc || !g_bb_dc || !g_bb_bmp || g_in_paint) return false;
    return BitBlt((HDC)hdc, 0, 0, g_bb_w, g_bb_h, g_bb_dc, 0, 0, SRCCOPY) != 0;
}

// TEST SEAM: the persistent back buffer holds the LAST frame after
// renderer_end_paint() - a selftest can save it as a screenshot.
void* renderer_last_frame(int* w, int* h) {
    if (w) *w = g_bb_w;
    if (h) *h = g_bb_h;
    return (void*)g_bb_bmp;
}

void* renderer_paint_dc(RendererContext* ctx) {
    g_clip_known = false;
    return renderer_draw_dc(ctx);
}

// The same DC for a caller that only DRAWS with it (its clip stays as it is).
void* renderer_draw_dc(RendererContext* ctx) {
    if (!ctx || !g_in_paint || !g_mem_dc) return NULL;
    g_gdi_owed = true;
    return (void*)g_mem_dc;
}

bool renderer_probe_pixel(RendererContext* ctx, int x, int y, Color* out) {
    if (!ctx || !g_in_paint || !g_mem_dc || !out) return false;
    if (x < 0 || y < 0 || x >= g_paint_w || y >= g_paint_h) return false;
    COLORREF c = GetPixel(g_mem_dc, x, y);
    if (c == CLR_INVALID) return false;
    out->r = GetRValue(c) / 255.0f;
    out->g = GetGValue(c) / 255.0f;
    out->b = GetBValue(c) / 255.0f;
    out->a = 1.0f;
    return true;
}

static bool sw_fill(const RECT* r, COLORREF cr, int a);
void renderer_begin_paint(void* window_handle) {
    if (g_in_paint) return;   // never nest paint blocks

    HWND hwnd = (HWND)window_handle;
    if (!hwnd) return;

    RECT rc = {0, 0, 0, 0};
    GetClientRect(hwnd, &rc);
    int w = rc.right, h = rc.bottom;
    if (w <= 0 || h <= 0) return;

    HDC paint_dc = BeginPaint(hwnd, &g_ps);
    if (!paint_dc) return;

    // The back buffer is KEPT between frames and only rebuilt when the
    // window size changes: allocating (and freeing) a full-window bitmap
    // every frame cost ~8 MB per frame at 1080p and ~33 MB at 4K of
    // churn through the GDI allocator.  Every frame still clears it
    // completely below, so reuse can never show stale pixels.
    if (g_bb_bmp && (g_bb_w != w || g_bb_h != h)) {
        if (g_bb_dc && g_bb_old) SelectObject(g_bb_dc, g_bb_old);
        DeleteObject(g_bb_bmp);
        g_bb_bmp = NULL;
        g_bb_old = NULL;
        g_bb_bits = NULL;
    }
    if (!g_bb_dc) g_bb_dc = CreateCompatibleDC(paint_dc);
    if (g_bb_dc && !g_bb_bmp) {
        // A 32-bit DIB, not a screen-compatible bitmap: GDI draws into a
        // DIB in plain memory, while every shape, icon blend and text run
        // into the compatible bitmap took a slow path (measured: the star
        // on each row alone was ~40% of a frame).  Screen copy unchanged.
        BITMAPINFO bi;
        void* bits = NULL;
        memset(&bi, 0, sizeof bi);
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        g_bb_bmp = CreateDIBSection(paint_dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
        g_bb_bits = g_bb_bmp ? (DWORD*)bits : NULL;
        if (!g_bb_bmp) g_bb_bmp = CreateCompatibleBitmap(paint_dc, w, h);
        if (g_bb_bmp) {
            g_bb_old = (HBITMAP)SelectObject(g_bb_dc, g_bb_bmp);
            g_bb_w = w;
            g_bb_h = h;
        }
    }
    HDC mem_dc = g_bb_dc;
    HBITMAP bmp = g_bb_bmp;
    if (!mem_dc || !bmp) {
        EndPaint(hwnd, &g_ps);
        return;
    }

    g_paint_hwnd = hwnd;
    g_paint_dc = paint_dc;
    g_mem_dc = mem_dc;
    g_mem_bmp = bmp;
    g_paint_w = w;
    g_paint_h = h;
    g_old_bmp = NULL;              // the cached buffer stays selected
    g_old_font = (HFONT)SelectObject(g_mem_dc, g_font ? g_font : GetStockObject(DEFAULT_GUI_FONT));

    SetBkMode(g_mem_dc, TRANSPARENT);
    SelectClipRgn(g_mem_dc, NULL);   // reused DC: no clip left from last frame

    g_in_paint = true;
    g_gdi_owed = true;
    SetRect(&g_clip, 0, 0, w, h);
    g_clip_known = true;

    // Fill the whole surface with the theme background.
    RECT full = {0, 0, w, h};
    if (!sw_fill(&full, to_colorref((Color)COLOR_BG), 255)) {
        bool cached = false;
        HBRUSH bg = acquire_brush(to_colorref((Color)COLOR_BG), &cached);
        FillRect(g_mem_dc, &full, bg);
        if (!cached) DeleteObject(bg);
    }
}

void renderer_end_paint(void) {
    if (!g_in_paint) return;

    if (g_mem_dc && g_paint_dc) {
        BitBlt(g_paint_dc, 0, 0, g_paint_w, g_paint_h, g_mem_dc, 0, 0, SRCCOPY);
    }

    if (g_mem_dc) {
        // The DC and its bitmap are the cached back buffer: only the
        // font goes back, nothing is destroyed (see begin_paint).
        if (g_old_font) SelectObject(g_mem_dc, g_old_font);
    }
    if (g_paint_hwnd && g_paint_dc) EndPaint(g_paint_hwnd, &g_ps);

    g_mem_dc = NULL;
    g_mem_bmp = NULL;
    g_old_bmp = NULL;
    g_old_font = NULL;
    g_paint_dc = NULL;
    g_paint_hwnd = NULL;
    g_paint_w = g_paint_h = 0;
    g_in_paint = false;
}

// ---------------------------------------------------------------
// Drawing (all no-ops outside a paint block)
// ---------------------------------------------------------------
void renderer_clear(RendererContext* ctx) {
    (void)ctx;
    // The background is already filled in renderer_begin_paint().
}

void renderer_present(RendererContext* ctx) {
    (void)ctx;
    // Painting ends in renderer_end_paint().
}

// ---- translucent solid fill ------------------------------------------
// to_colorref() drops the alpha and GDI's FillRect can only paint
// opaque, so every "translucent" fill landed as a SOLID BLACK rectangle
// - the reported "the whole background turns black when Settings opens"
// (the modal backdrops, the menu shadows and the cut-item fade were all
// affected). AlphaBlend applies the opacity through SourceConstantAlpha
// while a cached, grow-only, flat 32bpp DIB carries the colour. Only
// used when a < 1: the opaque path is bit-for-bit unchanged.
// (The g_af_* state lives with the caches at the top of the file, above
// renderer_destroy, which releases it.)
// ---- drawing straight into the frame's pixels ----------------------------
// Every GDI call costs a trip into the kernel (~6-15 us here); a frame
// made hundreds of them for row fills, hover tints and lines.  Those are
// now written into the DIB directly.  Order is kept: GDI work still queued
// (text...) is flushed first; a non-rectangular clip falls back to GDI.
static bool sw_clip(const RECT* want, RECT* out) {
    if (!g_in_paint || !g_bb_bits || g_mem_dc != g_bb_dc) return false;
    RECT b = g_clip;
    if (!g_clip_known) {
        int k = GetClipBox(g_mem_dc, &b);
        if (k == ERROR || k == COMPLEXREGION) return false;
        if (k == NULLREGION) SetRectEmpty(&b);
    }
    if (g_gdi_owed) { GdiFlush(); g_gdi_owed = false; }
    if (b.left < 0) b.left = 0;
    if (b.top < 0) b.top = 0;
    if (b.right > g_bb_w) b.right = g_bb_w;
    if (b.bottom > g_bb_h) b.bottom = g_bb_h;
    if (!IntersectRect(out, &b, want)) SetRectEmpty(out);
    return true;
}
// x / 255 for eight 16-bit numbers, exact for every value
static inline __m128i div255(__m128i v) {
    return _mm_srli_epi16(_mm_mulhi_epu16(v, _mm_set1_epi16((short)0x8081)), 7);
}
// a = 255: plain fill; else constant-alpha blend, as AlphaBlend does
static bool sw_fill(const RECT* r, COLORREF cr, int a) {
    RECT c;
    if (!sw_clip(r, &c)) return false;
    DWORD px = ((DWORD)GetRValue(cr) << 16) | ((DWORD)GetGValue(cr) << 8) | GetBValue(cr);
    int w = c.right - c.left;
    for (int y = c.top; y < c.bottom; y++) {
        DWORD* d = g_bb_bits + (size_t)y * g_bb_w + c.left;
        if (a >= 255) {
            if (w > 0) __stosd((unsigned long*)d, px, (size_t)w);
        } else {
            int ia = 255 - a;
            DWORD sr = ((px >> 16) & 255) * a, sg = ((px >> 8) & 255) * a, sb = (px & 255) * a;
            int x = 0;
            const __m128i z = _mm_setzero_si128();     // four pixels at a time
            const __m128i mul = _mm_set_epi16(0, (short)ia, (short)ia, (short)ia, 0, (short)ia, (short)ia, (short)ia);
            const __m128i add = _mm_set_epi16(0, (short)(sr + 127), (short)(sg + 127), (short)(sb + 127),
                                              0, (short)(sr + 127), (short)(sg + 127), (short)(sb + 127));
            for (; x + 4 <= w; x += 4) {
                __m128i v = _mm_loadu_si128((__m128i*)(d + x));
                __m128i lo = _mm_add_epi16(_mm_mullo_epi16(_mm_unpacklo_epi8(v, z), mul), add);
                __m128i hi = _mm_add_epi16(_mm_mullo_epi16(_mm_unpackhi_epi8(v, z), mul), add);
                _mm_storeu_si128((__m128i*)(d + x), _mm_packus_epi16(div255(lo), div255(hi)));
            }
            for (; x < w; x++) {
                DWORD v = d[x];
                DWORD rr = (sr + ((v >> 16) & 255) * ia + 127) / 255;
                DWORD gg = (sg + ((v >> 8) & 255) * ia + 127) / 255;
                DWORD bb = (sb + (v & 255) * ia + 127) / 255;
                d[x] = (rr << 16) | (gg << 8) | bb;
            }
        }
    }
    return true;
}

bool renderer_blend_bgra(const void* bits, int w, int h, int stride, int dx, int dy) {
    if (!bits || w <= 0 || h <= 0) return false;
    RECT want = {dx, dy, dx + w, dy + h}, c;
    if (!sw_clip(&want, &c)) return false;
    for (int y = c.top; y < c.bottom; y++) {
        const unsigned char* s = (const unsigned char*)bits + (size_t)(y - dy) * stride +
                                 (size_t)(c.left - dx) * 4;
        DWORD* d = g_bb_bits + (size_t)y * g_bb_w + c.left;
        int x = c.left;
        const __m128i z = _mm_setzero_si128(), rgb = _mm_set1_epi32(0xFFFFFF);
        const __m128i ff = _mm_set1_epi16(255), half = _mm_set1_epi16(127);
        for (; x + 4 <= c.right; x += 4, s += 16, d += 4) {     // four at a time
            __m128i v = _mm_loadu_si128((const __m128i*)s), a = _mm_srli_epi32(v, 24);
            __m128i none = _mm_cmpeq_epi32(a, z);
            if (_mm_movemask_epi8(none) == 0xFFFF) continue;
            __m128i o = _mm_loadu_si128((const __m128i*)d);
            a = _mm_or_si128(a, _mm_slli_epi32(a, 16));         // in every channel
            __m128i al = _mm_unpacklo_epi32(a, a), ah = _mm_unpackhi_epi32(a, a);
            __m128i lo = _mm_mullo_epi16(_mm_unpacklo_epi8(o, z), _mm_sub_epi16(ff, al));
            __m128i hi = _mm_mullo_epi16(_mm_unpackhi_epi8(o, z), _mm_sub_epi16(ff, ah));
            lo = div255(_mm_add_epi16(lo, half));
            hi = div255(_mm_add_epi16(hi, half));
            v = _mm_adds_epu8(_mm_packus_epi16(lo, hi), _mm_andnot_si128(none, v));
            _mm_storeu_si128((__m128i*)d, _mm_and_si128(v, rgb));
        }
        for (; x < c.right; x++, s += 4, d++) {
            unsigned a = s[3];
            if (a == 0) continue;
            if (a == 255) { *d = ((DWORD)s[2] << 16) | ((DWORD)s[1] << 8) | s[0]; continue; }
            DWORD v = *d;
            unsigned ia = 255 - a;
            unsigned rr = s[2] + (((v >> 16) & 255) * ia + 127) / 255;
            unsigned gg = s[1] + (((v >> 8) & 255) * ia + 127) / 255;
            unsigned bb = s[0] + ((v & 255) * ia + 127) / 255;
            if (rr > 255) rr = 255;
            if (gg > 255) gg = 255;
            if (bb > 255) bb = 255;
            *d = (rr << 16) | (gg << 8) | bb;
        }
    }
    return true;
}

static void rect_fill_alpha(const RECT* r, Color color) {
    int w = r->right - r->left, h = r->bottom - r->top;
    if (w <= 0 || h <= 0) return;
    int sa = (int)(color.a * 255.0f + 0.5f);
    if (sa <= 0) return;                       // fully transparent

    if (!g_af_dc) g_af_dc = CreateCompatibleDC(NULL);
    if (!g_af_dc) return;

    // grow-only cache: never shrink, so a full-window backdrop and the
    // small menu shadows share one DIB without thrashing
    if (!g_af_bmp || g_af_w < w || g_af_h < h) {
        int nw = w, nh = h;
        if (nw < g_af_w) nw = g_af_w;
        if (nh < g_af_h) nh = g_af_h;
        BITMAPINFO bi;
        memset(&bi, 0, sizeof bi);
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = nw;
        bi.bmiHeader.biHeight = -nh;           // top-down
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = NULL;
        HBITMAP bmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits,
                                       NULL, 0);
        if (!bmp || !bits) {
            if (bmp) DeleteObject(bmp);
            return;                            // no dim rather than a leak
        }
        if (g_af_bmp) {                        // deselect before deleting
            SelectObject(g_af_dc, g_af_old);
            DeleteObject(g_af_bmp);
        }
        g_af_bmp = bmp;
        g_af_bits = (DWORD*)bits;
        g_af_old = SelectObject(g_af_dc, g_af_bmp);  // keep it selected
        g_af_w = nw;
        g_af_h = nh;
        g_af_filled = false;
    }

    // flat colour into the DIB, once per colour: AlphaFormat = 0 makes
    // AlphaBlend ignore the pixel alpha, SourceConstantAlpha carries it
    COLORREF flat = to_colorref(color);
    if (!g_af_filled || flat != g_af_key) {
        // COLORREF is 0x00BBGGRR but a 32bpp DIB pixel is 0x00RRGGBB:
        // swap, or every non-grey tint lands with red and blue exchanged.
        DWORD px = ((DWORD)GetRValue(flat) << 16) |
                   ((DWORD)GetGValue(flat) << 8) | (DWORD)GetBValue(flat);
        int n = g_af_w * g_af_h;
        for (int i = 0; i < n; i++) g_af_bits[i] = px;
        g_af_key = flat;
        g_af_filled = true;
    }

    g_gdi_owed = true;
    BLENDFUNCTION bf = {AC_SRC_OVER, 0, (BYTE)sa, 0};
    AlphaBlend(g_mem_dc, r->left, r->top, w, h, g_af_dc, 0, 0, w, h, bf);
}

void renderer_draw_rect_fill(RendererContext* ctx, Rect rect, Color color) {
    if (!ctx || !g_in_paint || !g_mem_dc) return;

    RECT r;
    r.left = (LONG)rect.x;
    r.top = (LONG)rect.y;
    r.right = (LONG)(rect.x + rect.width);
    r.bottom = (LONG)(rect.y + rect.height);
    if (r.right < r.left) { LONG t = r.left; r.left = r.right; r.right = t; }
    if (r.bottom < r.top) { LONG t = r.top; r.top = r.bottom; r.bottom = t; }

    if (color.a <= 0.0f) return;              // nothing to paint
    if (color.a < 0.999f) {                   // translucent: blend, not fill
        int sa = (int)(color.a * 255.0f + 0.5f);
        if (sw_fill(&r, to_colorref(color), sa)) return;
        rect_fill_alpha(&r, color);
        return;
    }
    if (sw_fill(&r, to_colorref(color), 255)) return;   // straight into the pixels
    g_gdi_owed = true;

    bool cached = false;
    HBRUSH b = acquire_brush(to_colorref(color), &cached);
    FillRect(g_mem_dc, &r, b);
    if (!cached) DeleteObject(b);
}

static HDC g_tc_dc;
static HBITMAP g_tc_bmp;
static DWORD* g_tc_bits;
static int g_tc_bw, g_tc_bh;
// Room for bw x bh pixels on the shared drawing sheet.
static bool sheet_room(int bw, int bh) {
    if (bw > g_tc_bw || bh > g_tc_bh) {         // the shared drawing sheet
        int nw = bw > g_tc_bw ? bw + 64 : g_tc_bw, nh = bh > g_tc_bh ? bh + 16 : g_tc_bh;
        BITMAPINFO bi;
        memset(&bi, 0, sizeof bi);
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = nw;
        bi.bmiHeader.biHeight = -nh;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        void* bits = NULL;
        HBITMAP b = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
        if (!b) return false;
        if (!g_tc_dc) g_tc_dc = CreateCompatibleDC(NULL);
        if (!g_tc_dc) { DeleteObject(b); return false; }
        SelectObject(g_tc_dc, b);
        if (g_tc_bmp) DeleteObject(g_tc_bmp);
        g_tc_bmp = b;
        g_tc_bits = (DWORD*)bits;
        g_tc_bw = nw;
        g_tc_bh = nh;
    }
    return true;
}

// ---- rounded boxes ----------------------------------------------------
// GDI draws a box of each size once; its corners are kept and copied, the
// middle stretched: exactly GDI's pixels without its ~10 us a box.
#define RR_N 256
#define RR_MAX 24                   // largest corner ellipse kept this way
static bool rr_draw(int x, int y, int w, int h, int ew, bool filled, COLORREF fill,
                    bool line, COLORREF stroke) {
    static struct { short w, h, ew, line; unsigned char* m; } seen[RR_N];
    int c = ew / 2 + 2, n = 2 * c + 1;             // corner, middle, corner
    if (ew > RR_MAX || w < n || h < n || w > 1400 || h > 300) return false;
    RECT want = {x, y, x + w, y + h}, cl;
    if (!sw_clip(&want, &cl)) return false;
    int at = ((unsigned)(w * 1009 + h * 131 + ew * 2 + line) * 2654435761u) >> 24;
    unsigned char* m = seen[at].m;                 // 0 nothing, 1 inside, 2 line
    if (!m || seen[at].w != w || seen[at].h != h || seen[at].ew != ew || seen[at].line != line) {
        if (!sheet_room(w, h) || !(m = (unsigned char*)realloc(m, (size_t)n * n))) return false;
        for (int i = 0; i < h; i++) memset(g_tc_bits + (size_t)i * g_tc_bw, 0, (size_t)w * 4);
        HGDIOBJ o1 = SelectObject(g_tc_dc, GetStockObject(WHITE_BRUSH));
        HGDIOBJ o2 = SelectObject(g_tc_dc, GetStockObject(line ? DC_PEN : NULL_PEN));
        SetDCPenColor(g_tc_dc, RGB(255, 0, 0));
        RoundRect(g_tc_dc, 0, 0, w, h, ew, ew);
        SelectObject(g_tc_dc, o1);
        SelectObject(g_tc_dc, o2);
        GdiFlush();
        for (int i = 0; i < n; i++)
            for (int k = 0; k < n; k++) {
                DWORD v = g_tc_bits[(size_t)(i <= c ? i : i + h - n) * g_tc_bw + (k <= c ? k : k + w - n)];
                m[i * n + k] = !(v & 0xFFFFFF) ? 0 : (v & 255) ? 1 : 2;
            }
        seen[at].w = (short)w;
        seen[at].h = (short)h;
        seen[at].ew = (short)ew;
        seen[at].line = line;
        seen[at].m = m;
    }
    DWORD col[3] = {0, ((DWORD)GetRValue(fill) << 16) | ((DWORD)GetGValue(fill) << 8) | GetBValue(fill),
                    ((DWORD)GetRValue(stroke) << 16) | ((DWORD)GetGValue(stroke) << 8) | GetBValue(stroke)};
    bool on[3] = {false, filled, true};
    for (int yy = cl.top; yy < cl.bottom; yy++) {
        int ry = yy - y;
        const unsigned char* row = m + (size_t)n * (ry < c ? ry : ry >= h - c ? ry - h + n : c);
        DWORD* d = g_bb_bits + (size_t)yy * g_bb_w;
        for (int xx = cl.left; xx < cl.right; xx++) {
            int rx = xx - x;
            if (rx == c) {                          // the straight middle at once
                int e = x + w - c;
                if (e > cl.right) e = cl.right;
                if (e > xx) {
                    if (on[row[c]]) __stosd((unsigned long*)d + xx, col[row[c]], (size_t)(e - xx));
                    xx = e - 1;
                    continue;
                }
            }
            int k = row[rx < c ? rx : rx >= w - c ? rx - w + n : c];
            if (on[k]) d[xx] = col[k];
        }
    }
    return true;
}

void renderer_draw_round_rect(RendererContext* ctx, Rect rect, float radius,
                              Color fill, Color stroke, float stroke_width) {
    if (!ctx || !g_in_paint || !g_mem_dc) return;

    int x = (int)rect.x, y = (int)rect.y;
    int w = (int)rect.width, h = (int)rect.height;
    if (w <= 0 || h <= 0) return;

    int rr = (int)(radius + 0.5f);
    if (rr < 0) rr = 0;
    int ew = rr * 2;
    if (ew > w) ew = w;
    if (ew > h) ew = h;
    if ((int)(stroke_width + 0.5f) <= 1 || stroke.a <= 0.001f) {
        bool ln = stroke.a > 0.001f && (int)(stroke_width + 0.5f) == 1;
        if (rr_draw(x, y, w, h, ew, fill.a > 0.001f, to_colorref(fill), ln, to_colorref(stroke)))
            return;
    }
    g_gdi_owed = true;

    bool cached = false;
    // A fully transparent fill means NO fill (an outline only).  Brushes have
    // no alpha either: the search magnifiers used to be filled solid black.
    HBRUSH brush;
    if (fill.a <= 0.001f) {
        brush = (HBRUSH)GetStockObject(NULL_BRUSH);
        cached = true;                             // a stock object: never deleted
    } else brush = acquire_brush(to_colorref(fill), &cached);

    int pw = (int)(stroke_width + 0.5f);
    // A FULLY TRANSPARENT stroke means NO stroke.  GDI pens carry no alpha
    // (to_colorref drops it), so honouring the request literally paints a
    // solid BLACK ring - which is what the dock chooser chips got when they
    // asked for a fill-only rounded rect.
    if (stroke.a <= 0.001f) pw = 0;
    HPEN pen = NULL;
    if (pw == 1) {
        pen = (HPEN)GetStockObject(DC_PEN);
        SetDCPenColor(g_mem_dc, to_colorref(stroke));
    } else if (pw > 1) pen = CreatePen(PS_SOLID, pw, to_colorref(stroke));
    HGDIOBJ old_pen = SelectObject(g_mem_dc, pen ? (HGDIOBJ)pen
                                                 : GetStockObject(NULL_PEN));
    HGDIOBJ old_brush = SelectObject(g_mem_dc, brush);

    RoundRect(g_mem_dc, x, y, x + w, y + h, ew, ew);

    SelectObject(g_mem_dc, old_brush);
    if (old_pen) SelectObject(g_mem_dc, old_pen);
    if (pen && pw > 1) DeleteObject(pen);
    if (!cached) DeleteObject(brush);
}

void renderer_draw_line(RendererContext* ctx, float x1, float y1, float x2, float y2,
                        Color color, float thickness) {
    if (!ctx || !g_in_paint || !g_mem_dc) return;

    int w = (int)thickness;
    if (w < 1) w = 1;

    // Same pixels, no pen made and dropped per line: a straight 1 px line
    // is a thin fill (LineTo leaves the end point out, so does FillRect),
    // a slanted one uses the stock pen that takes any colour.
    int ax = (int)x1, ay = (int)y1, bx = (int)x2, by = (int)y2;
    if (w == 1 && ((ay == by && bx > ax) || (ax == bx && by > ay))) {
        RECT r = {ax, ay, ay == by ? bx : ax + 1, ay == by ? ay + 1 : by};
        if (sw_fill(&r, to_colorref(color), 255)) return;
        g_gdi_owed = true;
        bool cached = false;
        HBRUSH b = acquire_brush(to_colorref(color), &cached);
        FillRect(g_mem_dc, &r, b);
        if (!cached) DeleteObject(b);
        return;
    }
    g_gdi_owed = true;
    HPEN pen = w == 1 ? (HPEN)GetStockObject(DC_PEN)
                      : CreatePen(PS_SOLID, w, to_colorref(color));
    if (!pen) return;
    if (w == 1) SetDCPenColor(g_mem_dc, to_colorref(color));
    HGDIOBJ old_pen = SelectObject(g_mem_dc, pen);

    MoveToEx(g_mem_dc, ax, ay, NULL);
    LineTo(g_mem_dc, bx, by);

    SelectObject(g_mem_dc, old_pen);
    if (w != 1) DeleteObject(pen);
}

static HDC text_dc(void);
static HFONT icon_font(int px);
#define PX_ICON 0x1000              // size flag: the icon font, not the text font
static HFONT any_font(int px) { return px & PX_ICON ? icon_font(px & ~PX_ICON) : font_for(px); }
// ---- text cache -------------------------------------------------------
// TextOut is the costliest call left (~14 us each, ~150 a frame).  A text
// on a plain background is drawn by GDI ONCE onto that very colour and
// kept; later frames copy those exact pixels (only the inked box) when
// the background under it is still that one colour.  Anything else (a
// gradient, a picture, a cut-off clip) goes to GDI as before.
#define TC_N 1024                   // entries (a power of two)
#define TC_PAD 6                    // ink may reach past the cell a little
typedef struct {
    unsigned h;                     // hash of the key
    char* s;                        // text (owned)
    short px;
    DWORD fg, bg;                   // text colour, background pixel
    short ox, oy, w, ih;            // inked box: offset from (x, y), size
    DWORD* pix;                     // w * ih pixels (NULL: no ink)
    DWORD used;
} TextC;
static TextC g_tc[TC_N];
static DWORD g_tc_tick;

static TextC* tc_build(TextC* e, const char* text, size_t len, int px, DWORD fg,
                       DWORD bg, const WideText* wt) {
    HFONT f = any_font(px);
    HDC m = text_dc();
    SIZE sz = {0, 0};
    HGDIOBJ of = SelectObject(m, f);
    GetTextExtentPoint32W(m, wt->w, wt->n, &sz);
    TEXTMETRICW tm;
    GetTextMetricsW(m, &tm);
    SelectObject(m, of);
    int bw = sz.cx + 2 * TC_PAD, bh = (int)tm.tmHeight + 2 * TC_PAD;
    if (bw > 1400 || bh > 300 || bw <= 0 || bh <= 0) return NULL;
    if (!sheet_room(bw, bh)) return NULL;
    for (int yy = 0; yy < bh; yy++)
        __stosd((unsigned long*)g_tc_bits + (size_t)yy * g_tc_bw, bg, (size_t)bw);
    of = SelectObject(g_tc_dc, f);
    SetTextColor(g_tc_dc, RGB((fg >> 16) & 255, (fg >> 8) & 255, fg & 255));
    SetBkMode(g_tc_dc, TRANSPARENT);
    TextOutW(g_tc_dc, TC_PAD, TC_PAD, wt->w, wt->n);
    SelectObject(g_tc_dc, of);
    GdiFlush();
    int x0 = bw, y0 = bh, x1 = -1, y1 = -1;     // the inked box
    for (int yy = 0; yy < bh; yy++)
        for (int xx = 0; xx < bw; xx++)
            if ((g_tc_bits[(size_t)yy * g_tc_bw + xx] & 0xFFFFFF) != bg) {
                if (xx < x0) x0 = xx;
                if (xx > x1) x1 = xx;
                if (yy < y0) y0 = yy;
                if (yy > y1) y1 = yy;
            }
    char* cp = (char*)malloc(len + 1);
    if (!cp) return NULL;
    memcpy(cp, text, len + 1);
    DWORD* pix = NULL;
    int w = 0, ih = 0;
    if (x1 >= 0) {
        w = x1 - x0 + 1;
        ih = y1 - y0 + 1;
        pix = (DWORD*)malloc((size_t)w * ih * 4);
        if (!pix) { free(cp); return NULL; }
        for (int yy = 0; yy < ih; yy++)
            for (int xx = 0; xx < w; xx++)
                pix[(size_t)yy * w + xx] = g_tc_bits[(size_t)(y0 + yy) * g_tc_bw + x0 + xx] & 0xFFFFFF;
    }
    free(e->s);
    free(e->pix);
    e->s = cp;
    e->px = (short)px;
    e->fg = fg;
    e->bg = bg;
    e->ox = (short)(x0 - TC_PAD);
    e->oy = (short)(y0 - TC_PAD);
    e->w = (short)w;
    e->ih = (short)ih;
    e->pix = pix;
    return e;
}

static void text_gdi(HDC dc, const WideText* wt, int x, int y, int px, Color color) {
    HGDIOBJ old = SelectObject(dc, any_font(px));
    SetTextColor(dc, to_colorref(color));
    SetBkMode(dc, TRANSPARENT);
    TextOutW(dc, x, y, wt->w, wt->n);
    if (old) SelectObject(dc, old);
    g_gdi_owed = true;
}

// Text over a picture or another glyph (box r of the frame): the pixels that
// were under it are kept with the result, and used while they are the same.
static bool tc_over(const char* text, unsigned h, int x, int y, int px, DWORD fg,
                    Color color, const RECT* r) {
    int w = r->right - r->left, ih = r->bottom - r->top;
    size_t n = (size_t)w * ih;
    h = h * 31 + 7;
    TextC* e = &g_tc[(h ^ h >> 13) & (TC_N - 1)];
    DWORD* fr = g_bb_bits + (size_t)r->top * g_bb_w + r->left;
    if (e->s && e->pix && e->h == h && e->px == px && e->fg == fg && e->w == w &&
        e->ih == ih && strcmp(e->s, text) == 0) {
        int k = 0;
        while (k < ih && !memcmp(fr + (size_t)k * g_bb_w, e->pix + (size_t)k * w, (size_t)w * 4)) k++;
        if (k == ih) {
            for (k = 0; k < ih; k++)
                memcpy(fr + (size_t)k * g_bb_w, e->pix + n + (size_t)k * w, (size_t)w * 4);
            e->used = ++g_tc_tick;
            return true;
        }
    }
    WideText wt;
    size_t len = strlen(text);
    char* cp = (char*)malloc(len + 1);
    DWORD* pix = (DWORD*)malloc(n * 8);
    if (!cp || !pix || !wide_text(text, &wt)) { free(cp); free(pix); return false; }
    memcpy(cp, text, len + 1);
    for (int k = 0; k < ih; k++) memcpy(pix + (size_t)k * w, fr + (size_t)k * g_bb_w, (size_t)w * 4);
    text_gdi(g_mem_dc, &wt, x, y, px, color);
    wide_text_free(&wt);
    GdiFlush();
    for (int k = 0; k < ih; k++) memcpy(pix + n + (size_t)k * w, fr + (size_t)k * g_bb_w, (size_t)w * 4);
    free(e->s);
    free(e->pix);
    TextC t = {h, cp, (short)px, fg, ~0u, 0, 0, (short)w, (short)ih, pix, ++g_tc_tick};
    *e = t;
    return true;
}

// true = drawn from the cache (or nothing to draw)
static bool tc_draw(const char* text, int x, int y, int px, Color color) {
    if (!g_bb_bits || !g_in_paint || g_mem_dc != g_bb_dc) return false;
    size_t len = strlen(text);
    if (len > 400) return false;
    if (x < 0 || y < 0 || x >= g_bb_w || y >= g_bb_h) return false;
    COLORREF c = to_colorref(color);
    DWORD fg = ((DWORD)GetRValue(c) << 16) | ((DWORD)GetGValue(c) << 8) | GetBValue(c);
    RECT all = {0, 0, g_bb_w, g_bb_h}, b;
    if (!sw_clip(&all, &b)) return false;       // (and the frame is up to date)
    DWORD bg = g_bb_bits[(size_t)y * g_bb_w + x] & 0xFFFFFF;
    unsigned h = 2166136261u ^ (unsigned)px * 16777619u;
    for (size_t i = 0; i < len; i++) h = (h ^ (unsigned char)text[i]) * 16777619u;
    h = (h ^ fg * 2654435761u) * 16777619u ^ bg * 40503u;
    TextC* e = NULL;
    TextC* slot = &g_tc[h & (TC_N - 1)];
    TextC* alt = &g_tc[(h >> 10 ^ h) & (TC_N - 1)];
    TextC* cand[2] = {slot, alt};
    for (int k = 0; k < 2 && !e; k++)
        if (cand[k]->s && cand[k]->h == h && cand[k]->px == px && cand[k]->fg == fg &&
            cand[k]->bg == bg && strcmp(cand[k]->s, text) == 0)
            e = cand[k];
    if (!e) {
        WideText wt;
        if (!wide_text(text, &wt)) return false;
        TextC* v = slot->used <= alt->used ? slot : alt;   // older one goes
        e = tc_build(v, text, len, px, fg, bg, &wt);
        wide_text_free(&wt);
        if (!e) return false;
        e->h = h;
    }
    e->used = ++g_tc_tick;
    if (!e->pix) return true;
    RECT want = {x + e->ox, y + e->oy, x + e->ox + e->w, y + e->oy + e->ih}, cl;
    if (!IntersectRect(&cl, &b, &want)) return true;   // all clipped away
    // the background must be that one colour under the whole inked box
    for (int yy = cl.top; yy < cl.bottom; yy++) {
        const DWORD* d = g_bb_bits + (size_t)yy * g_bb_w;
        for (int xx = cl.left; xx < cl.right; xx++)
            if ((d[xx] & 0xFFFFFF) != bg)
                return EqualRect(&cl, &want) &&
                       tc_over(text, h, x, y, px, fg, color, &want);
    }
    for (int yy = cl.top; yy < cl.bottom; yy++)
        memcpy(g_bb_bits + (size_t)yy * g_bb_w + cl.left,
               e->pix + (size_t)(yy - want.top) * e->w + (cl.left - want.left),
               (size_t)(cl.right - cl.left) * 4);
    return true;
}

void renderer_draw_text(RendererContext* ctx, const char* text, float x, float y,
                        float font_size, Color color) {
    if (!ctx || !g_mem_dc || !text || !text[0]) return;
    if (!g_in_paint) return;
    if (tc_draw(text, (int)x, (int)y, (int)(font_size + 0.5f), color)) return;

    // Pick the font that matches the requested (DPI scaled) size, draw,
    // then put the previous font back so DC state stays clean.
    WideText wt;
    if (wide_text(text, &wt)) {
        text_gdi(g_mem_dc, &wt, (int)x, (int)y, (int)(font_size + 0.5f), color);
        wide_text_free(&wt);
    }
}

// Persistent screen-compatible DC for text MEASUREMENT. Metrics are asked
// for OUTSIDE paint blocks too (click-to-caret, layout, line height), where
// g_mem_dc does not exist; this DC is created once, holds a font only for
// the duration of a single call (invariant: fonts are never live in a DC
// when font_for recycles them), and is never the frame's drawing surface.
static HDC text_dc(void) {
    if (!g_text_dc) g_text_dc = CreateCompatibleDC(NULL);
    return g_text_dc;
}

// Widths already measured.  The same names, dates and labels are asked for
// on every frame; a width depends on the text and the pixel size only.
// The full text is compared, so a hit can never be another string's width.
#define TW_CACHE 1024                          // a power of two
typedef struct { unsigned h; short px; short len; float w; char s[60]; } TextW;
static TextW g_tw[TW_CACHE];

float renderer_text_width(RendererContext* ctx, const char* text, float font_size) {
    if (!ctx || !text) return 0.0f;
    size_t len = strlen(text);
    if (len == 0) return 0.0f;
    TextW* e = NULL;
    int px = (int)(font_size + 0.5f);
    unsigned h = 2166136261u ^ (unsigned)px;
    if (len < sizeof g_tw[0].s) {
        for (size_t i = 0; i < len; i++) h = (h ^ (unsigned char)text[i]) * 16777619u;
        e = &g_tw[(h ^ h >> 15) & (TW_CACHE - 1)];
        if (e->h == h && e->px == px && e->len == (int)len && memcmp(e->s, text, len) == 0)
            return e->w;
    }
    // Metrics must be TRUE at ANY moment, not only inside a paint block:
    // click-to-caret and the per-frame layout measure BEFORE begin_paint,
    // where g_mem_dc does not exist - the old "len * 8" fallback there
    // mapped a click to the wrong character, and the higher the UI scale
    // the wider the real glyphs got while the fallback stayed at 8px
    // (user report: the search caret "moves away" after zooming in).
    // The shared measurement DC uses the SAME font objects the paint path
    // uses, so both give identical numbers, and the frame DC is never
    // touched outside its own paint block.
    HDC dc = text_dc();
    if (!dc) return (float)(len * 8);   // DC-less last resort
    HFONT use = font_for((int)(font_size + 0.5f));
    HFONT old = (HFONT)SelectObject(dc, use);
    SIZE sz = {0, 0};
    WideText wt;
    if (wide_text(text, &wt)) {
        GetTextExtentPoint32W(dc, wt.w, wt.n, &sz);
        wide_text_free(&wt);
    }
    if (old) SelectObject(dc, old);
    if (e && sz.cx > 0) {
        e->h = h;
        e->px = (short)px;
        e->len = (short)len;
        e->w = (float)sz.cx;
        memcpy(e->s, text, len);
    }
    return (float)sz.cx;
}

// The font's REAL line height (ascent + descent, tmHeight) for the exact
// HFONT the text is drawn with - the number a box needs to center text
// vertically at ANY UI scale. The nominal TEXT_H and the rounded font cell
// drift apart as the scale grows (19px vs 16px at 100%, 30px vs 24px at
// 150% for the search box), which used to sink text below its field's
// middle. Measured on the shared measurement DC, identical to paint.
int renderer_text_height(RendererContext* ctx, float font_size) {
    // ~1.33em is the Segoe UI cell ratio, only for a missing DC.
    int fb = (int)(font_size * 1.33f + 0.5f);
    if (!ctx) return fb < 1 ? 1 : fb;
    static short known[257];                   // by pixel size, 0 = not asked yet
    int px = (int)(font_size + 0.5f);
    if (px > 0 && px <= 256 && known[px]) return known[px];
    HDC dc = text_dc();
    if (!dc) return fb < 1 ? 1 : fb;
    HFONT use = font_for((int)(font_size + 0.5f));
    HFONT old = (HFONT)SelectObject(dc, use);
    TEXTMETRICA tm;
    int h = GetTextMetricsA(dc, &tm) ? tm.tmHeight : 0;
    if (old) SelectObject(dc, old);
    if (h < 1) return fb;
    if (px > 0 && px <= 256) known[px] = (short)h;
    return h;
}

int renderer_text_fit(RendererContext* ctx, const char* text, float font_size, int max_w) {
    if (!ctx || !text || !text[0] || max_w <= 0) return 0;
    int len = (int)strlen(text), fit = 0;
    // the same long names are cut to the same width on every frame
    static struct { unsigned h; int max_w; short px, len, fit; char s[118]; } seen[256];
    int px = (int)(font_size + 0.5f);
    unsigned h = 2166136261u ^ (unsigned)px ^ (unsigned)max_w << 8;
    for (int i = 0; i < len; i++) h = (h ^ (unsigned char)text[i]) * 16777619u;
    int at = (h ^ h >> 15) & 255;
    bool keep = len < (int)sizeof seen[0].s;
    if (keep && seen[at].h == h && seen[at].px == px && seen[at].max_w == max_w &&
        seen[at].len == len && memcmp(seen[at].s, text, (size_t)len) == 0)
        return seen[at].fit;
    HDC dc = text_dc();
    WideText wt;
    if (!dc || !wide_text(text, &wt)) return len;
    HFONT old = (HFONT)SelectObject(dc, font_for((int)(font_size + 0.5f)));
    SIZE sz;
    GetTextExtentExPointW(dc, wt.w, wt.n, max_w, &fit, NULL, &sz);
    if (old) SelectObject(dc, old);
    if (fit > 0 && fit < wt.n && wt.w[fit] >= 0xDC00 && wt.w[fit] <= 0xDFFF)
        fit--;                                    // never half an emoji
    int bytes = fit >= wt.n ? len
              : WideCharToMultiByte(CP_ACP, 0, wt.w, fit, NULL, 0, NULL, NULL);
    wide_text_free(&wt);
    if (bytes > len) bytes = len;
    if (keep) {
        seen[at].h = h;
        seen[at].px = (short)px;
        seen[at].max_w = max_w;
        seen[at].len = (short)len;
        seen[at].fit = (short)bytes;
        memcpy(seen[at].s, text, (size_t)len);
    }
    return bytes;
}

// Windows' icon font: "Segoe Fluent Icons" (11), else "Segoe MDL2 Assets"
// (10) - the same code points for every glyph the app uses.
static int CALLBACK icon_font_seen(const LOGFONTW* lf, const TEXTMETRICW* tm,
                                   DWORD type, LPARAM p) {
    (void)lf; (void)tm; (void)type;
    *(int*)p = 1;
    return 0;
}
#define ICON_FONT_CACHE 12
static HFONT icon_font(int px) {
    static HFONT f[ICON_FONT_CACHE];
    static int size[ICON_FONT_CACHE], n = 0, rr = 0;
    static const wchar_t* face = NULL;
    if (!face) {
        int seen = 0;
        LOGFONTW lf;
        memset(&lf, 0, sizeof lf);
        lf.lfCharSet = DEFAULT_CHARSET;
        lstrcpyW(lf.lfFaceName, L"Segoe Fluent Icons");
        EnumFontFamiliesExW(text_dc(), &lf, (FONTENUMPROCW)icon_font_seen,
                            (LPARAM)&seen, 0);
        face = seen ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets";
    }
    for (int i = 0; i < n; i++) if (size[i] == px) return f[i];
    HFONT h = CreateFontW(-px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                          ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
    if (!h) return (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    int k = n < ICON_FONT_CACHE ? n++ : (rr++ % ICON_FONT_CACHE);
    if (f[k]) DeleteObject(f[k]);
    f[k] = h;
    size[k] = px;
    return h;
}
void renderer_draw_glyph(RendererContext* ctx, unsigned cp, float cx, float cy,
                         int px, Color color) {
    if (!ctx || !g_mem_dc || !g_in_paint || px < 1) return;
    wchar_t w = (wchar_t)cp;
    HFONT old = NULL;
    static struct { wchar_t cp; short px, cx, cy; } seen[256];
    int at = (cp * 31 + (unsigned)px) & 255;
    SIZE sz = {px, px};
    if (seen[at].cp == w && seen[at].px == px) {
        sz.cx = seen[at].cx;
        sz.cy = seen[at].cy;
    } else {
        old = (HFONT)SelectObject(g_mem_dc, icon_font(px));
        if (GetTextExtentPoint32W(g_mem_dc, &w, 1, &sz)) {
            seen[at].cp = w;
            seen[at].px = (short)px;
            seen[at].cx = (short)sz.cx;
            seen[at].cy = (short)sz.cy;
        }
        if (old) SelectObject(g_mem_dc, old);
    }
    int x = (int)(cx - sz.cx / 2.0f + 0.5f), y = (int)(cy - sz.cy / 2.0f + 0.5f);
    char u[8];
    int un = WideCharToMultiByte(CP_ACP, 0, &w, 1, u, 7, NULL, NULL);
    if (un > 2 && px < PX_ICON) {              // (UTF-8 page: the glyph survives)
        u[un] = 0;
        if (tc_draw(u, x, y, px | PX_ICON, color)) return;
    }
    WideText wt;
    wt.w = wt.stack;
    wt.stack[0] = w;
    wt.n = 1;
    text_gdi(g_mem_dc, &wt, x, y, px | PX_ICON, color);
}

void renderer_set_scissor(RendererContext* ctx, Rect clip) {
    if (!ctx || !g_in_paint || !g_mem_dc) return;
    RECT r;
    r.left = (LONG)clip.x;
    r.top = (LONG)clip.y;
    r.right = (LONG)(clip.x + clip.width);
    r.bottom = (LONG)(clip.y + clip.height);
    // INTERSECT, never Exclude: ExcludeClipRect would hide everything
    // INSIDE the rect (that is what made the sidebar rows disappear).
    IntersectClipRect(g_mem_dc, r.left, r.top, r.right, r.bottom);
    if (g_clip_known && !IntersectRect(&g_clip, &g_clip, &r)) SetRectEmpty(&g_clip);
}

void renderer_reset_scissor(RendererContext* ctx) {
    if (!ctx || !g_in_paint || !g_mem_dc) return;
    SelectClipRgn(g_mem_dc, NULL);
    SetRect(&g_clip, 0, 0, g_paint_w, g_paint_h);
    g_clip_known = true;
}

void renderer_begin_batch(RendererContext* ctx) { (void)ctx; }
void renderer_end_batch(RendererContext* ctx) { (void)ctx; }

// ---------------------------------------------------------------
// Theme
// ---------------------------------------------------------------
Theme* theme_create_dark(void) {
    Theme* t = (Theme*)mem_zero(sizeof(Theme));
    if (!t) return NULL;

    t->bg_primary = COLOR_DARK_GRAY;
    t->bg_secondary = COLOR_PANEL;
    t->bg_panel = COLOR_PANEL;
    t->bg_input = (Color){0.2f, 0.2f, 0.22f, 1.0f};
    t->text_primary = COLOR_TEXT;
    t->text_secondary = COLOR_LIGHT_GRAY;
    t->accent = COLOR_ACCENT;
    t->border = COLOR_BORDER;
    t->selected = COLOR_SELECTED;
    t->hover = (Color){0.2f, 0.25f, 0.3f, 1.0f};
    t->active = COLOR_ACCENT;
    t->border_radius = 4.0f;
    t->padding = 8.0f;
    g_current_theme = *t;
    return t;
}

Theme* theme_create_light(void) {
    Theme* t = (Theme*)mem_zero(sizeof(Theme));
    if (!t) return NULL;

    t->bg_primary = (Color){0.95f, 0.95f, 0.96f, 1.0f};
    t->bg_secondary = (Color){0.9f, 0.9f, 0.92f, 1.0f};
    t->bg_panel = (Color){0.92f, 0.92f, 0.94f, 1.0f};
    t->bg_input = (Color){1.0f, 1.0f, 1.0f, 1.0f};
    t->text_primary = (Color){0.15f, 0.15f, 0.15f, 1.0f};
    t->text_secondary = (Color){0.4f, 0.4f, 0.4f, 1.0f};
    t->accent = COLOR_ACCENT;
    t->border = (Color){0.8f, 0.8f, 0.85f, 1.0f};
    t->selected = COLOR_SELECTED;
    t->hover = (Color){0.85f, 0.9f, 0.95f, 1.0f};
    t->active = COLOR_ACCENT;
    t->border_radius = 4.0f;
    t->padding = 8.0f;
    return t;
}

void theme_apply(Theme* theme, RendererContext* ctx) {
    if (!theme || !ctx) return;
    ctx->background_r = theme->bg_primary.r;
    ctx->background_g = theme->bg_primary.g;
    ctx->background_b = theme->bg_primary.b;
    ctx->background_a = theme->bg_primary.a;
}
