// bgm_ffmpeg_min.cpp -- keeps unused FFmpeg codecs and demuxers out of the plugin (and so out of its memory).
//
// FFmpeg finds components through generated lists (allcodecs.o, allformats.o, ...). Anything on those lists is linked
// in with all its static tables, and --gc-sections cannot drop it. The plugin only ever plays AAC in MP4, so it
// defines the list functions itself: the linker then never takes FFmpeg's list objects, nor what they reference.
//
// If a build fails with "multiple definition" of one of these, something needed another symbol from the same FFmpeg
// object: add that symbol here too. `make BGM_FULL_FFMPEG=1` builds without this file.
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
extern AVCodec ff_aac_decoder;
extern AVInputFormat ff_mov_demuxer;
}
#include <cstring>

#if LIBAVCODEC_VERSION_MAJOR != 58
#error "bgm_ffmpeg_min.cpp is written for FFmpeg 4.x (libavcodec 58): check it, or build with BGM_FULL_FFMPEG=1"
#endif

extern "C" {

// ---- codecs: the AAC decoder only ----
AVCodec* avcodec_find_decoder(enum AVCodecID id) { return id == AV_CODEC_ID_AAC ? &ff_aac_decoder : nullptr; }
AVCodec* avcodec_find_decoder_by_name(const char* name) { return name && !strcmp(name, "aac") ? &ff_aac_decoder : nullptr; }
AVCodec* avcodec_find_encoder(enum AVCodecID) { return nullptr; }
AVCodec* avcodec_find_encoder_by_name(const char*) { return nullptr; }
const AVCodec* av_codec_iterate(void** opaque) {
    if (*opaque) return nullptr;
    *opaque = &ff_aac_decoder;
    return &ff_aac_decoder;
}
AVCodec* av_codec_next(const AVCodec* c) { return c ? nullptr : &ff_aac_decoder; }
void avcodec_register(AVCodec*) {}
void avcodec_register_all(void) {}

// ---- demuxers: MP4 only; no muxers ----
const AVInputFormat* av_demuxer_iterate(void** opaque) {
    if (*opaque) return nullptr;
    *opaque = &ff_mov_demuxer;
    return &ff_mov_demuxer;
}
AVInputFormat* av_iformat_next(const AVInputFormat* f) { return f ? nullptr : &ff_mov_demuxer; }
const AVOutputFormat* av_muxer_iterate(void**) { return nullptr; }
AVOutputFormat* av_oformat_next(const AVOutputFormat*) { return nullptr; }
void av_register_all(void) {}
void av_register_input_format(AVInputFormat*) {}
void av_register_output_format(AVOutputFormat*) {}

// ---- no parsers, no bitstream filters ----
const AVCodecParser* av_parser_iterate(void**) { return nullptr; }
AVCodecParser* av_parser_next(const AVCodecParser*) { return nullptr; }
void av_register_codec_parser(AVCodecParser*) {}
const AVBitStreamFilter* av_bsf_iterate(void**) { return nullptr; }
const AVBitStreamFilter* av_bsf_next(void**) { return nullptr; }
const AVBitStreamFilter* av_bsf_get_by_name(const char*) { return nullptr; }
const AVClass* ff_bsf_child_class_next(const AVClass*) { return nullptr; }
const AVClass* ff_bsf_child_class_iterate(void**) { return nullptr; }    // newer snapshots, such as FFmpeg-wiiu

} // extern "C"
