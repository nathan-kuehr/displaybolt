#include "protocol.h"
#include "audio/audio.h"

#include <errno.h>
#include <stdio.h>

// The sender transmits continuously, even during silence
#define READ_TIMEOUT_MS 500

_Static_assert(sizeof(AudioFrame) == DPB_CHANNELS * sizeof(AudioSample),
               "AudioFrame must match protocol");

/// @brief Reads and checks the next packet header
/// @return 0, -EPROTO if the header is invalid, otherwise see TCP_read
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
    size_t     filled = 0;

    printf("Audio connected: %s:%s\n", conn->peer, conn->service);
    TCP_setReadTimeout(conn, READ_TIMEOUT_MS);

    int    err;
    size_t left; // frames left in the current packet
    while ((err = readHeader(conn, &left)) == 0) {
        while (left > 0) {
            size_t n = DPB_AUDIO_BLOCK - filled;
            if (n > left) n = left;

            if ((err = TCP_read(conn, block + filled, n * sizeof *block)))
                goto end;
            filled += n;
            left   -= n;

            if (filled < DPB_AUDIO_BLOCK) continue;
            if ((err = Audio_write(audio, block, filled)) < 0) {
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
