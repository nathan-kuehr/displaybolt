#include "protocol.h"
#include "audio/audio.h"

#include <errno.h>
#include <stdio.h>

// The sender transmits continuously, even during silence
#define READ_TIMEOUT_MS 500


typedef struct AudioContext {
    const Audio *audio;

    // Packets vary in size, but drift control is tuned to full blocks
    AudioFrame block[DPB_AUDIO_BLOCK];
    size_t     filled; // frames in block
} AudioContext;

int DPB_readAudioHeader(const TCPConnection *conn, DPBAudioHeader *header) {
    int err = TCP_read(conn, header->enc, sizeof *header);
    if (err) return err;

    if (header->dec.magic != DPB_AUDIO_MAGIC
        || header->dec.n_samples % DPB_CHANNELS != 0)
        return -EPROTO;
    return 0;
}

static int handlePayload(const TCPConnection *conn, void *data,
                         const DPBAudioHeader *header) {
    AudioContext *ctx  = data;
    size_t        left = header->dec.n_samples / DPB_CHANNELS;
    int           err;

    while (left > 0) {
        // Read at most left frames
        size_t to_write = DPB_AUDIO_BLOCK - ctx->filled;
        if (to_write > left) to_write = left;

        if ((err = TCP_read(conn, ctx->block + ctx->filled,
                            to_write * sizeof(AudioFrame)))) {
            return err;
        }
        ctx->filled += to_write;
        left        -= to_write;

        // If block full, write
        if (ctx->filled >= DPB_AUDIO_BLOCK) {
            err = Audio_write(ctx->audio, ctx->block, DPB_AUDIO_BLOCK);
            if (err < 0) {
                fprintf(stderr, "Audio_write failed: %d\n", err);
                return err;
            }
            ctx->filled = 0;
        }
    }
    return 0;
}

bool DPB_serveAudio(const TCPConnection *conn, void *data) {
    AudioContext   ctx = {.audio = data};
    DPBAudioHeader header;

    printf("Audio connected: %s:%s\n", conn->peer, conn->service);
    TCP_setReadTimeout(conn, READ_TIMEOUT_MS);

    int err;
    while (!(err = DPB_readAudioHeader(conn, &header))
           && !(err = handlePayload(conn, &ctx, &header))) {}

    printf("Audio disconnected: %s\n", strerror(-err));
    Audio_reset(ctx.audio);
    return true; // Wait for next
}
