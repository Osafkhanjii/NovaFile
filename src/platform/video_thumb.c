// video_thumb.c - see include/video_thumb.h.
//
// IMFSourceReader with video processing on: Media Foundation picks the
// decoder (H.264, HEVC when its extension is installed, MJPEG, ...) and
// converts to RGB32 for us.  Every MF entry point is resolved with
// GetProcAddress and the few GUIDs are defined here, so nothing links
// against mfplat / mfreadwrite and the exe runs on systems without them.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601      // InitOnceExecuteOnce (Windows 7+)
#endif
#include "video_thumb.h"
#include "mov.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wincodec.h>
#include <d3d11.h>
#include <stdlib.h>
#include <string.h>

bool video_is_video_name(const char* name) {
    if (!name) return false;
    const char* dot = strrchr(name, '.');
    if (!dot) return false;
    return !_stricmp(dot, ".mov") || !_stricmp(dot, ".mp4") || !_stricmp(dot, ".m4v");
}

// GUIDs (values from the Windows SDK headers)
static const GUID kReaderVideoProcessing =
    {0xfb394f3d, 0xccf1, 0x42ee, {0xbb, 0xb3, 0xf9, 0xb8, 0x45, 0xd5, 0x68, 0x1d}};
static const GUID kMajorType =
    {0x48eba18e, 0xf8c9, 0x4687, {0xbf, 0x11, 0x0a, 0x74, 0xc9, 0xf9, 0x6a, 0x8f}};
static const GUID kSubtype =
    {0xf7e34c9a, 0x42e8, 0x4714, {0xb7, 0x4b, 0xcb, 0x29, 0xd7, 0x2c, 0x35, 0xe5}};
static const GUID kFrameSize =
    {0x1652c33d, 0xd6b2, 0x4012, {0xb8, 0x34, 0x72, 0x03, 0x08, 0x49, 0xa3, 0x7d}};
static const GUID kDefaultStride =
    {0x644b4e48, 0x1e02, 0x4516, {0xb0, 0xeb, 0xc0, 0x1c, 0xa9, 0xd4, 0x9a, 0xc6}};
static const GUID kVideo =
    {0x73646976, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
static const GUID kRGB32 =
    {0x00000016, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
static const GUID kDuration =
    {0x6c990d33, 0xbb8e, 0x477a, {0x85, 0x98, 0x0d, 0x5d, 0x96, 0xfc, 0xd8, 0x8a}};
static const GUID kNull = {0, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};

#define READER_FIRST_VIDEO 0xFFFFFFFCu
#define READER_MEDIASOURCE 0xFFFFFFFFu
#define MF_VER_WIN7        0x00020070u

typedef HRESULT (WINAPI* PFN_Startup)(ULONG, DWORD);
typedef HRESULT (WINAPI* PFN_CreateAttributes)(IMFAttributes**, UINT32);
typedef HRESULT (WINAPI* PFN_CreateMediaType)(IMFMediaType**);
typedef HRESULT (WINAPI* PFN_CreateReader)(LPCWSTR, IMFAttributes*, IMFSourceReader**);

static PFN_CreateAttributes p_attr;
static PFN_CreateMediaType  p_type;
static PFN_CreateReader     p_reader;
static INIT_ONCE g_mf_once = INIT_ONCE_STATIC_INIT;
static bool g_mf_ok = false;

static BOOL CALLBACK mf_init(PINIT_ONCE o, PVOID a, PVOID* c) {
    (void)o; (void)a; (void)c;
    HMODULE plat = LoadLibraryA("mfplat.dll");
    HMODULE rw = LoadLibraryA("mfreadwrite.dll");
    if (!plat || !rw) return TRUE;
    PFN_Startup st = (PFN_Startup)(void*)GetProcAddress(plat, "MFStartup");
    p_attr = (PFN_CreateAttributes)(void*)GetProcAddress(plat, "MFCreateAttributes");
    p_type = (PFN_CreateMediaType)(void*)GetProcAddress(plat, "MFCreateMediaType");
    p_reader = (PFN_CreateReader)(void*)GetProcAddress(rw, "MFCreateSourceReaderFromURL");
    if (!st || !p_attr || !p_type || !p_reader) return TRUE;
    g_mf_ok = SUCCEEDED(st(MF_VER_WIN7, 1 /* MFSTARTUP_LITE: no sockets */));
    return TRUE;   // MF stays started for the life of the process
}

bool video_frame_preview(const char* path, int max_w, int max_h,
                         unsigned char** out_bgra, int* out_w, int* out_h) {
    if (!path || !out_bgra || !out_w || !out_h) return false;
    *out_bgra = NULL;
    InitOnceExecuteOnce(&g_mf_once, mf_init, NULL, NULL);
    if (!g_mf_ok) return false;
    wchar_t wp[1024];
    if (MultiByteToWideChar(CP_ACP, 0, path, -1, wp, 1024) <= 0) return false;

    bool ok = false;
    IMFAttributes* at = NULL;
    IMFSourceReader* rd = NULL;
    IMFMediaType* want = NULL;
    IMFMediaType* got = NULL;
    IMFSample* smp = NULL;
    IMFMediaBuffer* buf = NULL;
    if (FAILED(p_attr(&at, 1))) goto done;
    at->lpVtbl->SetUINT32(at, &kReaderVideoProcessing, TRUE);
    if (FAILED(p_reader(wp, at, &rd))) goto done;
    if (FAILED(p_type(&want))) goto done;
    want->lpVtbl->SetGUID(want, &kMajorType, &kVideo);
    want->lpVtbl->SetGUID(want, &kSubtype, &kRGB32);
    if (FAILED(rd->lpVtbl->SetCurrentMediaType(rd, READER_FIRST_VIDEO, NULL, want)))
        goto done;
    rd->lpVtbl->SetStreamSelection(rd, 0xFFFFFFFEu /* all */, FALSE);
    rd->lpVtbl->SetStreamSelection(rd, READER_FIRST_VIDEO, TRUE);
    if (FAILED(rd->lpVtbl->GetCurrentMediaType(rd, READER_FIRST_VIDEO, &got))) goto done;
    UINT64 fs = 0;
    if (FAILED(got->lpVtbl->GetUINT64(got, &kFrameSize, &fs))) goto done;
    int fw = (int)(fs >> 32), fh = (int)(fs & 0xffffffffu);
    if (fw < 1 || fh < 1 || fw > 16384 || fh > 16384) goto done;
    UINT32 sv = 0;
    LONG stride = fw * 4;
    if (SUCCEEDED(got->lpVtbl->GetUINT32(got, &kDefaultStride, &sv))) stride = (LONG)(INT32)sv;

    // 10% in, like Explorer (a fade-in must not give a black tile)
    PROPVARIANT pv;
    PropVariantInit(&pv);
    if (SUCCEEDED(rd->lpVtbl->GetPresentationAttribute(rd, READER_MEDIASOURCE, &kDuration, &pv)) &&
        pv.vt == VT_UI8 && pv.uhVal.QuadPart > 0) {
        LONGLONG t = (LONGLONG)(pv.uhVal.QuadPart / 10);
        PropVariantClear(&pv);
        pv.vt = VT_I8;
        pv.hVal.QuadPart = t;
        rd->lpVtbl->SetCurrentPosition(rd, &kNull, &pv);
    }
    PropVariantClear(&pv);

    for (int tries = 0; tries < 30 && !smp; tries++) {
        DWORD idx = 0, flags = 0;
        LONGLONG ts = 0;
        if (FAILED(rd->lpVtbl->ReadSample(rd, READER_FIRST_VIDEO, 0, &idx, &flags, &ts, &smp)))
            goto done;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    }
    if (!smp || FAILED(smp->lpVtbl->ConvertToContiguousBuffer(smp, &buf))) goto done;
    BYTE* p = NULL;
    DWORD maxlen = 0, cur = 0;
    if (FAILED(buf->lpVtbl->Lock(buf, &p, &maxlen, &cur)) || !p) goto done;
    LONG ast = stride < 0 ? -stride : stride;
    if (ast < fw * 4 || (unsigned long long)ast * fh > cur) {
        buf->lpVtbl->Unlock(buf);
        goto done;
    }
    {
        // fit and box-filter straight from the locked frame
        if (max_w < 1) max_w = 1;
        if (max_h < 1) max_h = 1;
        double s = (double)max_w / fw;
        if ((double)max_h / fh < s) s = (double)max_h / fh;
        if (s > 1.0) s = 1.0;
        int ow = (int)(fw * s + 0.5), oh = (int)(fh * s + 0.5);
        if (ow < 1) ow = 1;
        if (oh < 1) oh = 1;
        unsigned char* out = (unsigned char*)malloc((size_t)ow * oh * 4);
        if (out) {
            for (int oy = 0; oy < oh; oy++) {
                int y0 = (int)((long long)oy * fh / oh), y1 = (int)((long long)(oy + 1) * fh / oh);
                if (y1 <= y0) y1 = y0 + 1;
                for (int ox = 0; ox < ow; ox++) {
                    int x0 = (int)((long long)ox * fw / ow), x1 = (int)((long long)(ox + 1) * fw / ow);
                    if (x1 <= x0) x1 = x0 + 1;
                    unsigned sb = 0, sg = 0, sr = 0, n = 0;
                    for (int y = y0; y < y1; y++) {
                        // a negative stride means the rows are stored bottom-up
                        const BYTE* row = stride >= 0 ? p + (size_t)y * ast
                                                      : p + (size_t)(fh - 1 - y) * ast;
                        for (int x = x0; x < x1; x++) {
                            sb += row[x * 4];
                            sg += row[x * 4 + 1];
                            sr += row[x * 4 + 2];
                            n++;
                        }
                    }
                    unsigned char* o = out + ((size_t)oy * ow + ox) * 4;
                    o[0] = (unsigned char)(sb / n);
                    o[1] = (unsigned char)(sg / n);
                    o[2] = (unsigned char)(sr / n);
                    o[3] = 255;
                }
            }
            *out_bgra = out;
            *out_w = ow;
            *out_h = oh;
            ok = true;
        }
    }
    buf->lpVtbl->Unlock(buf);
done:
    if (buf) buf->lpVtbl->Release(buf);
    if (smp) smp->lpVtbl->Release(smp);
    if (got) got->lpVtbl->Release(got);
    if (want) want->lpVtbl->Release(want);
    if (rd) rd->lpVtbl->Release(rd);
    if (at) at->lpVtbl->Release(at);
    return ok;
}

// ---- hover preview playback --------------------------------------------
// One reader per player, on its own below-normal thread.  The reader is
// asked for frames already scaled to the preview size (advanced video
// processing), so a 4K file costs no more than a small one; where that
// is refused, the full frame is shrunk here with a 2x2 sample average.
static const GUID kAdvancedProcessing =
    {0x0f81da2c, 0xb537, 0x4672, {0xa8, 0xb2, 0xa6, 0x81, 0xb1, 0x73, 0x07, 0xa3}};

struct VideoPlay {
    CRITICAL_SECTION cs;
    volatile LONG stop;
    wchar_t path[1024];
    int max_w, max_h;
    unsigned char* frame;    // newest frame, top-down BGRA
    int fw, fh, seq;         // seq -1: cannot play
    volatile LONG hold;      // made ahead: wait after the first frame
};
static volatile LONG g_vp_live = 0;

extern void platform_wake(void);   // platform layer: repaint the window

static void vp_fit(int sw, int sh, int mw, int mh, int* ow, int* oh) {
    double s = (double)mw / sw;
    if ((double)mh / sh < s) s = (double)mh / sh;
    if (s > 1.0) s = 1.0;
    *ow = (int)(sw * s + 0.5) & ~1;
    *oh = (int)(sh * s + 0.5) & ~1;
    if (*ow < 2) *ow = 2;
    if (*oh < 2) *oh = 2;
}

// ---- GPU decoding ------------------------------------------------------
// A big video (a 3.5K / 60 fps screen recording, a 4K phone clip) is far
// too heavy for the CPU decoder: it stuttered and took ~0.5 s to start.
// With a D3D11 device manager MF decodes on the GPU and also scales and
// converts to RGB there; only the small preview comes back to memory.
// One device for the whole app, made once; everything resolved at run
// time (no d3d11 / mfplat import), so a PC without it uses the CPU path.
static const GUID kD3DManager =        // MF_SOURCE_READER_D3D_MANAGER
    {0xec822da2, 0xe1e9, 0x4b29, {0xa0, 0xd8, 0x56, 0x3c, 0x71, 0x9f, 0x52, 0x69}};
static const GUID kHwTransforms =      // MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS
    {0xa634a91c, 0x822b, 0x41b9, {0xa4, 0x94, 0x4d, 0xe4, 0x64, 0x36, 0x12, 0xb0}};
static const GUID kLowLatency =        // MF_LOW_LATENCY: first frame sooner
    {0x9c27891a, 0xed7a, 0x40e1, {0x88, 0xe8, 0xb2, 0x27, 0x27, 0xa0, 0x24, 0xee}};
static const GUID kIID_Multithread =   // ID3D10Multithread
    {0x9b7e4e00, 0x342c, 0x4106, {0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0}};
typedef HRESULT (WINAPI* PFN_D3D11Create)(void*, int, HMODULE, UINT, const int*,
                                          UINT, UINT, void**, int*, void**);
typedef HRESULT (WINAPI* PFN_DxgiMgr)(UINT*, IUnknown**);
static INIT_ONCE g_gpu_once = INIT_ONCE_STATIC_INIT;
static IUnknown* g_gpu_mgr = NULL;     // IMFDXGIDeviceManager
static ID3D11Device* g_gpu_dev = NULL; // its device

static BOOL CALLBACK gpu_init(PINIT_ONCE o, PVOID a, PVOID* c) {
    (void)o; (void)a; (void)c;
    HMODULE d3 = LoadLibraryA("d3d11.dll");
    HMODULE plat = GetModuleHandleA("mfplat.dll");
    PFN_D3D11Create mk = d3 ? (PFN_D3D11Create)(void*)GetProcAddress(d3, "D3D11CreateDevice") : NULL;
    PFN_DxgiMgr mm = plat ? (PFN_DxgiMgr)(void*)GetProcAddress(plat, "MFCreateDXGIDeviceManager") : NULL;
    if (!mk || !mm) return TRUE;
    static const int lv[] = {0xb100, 0xb000, 0xa100, 0xa000};   // 11.1 .. 10.0
    ID3D11Device* dev = NULL;
    // HARDWARE driver, VIDEO_SUPPORT | BGRA_SUPPORT
    if (FAILED(mk(NULL, 1, NULL, 0x800 | 0x20, lv, 4, 7, (void**)&dev, NULL, NULL)) &&
        FAILED(mk(NULL, 1, NULL, 0x800 | 0x20, lv + 1, 3, 7, (void**)&dev, NULL, NULL)))
        return TRUE;
    IUnknown* mt = NULL;               // MF uses the device from its threads
    if (SUCCEEDED(dev->lpVtbl->QueryInterface(dev, &kIID_Multithread, (void**)&mt))) {
        typedef BOOL (STDMETHODCALLTYPE* SetProt)(IUnknown*, BOOL);
        ((SetProt)((void**)mt->lpVtbl)[5])(mt, TRUE);
        mt->lpVtbl->Release(mt);
    }
    UINT token = 0;
    IUnknown* mgr = NULL;
    if (SUCCEEDED(mm(&token, &mgr))) {
        typedef HRESULT (STDMETHODCALLTYPE* Reset)(IUnknown*, IUnknown*, UINT);
        if (SUCCEEDED(((Reset)((void**)mgr->lpVtbl)[7])(mgr, (IUnknown*)dev, token)))
            g_gpu_mgr = mgr;
        else
            mgr->lpVtbl->Release(mgr);
    }
    if (g_gpu_mgr) g_gpu_dev = dev;
    else dev->lpVtbl->Release(dev);
    return TRUE;
}

// No video plays any more: the driver keeps the memory of every closed one
// (~200 MB after a few) until it is asked to let go.
static DWORD WINAPI vp_rest_thread(LPVOID a) {
    static const GUID dxgi3 = {0x6007896c, 0x3244, 0x4afd, {0xbf, 0x18, 0xa6, 0xd3, 0xbe, 0xda, 0x50, 0x23}};
    (void)a;
    ID3D11DeviceContext* cx = NULL;
    g_gpu_dev->lpVtbl->GetImmediateContext(g_gpu_dev, &cx);
    if (cx) {
        if (!g_vp_live) cx->lpVtbl->ClearState(cx);
        cx->lpVtbl->Flush(cx);
        cx->lpVtbl->Release(cx);
    }
    IUnknown* d3 = NULL;
    if (!g_vp_live && SUCCEEDED(g_gpu_dev->lpVtbl->QueryInterface(g_gpu_dev, &dxgi3, (void**)&d3)) && d3) {
        ((void (STDMETHODCALLTYPE*)(IUnknown*))((void**)d3->lpVtbl)[17])(d3);   // Trim
        d3->lpVtbl->Release(d3);
    }
    HeapCompact(GetProcessHeap(), 0);
    return 0;
}
void video_play_rest(void) {
    static bool owed = false;
    static DWORD at = 0;
    if (g_vp_live) { owed = true; at = GetTickCount(); return; }
    if (!owed || !g_gpu_dev || GetTickCount() - at < 6000) return;
    owed = false;
    HANDLE th = CreateThread(NULL, 0, vp_rest_thread, NULL, 0, NULL);
    if (th) CloseHandle(th);
}

// Opens the reader with RGB32 output, scaled by MF when it can: on the
// GPU first, then the CPU with MF scaling, then plain CPU.
static IMFSourceReader* vp_open(const wchar_t* wp, int mw, int mh, int* fw,
                                int* fh, LONG* stride) {
    IMFSourceReader* rd = NULL;
    InitOnceExecuteOnce(&g_gpu_once, gpu_init, NULL, NULL);
    for (int adv = g_gpu_mgr ? 2 : 1; adv >= 0 && !rd; adv--) {
        IMFAttributes* at = NULL;
        IMFMediaType *nt = NULL, *want = NULL, *got = NULL;
        if (FAILED(p_attr(&at, 4))) return NULL;
        at->lpVtbl->SetUINT32(at, adv ? &kAdvancedProcessing : &kReaderVideoProcessing, TRUE);
        at->lpVtbl->SetUINT32(at, &kLowLatency, TRUE);
        if (adv == 2) {
            at->lpVtbl->SetUnknown(at, &kD3DManager, g_gpu_mgr);
            at->lpVtbl->SetUINT32(at, &kHwTransforms, TRUE);
        }
        if (FAILED(p_reader(wp, at, &rd))) rd = NULL;
        bool ok = false;
        if (rd && SUCCEEDED(p_type(&want))) {
            want->lpVtbl->SetGUID(want, &kMajorType, &kVideo);
            want->lpVtbl->SetGUID(want, &kSubtype, &kRGB32);
            UINT64 ns = 0;
            if (adv && SUCCEEDED(rd->lpVtbl->GetNativeMediaType(rd, READER_FIRST_VIDEO, 0, &nt)) &&
                SUCCEEDED(nt->lpVtbl->GetUINT64(nt, &kFrameSize, &ns)) && ns) {
                int ow, oh;
                vp_fit((int)(ns >> 32), (int)(ns & 0xffffffffu), mw, mh, &ow, &oh);
                want->lpVtbl->SetUINT64(want, &kFrameSize, ((UINT64)ow << 32) | (UINT32)oh);
            }
            if (SUCCEEDED(rd->lpVtbl->SetCurrentMediaType(rd, READER_FIRST_VIDEO, NULL, want)) &&
                SUCCEEDED(rd->lpVtbl->GetCurrentMediaType(rd, READER_FIRST_VIDEO, &got))) {
                UINT64 fs = 0;
                if (SUCCEEDED(got->lpVtbl->GetUINT64(got, &kFrameSize, &fs))) {
                    *fw = (int)(fs >> 32);
                    *fh = (int)(fs & 0xffffffffu);
                    UINT32 sv = 0;
                    *stride = *fw * 4;
                    if (SUCCEEDED(got->lpVtbl->GetUINT32(got, &kDefaultStride, &sv)))
                        *stride = (LONG)(INT32)sv;
                    ok = *fw > 0 && *fh > 0 && *fw <= 16384 && *fh <= 16384;
                }
            }
        }
        if (got) got->lpVtbl->Release(got);
        if (want) want->lpVtbl->Release(want);
        if (nt) nt->lpVtbl->Release(nt);
        at->lpVtbl->Release(at);
        if (rd && !ok) {
            rd->lpVtbl->Release(rd);
            rd = NULL;
        }
    }
    if (rd) {
        rd->lpVtbl->SetStreamSelection(rd, 0xFFFFFFFEu /* all */, FALSE);
        rd->lpVtbl->SetStreamSelection(rd, READER_FIRST_VIDEO, TRUE);
    }
    return rd;
}

// A frame for the UI (takes `out`).
static void vp_publish(VideoPlay* v, unsigned char* out, int w, int h) {
    EnterCriticalSection(&v->cs);
    free(v->frame);
    v->frame = out;
    v->fw = w;
    v->fh = h;
    if (++v->seq <= 0) v->seq = 1;
    LeaveCriticalSection(&v->cs);
    platform_wake();
}

static const GUID kWicFactory =      // (no windowscodecs import lib)
    {0xcacaf262, 0x9370, 0x4615, {0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a}};
static const GUID kWicFactoryIid =
    {0xec5ec8a9, 0xc395, 0x4314, {0x9c, 0x77, 0x54, 0xd7, 0xa9, 0x35, 0xff, 0x70}};
static const GUID kWic32bppBGR =
    {0x6fddc324, 0x4e03, 0x4bfe, {0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0e}};

// One PNG / JPEG frame (WIC decodes both) at most mw x mh, aspect kept.
static unsigned char* vp_wic(IWICImagingFactory* wf, const unsigned char* p,
                             unsigned n, int mw, int mh, int* ow, int* oh) {
    IWICStream* st = NULL;
    IWICBitmapDecoder* dec = NULL;
    IWICBitmapFrameDecode* fr = NULL;
    IWICBitmapScaler* sc = NULL;
    IWICFormatConverter* cv = NULL;
    unsigned char* out = NULL;
    UINT w = 0, h = 0;
    if (SUCCEEDED(wf->lpVtbl->CreateStream(wf, &st)) &&
        SUCCEEDED(st->lpVtbl->InitializeFromMemory(st, (BYTE*)p, n)) &&
        SUCCEEDED(wf->lpVtbl->CreateDecoderFromStream(wf, (IStream*)st, NULL,
                      WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(dec->lpVtbl->GetFrame(dec, 0, &fr)) &&
        SUCCEEDED(fr->lpVtbl->GetSize(fr, &w, &h)) && w && h &&
        w <= 16384 && h <= 16384) {
        int tw, th;
        vp_fit((int)w, (int)h, mw, mh, &tw, &th);
        if (SUCCEEDED(wf->lpVtbl->CreateBitmapScaler(wf, &sc)) &&
            SUCCEEDED(sc->lpVtbl->Initialize(sc, (IWICBitmapSource*)fr, (UINT)tw,
                                             (UINT)th, WICBitmapInterpolationModeLinear)) &&
            SUCCEEDED(wf->lpVtbl->CreateFormatConverter(wf, &cv)) &&
            SUCCEEDED(cv->lpVtbl->Initialize(cv, (IWICBitmapSource*)sc,
                          &kWic32bppBGR, WICBitmapDitherTypeNone,
                          NULL, 0, WICBitmapPaletteTypeCustom)) &&
            (out = (unsigned char*)malloc((size_t)tw * th * 4)) != NULL) {
            if (FAILED(cv->lpVtbl->CopyPixels(cv, NULL, (UINT)tw * 4,
                                              (UINT)tw * th * 4, out))) {
                free(out);
                out = NULL;
            } else {
                for (size_t i = 0; i < (size_t)tw * th; i++) out[i * 4 + 3] = 255;
                *ow = tw;
                *oh = th;
            }
        }
    }
    if (cv) cv->lpVtbl->Release(cv);
    if (sc) sc->lpVtbl->Release(sc);
    if (fr) fr->lpVtbl->Release(fr);
    if (dec) dec->lpVtbl->Release(dec);
    if (st) st->lpVtbl->Release(st);
    return out;
}

// A .mov whose codec Windows cannot play: NovaFile decodes it itself -
// ProRes (every profile, from its block averages: 1/8 size, a few ms even
// for 4K), PNG / JPEG frames (WIC) and QuickTime Animation (its own RLE
// reader) - played at the file's own rate; a slow disk just skips frames.
static bool vp_prores(VideoPlay* v) {
    HANDLE f = CreateFileW(v->path, GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz;
    HANDLE m = NULL;
    const unsigned char* d = NULL;
    if (GetFileSizeEx(f, &sz) && sz.QuadPart >= 16 &&
        (unsigned long long)sz.QuadPart < ((size_t)-1) / 2 &&
        (m = CreateFileMappingW(f, NULL, PAGE_READONLY, 0, 0, NULL)) != NULL)
        d = (const unsigned char*)MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
    size_t n = (size_t)sz.QuadPart;
    MovFrame mf;
    bool any = false;
    int kind = 0;                     // 1 ProRes, 2 PNG / JPEG, 3 Animation
    if (d && mov_frame_ref(d, n, 0, &mf) && mf.count) {
        if (mov_prores_frames(d, n, NULL, NULL)) kind = 1;
        else if (!memcmp(mf.fourcc, "png ", 4) || !memcmp(mf.fourcc, "jpeg", 4))
            kind = 2;
        else if (!memcmp(mf.fourcc, "rle ", 4) && mf.w > 0 && mf.h > 0 &&
                 mf.w <= 8192 && mf.h <= 8192 && (mf.depth == 24 || mf.depth == 32))
            kind = 3;
    }
    IWICImagingFactory* wf = NULL;
    if (kind == 2 && FAILED(CoCreateInstance(&kWicFactory, NULL,
                                             CLSCTX_INPROC_SERVER, &kWicFactoryIid,
                                             (void**)&wf)))
        kind = 0;
    unsigned char* canvas = kind == 3 ? (unsigned char*)calloc((size_t)mf.w * mf.h, 4) : NULL;
    if (kind == 3 && !canvas) kind = 0;
    if (kind) {
        double fps = mf.fps >= 1 && mf.fps <= 240 ? mf.fps : 24;
        LARGE_INTEGER qf, q0, qn;
        QueryPerformanceFrequency(&qf);
        QueryPerformanceCounter(&q0);
        long long last = -1;
        while (!v->stop) {
            QueryPerformanceCounter(&qn);
            long long fr = (long long)((double)(qn.QuadPart - q0.QuadPart) /
                                       qf.QuadPart * fps) % mf.count;
            if (fr != last) {
                unsigned char* px = NULL;
                int w = 0, h = 0;
                MovFrame cur;
                if (kind == 1) {
                    if (!mov_preview_mem_at(d, n, fr, v->max_w, v->max_h, &px, &w, &h))
                        px = NULL;
                } else if (kind == 2) {
                    if (mov_frame_ref(d, n, fr, &cur))
                        px = vp_wic(wf, d + cur.off, cur.size, v->max_w, v->max_h, &w, &h);
                } else {
                    // each frame draws over the last: play every frame in order
                    long long k = last < 0 || fr < last ? 0 : last + 1;
                    bool ok = true;
                    if (k == 0) memset(canvas, 0, (size_t)mf.w * mf.h * 4);
                    for (; k <= fr && ok && !v->stop; k++)
                        ok = mov_frame_ref(d, n, k, &cur) &&
                             mov_qtrle_apply(d + cur.off, cur.size, mf.depth,
                                             canvas, mf.w, mf.h);
                    vp_fit(mf.w, mf.h, v->max_w, v->max_h, &w, &h);
                    if (w > mf.w) w = mf.w;
                    if (h > mf.h) h = mf.h;
                    if (ok && (px = (unsigned char*)malloc((size_t)w * h * 4)) != NULL)
                        for (int y = 0; y < h; y++)
                            for (int x = 0; x < w; x++)
                                memcpy(px + ((size_t)y * w + x) * 4,
                                       canvas + ((size_t)((long long)y * mf.h / h) * mf.w +
                                                 (size_t)((long long)x * mf.w / w)) * 4, 4);
                }
                last = fr;
                if (px) {
                    vp_publish(v, px, w, h);
                    any = true;
                } else if (!any) {
                    break;
                }
            }
            if (mf.count == 1) break;        // a still: nothing to play
            if (v->hold && any) {            // made ahead: wait to be played
                while (v->hold && !v->stop) Sleep(3);
                QueryPerformanceCounter(&q0);
                last = 0;
            }
            Sleep(8);
        }
    }
    if (wf) wf->lpVtbl->Release(wf);
    free(canvas);
    if (d) UnmapViewOfFile(d);
    if (m) CloseHandle(m);
    CloseHandle(f);
    return any;
}

static DWORD WINAPI vp_thread(LPVOID arg) {
    VideoPlay* v = (VideoPlay*)arg;
    HRESULT ci = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    int fw = 0, fh = 0;
    LONG stride = 0;
    IMFSourceReader* rd = v->stop ? NULL : vp_open(v->path, v->max_w, v->max_h, &fw, &fh, &stride);
    if (!rd && !v->stop && vp_prores(v)) {
        // played (or a single frame shown) until stop
    } else if (!rd) {
        EnterCriticalSection(&v->cs);
        v->seq = -1;
        LeaveCriticalSection(&v->cs);
        platform_wake();
    }
    LARGE_INTEGER qf, q0, qn;
    QueryPerformanceFrequency(&qf);
    LONGLONG ts0 = -1;
    int fails = 0;
    while (rd && !v->stop) {
        DWORD idx = 0, flags = 0;
        LONGLONG ts = 0;
        IMFSample* smp = NULL;
        if (FAILED(rd->lpVtbl->ReadSample(rd, READER_FIRST_VIDEO, 0, &idx, &flags, &ts, &smp)) ||
            (flags & MF_SOURCE_READERF_ERROR)) {
            if (smp) smp->lpVtbl->Release(smp);
            break;
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {   // loop from the start
            if (smp) smp->lpVtbl->Release(smp);
            if (++fails > 3) break;                     // nothing decodes
            PROPVARIANT pv;
            PropVariantInit(&pv);
            pv.vt = VT_I8;
            pv.hVal.QuadPart = 0;
            rd->lpVtbl->SetCurrentPosition(rd, &kNull, &pv);
            ts0 = -1;
            continue;
        }
        if (!smp) continue;
        fails = 0;
        // made ahead: the first frame is up; this next one is decoded
        // (the decoder's slow warm-up is over) - wait here until played
        if (v->hold && v->seq > 0) {
            while (v->hold && !v->stop) Sleep(3);
            ts0 = -1;
        }
        // pace to the file's own clock
        if (ts0 < 0) {
            ts0 = ts;
            QueryPerformanceCounter(&q0);
        }
        for (;;) {
            QueryPerformanceCounter(&qn);
            LONGLONG el = (qn.QuadPart - q0.QuadPart) * 1000 / qf.QuadPart;
            LONGLONG due = (ts - ts0) / 10000 - el;
            // late (the decoder stalled) or a jump in the timestamps: go
            // on from here at normal speed - never rush to catch up
            if (due > 2000 || due < -50) {
                ts0 = ts;
                q0 = qn;
                break;
            }
            if (due <= 0 || v->stop) break;
            Sleep(due > 15 ? 15 : (DWORD)due);
        }
        IMFMediaBuffer* buf = NULL;
        BYTE* p = NULL;
        DWORD maxlen = 0, cur = 0;
        if (!v->stop && SUCCEEDED(smp->lpVtbl->ConvertToContiguousBuffer(smp, &buf)) &&
            SUCCEEDED(buf->lpVtbl->Lock(buf, &p, &maxlen, &cur)) && p) {
            LONG ast = stride < 0 ? -stride : stride;
            if (ast >= fw * 4 && (unsigned long long)ast * fh <= cur) {
                int ow, oh;
                vp_fit(fw, fh, v->max_w, v->max_h, &ow, &oh);
                if (ow > fw) ow = fw;
                if (oh > fh) oh = fh;
                unsigned char* out = (unsigned char*)malloc((size_t)ow * oh * 4);
                if (out) {
                    for (int oy = 0; oy < oh; oy++) {
                        int ya = (int)(((long long)oy * 4 + 1) * fh / (oh * 4));
                        int yb = (int)(((long long)oy * 4 + 3) * fh / (oh * 4));
                        if (stride < 0) { ya = fh - 1 - ya; yb = fh - 1 - yb; }
                        const BYTE* ra = p + (size_t)ya * ast;
                        const BYTE* rb = p + (size_t)yb * ast;
                        unsigned char* o = out + (size_t)oy * ow * 4;
                        for (int ox = 0; ox < ow; ox++, o += 4) {
                            int xa = (int)(((long long)ox * 4 + 1) * fw / (ow * 4)) * 4;
                            int xb = (int)(((long long)ox * 4 + 3) * fw / (ow * 4)) * 4;
                            for (int c = 0; c < 3; c++)
                                o[c] = (unsigned char)((ra[xa + c] + ra[xb + c] + rb[xa + c] + rb[xb + c] + 2) >> 2);
                            o[3] = 255;
                        }
                    }
                    vp_publish(v, out, ow, oh);
                }
            }
            buf->lpVtbl->Unlock(buf);
        }
        if (buf) buf->lpVtbl->Release(buf);
        smp->lpVtbl->Release(smp);
    }
    if (rd) {
        rd->lpVtbl->Release(rd);
        // opened, but no frame ever decoded (no codec for this track,
        // e.g. ProRes 4444): NovaFile's own reader, else "cannot play"
        if (!v->stop && v->seq == 0 && !vp_prores(v)) {
            EnterCriticalSection(&v->cs);
            v->seq = -1;
            LeaveCriticalSection(&v->cs);
            platform_wake();
        }
    }
    while (!v->stop) Sleep(20);         // the UI still reads v until stop
    DeleteCriticalSection(&v->cs);
    free(v->frame);
    free(v);
    if (SUCCEEDED(ci)) CoUninitialize();
    InterlockedDecrement(&g_vp_live);
    return 0;
}

static VideoPlay* vp_make(const char* path, int max_w, int max_h, bool hold);
VideoPlay* video_play_start(const char* path, int max_w, int max_h) {
    return vp_make(path, max_w, max_h, false);
}
VideoPlay* video_play_start_held(const char* path, int max_w, int max_h) {
    return vp_make(path, max_w, max_h, true);
}
void video_play_go(VideoPlay* v) {
    if (v) InterlockedExchange(&v->hold, 0);
}
int video_play_live(void) { return (int)g_vp_live; }

static DWORD WINAPI vp_warm_thread(LPVOID a) {
    (void)a;
    HRESULT ci = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    InitOnceExecuteOnce(&g_mf_once, mf_init, NULL, NULL);
    if (g_mf_ok) InitOnceExecuteOnce(&g_gpu_once, gpu_init, NULL, NULL);
    if (SUCCEEDED(ci)) CoUninitialize();
    return 0;
}
void video_play_warm(void) {
    static volatile LONG once = 0;
    if (InterlockedExchange(&once, 1)) return;
    HANDLE th = CreateThread(NULL, 0, vp_warm_thread, NULL, 0, NULL);
    if (th) CloseHandle(th);
}

static VideoPlay* vp_make(const char* path, int max_w, int max_h, bool hold) {
    if (!path) return NULL;
    InitOnceExecuteOnce(&g_mf_once, mf_init, NULL, NULL);
    if (!g_mf_ok) return NULL;
    VideoPlay* v = (VideoPlay*)calloc(1, sizeof(*v));
    if (!v) return NULL;
    if (MultiByteToWideChar(CP_ACP, 0, path, -1, v->path, 1024) <= 0) {
        free(v);
        return NULL;
    }
    v->max_w = max_w < 16 ? 16 : max_w;
    v->max_h = max_h < 16 ? 16 : max_h;
    v->hold = hold ? 1 : 0;
    InitializeCriticalSection(&v->cs);
    InterlockedIncrement(&g_vp_live);
    HANDLE th = CreateThread(NULL, 0, vp_thread, v, 0, NULL);
    if (!th) {
        InterlockedDecrement(&g_vp_live);
        DeleteCriticalSection(&v->cs);
        free(v);
        return NULL;
    }
    CloseHandle(th);
    return v;
}

int video_play_get(VideoPlay* v, int last_seq, unsigned char** buf,
                   size_t* cap, int* w, int* h) {
    if (!v) return -1;
    EnterCriticalSection(&v->cs);
    int seq = v->seq;
    if (seq > 0 && seq != last_seq && v->frame) {
        size_t need = (size_t)v->fw * v->fh * 4;
        if (*cap < need) {
            unsigned char* nb = (unsigned char*)realloc(*buf, need);
            if (nb) {
                *buf = nb;
                *cap = need;
            }
        }
        if (*cap >= need) {
            memcpy(*buf, v->frame, need);
            *w = v->fw;
            *h = v->fh;
        } else {
            seq = last_seq;                // out of memory: keep the old one
        }
    }
    LeaveCriticalSection(&v->cs);
    return seq;
}

void video_play_stop(VideoPlay* v) {
    if (v) InterlockedExchange(&v->stop, 1);
}
