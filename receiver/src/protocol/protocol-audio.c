#include "protocol.h"
#include "audio/audio.h"

#include <errno.h>
#include <stdio.h>

// The sender transmits continuously, even during silence
#define READ_TIMEOUT_MS 500


static int readHeader(const TCPConnection *conn, size_t *n_frames) {
    DPBAudioHeader header;

    int err = TCP_read(conn, header.enc, sizeof header);
    if (err) return err;

    if (header.dec.magic != DPB_AUDIO_MAGIC
        || header.dec.n_samples % DPB_CHANNELS != 0)
        return -EPROTO;

    *n_frames = header.dec.n_samples / DPB_CHANNELS;
    return 0;
}

bool DPB_serveAudio(const TCPConnection *conn, void *data) {
    const Audio *audio = (Audio *) data;

    // Packets vary in size, but drift control is tuned to full blocks
    AudioFrame block[DPB_AUDIO_BLOCK];

    printf("Audio connected: %s:%s\n", conn->peer, conn->service);
    TCP_setReadTimeout(conn, READ_TIMEOUT_MS);

    int err;

    size_t filled = 0, left = 0;

    while (left > 0 || !(err = readHeader(conn, &left))) {
        // Check for empty packets
        if (left == 0) continue;

        // Read at most left frames
        size_t to_write = DPB_AUDIO_BLOCK - filled;
        if (to_write > left) to_write = left;

        if ((err = TCP_read(conn, block + filled,
                            to_write * sizeof(AudioFrame)))) {
            goto end;
        }
        filled += to_write;
        left   -= to_write;

        // If block full, write
        if (filled >= DPB_AUDIO_BLOCK) {
            if ((err = Audio_write(audio, block, DPB_AUDIO_BLOCK)) < 0) {
                fprintf(stderr, "Audio_write failed: %d\n", err);
                goto end;
            }
            filled = 0;
        }
    }
end:
    printf("Audio disconnected: %s\n", strerror(-err));
    Audio_reset(audio);
    return true; // Wait for next
}
