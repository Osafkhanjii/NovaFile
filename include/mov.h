// mov.h - fast thumbnails for QuickTime .mov files.
//
// Windows ships no Apple ProRes codec, so Explorer (and the shell
// thumbnail route NovaFile uses for videos) shows a blank icon for every
// ProRes .mov - the standard delivery format in VFX / editing.  NovaFile
// reads the container itself and decodes ONE frame of a ProRes track
// (every profile: Proxy, LT, 422, HQ, 4444, 4444 XQ; progressive or
// interlaced) from its 8x8 block averages alone - a 1/8 resolution
// picture, in a few milliseconds even for 4K.  Pure C, no libraries.
//
// Other codecs (H.264, HEVC, ...) return false: the caller then uses the
// shell, and Media Foundation after that.
#ifndef NOVA_MOV_H
#define NOVA_MOV_H

#include <stdbool.h>
#include <stddef.h>

// True for a ".mov" file name (case-insensitive).
bool mov_is_mov_name(const char* name);

// Decode a preview of the ProRes video track that fits max_w x max_h
// (aspect kept, never larger than 1/8 of the frame).  On success
// *out_bgra is a malloc'ed, opaque, top-down BGRA buffer the caller
// frees.  False = not a ProRes .mov, or a damaged one.
bool mov_preview_mem(const unsigned char* data, size_t size, int max_w, int max_h,
                     unsigned char** out_bgra, int* out_w, int* out_h);
bool mov_preview_file(const char* path, int max_w, int max_h,
                      unsigned char** out_bgra, int* out_w, int* out_h);
// Hover playback of a ProRes .mov (Windows cannot play one): the video
// track's frame count and rate, then any frame by its index (wraps).
bool mov_prores_frames(const unsigned char* data, size_t size,
                       unsigned* count, double* fps);
bool mov_preview_mem_at(const unsigned char* data, size_t size, long long frame,
                        int max_w, int max_h,
                        unsigned char** out_bgra, int* out_w, int* out_h);
// Any codec: where frame `frame` (wraps) of the video track is, and the
// track's codec, frame size / depth, frame count and rate.
typedef struct {
    char fourcc[4];
    unsigned long long off;
    unsigned size, count;
    double fps;
    int w, h, depth;
} MovFrame;
bool mov_frame_ref(const unsigned char* data, size_t size, long long frame,
                   MovFrame* out);
// QuickTime Animation (24 / 32 bit): draws one frame's changes onto the
// previous frame (top-down BGRA, w x h).  False = damaged.
bool mov_qtrle_apply(const unsigned char* f, size_t n, int depth,
                     unsigned char* bgra, int w, int h);

#endif // NOVA_MOV_H
