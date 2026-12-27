// Build:  cmake --build build --target video_test   (in receiver/)

#include "common/protocol.h"
#include "display/display.h"
#include "net/tcp-conn.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>

/* ---- Tiling -------------------------------------------------------------- */

/// @brief Pixel offset of tile ( @p tx, @p ty )'s top-left corner in the shadow
/// buffer
inline static size_t tile_offset(uint16_t tx, uint16_t ty) {
    return ((size_t) ty * DPB_W + tx) * DPB_TILE_SIZE;
}

#define is_magic(ptr) (memcmp(ptr, DPB_VIDEO_MAGIC, 4) == 0)

/* ---- Frame state -------------------------------------------------------- */


typedef bool TileMap[DPB_TILE_WIDTH][DPB_TILE_HEIGHT];

typedef struct FrameLoopContext {
    const TCPConnection *tcp_conn; // current sender
    uint8_t
        payload[DPB_TILE_NUMBER
                * (DPB_TILE_BYTES + sizeof(DPBTileHeader))]; // raw packet body
    Pixel   shadow[DPB_W * DPB_H]; // full frame in RAM
    uint8_t parity;                // which stale map is current
    TileMap stale[2];              // changed tiles of the last two frames
} FrameLoopContext;
static FrameLoopContext ctx;

/* ---- Frame loop callbacks ----------------------------------------------- */

/// Copies one tile from the packet into the shadow buffer

/// @brief Copies one tile from @p src into the shadow buffer at position ( @p
/// tx, @p ty)
inline static void blit_tile_to_shadow(const uint8_t *src, uint16_t tx,
                                       uint16_t ty) {
    Pixel *dest = ctx.shadow + tile_offset(tx, ty);

    for (int i = 0; i < DPB_TILE_SIZE; i++) {
        memcpy(dest, src, DPB_TILE_SIZE * sizeof(Pixel));
        dest += DPB_W;
        src  += DPB_TILE_SIZE * sizeof(Pixel);
    }
}
/// @brief Update step: receives one packet and writes it to the shadow buffer.
/// @return false when the connection ends or the packet is invalid.
bool receive_packet(void *data) {
    DPBVideoHeader packet;
    DPBTileHeader  tile;

    // Header
    if (TCP_read(ctx.tcp_conn, packet.enc, sizeof packet)) return false;
    if (!is_magic(packet.dec.magic) || packet.dec.n_tiles > DPB_TILE_NUMBER)
        return false;

    // All tiles
    size_t to_read =
        (size_t) packet.dec.n_tiles * (DPB_TILE_BYTES + sizeof tile);
    if (TCP_read(ctx.tcp_conn, ctx.payload, to_read)) return false;

    // Fresh stale map
    ctx.parity = !ctx.parity;
    memset(ctx.stale[ctx.parity], 0, sizeof ctx.stale[ctx.parity]);

    // Unpack to shadow
    for (uint32_t i = 0; i < packet.dec.n_tiles; i++) {
        const uint8_t *cursor =
            ctx.payload + (size_t) i * (DPB_TILE_BYTES + sizeof tile);
        memcpy(&tile.enc, cursor, sizeof tile);

        if (tile.dec.tx < DPB_TILE_WIDTH && tile.dec.ty < DPB_TILE_HEIGHT) {
            blit_tile_to_shadow(cursor + sizeof tile, tile.dec.tx, tile.dec.ty);
            ctx.stale[ctx.parity][tile.dec.tx][tile.dec.ty] = true;
        }
    }
    return true;
}

/// @brief Draw step: copies changed tiles into the back buffer.
bool draw_to_display(const Display *d, uint64_t dt, void *data) {
    (void) dt;
    (void) data;

    for (int ty = 0; ty < DPB_TILE_HEIGHT; ty++) {
        for (int tx = 0; tx < DPB_TILE_WIDTH; tx++) {
            if (ctx.stale[0][tx][ty] || ctx.stale[1][tx][ty]) {
                if (Display_blit(d, ctx.shadow, tx * DPB_TILE_SIZE,
                                 ty * DPB_TILE_SIZE, DPB_TILE_SIZE,
                                 DPB_TILE_SIZE)
                    < 0)
                    return false;
            }
        }
    }
    return true;
}

/* ---- Connection handling ------------------------------------------------ */

/// @brief Runs the frame loop for one sender.
bool dispatch_connection(const TCPConnection *conn, void *data) {
    const Display *d = data;

    printf("Connected: %s:%s\n", conn->peer, conn->service);
    ctx.tcp_conn = conn;

    // Abort after 10 missed frames
    TCP_setReadTimeout(conn, 10 * DPB_FRAME_MS);

    int err;
    if ((err = Display_takeControl(d)) != 0) {
        errno = -err;
        perror("Display_takeControl");
    }
    if ((err = Display_run(d, receive_packet, draw_to_display, NULL)) != 0) {
        errno = -err;
        perror("Display_run");
    }
    Display_yieldControl(d);

    ctx.tcp_conn = NULL;
    printf("Disconnected.\n");

    // Keep serving unless the display failed or Ctrl+C was pressed
    return err >= 0 && !Display_isStopRequested(d);
}

static TCPServer *server = NULL;


static void onSignal(int sig) {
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
    // One flag stops both the frame loop and the server
    TCP_setStopFlag(server, Display_getStopFlag(d));

    struct sigaction sa = {.sa_handler = onSignal};
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    // Serve senders one after another until Ctrl+C or an error
    int err = TCP_run(server, dispatch_connection, (void *) d);
    if (err < 0) fprintf(stderr, "Server stopped: %s\n", strerror(-err));

    TCP_close(server);
    Display_close(d); // restores the original screen
    return err < 0;
}
