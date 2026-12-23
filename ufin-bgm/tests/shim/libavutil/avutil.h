// Compile-check shim ONLY: just enough of FFmpeg's declarations for `g++ -fsyntax-only` of the plugin on a PC.
// It is not FFmpeg and is never used for a real build.
#pragma once
#include <stddef.h>
#include <stdint.h>
extern "C" {
typedef struct AVRational { int num, den; } AVRational;
enum AVSampleFormat { AV_SAMPLE_FMT_NONE = -1, AV_SAMPLE_FMT_S16 = 1, AV_SAMPLE_FMT_FLTP = 8 };
#define AV_NOPTS_VALUE ((int64_t)0x8000000000000000ULL)
typedef struct AVFrame { uint8_t **extended_data; int nb_samples; int sample_rate; int64_t pts; } AVFrame;
void *av_malloc(size_t size);
void av_freep(void *ptr);
int64_t av_get_default_channel_layout(int nb_channels);
}
