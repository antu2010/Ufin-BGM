#pragma once
#include "../libavutil/avutil.h"
extern "C" { typedef struct AVCodecContext { int width, height, sample_rate; AVSampleFormat sample_fmt; } AVCodecContext;
typedef struct AVPacket { int64_t pts, dts; } AVPacket; }
