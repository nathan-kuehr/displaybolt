#include "protocol.h"
#include "audio/audio.h"

#include <stdio.h>

_Static_assert(sizeof(AudioFrame) == DPB_CHANNELS * sizeof(AudioSample),
               "AudioFrame must match protocol");

bool DPB_serveAudio(const TCPConnection *conn, void *data) {
    const Audio *audio = (Audio *) data;

    AudioFrame buf[DPB_AUDIO_BLOCK];

    printf("Connected: %s:%s\n", conn->peer, conn->service);

    int err;
    while ((err = TCP_read(conn, buf, sizeof buf)) == 0) {
        if ((err = Audio_write(audio, buf, DPB_AUDIO_BLOCK)) < 0) {
            fprintf(stderr, "Audio_write failed: %d\n", err);
            break;
        }
    }

    printf("Disconnected (%d)\n", err);
    Audio_reset(audio);
    return true; // Wait for next
}
