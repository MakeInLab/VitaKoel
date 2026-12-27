#include "language.hpp"
#include "player.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/mem.h>
#include <libswresample/swresample.h>
}

void Stream::reset(unsigned offset) {
    stop = paused = eof = complete = ready = false;
    head = tail = 0;
    startSample = samples = offset;
    seeking = offset != 0;
}

bool Stream::replay(unsigned offset) {
    if (!complete || !head || head > capacity) return false;
    tail = 0;
    stop = paused = ready = false;
    eof = true;
    startSample = samples = offset;
    seeking = offset != 0;
    return true;
}

bool Stream::receive(void *context, const unsigned char *data, size_t length) {
    auto &s = *static_cast<Stream *>(context);
    while (length && !s.stop) {
        unsigned w = s.head.load();
        unsigned available = capacity - (w - s.tail.load());
        if (!available) { waitMs(5); continue; }
        unsigned pos = w % capacity;
        size_t n = std::min<size_t>(length, std::min(available, capacity - pos));
        std::memcpy(s.bytes + pos, data, n);
        s.head.store(w + n); // Publier uniquement après la copie.
        data += n;
        length -= n;
    }
    return !s.stop;
}

int Stream::read(void *context, uint8_t *data, int length) {
    auto &s = *static_cast<Stream *>(context);
    unsigned idle = 0;
    while (!s.stop) {
        bool finished = s.eof;
        unsigned r = s.tail.load();
        unsigned available = s.head.load() - r;
        if (available) {
            unsigned pos = r % capacity;
            unsigned n = std::min<unsigned>(length, std::min(available, capacity - pos));
            std::memcpy(data, s.bytes + pos, n);
            s.tail.store(r + n);
            return static_cast<int>(n);
        }
        if (finished) return AVERROR_EOF;
        if (++idle > 5000) return AVERROR(ETIMEDOUT);
        waitMs(5);
    }
    return AVERROR_EXIT;
}

namespace {
// Le même chemin de sortie sert au test sonore et à la musique.
struct Audio {
    Stream &stream;
    Output output;
    int16_t buffer[2 * Stream::block]{};
    int used = 0;
    unsigned skip = stream.startSample;
    bool started = false;

    bool flush() {
        if (!used) return true;
        if (skip) {
            // Les positions sont mesurées après rééchantillonnage, à 48 kHz.
            const auto count = std::min(skip,static_cast<unsigned>(used));
            skip -= count;
            used -= count;
            if (!used) return !stream.stop;
            std::memmove(buffer,buffer+2*count,used*2*sizeof(int16_t));
        }
        stream.seeking=false;
        // Une recherche en pause peut être confirmée sans émettre de son.
        if (stream.paused && !stream.stop) stream.ready=true;
        while (stream.paused && !stream.stop) waitMs(15);
        std::fill(buffer + 2 * used, buffer + 2 * Stream::block, 0);
        if (stream.stop || !output(buffer)) return false;
        started = true;
        stream.samples += used;
        stream.ready=true;
        used = 0;
        return true;
    }

    bool soundCheck() {
        // Trois notes douces, avec une enveloppe pour éviter les clics.
        for (double hz : {329.63, 392.0, 493.88}) {
            for (int i = 0; i < Stream::rate / 2; ++i) {
                double t = double(i) / Stream::rate;
                double volume = std::min(1.0, t * 80) * (1 - 2 * t);
                auto sample = int16_t(3600 * volume * std::sin(6.28318530718 * hz * t));
                buffer[2 * used] = buffer[2 * used + 1] = sample;
                if (++used == Stream::block && !flush()) return false;
            }
        }
        return flush();
    }
};

struct Decoder {
    AVFormatContext *format = avformat_alloc_context();
    AVIOContext *io = nullptr;
    AVCodecContext *codec = nullptr;
    AVPacket *packet = av_packet_alloc();
    AVFrame *frame = av_frame_alloc();
    SwrContext *resampler = nullptr;
    int inputFormat = -1, inputRate = 0, inputChannels = 0;

    ~Decoder() {
        swr_free(&resampler);
        av_frame_free(&frame);
        av_packet_free(&packet);
        avcodec_free_context(&codec);
        avformat_close_input(&format);
        if (io) av_freep(&io->buffer);
        avio_context_free(&io);
    }

    // FFmpeg lit exclusivement les octets déjà reçus par libcurl.
    bool open(Stream &stream) {
        if (!format || !packet || !frame) return false;
        auto *buf = static_cast<uint8_t *>(av_malloc(32768));
        if (!buf) return false;
        io = avio_alloc_context(buf, 32768, 0, &stream, Stream::read, nullptr, nullptr);
        if (!io) { av_free(buf); return false; }
        format->pb = io;
        format->flags |= AVFMT_FLAG_CUSTOM_IO;
        format->probesize = 256 * 1024;
        format->max_analyze_duration = AV_TIME_BASE;
        AVDictionary *options = nullptr;
        av_dict_set(&options, "format_whitelist", "mp3,flac,ogg,wav,aac", 0);
        av_dict_set(&options, "protocol_whitelist", "none", 0);
        int result = avformat_open_input(&format, nullptr, nullptr, &options);
        av_dict_free(&options);
        return result >= 0 && avformat_find_stream_info(format, nullptr) >= 0;
    }

    // Le port principal Vita attend du PCM stéréo 16 bits à 48 kHz.
    bool convert(Audio &audio, bool end) {
        if (!resampler) {
            if (end) return true;
            AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
            if (swr_alloc_set_opts2(&resampler, &stereo, AV_SAMPLE_FMT_S16, Stream::rate,
                    &frame->ch_layout, static_cast<AVSampleFormat>(frame->format),
                    frame->sample_rate, 0, nullptr) < 0 || swr_init(resampler) < 0)
                return false;
            inputFormat = frame->format;
            inputRate = frame->sample_rate;
            inputChannels = frame->ch_layout.nb_channels;
        }
        // Refuser une trame qui ne correspond plus aux plans audio du convertisseur.
        if (!end && (inputFormat != frame->format || inputRate != frame->sample_rate
                     || inputChannels != frame->ch_layout.nb_channels)) return false;
        const uint8_t **input = end ? nullptr : const_cast<const uint8_t **>(frame->extended_data);
        int count = end ? 0 : frame->nb_samples;
        // Une trame décodée peut remplir plusieurs blocs de sortie.
        do {
            uint8_t *dest = reinterpret_cast<uint8_t *>(audio.buffer + 2 * audio.used);
            int n = swr_convert(resampler, &dest, Stream::block - audio.used, input, count);
            if (n < 0) return false;
            if (n == 0) break;
            count = 0;
            audio.used += n;
            if (audio.used < Stream::block) break;
            if (!audio.flush()) return false;
        } while (!audio.stream.stop);
        return true;
    }

    bool decode(Audio &audio, const AVPacket *p) {
        if (avcodec_send_packet(codec, p) < 0) return false;
        while (!audio.stream.stop) {
            int rc = avcodec_receive_frame(codec, frame);
            if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF) return true;
            if (rc < 0 || !convert(audio, false)) return false;
            av_frame_unref(frame);
        }
        return false;
    }
};
} // namespace

std::string play(Stream &stream, Output output, bool demo) {
    Audio audio{stream, output};
    if (demo) return audio.soundCheck() ? "" : tr("Erreur de sortie audio.","Audio output error.");

    Decoder d;
    if (!d.open(stream)) return tr("Flux illisible ou format non pris en charge.","Unreadable stream or unsupported format.");
    const AVCodec *decoder = nullptr;
    int index = av_find_best_stream(d.format, AVMEDIA_TYPE_AUDIO, -1, -1, &decoder, 0);
    if (index < 0 || !decoder) return tr("Aucune piste audio compatible.","No compatible audio track.");
    d.codec = avcodec_alloc_context3(decoder);
    if (!d.codec || avcodec_parameters_to_context(d.codec, d.format->streams[index]->codecpar) < 0)
        return tr("Impossible de préparer le décodeur.","Could not prepare the decoder.");
    d.codec->thread_count = 1;
    if (avcodec_open2(d.codec, decoder, nullptr) < 0) return tr("Codec indisponible.","Codec unavailable.");

    // Le flux brut de Koel n'est pas nécessairement positionnable. Pour un
    // MP3, sauter les paquets horodatés, en gardant une seconde d'amorce
    // pour le réservoir de bits. Les autres codecs passent par le décodeur.
    auto *track = d.format->streams[index];
    const int64_t origin = track->start_time == AV_NOPTS_VALUE ? 0 : track->start_time;
    bool fast = d.codec->codec_id==AV_CODEC_ID_MP3 && audio.skip > Stream::rate;
    int rc = 0;
    while (!stream.stop && (rc = av_read_frame(d.format, d.packet)) >= 0) {
        if (d.packet->stream_index == index && fast) {
            if (d.packet->pts!=AV_NOPTS_VALUE && d.packet->duration>0) {
                auto end = av_rescale_q(d.packet->pts+d.packet->duration-origin,
                                        track->time_base,{1,Stream::rate});
                if (end>0 && end+Stream::rate<stream.startSample) {
                    audio.skip=stream.startSample-static_cast<unsigned>(end);
                    av_packet_unref(d.packet);
                    continue;
                }
            }
            fast=false;
        }
        if (d.packet->stream_index == index && !d.decode(audio, d.packet))
            return tr("Erreur de décodage ou de sortie audio.","Decoding or audio output error.");
        av_packet_unref(d.packet);
    }
    if (stream.stop) return {};
    if (rc != AVERROR_EOF || d.io->error < 0) return tr("Flux interrompu. Vérifie le Wi-Fi.","Stream interrupted. Check Wi-Fi.");
    if (!d.decode(audio, nullptr) || !d.convert(audio, true) || !audio.flush() || !audio.started)
        return tr("Aucun son ou fin de flux invalide.","No audio or invalid end of stream.");
    return {};
}
