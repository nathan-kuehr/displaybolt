// clang-format off
// Build:  gcc -O2 -Wall test/audio-test.c audio.c tcp-conn.c -o audio_test $(pkg-config --cflags --libs alsa)
// clang-format on

#include "../audio.h"
#include "../tcp-conn.h"

#include <stdbool.h>
#include <stdio.h>

#define PORT  7001
#define BLOCK 256 // frames per block, must match test.swift

static bool play(const TCPConnection *conn, void *data) {
    const Audio *a = data;
    AudioFrame   buf[BLOCK];

    printf("Connected: %s:%s\n", conn->peer, conn->service);

    int err;
    while ((err = TCP_read(conn, buf, sizeof buf)) == 0) {
        if ((err = Audio_write(a, buf, BLOCK)) < 0) {
            fprintf(stderr, "Audio_write failed: %d\n", err);
            break;
        }
    }

    printf("Disconnected (%d)\n", err);
    Audio_reset(a);
    return true; // Wait for next
}

int main(void) {
    const Audio *a = Audio_open();
    if (!a) return 1;

    printf("Waiting on port %d ...\n", PORT);
    int err = TCP_dispatchConnection(PORT, play, (void *) a);

    Audio_close(a);
    return err < 0 ? 1 : 0;
}
