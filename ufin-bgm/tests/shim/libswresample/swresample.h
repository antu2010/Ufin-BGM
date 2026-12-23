#pragma once
#include "../libavutil/avutil.h"
extern "C" {
typedef struct SwrContext SwrContext;
SwrContext *swr_alloc_set_opts(SwrContext *s, int64_t out_ch_layout, AVSampleFormat out_fmt, int out_rate,
                               int64_t in_ch_layout, AVSampleFormat in_fmt, int in_rate, int log_offset, void *log_ctx);
int swr_init(SwrContext *s);
void swr_free(SwrContext **s);
int64_t swr_get_delay(SwrContext *s, int64_t base);
int swr_convert(SwrContext *s, uint8_t **out, int out_count, const uint8_t **in, int in_count);
}
