// clang-format off
// Build:  cmake --build build --target audio_test   (in receiver/)
// clang-format on

#include "audio/audio.h"
#include "common/protocol.h"
#include "net/tcp-conn.h"

#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static TCPServer *server = NULL;

static void onSignal(int sig) {
    TCP_stop(server);
}

static bool play(const TCPConnection *conn, void *data) {
    const Audio *a = data;
    AudioFrame   buf[DPB_AUDIO_BLOCK];

    printf("Connected: %s:%s\n", conn->peer, conn->service);

    int err;
    while ((err = TCP_read(conn, buf, sizeof buf)) == 0) {
        if ((err = Audio_write(a, buf, DPB_AUDIO_BLOCK)) < 0) {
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

    if (!(server = TCP_open(DPB_AUDIO_PORT))) {
        Audio_close(a);
        return 1;
    }

    struct sigaction sa = {.sa_handler = onSignal};
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    printf("Waiting on port %d ...\n", DPB_AUDIO_PORT);
    int err = TCP_run(server, play, (void *) a);
    if (err < 0) fprintf(stderr, "Server stopped: %s\n", strerror(-err));

    TCP_close(server);
    Audio_close(a);
    return err < 0 ? 1 : 0;
}
