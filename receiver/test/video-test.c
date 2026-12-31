// Build:  cmake --build build --target video_test   (in receiver/)

#include "common/protocol.h"
#include "display/display.h"
#include "net/tcp-conn.h"
#include "protocol/protocol.h"

#include <signal.h>
#include <stdio.h>
#include <string.h>

static TCPServer *server = NULL;


static void onSignal(int sig) {
    Display_stop(Display_getHandle());
    TCP_stop(server);
}

int main(void) {
    // Display must support exactly DPB_W x DPB_H, the tiling depends on it
    const Display *d = Display_open((Display_Resolution){DPB_W, DPB_H});
    if (!d || d->res.w != DPB_W || d->res.h != DPB_H) {
        Display_close(d);
        return 1;
    }

    if (!(server = TCP_open(DPB_VIDEO_PORT))) {
        Display_close(d);
        return 1;
    }

    struct sigaction sa = {.sa_handler = onSignal};
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    // Serve senders one after another until Ctrl+C or an error
    int err = TCP_run(server, DPB_serveVideo, (void *) d);
    if (err < 0) fprintf(stderr, "Server stopped: %s\n", strerror(-err));

    TCP_close(server);
    Display_close(d); // restores the original screen
    return err < 0;
}
