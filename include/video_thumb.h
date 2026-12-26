// video_thumb.h - one video frame through Windows Media Foundation.
//
// The fallback for videos the shell has no thumbnail for (some PCs never
// register a thumbnail handler for .mov even though Windows can decode
// the H.264 inside).  Media Foundation is loaded at run time, so the app
// still starts on Windows "N" editions that ship without it - there this
// simply returns false.
#ifndef NOVA_VIDEO_THUMB_H
#define NOVA_VIDEO_THUMB_H

#include <stdbool.h>
#include <stddef.h>

// True for the video names this route is tried on (.mov .mp4 .m4v).
bool video_is_video_name(const char* name);

// A frame ~10% into the video, scaled to fit max_w x max_h (aspect
// kept).  *out_bgra: malloc'ed opaque top-down BGRA, the caller frees.
// Call from a thread that has initialised COM.
bool video_frame_preview(const char* path, int max_w, int max_h,
                         unsigned char** out_bgra, int* out_w, int* out_h);

// Silent, looping playback for the hover preview.  Decoding runs on its
// own thread; frames are fitted into max_w x max_h.  start returns NULL
// when Media Foundation is missing.  stop is instant: the thread notices,
// cleans up and frees the player itself, so never touch it afterwards.
typedef struct VideoPlay VideoPlay;
VideoPlay* video_play_start(const char* path, int max_w, int max_h);
// Copies the newest frame into *buf (grown with realloc, *cap = bytes)
// when its number differs from last_seq.  Returns the frame number
// (0 = nothing decoded yet, -1 = the file cannot be played).
int  video_play_get(VideoPlay* v, int last_seq, unsigned char** buf,
                    size_t* cap, int* w, int* h);
void video_play_stop(VideoPlay* v);
// Made ahead for a file the mouse is likely to hover next: shows its first
// frame and decodes on a little, then waits until play (instant start).
VideoPlay* video_play_start_held(const char* path, int max_w, int max_h);
void video_play_go(VideoPlay* v);
int  video_play_live(void);          // player threads still running
void video_play_rest(void);          // often: gives memory back once none plays
void video_play_warm(void);          // set up MF + the GPU in the background

#endif // NOVA_VIDEO_THUMB_H
