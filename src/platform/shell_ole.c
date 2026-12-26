// ============================================
// Nova File - Windows shell integration (OLE / COM)
// ============================================
// Two Explorer features that only the shell itself can provide:
//
//   1. "Show more options" - the REAL Windows context menu for the
//      selection (or the folder background): every verb other programs
//      registered (7-Zip, Git, antivirus scans, "Open with", "Send to",
//      "Give access to", ...), exactly as Explorer shows it.
//   2. Drag OUT - dragging the selected items from NovaFile into Explorer,
//      the desktop, an e-mail, a chat window or any other drop target.
//
// Kept in its own file because it needs <shlobj.h>, whose VIEW_* macros
// collide with the app's own view enum in main.c.  Pure C through the
// COBJMACROS vtable helpers; only shell32 / ole32 (already linked).
#define COBJMACROS
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shell_ole.h"

// ---------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------
// App strings are in the active code page (UTF-8 with the manifest).
static bool to_wide(const char* s, wchar_t* out, int cap) {
    if (!s || !out || cap <= 0) return false;
    return MultiByteToWideChar(CP_ACP, 0, s, -1, out, cap) > 0;
}

static PIDLIST_ABSOLUTE pidl_of(const char* path) {
    wchar_t w[2048];
    if (!to_wide(path, w, 2048)) return NULL;
    PIDLIST_ABSOLUTE pidl = NULL;
    if (FAILED(SHParseDisplayName(w, NULL, &pidl, 0, NULL))) return NULL;
    return pidl;
}

// The parent folder + one child id per path.  Every path must live in the
// SAME folder (a selection always does).  Returns the IShellFolder of the
// parent; *abs receives the absolute pidls (caller frees with free_pidls).
static IShellFolder* items_of(char** paths, int n, PIDLIST_ABSOLUTE* abs,
                              PCUITEMID_CHILD* kids) {
    IShellFolder* parent = NULL;
    for (int i = 0; i < n; i++) {
        abs[i] = pidl_of(paths[i]);
        if (!abs[i]) return parent ? (IShellFolder_Release(parent), NULL)
                                   : NULL;
        IShellFolder* psf = NULL;
        PCUITEMID_CHILD child = NULL;
        if (FAILED(SHBindToParent(abs[i], &IID_IShellFolder, (void**)&psf,
                                  &child))) {
            if (parent) IShellFolder_Release(parent);
            return NULL;
        }
        kids[i] = child;
        if (!parent) parent = psf;
        else IShellFolder_Release(psf);
    }
    return parent;
}

static void free_pidls(PIDLIST_ABSOLUTE* abs, int n) {
    for (int i = 0; i < n; i++)
        if (abs[i]) CoTaskMemFree(abs[i]);
}

// ---------------------------------------------------------------------
// opening a picture / video WITH its folder
// ---------------------------------------------------------------------
// The Photos app shows Next / Previous only when it is told which folder
// the picture was opened from.  Explorer tells it through the "site" of
// the launch: Windows asks that site for the folder view, and the view for
// its folder, order and columns.  A bare ShellExecute has no site, so
// Photos got ONE picture and nothing to step to.  This is the smallest
// view that answers those questions; everything else is "not implemented",
// which Windows accepts.  One block, four interfaces, one count.
typedef struct { void** v; } SiteItf;
typedef struct {
    SiteItf sp, fv, pl, cm;    // IServiceProvider, IFolderView2,
    LONG ref;                  // IPersistIDList, IColumnManager
    PIDLIST_ABSOLUTE dir, item;
    int key, dirn;             // 0 name, 1 size, 2 date, 3 type; +1 / -1
} OpenSite;
typedef struct { GUID fmtid; DWORD pid; } SiteKey;
typedef struct { SiteKey k; int dir; } SiteSort;

static const GUID SITE_SFV  = {0xcde725b0, 0xccc9, 0x4519, {0x91, 0x7e, 0x32, 0x5d, 0x72, 0xfa, 0xb4, 0xce}};
static const GUID SITE_FV   = {0xcde725b0, 0xccc9, 0x4519, {0x91, 0x7e, 0x32, 0x5d, 0x72, 0xfa, 0xb4, 0xce}};
static const GUID SITE_FV2  = {0x1af3a467, 0x214f, 0x4298, {0x90, 0x8e, 0x06, 0xb0, 0x3e, 0x0b, 0x39, 0xf9}};
static const GUID SITE_PIDL = {0x1079acfc, 0x29bd, 0x11d3, {0x8e, 0x0d, 0x00, 0xc0, 0x4f, 0x68, 0x37, 0xd5}};
static const GUID SITE_COLS = {0xd8ec27bb, 0x3f3b, 0x4042, {0xb1, 0x0a, 0x4a, 0xcf, 0xd9, 0x24, 0xd4, 0x53}};
static const GUID SITE_SP   = {0x6d5140c1, 0x7436, 0x11ce, {0x80, 0x34, 0x00, 0xaa, 0x00, 0x60, 0x09, 0xfa}};
static const GUID SITE_STG  = {0xb725f130, 0x47ef, 0x101a, {0xa5, 0xf1, 0x02, 0x60, 0x8c, 0x9e, 0xeb, 0xac}};

#define SITE_OF(t, m) ((OpenSite*)((char*)(t) - offsetof(OpenSite, m)))
static ULONG site_add(OpenSite* s) { return (ULONG)InterlockedIncrement(&s->ref); }
static ULONG site_rel(OpenSite* s) {
    LONG r = InterlockedDecrement(&s->ref);
    if (r == 0) { CoTaskMemFree(s->dir); CoTaskMemFree(s->item); free(s); }
    return (ULONG)r;
}
static HRESULT site_give(OpenSite* s, SiteItf* i, void** o) { site_add(s); *o = i; return S_OK; }
static HRESULT WINAPI site_none(void* t) { (void)t; return E_NOTIMPL; }

static HRESULT WINAPI sp_qi(void* t, REFIID r, void** o) {
    OpenSite* s = SITE_OF(t, sp);
    if (IsEqualIID(r, &IID_IUnknown) || IsEqualIID(r, &SITE_SP)) return site_give(s, &s->sp, o);
    *o = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI sp_add(void* t) { return site_add(SITE_OF(t, sp)); }
static ULONG WINAPI sp_rel(void* t) { return site_rel(SITE_OF(t, sp)); }
// all the view's interfaces are one object: same answers from each
static HRESULT view_qi(OpenSite* s, REFIID r, void** o) {
    if (IsEqualIID(r, &IID_IUnknown) || IsEqualIID(r, &SITE_FV) || IsEqualIID(r, &SITE_FV2))
        return site_give(s, &s->fv, o);
    if (IsEqualIID(r, &SITE_PIDL)) return site_give(s, &s->pl, o);
    if (IsEqualIID(r, &SITE_COLS)) return site_give(s, &s->cm, o);
    *o = NULL;
    return E_NOINTERFACE;
}
static HRESULT WINAPI sp_service(void* t, REFGUID sid, REFIID r, void** o) {
    *o = NULL;
    return IsEqualGUID(sid, &SITE_SFV) ? view_qi(SITE_OF(t, sp), r, o) : E_NOINTERFACE;
}
#define SITE_UNK(m) \
    static HRESULT WINAPI m##_qi(void* t, REFIID r, void** o) { return view_qi(SITE_OF(t, m), r, o); } \
    static ULONG WINAPI m##_add(void* t) { return site_add(SITE_OF(t, m)); } \
    static ULONG WINAPI m##_rel(void* t) { return site_rel(SITE_OF(t, m)); }
SITE_UNK(fv)
SITE_UNK(pl)
SITE_UNK(cm)

static HRESULT site_item(PCIDLIST_ABSOLUTE p, REFIID r, void** o) {
    typedef HRESULT (WINAPI *Mk)(PCIDLIST_ABSOLUTE, REFIID, void**);
    Mk mk = (Mk)(void*)GetProcAddress(GetModuleHandleA("shell32.dll"), "SHCreateItemFromIDList");
    *o = NULL;
    return mk ? mk(p, r, o) : E_NOTIMPL;
}
static HRESULT WINAPI fv_folder(void* t, REFIID r, void** o) { return site_item(SITE_OF(t, fv)->dir, r, o); }
static HRESULT WINAPI fv_item(void* t, int i, PITEMID_CHILD* o) {
    *o = i == 0 ? (PITEMID_CHILD)ILClone((PCUIDLIST_RELATIVE)ILFindLastID((PCUIDLIST_RELATIVE)SITE_OF(t, fv)->item)) : NULL;
    return *o ? S_OK : E_INVALIDARG;
}
static HRESULT WINAPI fv_count(void* t, UINT f, int* n) { (void)t; (void)f; *n = 1; return S_OK; }
static HRESULT WINAPI fv_marked(void* t, int* i) { (void)t; *i = 0; return S_OK; }
static HRESULT WINAPI fv_group(void* t, SiteKey* k, BOOL* up) {
    (void)t;
    memset(k, 0, sizeof *k);
    if (up) *up = TRUE;
    return S_OK;
}
static HRESULT WINAPI fv_flags(void* t, DWORD* f) { (void)t; *f = 0; return S_OK; }
static HRESULT WINAPI fv_sortn(void* t, int* n) { (void)t; *n = 1; return S_OK; }
static HRESULT WINAPI fv_sort(void* t, SiteSort* c, int n) {
    static const DWORD pid[4] = {10, 12, 14, 4};   // name, size, modified, type
    OpenSite* s = SITE_OF(t, fv);
    if (n < 1) return E_INVALIDARG;
    c->k.fmtid = SITE_STG;
    c->k.pid = pid[s->key & 3];
    c->dir = s->dirn < 0 ? -1 : 1;
    return S_OK;
}
static HRESULT WINAPI fv_getitem(void* t, int i, REFIID r, void** o) {
    *o = NULL;
    return i == 0 ? site_item(SITE_OF(t, fv)->item, r, o) : E_INVALIDARG;
}
static HRESULT WINAPI fv_selected(void* t, int from, int* i) {
    (void)t;
    *i = from <= 0 ? 0 : -1;
    return from <= 0 ? S_OK : S_FALSE;
}
static HRESULT WINAPI fv_mode(void* t, int* m, int* px) { (void)t; *m = 4; *px = 16; return S_OK; }
static HRESULT WINAPI pl_class(void* t, GUID* g) { (void)t; memset(g, 0, sizeof *g); return S_OK; }
static HRESULT WINAPI pl_get(void* t, PIDLIST_ABSOLUTE* o) {
    *o = (PIDLIST_ABSOLUTE)ILClone((PCUIDLIST_RELATIVE)SITE_OF(t, pl)->dir);
    return *o ? S_OK : E_OUTOFMEMORY;
}
static HRESULT WINAPI cm_count(void* t, int f, UINT* n) { (void)t; (void)f; *n = 1; return S_OK; }
static HRESULT WINAPI cm_get(void* t, int f, SiteKey* k, UINT n) {
    (void)t; (void)f;
    if (n < 1) return E_INVALIDARG;
    k->fmtid = SITE_STG;
    k->pid = 10;
    return S_OK;
}

static OpenSite* site_new(const wchar_t* file, int key, int dirn) {
    static void* vsp[] = {sp_qi, sp_add, sp_rel, sp_service};
    static void* vpl[] = {pl_qi, pl_add, pl_rel, pl_class, site_none, pl_get};
    static void* vcm[] = {cm_qi, cm_add, cm_rel, site_none, site_none, cm_count, cm_get, site_none};
    // IFolderView (3-16) and IFolderView2 (17-41), in the order of the SDK
    static void* vfv[42] = {fv_qi, fv_add, fv_rel,
        [5] = fv_folder, [6] = fv_item, [7] = fv_count, [9] = fv_marked, [10] = fv_marked,
        [18] = fv_group, [25] = fv_flags, [26] = fv_sortn, [28] = fv_sort,
        [29] = fv_getitem, [31] = fv_selected, [36] = fv_mode};
    for (int i = 3; i < 42; i++) if (!vfv[i]) vfv[i] = site_none;
    OpenSite* s = (OpenSite*)calloc(1, sizeof *s);
    if (!s) return NULL;
    s->ref = 1;
    s->sp.v = vsp; s->fv.v = vfv; s->pl.v = vpl; s->cm.v = vcm;
    s->key = key;
    s->dirn = dirn;
    if (SUCCEEDED(SHParseDisplayName(file, NULL, &s->item, 0, NULL)) && s->item &&
        (s->dir = (PIDLIST_ABSOLUTE)ILClone((PCUIDLIST_RELATIVE)s->item)) != NULL && ILRemoveLastID((PUIDLIST_RELATIVE)s->dir))
        return s;
    site_rel(s);
    return NULL;
}

// Pictures and videos of every format this PC knows (Windows' own "kind" of
// the extension), plus the ones Windows only learns from an add-on.
bool shell_is_media(const char* path) {
    typedef HRESULT (WINAPI *Kind)(LPCWSTR, int*, DWORD*, LPWSTR*);
    static const char* const more[] = {".webp", ".heic", ".heif", ".avif", ".jxl", ".jfif", ".jpe",
        ".svg", ".tif", ".tiff", ".ico", ".dds", ".jxr", ".dng", ".cr2", ".cr3", ".nef", ".arw",
        ".raf", ".orf", ".rw2", ".pef", ".srw", ".mkv", ".webm", ".m4v", NULL};
    const char* dot = path ? strrchr(path, '.') : NULL;
    if (!dot || strpbrk(dot, "\\/")) return false;
    for (int i = 0; more[i]; i++) if (_stricmp(dot, more[i]) == 0) return true;
    static Kind fn = NULL;
    if (!fn) {
        HMODULE h = LoadLibraryA("shlwapi.dll");
        fn = h ? (Kind)(void*)GetProcAddress(h, "AssocGetPerceivedType") : NULL;
    }
    wchar_t w[64];
    int kind = 0;
    DWORD fl = 0;
    return fn && to_wide(dot, w, 64) && SUCCEEDED(fn(w, &kind, &fl, NULL)) &&
           (kind == 2 || kind == 4);            // image, video
}

bool shell_open_in_folder(void* hwnd, const wchar_t* file, int key, int dirn) {
    OpenSite* s = site_new(file, key, dirn);
    if (!s) return false;
    SHELLEXECUTEINFOW sei;
    memset(&sei, 0, sizeof sei);
    sei.cbSize = sizeof sei;
    sei.fMask = SEE_MASK_FLAG_NO_UI | 0x08000000;      // ..._HINST_IS_SITE
    sei.hwnd = (HWND)hwnd;
    sei.lpFile = file;
    sei.nShow = SW_SHOWNORMAL;
    sei.hInstApp = (HINSTANCE)&s->sp;
    bool ok = ShellExecuteExW(&sei) != 0;
    DWORD err = GetLastError();
    site_rel(s);
    SetLastError(err);
    return ok;
}

// The right-click menu of ONE picture / video gets the same site, so
// "Open with > Photos" can step through the folder too.
static void menu_site(IContextMenu* cm, char** paths, int n) {
    wchar_t w[2048];
    IObjectWithSite* o = NULL;
    if (n != 1 || !shell_is_media(paths[0]) || !to_wide(paths[0], w, 2048)) return;
    if (FAILED(IContextMenu_QueryInterface(cm, &IID_IObjectWithSite, (void**)&o)) || !o) return;
    OpenSite* s = site_new(w, 0, 1);
    if (s) {
        IObjectWithSite_SetSite(o, (IUnknown*)&s->sp);      // the menu keeps it
        site_rel(s);
    }
    IObjectWithSite_Release(o);
}
// A command that needs more than this small site knows runs again without it.
// Only for "not supported": a cancelled command must never run twice.
static HRESULT menu_invoke(IContextMenu* cm, CMINVOKECOMMANDINFOEX* ici) {
    HRESULT hr = IContextMenu_InvokeCommand(cm, (LPCMINVOKECOMMANDINFO)ici);
    IObjectWithSite* o = NULL;
    if ((hr == E_NOINTERFACE || hr == E_NOTIMPL) &&
        SUCCEEDED(IContextMenu_QueryInterface(cm, &IID_IObjectWithSite, (void**)&o)) && o) {
        void* had = NULL;
        IObjectWithSite_GetSite(o, &IID_IUnknown, &had);
        IObjectWithSite_SetSite(o, NULL);
        IObjectWithSite_Release(o);
        if (had) {
            IUnknown_Release((IUnknown*)had);
            hr = IContextMenu_InvokeCommand(cm, (LPCMINVOKECOMMANDINFO)ici);
        }
    }
    return hr;
}

// ---------------------------------------------------------------------
// 1. the native context menu
// ---------------------------------------------------------------------
// Owner-drawn parts of the shell menu ("Open with" icons, "Send to") are
// painted by the menu's own IContextMenu2/3 - the window procedure hands
// those messages over through shell_menu_handle_msg() while it is open.
static IContextMenu2* g_cm2 = NULL;
static IContextMenu3* g_cm3 = NULL;

bool shell_menu_handle_msg(unsigned msg, uintptr_t wp, intptr_t lp,
                           intptr_t* result) {
    if (!g_cm2 && !g_cm3) return false;
    switch (msg) {
    case WM_INITMENUPOPUP:
    case WM_DRAWITEM:
    case WM_MEASUREITEM:
    case WM_MENUCHAR: {
        LRESULT r = 0;
        if (g_cm3) {
            if (SUCCEEDED(IContextMenu3_HandleMenuMsg2(g_cm3, msg, (WPARAM)wp,
                                                       (LPARAM)lp, &r))) {
                if (result) *result = (intptr_t)r;
                return true;
            }
        } else if (g_cm2) {
            if (SUCCEEDED(IContextMenu2_HandleMenuMsg(g_cm2, msg, (WPARAM)wp,
                                                      (LPARAM)lp))) {
                if (result) *result = 0;
                return true;
            }
        }
        return false;
    }
    default:
        return false;
    }
}

#define SHM_FIRST 1
#define SHM_LAST  0x7FFF

static int run_menu(IContextMenu* cm, void* hwnd_v, int sx, int sy,
                    bool extended) {
    HWND hwnd = (HWND)hwnd_v;
    HMENU menu = CreatePopupMenu();
    if (!menu) return 0;
    UINT flags = CMF_NORMAL | CMF_CANRENAME;
    if (extended) flags |= CMF_EXTENDEDVERBS;     // Shift held: all verbs
    int result = 0;
    if (SUCCEEDED(IContextMenu_QueryContextMenu(cm, menu, 0, SHM_FIRST,
                                                SHM_LAST, flags))) {
        IContextMenu_QueryInterface(cm, &IID_IContextMenu3, (void**)&g_cm3);
        if (!g_cm3)
            IContextMenu_QueryInterface(cm, &IID_IContextMenu2, (void**)&g_cm2);
        UINT cmd = (UINT)TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                          sx, sy, hwnd, NULL);
        if (g_cm3) { IContextMenu3_Release(g_cm3); g_cm3 = NULL; }
        if (g_cm2) { IContextMenu2_Release(g_cm2); g_cm2 = NULL; }
        if (cmd >= SHM_FIRST) {
            // "rename" is the one verb the shell wants the VIEW to do: hand
            // it back so the app opens its own inline rename field.
            char verb[64] = "";
            IContextMenu_GetCommandString(cm, cmd - SHM_FIRST, GCS_VERBA,
                                          NULL, verb, sizeof verb);
            if (_stricmp(verb, "rename") == 0) {
                result = SHELL_MENU_RENAME;
            } else {
                CMINVOKECOMMANDINFOEX ici;
                memset(&ici, 0, sizeof ici);
                ici.cbSize = sizeof ici;
                ici.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE |
                            CMIC_MASK_ASYNCOK;
                if (GetKeyState(VK_CONTROL) < 0) ici.fMask |= CMIC_MASK_CONTROL_DOWN;
                if (GetKeyState(VK_SHIFT) < 0) ici.fMask |= CMIC_MASK_SHIFT_DOWN;
                ici.hwnd = hwnd;
                ici.lpVerb = MAKEINTRESOURCEA(cmd - SHM_FIRST);
                ici.lpVerbW = MAKEINTRESOURCEW(cmd - SHM_FIRST);
                ici.nShow = SW_SHOWNORMAL;
                ici.ptInvoke.x = sx;
                ici.ptInvoke.y = sy;
                if (SUCCEEDED(menu_invoke(cm, &ici)))
                    result = SHELL_MENU_INVOKED;
            }
        }
    }
    DestroyMenu(menu);
    return result;
}

int shell_context_menu(void* hwnd, char** paths, int n, int sx, int sy,
                       bool extended) {
    if (!paths || n <= 0) return 0;
    if (n > 512) n = 512;
    PIDLIST_ABSOLUTE* abs = (PIDLIST_ABSOLUTE*)calloc((size_t)n, sizeof *abs);
    PCUITEMID_CHILD* kids = (PCUITEMID_CHILD*)calloc((size_t)n, sizeof *kids);
    int r = 0;
    if (abs && kids) {
        IShellFolder* parent = items_of(paths, n, abs, kids);
        if (parent) {
            IContextMenu* cm = NULL;
            if (SUCCEEDED(IShellFolder_GetUIObjectOf(parent, (HWND)hwnd,
                                                     (UINT)n, kids,
                                                     &IID_IContextMenu, NULL,
                                                     (void**)&cm)) && cm) {
                menu_site(cm, paths, n);
                r = run_menu(cm, hwnd, sx, sy, extended);
                IContextMenu_Release(cm);
            }
            IShellFolder_Release(parent);
        }
        free_pidls(abs, n);
    }
    free(abs);
    free(kids);
    return r;
}

int shell_background_menu(void* hwnd, const char* folder, int sx, int sy,
                          bool extended) {
    PIDLIST_ABSOLUTE pidl = pidl_of(folder);
    if (!pidl) return 0;
    int r = 0;
    IShellFolder* desk = NULL;
    if (SUCCEEDED(SHGetDesktopFolder(&desk)) && desk) {
        IShellFolder* fold = NULL;
        HRESULT hr;
        if (ILIsEmpty((PCUIDLIST_RELATIVE)pidl)) {   // the desktop itself
            fold = desk;
            IShellFolder_AddRef(fold);
            hr = S_OK;
        } else {
            hr = IShellFolder_BindToObject(desk, (PCUIDLIST_RELATIVE)pidl,
                                           NULL, &IID_IShellFolder,
                                           (void**)&fold);
        }
        if (SUCCEEDED(hr) && fold) {
            IContextMenu* cm = NULL;
            if (SUCCEEDED(IShellFolder_CreateViewObject(fold, (HWND)hwnd,
                                                        &IID_IContextMenu,
                                                        (void**)&cm)) && cm) {
                r = run_menu(cm, hwnd, sx, sy, extended);
                IContextMenu_Release(cm);
            }
            IShellFolder_Release(fold);
        }
        IShellFolder_Release(desk);
    }
    CoTaskMemFree(pidl);
    return r;
}

// ---------------------------------------------------------------------
// 2. drag OUT (OLE drag source)
// ---------------------------------------------------------------------
// The data object comes from the shell (GetUIObjectOf IID_IDataObject), so
// every target sees exactly what an Explorer drag carries.  Only the
// IDropSource - "keep going / drop / cancel" - is ours.
typedef struct {
    IDropSourceVtbl* lpVtbl;
    LONG ref;
} NovaDropSource;

static HRESULT STDMETHODCALLTYPE ds_qi(IDropSource* This, REFIID riid,
                                       void** out) {
    if (!out) return E_POINTER;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDropSource)) {
        *out = This;
        IDropSource_AddRef(This);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE ds_addref(IDropSource* This) {
    return (ULONG)InterlockedIncrement(&((NovaDropSource*)This)->ref);
}
static ULONG STDMETHODCALLTYPE ds_release(IDropSource* This) {
    LONG r = InterlockedDecrement(&((NovaDropSource*)This)->ref);
    return (ULONG)(r < 0 ? 0 : r);          // lives on the caller's stack
}
static int g_ds_escaped = 0;
int shell_drag_escaped(void) { return g_ds_escaped; }
static HRESULT STDMETHODCALLTYPE ds_continue(IDropSource* This, BOOL esc,
                                             DWORD keys) {
    (void)This;
    if (esc) { g_ds_escaped = 1; return DRAGDROP_S_CANCEL; }
    if (!(keys & MK_LBUTTON)) return DRAGDROP_S_DROP;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE ds_feedback(IDropSource* This, DWORD eff) {
    (void)This;
    (void)eff;
    return DRAGDROP_S_USEDEFAULTCURSORS;
}
static IDropSourceVtbl g_ds_vtbl = {ds_qi, ds_addref, ds_release, ds_continue,
                                    ds_feedback};

// SHMultiFileProperties takes the items as a data object (from the
// shell itself, like the drag below) and opens the sheet on its own
// thread.  It needs no context menu, so no shell extension is loaded:
// the dialog shows at once.  Looked up at run time - old import
// libraries do not list it.
static bool props_of_pidl(HWND hwnd, PCIDLIST_ABSOLUTE pidl) {
    SHELLEXECUTEINFOW sei;                    // the item's own "Properties" verb
    memset(&sei, 0, sizeof sei);
    sei.cbSize = sizeof sei;
    sei.fMask = SEE_MASK_INVOKEIDLIST | SEE_MASK_FLAG_NO_UI;
    sei.hwnd = hwnd;
    sei.lpVerb = L"properties";
    sei.lpIDList = (void*)pidl;
    sei.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&sei) != 0;
}
// Several items, from one folder or (search results) from many.
static bool props_of_many(PIDLIST_ABSOLUTE* abs, int n) {
    typedef HRESULT (WINAPI *MultiProps)(IDataObject*, DWORD);
    typedef HRESULT (WINAPI *ArrayOf)(UINT, PCIDLIST_ABSOLUTE*, IShellItemArray**);
    static const GUID bhid_data = {0xB8C0BD9F, 0xED24, 0x455C,
                                   {0x83, 0xE6, 0xD5, 0x39, 0x0C, 0x4F, 0xE8, 0xC4}};
    HMODULE sh = GetModuleHandleA("shell32.dll");
    MultiProps fn = (MultiProps)(void*)GetProcAddress(sh, "SHMultiFileProperties");
    ArrayOf mk = (ArrayOf)(void*)GetProcAddress(sh, "SHCreateShellItemArrayFromIDLists");
    IShellItemArray* arr = NULL;
    IDataObject* data = NULL;
    bool ok = false;
    if (!fn || !mk || FAILED(mk((UINT)n, (PCIDLIST_ABSOLUTE*)abs, &arr)) || !arr) return false;
    if (SUCCEEDED(IShellItemArray_BindToHandler(arr, NULL, &bhid_data, &IID_IDataObject,
                                                (void**)&data)) && data) {
        ok = SUCCEEDED(fn(data, 0));
        IDataObject_Release(data);
    }
    IShellItemArray_Release(arr);
    return ok;
}
bool shell_properties(void* hwnd, char** paths, int n) {
    if (!paths || n <= 0) return false;
    if (n > 20000) n = 20000;
    PIDLIST_ABSOLUTE* abs = (PIDLIST_ABSOLUTE*)calloc((size_t)n, sizeof *abs);
    if (!abs) return false;
    int k = 0;
    for (int i = 0; i < n; i++)
        if ((abs[k] = pidl_of(paths[i]))) k++;
    bool ok = false;
    if (k == 1) ok = props_of_pidl((HWND)hwnd, abs[0]);
    else if (k > 1) {
        ok = props_of_many(abs, k);
        if (!ok)                              // drives: one window each
            for (int i = 0; i < k && i < 8; i++) ok |= props_of_pidl((HWND)hwnd, abs[i]);
    }
    free_pidls(abs, k);
    free(abs);
    return ok;
}

// One item of the Recycle Bin, named by its "$R" file.  Windows' window for
// it (where it was, when it was deleted) belongs to the bin's own item, not
// to the hidden file.
static bool bin_props(const char* path) {
    PIDLIST_ABSOLUTE bin = pidl_of("::{645FF040-5081-101B-9F08-00AA002F954E}");
    IShellFolder *desk = NULL, *f = NULL;
    IEnumIDList* en = NULL;
    bool ok = false;
    if (!bin) return false;
    PITEMID_CHILD item = NULL;
    if (SUCCEEDED(SHGetDesktopFolder(&desk)) && desk) {
        if (SUCCEEDED(IShellFolder_BindToObject(desk, bin, NULL, &IID_IShellFolder,
                                                (void**)&f)) && f &&
            IShellFolder_EnumObjects(f, NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS |
                                     SHCONTF_INCLUDEHIDDEN, &en) == S_OK && en) {
            PITEMID_CHILD kid = NULL;
            while (!item && IEnumIDList_Next(en, 1, &kid, NULL) == S_OK) {
                STRRET sr;
                char nm[2048] = "";
                if (SUCCEEDED(IShellFolder_GetDisplayNameOf(f, kid, SHGDN_FORPARSING, &sr)) &&
                    sr.uType == STRRET_WSTR && sr.pOleStr) {
                    WideCharToMultiByte(CP_ACP, 0, sr.pOleStr, -1, nm, sizeof nm, NULL, NULL);
                    CoTaskMemFree(sr.pOleStr);
                }
                if (_stricmp(nm, path) == 0) item = kid;
                else CoTaskMemFree(kid);
            }
            IEnumIDList_Release(en);
        }
        IContextMenu* cm = NULL;
        if (item && SUCCEEDED(IShellFolder_GetUIObjectOf(f, NULL, 1,
                                                      (PCUITEMID_CHILD_ARRAY)&item,
                                                      &IID_IContextMenu, NULL, (void**)&cm)) && cm) {
            HMENU m = CreatePopupMenu();
            CMINVOKECOMMANDINFO ici;
            memset(&ici, 0, sizeof ici);
            ici.cbSize = sizeof ici;
            ici.lpVerb = "properties";
            ici.nShow = SW_SHOWNORMAL;
            IContextMenu_QueryContextMenu(cm, m, 0, SHM_FIRST, SHM_LAST, CMF_NORMAL);
            ok = SUCCEEDED(IContextMenu_InvokeCommand(cm, &ici));
            DestroyMenu(m);
            IContextMenu_Release(cm);
        }
        CoTaskMemFree(item);
        if (f) IShellFolder_Release(f);
        IShellFolder_Release(desk);
    }
    CoTaskMemFree(bin);
    return ok;
}

// Windows keeps the caller inside that window until it is closed, so it gets
// a thread of its own and NovaFile stays free.
static BOOL CALLBACK any_win(HWND h, LPARAM l) {
    if (IsWindowVisible(h)) *(bool*)l = true;
    return TRUE;
}
static DWORD WINAPI bin_props_thread(void* arg) {
    char* path = (char*)arg;
    if (SUCCEEDED(OleInitialize(NULL))) {
        if (!bin_props(path)) MessageBeep(MB_ICONWARNING);
        for (bool open = true; open;) {      // a window that did come back early
            MSG m;
            while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
            open = false;
            EnumThreadWindows(GetCurrentThreadId(), any_win, (LPARAM)&open);
            if (open) MsgWaitForMultipleObjects(0, NULL, FALSE, 200, QS_ALLINPUT);
        }
        OleUninitialize();
    }
    free(path);
    return 0;
}
bool shell_bin_properties(char** paths, int n) {
    bool ok = false;                         // Windows opens nothing for several
    for (int i = 0; paths && i < n && i < 8; i++) {        // at once: one each
        char* p = _strdup(paths[i]);
        HANDLE t = p ? CreateThread(NULL, 0, bin_props_thread, p, 0, NULL) : NULL;
        if (t) { CloseHandle(t); ok = true; }
        else free(p);
    }
    return ok;
}

int shell_drag_files(void* hwnd, char** paths, int n) {
    g_ds_escaped = 0;
    if (!paths || n <= 0) return 0;
    if (n > 4096) n = 4096;
    PIDLIST_ABSOLUTE* abs = (PIDLIST_ABSOLUTE*)calloc((size_t)n, sizeof *abs);
    PCUITEMID_CHILD* kids = (PCUITEMID_CHILD*)calloc((size_t)n, sizeof *kids);
    int effect_out = 0;
    if (abs && kids) {
        IShellFolder* parent = items_of(paths, n, abs, kids);
        if (parent) {
            IDataObject* data = NULL;
            if (SUCCEEDED(IShellFolder_GetUIObjectOf(parent, (HWND)hwnd,
                                                     (UINT)n, kids,
                                                     &IID_IDataObject, NULL,
                                                     (void**)&data)) && data) {
                // The drag image Explorer shows (thumbnail + count badge).
                IDragSourceHelper* helper = NULL;
                if (SUCCEEDED(CoCreateInstance(&CLSID_DragDropHelper, NULL,
                                               CLSCTX_INPROC_SERVER,
                                               &IID_IDragSourceHelper,
                                               (void**)&helper)) && helper) {
                    POINT pt;
                    GetCursorPos(&pt);
                    IDragSourceHelper_InitializeFromWindow(helper, NULL, &pt,
                                                           data);
                    IDragSourceHelper_Release(helper);
                }
                NovaDropSource ds = {&g_ds_vtbl, 1};
                DWORD eff = 0;
                HRESULT hr = DoDragDrop(data, (IDropSource*)&ds,
                                        DROPEFFECT_COPY | DROPEFFECT_MOVE |
                                            DROPEFFECT_LINK,
                                        &eff);
                if (hr == DRAGDROP_S_DROP) effect_out = (int)eff | 0x100;
                IDataObject_Release(data);
            }
            IShellFolder_Release(parent);
        }
        free_pidls(abs, n);
    }
    free(abs);
    free(kids);
    return effect_out;
}

// ---------------------------------------------------------------------
// 3. the shell menu as DATA - for the app's own (dark, searchable) menu
// ---------------------------------------------------------------------
// File Pilot style: instead of popping the classic white Win32 menu, the
// app asks the shell to FILL a menu, walks it item by item (text, icon,
// submenus, state) and draws it in its own style.  The command ids stay
// valid while the ShellMenu lives, so a click maps straight back to
// IContextMenu::InvokeCommand - every verb works exactly as in Explorer.
#define SHM_ICONS_MAX 512
struct ShellMenu {
    IContextMenu* cm;
    IContextMenu2* cm2;
    IContextMenu3* cm3;
    HMENU menu;
    HBITMAP icons[SHM_ICONS_MAX];     // owned copies handed out by shm_get
    int icon_n;
};

static ShellMenu* shm_from_cm(IContextMenu* cm, bool extended) {
    ShellMenu* m = (ShellMenu*)calloc(1, sizeof *m);
    if (!m) { IContextMenu_Release(cm); return NULL; }
    m->cm = cm;
    m->menu = CreatePopupMenu();
    UINT flags = CMF_NORMAL | CMF_CANRENAME;
    if (extended) flags |= CMF_EXTENDEDVERBS;
    if (!m->menu ||
        FAILED(IContextMenu_QueryContextMenu(cm, m->menu, 0, SHM_FIRST,
                                             SHM_LAST, flags))) {
        shm_free(m);
        return NULL;
    }
    IContextMenu_QueryInterface(cm, &IID_IContextMenu3, (void**)&m->cm3);
    if (!m->cm3)
        IContextMenu_QueryInterface(cm, &IID_IContextMenu2, (void**)&m->cm2);
    return m;
}

ShellMenu* shm_for_items(void* hwnd, char** paths, int n, bool extended) {
    if (!paths || n <= 0) return NULL;
    if (n > 512) n = 512;
    PIDLIST_ABSOLUTE* abs = (PIDLIST_ABSOLUTE*)calloc((size_t)n, sizeof *abs);
    PCUITEMID_CHILD* kids = (PCUITEMID_CHILD*)calloc((size_t)n, sizeof *kids);
    ShellMenu* m = NULL;
    if (abs && kids) {
        IShellFolder* parent = items_of(paths, n, abs, kids);
        if (parent) {
            IContextMenu* cm = NULL;
            if (SUCCEEDED(IShellFolder_GetUIObjectOf(parent, (HWND)hwnd,
                                                     (UINT)n, kids,
                                                     &IID_IContextMenu, NULL,
                                                     (void**)&cm)) && cm) {
                menu_site(cm, paths, n);
                m = shm_from_cm(cm, extended);
            }
            IShellFolder_Release(parent);
        }
        free_pidls(abs, n);
    }
    free(abs);
    free(kids);
    return m;
}

ShellMenu* shm_for_folder(void* hwnd, const char* folder, bool extended) {
    PIDLIST_ABSOLUTE pidl = pidl_of(folder);
    if (!pidl) return NULL;
    ShellMenu* m = NULL;
    IShellFolder* desk = NULL;
    if (SUCCEEDED(SHGetDesktopFolder(&desk)) && desk) {
        IShellFolder* fold = NULL;
        HRESULT hr;
        if (ILIsEmpty((PCUIDLIST_RELATIVE)pidl)) {
            fold = desk;
            IShellFolder_AddRef(fold);
            hr = S_OK;
        } else {
            hr = IShellFolder_BindToObject(desk, (PCUIDLIST_RELATIVE)pidl, NULL,
                                           &IID_IShellFolder, (void**)&fold);
        }
        if (SUCCEEDED(hr) && fold) {
            IContextMenu* cm = NULL;
            if (SUCCEEDED(IShellFolder_CreateViewObject(fold, (HWND)hwnd,
                                                        &IID_IContextMenu,
                                                        (void**)&cm)) && cm)
                m = shm_from_cm(cm, extended);
            IShellFolder_Release(fold);
        }
        IShellFolder_Release(desk);
    }
    CoTaskMemFree(pidl);
    return m;
}

void* shm_root(ShellMenu* m) { return m ? (void*)m->menu : NULL; }

int shm_count(void* hmenu) {
    int n = hmenu ? GetMenuItemCount((HMENU)hmenu) : 0;
    return n < 0 ? 0 : n;
}

static LRESULT shm_msg(ShellMenu* m, UINT msg, WPARAM wp, LPARAM lp) {
    LRESULT r = 0;
    if (m->cm3) IContextMenu3_HandleMenuMsg2(m->cm3, msg, wp, lp, &r);
    else if (m->cm2) IContextMenu2_HandleMenuMsg(m->cm2, msg, wp, lp);
    return r;
}

void shm_prepare_sub(ShellMenu* m, void* hsub, int index) {
    // Lazily filled submenus ("Send to", "Open with", some archivers)
    // populate themselves on WM_INITMENUPOPUP - exactly what Windows sends
    // right before a submenu appears.
    if (!m || !hsub) return;
    shm_msg(m, WM_INITMENUPOPUP, (WPARAM)hsub, MAKELPARAM(index, FALSE));
}

static HBITMAP shm_dib(int w, int h, unsigned** bits) {
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;                 // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* p = NULL;
    HBITMAP b = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &p, NULL, 0);
    if (bits) *bits = (unsigned*)p;
    return b;
}

// Copy a bitmap the menu owns into a premultiplied 32bpp DIB of our own.
static HBITMAP shm_copy_bitmap(HBITMAP src) {
    BITMAP bm;
    if (!GetObject(src, sizeof bm, &bm) || bm.bmWidth <= 0 || bm.bmHeight == 0)
        return NULL;
    int w = bm.bmWidth, h = bm.bmHeight < 0 ? -bm.bmHeight : bm.bmHeight;
    if (w > 256 || h > 256) return NULL;
    unsigned* dst = NULL;
    HBITMAP out = shm_dib(w, h, &dst);
    if (!out) return NULL;
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    HDC dc = GetDC(NULL);
    int got = GetDIBits(dc, src, 0, (UINT)h, dst, &bi, DIB_RGB_COLORS);
    ReleaseDC(NULL, dc);
    if (got <= 0) { DeleteObject(out); return NULL; }
    // A bitmap without any alpha is opaque art: make it so.
    bool any_a = false;
    for (int i = 0; i < w * h; i++) if (dst[i] >> 24) { any_a = true; break; }
    if (!any_a) for (int i = 0; i < w * h; i++) dst[i] |= 0xFF000000u;
    return out;
}

// HBMMENU_CALLBACK: the handler DRAWS its icon on WM_DRAWITEM.  It is
// rendered twice - over black and over white - and the difference gives
// back the true per-pixel alpha (premultiplied colour = the black pass).
static HBITMAP shm_render_callback(ShellMenu* m, HMENU hm, UINT id,
                                   ULONG_PTR data, int px) {
    if (!m->cm3 && !m->cm2) return NULL;
    MEASUREITEMSTRUCT mis;
    memset(&mis, 0, sizeof mis);
    mis.CtlType = ODT_MENU;
    mis.itemID = id;
    mis.itemData = data;
    shm_msg(m, WM_MEASUREITEM, 0, (LPARAM)&mis);
    int w = px, h = px;
    unsigned *b0 = NULL, *b1 = NULL;
    HBITMAP k = shm_dib(w, h, &b0), wh = shm_dib(w, h, &b1);
    HBITMAP out = NULL;
    if (k && wh) {
        HDC dc = CreateCompatibleDC(NULL);
        for (int pass = 0; pass < 2; pass++) {
            unsigned* bits = pass ? b1 : b0;
            for (int i = 0; i < w * h; i++)
                bits[i] = pass ? 0xFFFFFFFFu : 0xFF000000u;
            HGDIOBJ old = SelectObject(dc, pass ? wh : k);
            DRAWITEMSTRUCT dis;
            memset(&dis, 0, sizeof dis);
            dis.CtlType = ODT_MENU;
            dis.itemID = id;
            dis.itemAction = ODA_DRAWENTIRE;
            dis.hwndItem = (HWND)hm;
            dis.hDC = dc;
            dis.rcItem.right = w;
            dis.rcItem.bottom = h;
            dis.itemData = data;
            shm_msg(m, WM_DRAWITEM, 0, (LPARAM)&dis);
            GdiFlush();
            SelectObject(dc, old);
        }
        DeleteDC(dc);
        unsigned* o = NULL;
        out = shm_dib(w, h, &o);
        bool drew = false;
        if (out) {
            for (int i = 0; i < w * h; i++) {
                unsigned c0 = b0[i], c1 = b1[i];
                int a = 255 - (int)((c1 & 0xFF) - (c0 & 0xFF));
                if (a < 0) a = 0;
                if (a > 255) a = 255;
                if (a) drew = true;
                o[i] = ((unsigned)a << 24) | (c0 & 0x00FFFFFFu);
            }
            if (!drew) { DeleteObject(out); out = NULL; }
        }
    }
    if (k) DeleteObject(k);
    if (wh) DeleteObject(wh);
    return out;
}

static void w_to_app(const wchar_t* w, char* out, int cap) {
    if (!WideCharToMultiByte(CP_ACP, 0, w, -1, out, cap, NULL, NULL)) out[0] = 0;
}

bool shm_get(ShellMenu* m, void* hmenu_v, int index, ShmItem* it, int icon_px) {
    if (!m || !hmenu_v || !it) return false;
    HMENU hm = (HMENU)hmenu_v;
    memset(it, 0, sizeof *it);
    wchar_t text[300];
    text[0] = 0;
    MENUITEMINFOW mi;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    mi.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_SUBMENU | MIIM_STRING |
               MIIM_BITMAP | MIIM_DATA;
    mi.dwTypeData = text;
    mi.cch = 299;
    if (!GetMenuItemInfoW(hm, (UINT)index, TRUE, &mi)) return false;
    if (mi.fType & MFT_SEPARATOR) { it->sep = true; return true; }
    it->id = mi.wID;
    it->disabled = (mi.fState & (MFS_DISABLED | MFS_GRAYED)) != 0;
    it->checked = (mi.fState & MFS_CHECKED) != 0;
    it->def = (mi.fState & MFS_DEFAULT) != 0;
    it->sub = mi.hSubMenu;
    it->ownerdraw = (mi.fType & MFT_OWNERDRAW) != 0;
    // label: mnemonics out ("&Open" -> "Open", "&&" -> "&"); the part after
    // a TAB is the accelerator hint the handler wants shown on the right.
    char raw[600];
    w_to_app(text, raw, sizeof raw);
    char* tab = strchr(raw, 9);
    if (tab) {
        *tab = 0;
        snprintf(it->hint, sizeof it->hint, "%s", tab + 1);
    }
    int o = 0;
    for (int i = 0; raw[i] && o < (int)sizeof it->text - 1; i++) {
        if (raw[i] == '&') {
            if (raw[i + 1] == '&') { it->text[o++] = '&'; i++; }
            continue;
        }
        it->text[o++] = raw[i];
    }
    it->text[o] = 0;
    // canonical verb (cut / copy / delete / rename / properties / open...)
    if (!it->sub && mi.wID >= SHM_FIRST && mi.wID <= SHM_LAST) {
        char v[64] = "";
        if (SUCCEEDED(IContextMenu_GetCommandString(m->cm, mi.wID - SHM_FIRST,
                                                    GCS_VERBA, NULL, v,
                                                    sizeof v)))
            snprintf(it->verb, sizeof it->verb, "%s", v);
    }
    // icon
    HBITMAP ib = NULL;
    if (mi.hbmpItem == HBMMENU_CALLBACK)
        ib = shm_render_callback(m, hm, mi.wID, mi.dwItemData,
                                 icon_px > 0 ? icon_px : 16);
    else if (mi.hbmpItem && (ULONG_PTR)mi.hbmpItem > 11)
        ib = shm_copy_bitmap(mi.hbmpItem);
    if (ib) {
        if (m->icon_n < SHM_ICONS_MAX) {
            m->icons[m->icon_n++] = ib;
            BITMAP bm;
            GetObject(ib, sizeof bm, &bm);
            it->icon = ib;
            it->icon_w = bm.bmWidth;
            it->icon_h = bm.bmHeight < 0 ? -bm.bmHeight : bm.bmHeight;
        } else {
            DeleteObject(ib);
        }
    }
    return true;
}

int shm_invoke(ShellMenu* m, unsigned id, void* hwnd, int sx, int sy) {
    if (!m || id < SHM_FIRST || id > SHM_LAST) return SHELL_MENU_NONE;
    CMINVOKECOMMANDINFOEX ici;
    memset(&ici, 0, sizeof ici);
    ici.cbSize = sizeof ici;
    ici.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE | CMIC_MASK_ASYNCOK;
    if (GetKeyState(VK_CONTROL) < 0) ici.fMask |= CMIC_MASK_CONTROL_DOWN;
    if (GetKeyState(VK_SHIFT) < 0) ici.fMask |= CMIC_MASK_SHIFT_DOWN;
    ici.hwnd = (HWND)hwnd;
    ici.lpVerb = MAKEINTRESOURCEA(id - SHM_FIRST);
    ici.lpVerbW = MAKEINTRESOURCEW(id - SHM_FIRST);
    ici.nShow = SW_SHOWNORMAL;
    ici.ptInvoke.x = sx;
    ici.ptInvoke.y = sy;
    return SUCCEEDED(menu_invoke(m->cm, &ici))
               ? SHELL_MENU_INVOKED
               : SHELL_MENU_NONE;
}

// Show ONE submenu of the shell menu natively (fallback for owner-drawn
// entries whose text the shell keeps to itself).  Returns the picked id.
unsigned shm_track_native(ShellMenu* m, void* hsub, void* hwnd, int sx, int sy) {
    if (!m || !hsub) return 0;
    g_cm3 = m->cm3;
    g_cm2 = m->cm2;
    UINT cmd = (UINT)TrackPopupMenuEx((HMENU)hsub, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                      sx, sy, (HWND)hwnd, NULL);
    g_cm3 = NULL;
    g_cm2 = NULL;
    return cmd;
}

void shm_free(ShellMenu* m) {
    if (!m) return;
    for (int i = 0; i < m->icon_n; i++) if (m->icons[i]) DeleteObject(m->icons[i]);
    if (m->menu) DestroyMenu(m->menu);
    if (m->cm3) IContextMenu3_Release(m->cm3);
    if (m->cm2) IContextMenu2_Release(m->cm2);
    if (m->cm) IContextMenu_Release(m->cm);
    free(m);
}

// ---------------------------------------------------------------------
// 4. the shell-menu SERVICE - a background STA thread
// ---------------------------------------------------------------------
// Asking the shell for a context menu loads every registered extension
// (archivers, cloud clients, editors...): ~1.4 s cold, 50-400 ms warm.
// Doing that on the UI thread froze the window on every right-click, so
// it runs here instead.  The app's menu opens INSTANTLY with its own rows;
// the shell's rows stream in when this thread has them:
//   phase 1 - the top level        (ver 1: shows almost at once)
//   phase 2 - every submenu filled (ver 2: Send to, Open with, 7-Zip...)
// Invoking a command is sent back here too: the IContextMenu belongs to
// this thread's apartment.  Icons stay owned by the ShellMenu until the
// app releases the request (it never draws a released request's nodes).
#define SVC_NODES_MAX 1500
#define WM_SVC_REQ     (WM_APP + 40)
#define WM_SVC_INVOKE  (WM_APP + 41)
#define WM_SVC_RELEASE (WM_APP + 42)
#define WM_SVC_QUIT    (WM_APP + 43)

typedef struct {
    int gen;
    bool folder;
    bool extended;
    char** paths;       // malloc'd copies (freed by the worker)
    int n;
} SvcReq;

typedef struct {
    int gen;
    unsigned id;
    int sx, sy;
    char way[1024];     // the row's name path instead of an id
} SvcInvoke;

static HANDLE g_svc_thread = NULL;
static DWORD g_svc_tid = 0;
static HANDLE g_svc_ready = NULL;
static void* g_svc_hwnd = NULL;
static void (*g_svc_wake)(void) = NULL;
static CRITICAL_SECTION g_svc_cs;
static volatile LONG g_svc_gen = 0;         // newest request id
static volatile LONG g_svc_keep = 0;        // this one has a click waiting
static int g_svc_done_gen = 0;              // request the snapshot belongs to
static int g_svc_ver = 0;                   // 0 none, 1 top level, 2 complete
static bool g_svc_failed = false;
static ShmNode* g_svc_nodes = NULL;         // published snapshot
static int g_svc_n = 0;
static int g_svc_icon_px = 16;

// worker-side state
static ShellMenu* g_svc_menu = NULL;
static int g_svc_menu_gen = 0;
static volatile DWORD g_svc_busy = 0;       // tick its present job began, 0 = idle
static volatile LONG g_svc_inv = 0;         // that job is a command, not a menu
static bool svc_retired(void) { return g_svc_tid != GetCurrentThreadId(); }

static void svc_publish(int gen, ShmNode* nodes, int n, int ver, bool failed) {
    EnterCriticalSection(&g_svc_cs);
    if (gen == (int)g_svc_gen) {
        ShmNode* copy = NULL;
        if (n > 0) {
            copy = (ShmNode*)malloc(sizeof(ShmNode) * (size_t)n);
            if (copy) memcpy(copy, nodes, sizeof(ShmNode) * (size_t)n);
            else n = 0;
        }
        free(g_svc_nodes);
        g_svc_nodes = copy;
        g_svc_n = n;
        g_svc_ver = ver;
        g_svc_done_gen = gen;
        g_svc_failed = failed;
    }
    LeaveCriticalSection(&g_svc_cs);
    if (g_svc_wake) g_svc_wake();
}

// Append the items of one HMENU as children of `parent` (-1 = root).
static int svc_walk(ShmNode* nodes, int n, void* hm, int parent, int depth,
                    bool expand, int gen) {
    int cnt = shm_count(hm);
    int first = n;
    for (int i = 0; i < cnt && n < SVC_NODES_MAX; i++) {
        if (gen != (int)g_svc_gen) return n;          // superseded: stop
        ShmItem it;
        if (!shm_get(g_svc_menu, hm, i, &it, g_svc_icon_px)) continue;
        ShmNode* d = &nodes[n];
        memset(d, 0, sizeof *d);
        d->parent = parent;
        d->first = -1;
        d->kind = it.sep ? SHM_SEP : (it.sub ? SHM_SUB : SHM_ITEM);
        d->id = it.id;
        d->disabled = it.disabled;
        d->def = it.def;
        d->icon = it.icon;
        d->icon_w = it.icon_w;
        d->icon_h = it.icon_h;
        snprintf(d->text, sizeof d->text, "%s", it.text);
        snprintf(d->hint, sizeof d->hint, "%s", it.hint);
        snprintf(d->verb, sizeof d->verb, "%s", it.verb);
        d->hsub = it.sub;
        d->index = i;
        n++;
    }
    int last = n;
    if (parent >= 0) {
        nodes[parent].first = first;
        nodes[parent].count = last - first;
        nodes[parent].filled = true;
    }
    if (expand && depth < 5) {
        for (int k = first; k < last && n < SVC_NODES_MAX; k++) {
            if (gen != (int)g_svc_gen) return n;
            if (nodes[k].kind != SHM_SUB || !nodes[k].hsub) continue;
            shm_prepare_sub(g_svc_menu, nodes[k].hsub, nodes[k].index);
            n = svc_walk(nodes, n, nodes[k].hsub, k, depth + 1, true, gen);
        }
    }
    return n;
}

static void svc_handle_req(SvcReq* r) {
    if (g_svc_menu) { shm_free(g_svc_menu); g_svc_menu = NULL; }
    g_svc_menu_gen = r->gen;
    if (r->gen == (int)g_svc_gen || r->gen == (int)g_svc_keep) {
        ShellMenu* m = r->folder
                         ? shm_for_folder(g_svc_hwnd, r->paths[0], r->extended)
                         : shm_for_items(g_svc_hwnd, r->paths, r->n, r->extended);
        if (svc_retired()) {               // it took so long that another
            shm_free(m);                   // thread has the job by now
            goto done;
        }
        g_svc_menu = m;
        if (!g_svc_menu) {
            svc_publish(r->gen, NULL, 0, 2, true);
        } else {
            ShmNode* nodes = (ShmNode*)malloc(sizeof(ShmNode) * SVC_NODES_MAX);
            if (nodes) {
                int n = svc_walk(nodes, 0, shm_root(g_svc_menu), -1, 0, false,
                                 r->gen);
                svc_publish(r->gen, nodes, n, 1, false);
                // phase 2: fill every submenu, then republish (same order,
                // so phase-1 indices stay valid for the open panels)
                int top = n;
                for (int k = 0; k < top && n < SVC_NODES_MAX; k++) {
                    if (r->gen != (int)g_svc_gen) break;
                    if (nodes[k].kind != SHM_SUB || !nodes[k].hsub) continue;
                    shm_prepare_sub(g_svc_menu, nodes[k].hsub, nodes[k].index);
                    n = svc_walk(nodes, n, nodes[k].hsub, k, 1, true, r->gen);
                }
                if (r->gen == (int)g_svc_gen) svc_publish(r->gen, nodes, n, 2, false);
                free(nodes);
            } else {
                svc_publish(r->gen, NULL, 0, 2, true);
            }
        }
    }
done:
    for (int i = 0; i < r->n; i++) free(r->paths[i]);
    free(r->paths);
    free(r);
}

// The command id of the row "Menu\tSub\tRow" in the menu held now; 0 = none.
static unsigned svc_find(char* way) {
    void* hm = shm_root(g_svc_menu);
    for (char* s = way; s && hm;) {
        char* tab = strchr(s, '\t');
        if (tab) *tab++ = 0;
        void* next = NULL;
        int cnt = shm_count(hm);
        for (int i = 0; i < cnt && !next && !svc_retired(); i++) {
            ShmItem it;
            char tx[sizeof ((ShmNode*)0)->text];
            if (!shm_get(g_svc_menu, hm, i, &it, g_svc_icon_px) || it.sep) continue;
            snprintf(tx, sizeof tx, "%s", it.text);
            if (strcmp(tx, s) != 0) continue;
            if (!tab) { if (!it.sub && !it.disabled) return it.id; }
            else if (it.sub) { shm_prepare_sub(g_svc_menu, it.sub, i); next = it.sub; }
        }
        hm = next;
        s = tab;
    }
    return 0;
}

static DWORD WINAPI svc_main(LPVOID arg) {
    (void)arg;
    OleInitialize(NULL);
    MSG msg;
    PeekMessageW(&msg, NULL, WM_USER, WM_USER, PM_NOREMOVE);  // make the queue
    SetEvent(g_svc_ready);
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        // replaced by a new thread: only the windows a command opened here
        // are still looked after
        bool old = svc_retired();
        if (!old) { g_svc_busy = 0; g_svc_inv = 0; }
        if (msg.hwnd == NULL && !old) {
            if (msg.message == WM_SVC_QUIT) break;
            g_svc_inv = msg.message == WM_SVC_INVOKE;
            g_svc_busy = GetTickCount() | 1;
            if (msg.message == WM_SVC_REQ) {
                svc_handle_req((SvcReq*)msg.lParam);
                if (!svc_retired()) g_svc_busy = 0;
                continue;
            }
            if (msg.message == WM_SVC_INVOKE) {
                SvcInvoke* iv = (SvcInvoke*)msg.lParam;
                if (g_svc_menu && iv->gen == g_svc_menu_gen && iv->way[0] &&
                    !(iv->id = svc_find(iv->way)))
                    MessageBeep(MB_ICONWARNING);      // not offered for this one
                else if (g_svc_menu && iv->gen == g_svc_menu_gen)
                    shm_invoke(g_svc_menu, iv->id, g_svc_hwnd, iv->sx, iv->sy);
                free(iv);
                if (!svc_retired()) g_svc_busy = 0;
                if (g_svc_wake) g_svc_wake();
                continue;
            }
            if (msg.message == WM_SVC_RELEASE) {
                if (g_svc_menu && (int)msg.wParam == g_svc_menu_gen) {
                    shm_free(g_svc_menu);
                    g_svc_menu = NULL;
                }
                g_svc_busy = 0;
                continue;
            }
        }
        TranslateMessage(&msg);       // dialogs a verb opened on this thread
        DispatchMessageW(&msg);
    }
    if (g_svc_menu && !svc_retired()) { shm_free(g_svc_menu); g_svc_menu = NULL; }
    OleUninitialize();
    return 0;
}

bool shmsvc_start(void* hwnd, void (*wake)(void), int icon_px) {
    if (g_svc_thread) return true;
    g_svc_hwnd = hwnd;
    g_svc_wake = wake;
    g_svc_icon_px = icon_px > 0 ? icon_px : 16;
    InitializeCriticalSection(&g_svc_cs);
    g_svc_ready = CreateEventA(NULL, TRUE, FALSE, NULL);
    g_svc_thread = CreateThread(NULL, 0, svc_main, NULL, 0, &g_svc_tid);
    if (!g_svc_thread) return false;
    WaitForSingleObject(g_svc_ready, 3000);
    return true;
}

void shmsvc_stop(void) {
    if (!g_svc_thread) return;
    InterlockedIncrement(&g_svc_gen);           // any walk in flight stops
    PostThreadMessageW(g_svc_tid, WM_SVC_QUIT, 0, 0);
    if (WaitForSingleObject(g_svc_thread, 2000) != WAIT_OBJECT_0) {
        // a hung shell extension must never keep the app from closing
    }
    CloseHandle(g_svc_thread);
    g_svc_thread = NULL;
    if (g_svc_ready) { CloseHandle(g_svc_ready); g_svc_ready = NULL; }
    free(g_svc_nodes);
    g_svc_nodes = NULL;
    g_svc_n = 0;
}

// A shell add-on that never returns, or a command with its dialog still open,
// keeps the menu thread busy: a new thread takes over and the menus go on.
static void svc_heal(void) {
    static int left = 12;
    DWORD b = g_svc_busy;
    if (!b || left <= 0 || GetTickCount() - b < (g_svc_inv ? 1500u : 6000u)) return;
    left--;
    ResetEvent(g_svc_ready);
    DWORD tid = 0;
    HANDLE h = CreateThread(NULL, 0, svc_main, NULL, CREATE_SUSPENDED, &tid);
    if (!h) return;
    CloseHandle(g_svc_thread);
    g_svc_thread = h;
    g_svc_tid = tid;                       // from here on the old one is retired
    g_svc_menu = NULL;                     // (its menu stays with it)
    g_svc_menu_gen = 0;
    g_svc_busy = 0;
    g_svc_inv = 0;
    ResumeThread(h);
    WaitForSingleObject(g_svc_ready, 1000);
}

int shmsvc_request(char** paths, int n, bool folder, bool extended) {
    if (!g_svc_thread || !paths || n <= 0) return 0;
    svc_heal();
    SvcReq* r = (SvcReq*)calloc(1, sizeof *r);
    if (!r) return 0;
    r->paths = (char**)calloc((size_t)n, sizeof(char*));
    if (!r->paths) { free(r); return 0; }
    for (int i = 0; i < n; i++) {
        r->paths[r->n] = _strdup(paths[i]);
        if (r->paths[r->n]) r->n++;
    }
    r->folder = folder;
    r->extended = extended;
    r->gen = (int)InterlockedIncrement(&g_svc_gen);
    EnterCriticalSection(&g_svc_cs);
    g_svc_ver = 0;
    g_svc_failed = false;
    LeaveCriticalSection(&g_svc_cs);
    if (!PostThreadMessageW(g_svc_tid, WM_SVC_REQ, 0, (LPARAM)r)) {
        for (int i = 0; i < r->n; i++) free(r->paths[i]);
        free(r->paths);
        free(r);
        return 0;
    }
    return r->gen;
}

// Copy the snapshot for `gen` (caller frees *out).  Returns its version:
// 0 = not ready yet, 1 = top level only, 2 = complete; -1 = failed.
int shmsvc_snapshot(int gen, ShmNode** out, int* n) {
    if (out) *out = NULL;
    if (n) *n = 0;
    int ver = 0;
    EnterCriticalSection(&g_svc_cs);
    if (gen != 0 && gen == g_svc_done_gen && g_svc_ver > 0) {
        ver = g_svc_failed ? -1 : g_svc_ver;
        if (!g_svc_failed && g_svc_n > 0 && out) {
            *out = (ShmNode*)malloc(sizeof(ShmNode) * (size_t)g_svc_n);
            if (*out) {
                memcpy(*out, g_svc_nodes, sizeof(ShmNode) * (size_t)g_svc_n);
                if (n) *n = g_svc_n;
            }
        }
    }
    LeaveCriticalSection(&g_svc_cs);
    return ver;
}

int shmsvc_version(int gen) {
    int v = 0;
    EnterCriticalSection(&g_svc_cs);
    if (gen != 0 && gen == g_svc_done_gen) v = g_svc_failed ? -1 : g_svc_ver;
    LeaveCriticalSection(&g_svc_cs);
    return v;
}

static void svc_invoke(int gen, unsigned id, const char* way, int sx, int sy) {
    if (!g_svc_thread) return;
    SvcInvoke* iv = (SvcInvoke*)calloc(1, sizeof *iv);
    if (!iv) return;
    iv->gen = gen;
    iv->id = id;
    if (way) { snprintf(iv->way, sizeof iv->way, "%s", way); g_svc_keep = gen; }
    iv->sx = sx;
    iv->sy = sy;
    if (!PostThreadMessageW(g_svc_tid, WM_SVC_INVOKE, 0, (LPARAM)iv)) free(iv);
}

void shmsvc_invoke(int gen, unsigned id, int sx, int sy) { svc_invoke(gen, id, NULL, sx, sy); }
void shmsvc_invoke_named(int gen, const char* way, int sx, int sy) { svc_invoke(gen, 0, way, sx, sy); }

void shmsvc_hurry(bool on) {
    if (g_svc_thread)
        SetThreadPriority(g_svc_thread, on ? THREAD_PRIORITY_NORMAL : THREAD_PRIORITY_BELOW_NORMAL);
}

void shmsvc_release(int gen) {
    if (!g_svc_thread || gen == 0) return;
    PostThreadMessageW(g_svc_tid, WM_SVC_RELEASE, (WPARAM)gen, 0);
}

// ---------------------------------------------------------------------
// Quick access (Explorer style's navigation pane)
// ---------------------------------------------------------------------
typedef HRESULT (WINAPI *ItemFromNameFn)(PCWSTR, IBindCtx*, REFIID, void**);

int shell_quick_access(ShellQuick* out, int max, bool* gallery) {
    static const GUID iid_item  = {0x43826d1e, 0xe718, 0x42ee, {0xbc, 0x55, 0xa1, 0xe2, 0x61, 0xc3, 0x7b, 0xfe}};
    static const GUID iid_item2 = {0x7e9fb0d3, 0x919f, 0x4307, {0xab, 0x2e, 0x9b, 0x18, 0x60, 0x31, 0x0c, 0x93}};
    static const GUID iid_enum  = {0x70629033, 0xe363, 0x4a28, {0xa5, 0x67, 0x0d, 0xb7, 0x80, 0x06, 0xe6, 0xd7}};
    static const GUID bhid_enum = {0x94f60519, 0x2850, 0x4924, {0xaa, 0x5a, 0xd1, 0x5e, 0x84, 0x86, 0x80, 0x39}};
    // System.Home.IsPinned
    static const PROPERTYKEY pinned = {{0x30C8EEF4, 0xA832, 0x41E2, {0xAB, 0x32, 0xE3, 0xC3, 0xCA, 0x28, 0xFD, 0x29}}, 4};
    int n = 0;
    if (gallery) *gallery = false;
    ItemFromNameFn from_name = (ItemFromNameFn)(void*)GetProcAddress(
        GetModuleHandleA("shell32.dll"), "SHCreateItemFromParsingName");
    if (!from_name || !out) return 0;
    IShellItem* it = NULL;
    if (gallery && SUCCEEDED(from_name(L"::{e88865ea-0e1c-4e20-9aa6-edcd0212c87c}",
                                       NULL, &iid_item, (void**)&it)) && it) {
        *gallery = true;
        IShellItem_Release(it);
    }
    it = NULL;
    if (FAILED(from_name(L"shell:::{679f85cb-0220-4080-b29b-5540cc05aab6}", NULL,
                         &iid_item, (void**)&it)) || !it)
        return 0;
    IEnumShellItems* en = NULL;
    if (SUCCEEDED(IShellItem_BindToHandler(it, NULL, &bhid_enum, &iid_enum,
                                           (void**)&en)) && en) {
        IShellItem* k = NULL;
        while (n < max && IEnumShellItems_Next(en, 1, &k, NULL) == S_OK && k) {
            SFGAOF at = 0;
            IShellItem_GetAttributes(k, SFGAO_FOLDER | SFGAO_STREAM, &at);
            wchar_t *nm = NULL, *pt = NULL;
            if ((at & SFGAO_FOLDER) && !(at & SFGAO_STREAM) &&   // (no .zip)
                SUCCEEDED(IShellItem_GetDisplayName(k, SIGDN_NORMALDISPLAY, &nm)) &&
                SUCCEEDED(IShellItem_GetDisplayName(k, SIGDN_DESKTOPABSOLUTEPARSING, &pt))) {
                ShellQuick* q = &out[n];
                memset(q, 0, sizeof *q);
                bool ok = WideCharToMultiByte(CP_ACP, 0, nm, -1, q->label,
                                              sizeof q->label, NULL, NULL) > 0 &&
                          WideCharToMultiByte(CP_ACP, 0, pt, -1, q->path,
                                              sizeof q->path, NULL, NULL) > 0;
                if (_stricmp(q->path, "::{20D04FE0-3AEA-1069-A2D8-08002B30309D}") == 0)
                    strcpy(q->path, "This PC");
                else if (q->path[0] == ':') ok = false;     // no real folder
                IShellItem2* k2 = NULL;
                if (ok && SUCCEEDED(IShellItem_QueryInterface(k, &iid_item2, (void**)&k2)) && k2) {
                    BOOL b = FALSE;
                    if (SUCCEEDED(IShellItem2_GetBool(k2, &pinned, &b))) q->pinned = b != FALSE;
                    IShellItem2_Release(k2);
                }
                if (ok) n++;
            }
            CoTaskMemFree(nm);
            CoTaskMemFree(pt);
            IShellItem_Release(k);
            k = NULL;
        }
        IEnumShellItems_Release(en);
    }
    IShellItem_Release(it);
    return n;
}

// Runs a named verb of a shell item, as a click in Explorer's menu would.
static bool item_verb(IShellItem* it, const char* verb) {
    static const GUID bhid_ui = {0x3981e225, 0xf559, 0x11d3, {0x8e, 0x3a, 0x00, 0xc0, 0x4f, 0x68, 0x37, 0xd5}};
    IContextMenu* cm = NULL;
    bool ok = false;
    if (FAILED(IShellItem_BindToHandler(it, NULL, &bhid_ui, &IID_IContextMenu, (void**)&cm)) || !cm)
        return false;
    HMENU m = CreatePopupMenu();
    if (m && SUCCEEDED(IContextMenu_QueryContextMenu(cm, m, 0, 1, 0x7fff, CMF_NORMAL))) {
        CMINVOKECOMMANDINFO ci;
        memset(&ci, 0, sizeof ci);
        ci.cbSize = sizeof ci;
        ci.fMask = CMIC_MASK_FLAG_NO_UI;
        ci.lpVerb = verb;
        ci.nShow = SW_SHOWNORMAL;
        ok = SUCCEEDED(IContextMenu_InvokeCommand(cm, &ci));
    }
    if (m) DestroyMenu(m);
    IContextMenu_Release(cm);
    return ok;
}
bool shell_quick_pin(const char* path, bool pin) {
    static const GUID iid_item = {0x43826d1e, 0xe718, 0x42ee, {0xbc, 0x55, 0xa1, 0xe2, 0x61, 0xc3, 0x7b, 0xfe}};
    static const GUID iid_enum = {0x70629033, 0xe363, 0x4a28, {0xa5, 0x67, 0x0d, 0xb7, 0x80, 0x06, 0xe6, 0xd7}};
    static const GUID bhid_enum = {0x94f60519, 0x2850, 0x4924, {0xaa, 0x5a, 0xd1, 0x5e, 0x84, 0x86, 0x80, 0x39}};
    ItemFromNameFn from_name = (ItemFromNameFn)(void*)GetProcAddress(
        GetModuleHandleA("shell32.dll"), "SHCreateItemFromParsingName");
    wchar_t w[1024];
    IShellItem* it = NULL;
    bool ok = false;
    if (!from_name || !MultiByteToWideChar(CP_ACP, 0, path, -1, w, 1024)) return false;
    if (FAILED(from_name(pin ? w : L"shell:::{679f85cb-0220-4080-b29b-5540cc05aab6}", NULL,
                         &iid_item, (void**)&it)) || !it)
        return false;
    IEnumShellItems* en = NULL;
    if (pin) {
        ok = item_verb(it, "pintohome");
    } else if (SUCCEEDED(IShellItem_BindToHandler(it, NULL, &bhid_enum, &iid_enum,
                                                  (void**)&en)) && en) {
        IShellItem* k = NULL;                // the entry INSIDE Quick access
        while (!ok && IEnumShellItems_Next(en, 1, &k, NULL) == S_OK && k) {
            wchar_t* pt = NULL;
            if (SUCCEEDED(IShellItem_GetDisplayName(k, SIGDN_DESKTOPABSOLUTEPARSING, &pt)) &&
                lstrcmpiW(pt, w) == 0)
                ok = item_verb(k, "unpinfromhome");
            CoTaskMemFree(pt);
            IShellItem_Release(k);
            k = NULL;
        }
        IEnumShellItems_Release(en);
    }
    IShellItem_Release(it);
    return ok;
}


// ---------------------------------------------------------------------
// Document preview: the file type's IPreviewHandler in a child window
// ---------------------------------------------------------------------
// Looked up exactly like Explorer: .ext\shellex\{IPreviewHandler}, then
// the ProgID's, then SystemFileAssociations.  The handler is started out
// of process first (prevhost.exe, as Explorer does), so a crashing
// third-party handler can never take NovaFile down; in process only if
// it has no surrogate.
static const IID kIID_PreviewHandler =
    {0x8895b1c6, 0xb41f, 0x4c1c, {0xa5, 0x62, 0x0d, 0x56, 0x42, 0x50, 0x83, 0x6f}};
static const IID kIID_InitFile =
    {0xb7d14566, 0x0509, 0x4cce, {0xa7, 0x1f, 0x0a, 0x55, 0x42, 0x33, 0xbd, 0x9b}};
static const IID kIID_InitStream =
    {0xb824b49d, 0x22ac, 0x4161, {0xac, 0x8a, 0x99, 0x16, 0xe8, 0xfa, 0x3f, 0x7f}};
static const IID kIID_InitItem =
    {0x7f73be3f, 0xfb79, 0x493c, {0xa6, 0xc7, 0x7e, 0xe1, 0x4e, 0x24, 0x58, 0x41}};
static const IID kIID_ShellItem =
    {0x43826d1e, 0xe718, 0x42ee, {0xbc, 0x55, 0xa1, 0xe2, 0x61, 0xc3, 0x7b, 0xfe}};
#define PV_KEY L"\\shellex\\{8895b1c6-b41f-4c1c-a562-0d564250836f}"

static bool pv_reg_str(const wchar_t* sub, wchar_t* out, DWORD cap_bytes) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, sub, 0, KEY_READ, &k) != ERROR_SUCCESS)
        return false;
    DWORD type = 0, n = cap_bytes - sizeof(wchar_t);
    LONG r = RegQueryValueExW(k, NULL, NULL, &type, (BYTE*)out, &n);
    RegCloseKey(k);
    if (r != ERROR_SUCCESS || type != REG_SZ) return false;
    out[n / sizeof(wchar_t)] = 0;
    return out[0] != 0;
}

static bool pv_clsid(const char* path, CLSID* out) {
    const char* dot = path ? strrchr(path, '.') : NULL;
    if (!dot || strchr(dot, '\\') || strlen(dot) > 16) return false;
    wchar_t ext[24], key[160], val[96];
    if (!to_wide(dot, ext, 24)) return false;
    _snwprintf(key, 160, L"%s" PV_KEY, ext);
    bool got = pv_reg_str(key, val, sizeof(val));
    if (!got && pv_reg_str(ext, val, sizeof(val)) && wcslen(val) < 100) {
        _snwprintf(key, 160, L"%s" PV_KEY, val);          // the ProgID's
        got = pv_reg_str(key, val, sizeof(val));
    }
    if (!got) {
        _snwprintf(key, 160, L"SystemFileAssociations\\%s" PV_KEY, ext);
        got = pv_reg_str(key, val, sizeof(val));
    }
    return got && SUCCEEDED(CLSIDFromString(val, out));
}

bool shell_preview_has(const char* path) {
    CLSID c;
    return pv_clsid(path, &c);
}

static bool pv_init(IPreviewHandler* ph, const wchar_t* wp) {
    // Give it the file: by path, else as a stream, else as a shell item.
    bool init = false;
    IUnknown* in = NULL;
    if (SUCCEEDED(IPreviewHandler_QueryInterface(ph, &kIID_InitFile, (void**)&in))) {
        init = SUCCEEDED(((IInitializeWithFile*)in)->lpVtbl->Initialize(
            (IInitializeWithFile*)in, wp, STGM_READ));
        in->lpVtbl->Release(in);
    }
    if (!init &&
        SUCCEEDED(IPreviewHandler_QueryInterface(ph, &kIID_InitStream, (void**)&in))) {
        typedef HRESULT (WINAPI* StreamFn)(LPCWSTR, DWORD, DWORD, BOOL,
                                           IStream*, IStream**);
        HMODULE sl = LoadLibraryA("shlwapi.dll");
        StreamFn mk = sl ? (StreamFn)(void*)GetProcAddress(sl, "SHCreateStreamOnFileEx") : NULL;
        IStream* st = NULL;
        if (mk && SUCCEEDED(mk(wp, STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE,
                               NULL, &st))) {
            init = SUCCEEDED(((IInitializeWithStream*)in)->lpVtbl->Initialize(
                (IInitializeWithStream*)in, st, STGM_READ));
            st->lpVtbl->Release(st);
        }
        in->lpVtbl->Release(in);
    }
    if (!init &&
        SUCCEEDED(IPreviewHandler_QueryInterface(ph, &kIID_InitItem, (void**)&in))) {
        typedef HRESULT (WINAPI* ItemFn)(PCWSTR, IBindCtx*, REFIID, void**);
        ItemFn mk = (ItemFn)(void*)GetProcAddress(GetModuleHandleA("shell32.dll"),
                                                  "SHCreateItemFromParsingName");
        IShellItem* it = NULL;
        if (mk && SUCCEEDED(mk(wp, NULL, &kIID_ShellItem, (void**)&it))) {
            init = SUCCEEDED(((IInitializeWithItem*)in)->lpVtbl->Initialize(
                (IInitializeWithItem*)in, it, STGM_READ));
            it->lpVtbl->Release(it);
        }
        in->lpVtbl->Release(in);
    }
    return init;
}

// ---------------------------------------------------------------------
// Document page images: the preview handler renders OFF SCREEN, the
// first page is captured as a picture
// ---------------------------------------------------------------------
// A live handler window is slow to appear (0.5 - 1 s) and brings the
// handler's own toolbars, zoom bar and pop-ups, with the page cut off.
// Instead worker threads each own a hidden window far off every monitor
// (tall, so a fit-to-width page is fully inside it), render a document
// there, capture it with PrintWindow and crop the first page out of the
// handler's frame.  The app keeps the picture (memory + disk), so every
// later look is instant, and it queues the documents in view ahead of
// time.  Handlers stay loaded and are re-used (Unload + Initialize, as
// Explorer does).  The hovered file always goes first: background work
// in progress is dropped for it and done again later.
#define DI_W 900                   // capture window (client px): a whole
#define DI_H 1500                  // A4 page at 100% fits, sides too
#define DI_QMAX 32
#define DI_RMAX 32
#define DI_WARM 3
#define DI_WORKERS 1               // handlers share ONE host process: more
                                   // workers only queue up inside it (measured)

typedef struct {
    char path[1024];
    unsigned char* bits;           // result: top-down BGRA (NULL = failed)
    int w, h;
    int now;                       // queue: 1 = the hovered file
} DiItem;

static CRITICAL_SECTION g_di_cs;
static INIT_ONCE g_di_once = INIT_ONCE_STATIC_INIT;
static HANDLE g_di_wake = NULL;    // manual-reset: "the queue has work"
static DiItem g_di_q[DI_QMAX];     // jobs, hovered first
static int g_di_qn = 0;
static DiItem g_di_r[DI_RMAX];     // finished, waiting for the app
static int g_di_rn = 0;
static char g_di_busy[DI_WORKERS][1024];   // being rendered now
static void (*g_di_wakefn)(void) = NULL;
static volatile LONG g_di_quit = 0;    // app exit: release and stop
static HANDLE g_di_gone = NULL;        // set when the worker let go
#define DI_IDLE_MS 15000               // idle this long: handlers released

static bool di_white(const unsigned char* p) {     // page paper, not the desk
    return p[0] >= 248 && p[1] >= 248 && p[2] >= 248;
}

static bool di_near(const unsigned char* a, const unsigned char* b) {
    return abs(a[0] - b[0]) + abs(a[1] - b[1]) + abs(a[2] - b[2]) < 12;
}
// A row of nothing but desk, from the paper's left edge on.
static bool di_desk_row(const unsigned char* p, int n, const unsigned char* desk) {
    int k = 0;
    for (int x = 0; x < n; x++, p += 4) {
        bool on = di_near(p, desk);
        if (!on && x > 2 && x < 8) return false;   // (corners may be round)
        k += on;
    }
    return k * 10 >= n * 9;
}

// A page that is nearly all photo has no white columns: take what lies
// between the desk left and right of the middle, up to the desk above and
// below.
static bool di_photo_page(const unsigned char* px, int W, int H, RECT* r) {
    int l = W, q = -1, y0 = H / 2, y1 = H / 2;
    const unsigned char* desk = px + ((size_t)(H / 2) * W + 1) * 4;
    if (di_white(desk)) return false;
    for (int i = 1; i < 4; i++) {
        const unsigned char* row = px + (size_t)(H * i / 4) * W * 4;
        int a = 1, b = W - 2;
        while (a < b && di_near(row + a * 4, desk)) a++;
        while (b > a && di_near(row + b * 4, desk)) b--;
        if (a < l) l = a;
        if (b > q) q = b;
    }
    int w = q - l + 1;
    if (w < W * 2 / 3) return false;
    while (y0 >= 0 && !di_desk_row(px + ((size_t)y0 * W + l) * 4, w, desk)) y0--;
    while (y1 < H && !di_desk_row(px + ((size_t)y1 * W + l) * 4, w, desk)) y1++;
    if (y0 < 0 || y1 >= H || y1 - y0 < W / 3) return false;
    if (y1 > y0 + w * 1414 / 1000) y1 = y0 + w * 1414 / 1000;
    *r = (RECT){l, y0 + 1, q + 1, y1};
    return true;
}

// A column of one colour from top to bottom: desk, a border.
static bool di_flat_col(const unsigned char* px, int W, int H, int x) {
    int n = 0;
    for (int y = 0; y < H; y += 2)
        n += di_near(px + ((size_t)y * W + x) * 4, px + ((size_t)(H / 2) * W + x) * 4);
    return n * 2 * 10 >= H * 9;
}

// Find the FIRST PAGE in the capture.
//  1) columns: the page is the widest band of columns that are white in
//     at least a quarter of all rows (pictures, tables and dark headings
//     inside the page leave that easily; the grey desk has none);
//  2) rows: a page row has white paper in its left AND right margin, so
//     a dark banner or a photo in the middle never cuts the page; the
//     longest run of such rows is the page (a white toolbar is short and
//     cut off from it by the desk);
//  3) a run longer than one A4 page (a handler that shows the text as one
//     endless sheet) keeps one page.
static bool di_page_rect(const unsigned char* px, int W, int H, RECT* r) {
    int bl = -1, br = -2, run0 = -1;
    for (int x = 0; x <= W; x++) {
        bool on = false;
        if (x < W) {
            int n = 0;
            for (int y = 0; y < H; y += 2) n += di_white(px + ((size_t)y * W + x) * 4);
            on = n * 2 * 4 >= H;
        }
        if (on && run0 < 0) run0 = x;
        if (!on && run0 >= 0) {
            if (x - 1 - run0 > br - bl) { bl = run0; br = x - 1; }
            run0 = -1;
        }
    }
    if (br - bl < W / 2 && di_photo_page(px, W, H, r)) return true;
    if (br - bl < 60) return false;
    // (a tinted side of the first page is page too)
    while (bl > 0 && !di_flat_col(px, W, H, bl - 1)) bl--;
    while (br < W - 1 && !di_flat_col(px, W, H, br + 1)) br++;
    int pw = br - bl + 1;
    int m = pw / 40 + 2;                   // sample just inside each margin
    int top = -1, bot = -2;
    run0 = -1;
    for (int y = 0; y <= H; y++) {
        bool on = false;
        if (y < H) {
            const unsigned char* row = px + (size_t)y * W * 4;
            int okl = 0, okr = 0;
            for (int k = 0; k < 3; k++) {
                okl += di_white(row + (bl + m + k * 2) * 4);
                okr += di_white(row + (br - m - k * 2) * 4);
            }
            on = okl >= 2 && okr >= 2;
        }
        if (on && run0 < 0) run0 = y;
        if (!on && run0 >= 0) {
            if (y - 1 - run0 > bot - top) { top = run0; bot = y - 1; }
            run0 = -1;
        }
    }
    if (bot - top < 60) return di_photo_page(px, W, H, r);
    // 2b) a coloured band or a table up to the paper's edge ended the run
    //     too early: go on, up and down, to where the desk really begins
    int a4 = pw * 1414 / 1000, t0 = top, b0 = bot, out = bl >= 2 ? bl - 2 : br + 2 < W ? br + 2 : -1;
    const unsigned char* desk = out < 0 ? NULL : px + ((size_t)((top + bot) / 2) * W + out) * 4;
    for (int d = -1; desk && !di_white(desk) && d < 2; d += 2) {
        int y = d < 0 ? top : bot;
        while (y >= 0 && y < H && !di_desk_row(px + ((size_t)y * W + bl) * 4, pw, desk)) y += d;
        if (y < 0 || y >= H) continue;       // none: the run was right
        if (d > 0) { bot = y - 1; continue; }
        top = y + 1;
        // a whole page above this one (tinted paper: it made no run)?
        for (;;) {
            while (y >= 0 && di_desk_row(px + ((size_t)y * W + bl) * 4, pw, desk)) y--;
            int e = y;
            while (y >= 0 && !di_desk_row(px + ((size_t)y * W + bl) * 4, pw, desk)) y--;
            if (y < 0 || e - y < W / 3) break;      // the toolbar
            top = y + 1;
            bot = e;
        }
    }
    // trim edge columns that are not clean paper (a scroll bar, a shadow)
    for (int k = 0; k < 16 && br - bl > 60; k++) {
        int nl = 0, nr = 0, c = 0;
        for (int y = t0; y <= b0; y += 2, c++) {
            nl += di_white(px + ((size_t)y * W + bl) * 4);
            nr += di_white(px + ((size_t)y * W + br) * 4);
        }
        bool cl = nl * 100 >= c * 99, cr = nr * 100 >= c * 99;
        if (cl && cr) break;
        if (!cl) bl++;
        if (!cr) br--;
    }
    if (bot - top + 1 > a4) bot = top + a4 - 1;
    r->left = bl; r->top = top; r->right = br + 1; r->bottom = bot + 1;
    return true;
}

// The page has something on it (text, a picture): not just blank white.
static bool di_has_ink(const unsigned char* px, int W, const RECT* r) {
    int ink = 0;
    for (int y = r->top; y < r->bottom; y += 3) {
        const unsigned char* row = px + (size_t)y * W * 4;
        for (int x = r->left; x < r->right; x += 3)
            if (row[x * 4] < 200 || row[x * 4 + 1] < 200 || row[x * 4 + 2] < 200)
                if (++ink > 12) return true;
    }
    return false;
}

static void di_pump(void) {
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

static LRESULT CALLBACK di_wndproc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        FillRect(dc, &ps.rcPaint, (HBRUSH)GetStockObject(GRAY_BRUSH));
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(h, m, w, l);
}

typedef struct { CLSID clsid; IPreviewHandler* ph; DWORD used; } DiWarm;

// Drop the job being rendered?  Yes when a hovered file waits: the
// mouse moved on, or it is background work (asked again later).
static bool di_should_abort(int me) {
    bool a;
    EnterCriticalSection(&g_di_cs);
    (void)me;
    a = g_di_quit != 0;                // closing: drop it
    for (int i = 0; i < g_di_qn && !a; i++) a = g_di_q[i].now != 0;
    LeaveCriticalSection(&g_di_cs);
    return a;
}

static DWORD WINAPI di_thread(LPVOID arg) {
    int me = (int)(INT_PTR)arg;
    OleInitialize(NULL);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    WNDCLASSW wc;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = di_wndproc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"NovaDocPage";
    RegisterClassW(&wc);                   // (the 2nd / 3rd call just fails)
    // far beyond every monitor, never activated, not on the taskbar
    RECT wr = {0, 0, DI_W, DI_H};
    AdjustWindowRectEx(&wr, WS_POPUP, FALSE, WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE);
    HWND top = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName,
                               L"", WS_POPUP, -32000, -32000, wr.right - wr.left,
                               wr.bottom - wr.top, NULL, NULL, wc.hInstance, NULL);
    HWND host = top ? CreateWindowExW(WS_EX_NOPARENTNOTIFY, L"STATIC", NULL,
                                      WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                                      0, 0, DI_W, DI_H, top, NULL, wc.hInstance, NULL)
                    : NULL;
    if (top) ShowWindow(top, SW_SHOWNOACTIVATE);
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = DI_W;
    bi.bmiHeader.biHeight = -DI_H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    HDC sdc = GetDC(NULL);
    HDC mdc = CreateCompatibleDC(sdc);
    void* cap = NULL;
    HBITMAP dib = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &cap, NULL, 0);
    ReleaseDC(NULL, sdc);
    if (dib) SelectObject(mdc, dib);
    unsigned char* prev = (unsigned char*)malloc((size_t)DI_W * DI_H * 4);
    DiWarm warm[DI_WARM];
    memset(warm, 0, sizeof warm);
    IPreviewHandler* loaded = NULL;    // has a file right now

    for (;;) {
        DiItem job;
        bool got = false;
        EnterCriticalSection(&g_di_cs);
        if (g_di_quit) g_di_qn = 0;        // closing: no more work
        // the hovered file first, then the background jobs in order
        int at = g_di_qn > 0 ? 0 : -1;
        for (int i = 0; i < g_di_qn; i++)
            if (g_di_q[i].now) { at = i; break; }
        if (at >= 0) {
            job = g_di_q[at];
            memmove(g_di_q + at, g_di_q + at + 1,
                    (size_t)(g_di_qn - at - 1) * sizeof(DiItem));
            g_di_qn--;
            snprintf(g_di_busy[me], sizeof g_di_busy[me], "%s", job.path);
            got = true;
        } else {
            ResetEvent(g_di_wake);
        }
        LeaveCriticalSection(&g_di_cs);
        if (!got) {
            if (loaded) {                  // idle: let go of the file
                IPreviewHandler_Unload(loaded);
                loaded = NULL;
            }
            // Idle a while (or the app is closing): release the handlers
            // too.  A handler lives in ANOTHER program (prevhost / WPS /
            // Office, often 300-500 MB) that stays running as long as we
            // hold it - even after NovaFile itself is gone.
            for (int i = 0; i < DI_WARM; i++)
                if (warm[i].ph && (g_di_quit ||
                                   GetTickCount() - warm[i].used > DI_IDLE_MS)) {
                    IPreviewHandler_Release(warm[i].ph);
                    warm[i].ph = NULL;
                }
            if (g_di_quit) break;
            MsgWaitForMultipleObjects(1, &g_di_wake, FALSE, 1000, QS_ALLINPUT);
            di_pump();
            continue;
        }
        job.bits = NULL;
        job.w = job.h = 0;
        bool aborted = false;              // not drawn, not failed either
        CLSID clsid;
        wchar_t wp[1024];
        IPreviewHandler* ph = NULL;
        if (host && dib && prev && pv_clsid(job.path, &clsid) &&
            to_wide(job.path, wp, 1024)) {
            int k = -1, old = 0;
            for (int i = 0; i < DI_WARM; i++) {
                if (warm[i].ph && IsEqualCLSID(&warm[i].clsid, &clsid)) k = i;
                if (warm[i].used < warm[old].used) old = i;
            }
            if (k < 0) {                   // start it (once per type)
                if (warm[old].ph) {
                    if (loaded == warm[old].ph) {
                        IPreviewHandler_Unload(loaded);
                        loaded = NULL;
                    }
                    IPreviewHandler_Release(warm[old].ph);
                    warm[old].ph = NULL;
                }
                if (SUCCEEDED(CoCreateInstance(&clsid, NULL, CLSCTX_LOCAL_SERVER,
                                               &kIID_PreviewHandler, (void**)&ph)) ||
                    SUCCEEDED(CoCreateInstance(&clsid, NULL, CLSCTX_INPROC_SERVER,
                                               &kIID_PreviewHandler, (void**)&ph))) {
                    warm[old].clsid = clsid;
                    warm[old].ph = ph;
                    k = old;
                }
            }
            if (k >= 0) {
                ph = warm[k].ph;
                warm[k].used = GetTickCount();
                if (loaded) {
                    IPreviewHandler_Unload(loaded);
                    loaded = NULL;
                }
                bool ok = !di_should_abort(me) && pv_init(ph, wp);
                if (ok) {
                    RECT rc = {0, 0, DI_W, DI_H};
                    IPreviewHandler_SetWindow(ph, host, &rc);
                    ok = SUCCEEDED(IPreviewHandler_DoPreview(ph));
                    loaded = ph;
                }
                // wait for the page to be drawn and to settle: two
                // captures in a row with the same page (only the page is
                // compared - the handler's own pop-ups may still animate)
                DWORD t0 = GetTickCount();
                RECT pr, last;
                memset(&pr, 0, sizeof pr);
                memset(&last, 0, sizeof last);
                bool have = false;
                while (ok && GetTickCount() - t0 < 6000) {
                    di_pump();
                    Sleep(10);
                    di_pump();
                    if (!PrintWindow(top, mdc, 2 /* PW_RENDERFULLCONTENT */)) break;
                    GdiFlush();
                    RECT r;
                    bool page = di_page_rect((unsigned char*)cap, DI_W, DI_H, &r) &&
                                di_has_ink((unsigned char*)cap, DI_W, &r);
                    if (page && GetTickCount() - t0 < 1500) {
                        RECT in = r;       // only the handler's own tip over
                        in.top += 50;      // blank paper: not drawn yet
                        page = di_has_ink((unsigned char*)cap, DI_W, &in);
                    }
                    bool same = page && EqualRect(&r, &last);
                    for (int y = r.top; same && y < r.bottom; y++) {
                        size_t o = ((size_t)y * DI_W + r.left) * 4;
                        same = memcmp(prev + o, (unsigned char*)cap + o,
                                      (size_t)(r.right - r.left) * 4) == 0;
                    }
                    memcpy(prev, cap, (size_t)DI_W * DI_H * 4);
                    last = page ? r : (RECT){0, 0, 0, 0};
                    if (same) { pr = r; have = true; break; }
                    if (di_should_abort(me)) { aborted = true; break; }
                }
                if (ok && !have && !aborted) aborted = di_should_abort(me);
                if (have) {
                    int cw = pr.right - pr.left, ch = pr.bottom - pr.top;
                    unsigned char* out = (unsigned char*)malloc((size_t)cw * ch * 4);
                    if (out) {
                        for (int y = 0; y < ch; y++)
                            memcpy(out + (size_t)y * cw * 4,
                                   (unsigned char*)cap + ((size_t)(pr.top + y) * DI_W + pr.left) * 4,
                                   (size_t)cw * 4);
                        for (size_t i = 0; i < (size_t)cw * ch; i++) out[i * 4 + 3] = 255;
                        job.bits = out;
                        job.w = cw;
                        job.h = ch;
                    }
                }
            }
        }
        EnterCriticalSection(&g_di_cs);
        g_di_busy[me][0] = '\0';
        if (aborted && g_di_qn < DI_QMAX) {   // later, behind the rest
            job.now = 0;
            g_di_q[g_di_qn++] = job;
        } else if (!aborted) {
            if (g_di_rn == DI_RMAX) {      // the app is not collecting
                free(g_di_r[0].bits);
                memmove(g_di_r, g_di_r + 1, (DI_RMAX - 1) * sizeof(DiItem));
                g_di_rn--;
            }
            g_di_r[g_di_rn++] = job;
        }
        SetEvent(g_di_wake);               // a waiting job may be ours now
        LeaveCriticalSection(&g_di_cs);
        if (!aborted && g_di_wakefn) g_di_wakefn();
    }
    if (top) DestroyWindow(top);
    OleUninitialize();
    SetEvent(g_di_gone);
    return 0;
}

static BOOL CALLBACK di_init(PINIT_ONCE o, PVOID a, PVOID* c) {
    (void)o; (void)a; (void)c;
    InitializeCriticalSection(&g_di_cs);
    g_di_wake = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_di_gone = CreateEventW(NULL, TRUE, FALSE, NULL);
    for (int i = 0; g_di_wake && i < DI_WORKERS; i++) {
        HANDLE th = CreateThread(NULL, 0, di_thread, (LPVOID)(INT_PTR)i, 0, NULL);
        if (th) CloseHandle(th);
    }
    return TRUE;
}

bool shell_docimg_request(const char* path, bool now, void (*wake)(void)) {
    CLSID c;
    if (!path || !path[0] || strlen(path) >= 1024 || !pv_clsid(path, &c))
        return false;
    InitOnceExecuteOnce(&g_di_once, di_init, NULL, NULL);
    if (!g_di_wake) return false;
    g_di_wakefn = wake;
    EnterCriticalSection(&g_di_cs);
    bool dup = false;
    for (int i = 0; i < DI_WORKERS && !dup; i++)
        dup = _stricmp(g_di_busy[i], path) == 0;
    for (int i = 0; i < g_di_rn && !dup; i++)
        dup = _stricmp(g_di_r[i].path, path) == 0;
    int at = -1;
    for (int i = 0; i < g_di_qn; i++)
        if (_stricmp(g_di_q[i].path, path) == 0) at = i;
    if (!dup && !(at == 0 && (g_di_q[0].now || !now))) {
        DiItem it;
        memset(&it, 0, sizeof it);
        snprintf(it.path, sizeof it.path, "%s", path);
        it.now = now ? 1 : 0;
        if (now) {
            // the hovered file goes first; an older hovered request is
            // stale now (the mouse moved on): it becomes background work
            for (int i = 0; i < g_di_qn; i++) g_di_q[i].now = 0;
            if (at >= 0) {
                memmove(g_di_q + 1, g_di_q, (size_t)at * sizeof(DiItem));
            } else {
                if (g_di_qn == DI_QMAX) g_di_qn--;
                memmove(g_di_q + 1, g_di_q, (size_t)g_di_qn * sizeof(DiItem));
                g_di_qn++;
            }
            g_di_q[0] = it;
        } else if (at < 0 && g_di_qn < DI_QMAX) {
            g_di_q[g_di_qn++] = it;
        }
        SetEvent(g_di_wake);
    }
    LeaveCriticalSection(&g_di_cs);
    return true;
}

bool shell_docimg_take(char* path, int cap, unsigned char** bits, int* w,
                       int* h) {
    if (!g_di_wake) return false;
    bool got = false;
    EnterCriticalSection(&g_di_cs);
    if (g_di_rn > 0) {
        snprintf(path, (size_t)cap, "%s", g_di_r[0].path);
        *bits = g_di_r[0].bits;
        *w = g_di_r[0].w;
        *h = g_di_r[0].h;
        memmove(g_di_r, g_di_r + 1, (size_t)(g_di_rn - 1) * sizeof(DiItem));
        g_di_rn--;
        got = true;
    }
    LeaveCriticalSection(&g_di_cs);
    return got;
}

void shell_docimg_drop_queue(void) {
    if (!g_di_wake) return;
    EnterCriticalSection(&g_di_cs);
    g_di_qn = 0;
    LeaveCriticalSection(&g_di_cs);
}

// App exit: the worker releases every handler so their programs can quit
// with us (a render in progress may take its time: wait at most 0.5 s).
void shell_docimg_shutdown(void) {
    if (!g_di_wake || !g_di_gone) return;
    shell_docimg_drop_queue();
    InterlockedExchange(&g_di_quit, 1);
    SetEvent(g_di_wake);
    WaitForSingleObject(g_di_gone, 500);
}

// ---------------------------------------------------------------------
// The computers Windows finds on the network ("\\NAME").  Slow (seconds):
// call it on a worker thread with COM ready.
// ---------------------------------------------------------------------
int shell_net_computers(char (*out)[300], int max) {
    PIDLIST_ABSOLUTE net = NULL;
    IShellFolder* desk = NULL;
    IShellFolder* f = NULL;
    IEnumIDList* en = NULL;
    int n = 0;
    if (FAILED(SHParseDisplayName(L"::{F02C1A0D-BE21-4350-88B0-7367FC96EF3C}", NULL,
                                  &net, 0, NULL)) || !net) return 0;
    if (SUCCEEDED(SHGetDesktopFolder(&desk))) {
        if (SUCCEEDED(IShellFolder_BindToObject(desk, net, NULL, &IID_IShellFolder,
                                                (void**)&f)) &&
            IShellFolder_EnumObjects(f, NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS,
                                     &en) == S_OK && en) {
            PITEMID_CHILD kid = NULL;
            while (n < max && IEnumIDList_Next(en, 1, &kid, NULL) == S_OK) {
                STRRET sr;
                wchar_t* w = NULL;
                if (SUCCEEDED(IShellFolder_GetDisplayNameOf(f, kid, SHGDN_FORPARSING, &sr)) &&
                    sr.uType == STRRET_WSTR && (w = sr.pOleStr)) {
                    if (w[0] == L'\\' && w[1] == L'\\' &&
                        WideCharToMultiByte(CP_ACP, 0, w, -1, out[n], 300, NULL, NULL) > 0)
                        n++;
                    CoTaskMemFree(w);
                }
                CoTaskMemFree(kid);
            }
            IEnumIDList_Release(en);
        }
        if (f) IShellFolder_Release(f);
        IShellFolder_Release(desk);
    }
    CoTaskMemFree(net);
    return n;
}
