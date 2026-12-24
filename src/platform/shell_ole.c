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
                if (SUCCEEDED(IContextMenu_InvokeCommand(
                        cm, (LPCMINVOKECOMMANDINFO)&ici)))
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
                                                     (void**)&cm)) && cm)
                m = shm_from_cm(cm, extended);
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
    return SUCCEEDED(IContextMenu_InvokeCommand(m->cm,
                                                (LPCMINVOKECOMMANDINFO)&ici))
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
} SvcInvoke;

static HANDLE g_svc_thread = NULL;
static DWORD g_svc_tid = 0;
static HANDLE g_svc_ready = NULL;
static void* g_svc_hwnd = NULL;
static void (*g_svc_wake)(void) = NULL;
static CRITICAL_SECTION g_svc_cs;
static volatile LONG g_svc_gen = 0;         // newest request id
static int g_svc_done_gen = 0;              // request the snapshot belongs to
static int g_svc_ver = 0;                   // 0 none, 1 top level, 2 complete
static bool g_svc_failed = false;
static ShmNode* g_svc_nodes = NULL;         // published snapshot
static int g_svc_n = 0;
static int g_svc_icon_px = 16;

// worker-side state
static ShellMenu* g_svc_menu = NULL;
static int g_svc_menu_gen = 0;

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
    if (r->gen == (int)g_svc_gen) {
        g_svc_menu = r->folder
                         ? shm_for_folder(g_svc_hwnd, r->paths[0], r->extended)
                         : shm_for_items(g_svc_hwnd, r->paths, r->n, r->extended);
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
    for (int i = 0; i < r->n; i++) free(r->paths[i]);
    free(r->paths);
    free(r);
}

static DWORD WINAPI svc_main(LPVOID arg) {
    (void)arg;
    OleInitialize(NULL);
    MSG msg;
    PeekMessageW(&msg, NULL, WM_USER, WM_USER, PM_NOREMOVE);  // make the queue
    SetEvent(g_svc_ready);
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (msg.hwnd == NULL) {
            if (msg.message == WM_SVC_QUIT) break;
            if (msg.message == WM_SVC_REQ) {
                svc_handle_req((SvcReq*)msg.lParam);
                continue;
            }
            if (msg.message == WM_SVC_INVOKE) {
                SvcInvoke* iv = (SvcInvoke*)msg.lParam;
                if (g_svc_menu && iv->gen == g_svc_menu_gen)
                    shm_invoke(g_svc_menu, iv->id, g_svc_hwnd, iv->sx, iv->sy);
                free(iv);
                if (g_svc_wake) g_svc_wake();
                continue;
            }
            if (msg.message == WM_SVC_RELEASE) {
                if (g_svc_menu && (int)msg.wParam == g_svc_menu_gen) {
                    shm_free(g_svc_menu);
                    g_svc_menu = NULL;
                }
                continue;
            }
        }
        TranslateMessage(&msg);       // dialogs a verb opened on this thread
        DispatchMessageW(&msg);
    }
    if (g_svc_menu) { shm_free(g_svc_menu); g_svc_menu = NULL; }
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

int shmsvc_request(char** paths, int n, bool folder, bool extended) {
    if (!g_svc_thread || !paths || n <= 0) return 0;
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

void shmsvc_invoke(int gen, unsigned id, int sx, int sy) {
    if (!g_svc_thread) return;
    SvcInvoke* iv = (SvcInvoke*)calloc(1, sizeof *iv);
    if (!iv) return;
    iv->gen = gen;
    iv->id = id;
    iv->sx = sx;
    iv->sy = sy;
    if (!PostThreadMessageW(g_svc_tid, WM_SVC_INVOKE, 0, (LPARAM)iv)) free(iv);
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
#define DI_W 640                   // capture window (client px)
#define DI_H 1180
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
    if (br - bl < 60) return false;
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
    if (bot - top < 60) return false;
    // trim edge columns that are not clean paper (a scroll bar, a shadow)
    for (int k = 0; k < 16 && br - bl > 60; k++) {
        int nl = 0, nr = 0, c = 0;
        for (int y = top; y <= bot; y += 2, c++) {
            nl += di_white(px + ((size_t)y * W + bl) * 4);
            nr += di_white(px + ((size_t)y * W + br) * 4);
        }
        bool cl = nl * 100 >= c * 99, cr = nr * 100 >= c * 99;
        if (cl && cr) break;
        if (!cl) bl++;
        if (!cr) br--;
    }
    pw = br - bl + 1;
    if (bot - top + 1 > pw * 1414 / 1000) bot = top + pw * 1414 / 1000 - 1;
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
