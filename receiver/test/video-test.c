// Build:  cmake --build build --target video_test   (in receiver/)

#include "display/display.h"
#include "net/tcp-conn.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

/* ---- Display and tiling ------------------------------------------------- */

#define REFRESH_RATE   60                    // Hz
#define FRAME_DURATION (1000 / REFRESH_RATE) // ms

#define W 2560 // display width in px
#define H 1440 // display height in px

#define TILE_SIZE   32                         // tile edge in px
#define TILE_WIDTH  (W / TILE_SIZE)            // tiles per row
#define TILE_HEIGHT (H / TILE_SIZE)            // tiles per column
#define TILE_NUMBER (TILE_WIDTH * TILE_HEIGHT) // tiles per frame
#define TILE_BYTES                                                             \
    (TILE_SIZE * TILE_SIZE * sizeof(Pixel)) // pixel data per tile

/// Pixel offset of tile (tx, ty)'s top-left corner in the shadow buffer

/// @brief Pixel offset of tile ( @p tx, @p ty )'s top-left corner in the shadow
/// buffer
inline static size_t tile_offset(uint16_t tx, uint16_t ty) {
    return ((size_t) ty * W + tx) * TILE_SIZE;
}

/* ---- Protocol ----------------------------------------------------------- */

#define DISPLAY_BOLT_PORT 7000

#define MAGIC         "DPB1"
#define is_magic(ptr) (memcmp(ptr, MAGIC, 4) == 0)

/// @brief Precedes each packet
typedef union PacketHeader {
    uint32_t enc[3];
    struct {
        uint8_t  magic[sizeof(uint32_t)]; // always "DPB1"
        uint32_t frame_id;                // running frame counter
        uint32_t n_tiles;                 // number of tiles that follow
    } dec;
} PacketHeader;
_Static_assert(sizeof(PacketHeader) == 12, "PacketHeader must be 12 bytes");

/// Precedes each tile's data
typedef union TileHeader {
    uint32_t enc;
    struct {
        uint16_t tx; // tile column
        uint16_t ty; // tile row
    } dec;
} TileHeader;
_Static_assert(sizeof(TileHeader) == 4, "TileHeader must be 4 bytes");

/* ---- Frame state -------------------------------------------------------- */


typedef bool TileMap[TILE_WIDTH][TILE_HEIGHT];

typedef struct FrameLoopContext {
    const TCPConnection *tcp_conn; // current sender
    uint8_t payload[TILE_NUMBER
                    * (TILE_BYTES + sizeof(TileHeader))]; // raw packet body
    Pixel   shadow[W * H];                                // full frame in RAM
    uint8_t parity;   // which stale map is current
    TileMap stale[2]; // changed tiles of the last two frames
} FrameLoopContext;
static FrameLoopContext ctx;

/* ---- Frame loop callbacks ----------------------------------------------- */

/// Copies one tile from the packet into the shadow buffer

/// @brief Copies one tile from @p src into the shadow buffer at position ( @p
/// tx, @p ty)
inline static void blit_tile_to_shadow(const uint8_t *src, uint16_t tx,
                                       uint16_t ty) {
    Pixel *dest = ctx.shadow + tile_offset(tx, ty);

    for (int i = 0; i < TILE_SIZE; i++) {
        memcpy(dest, src, TILE_SIZE * sizeof(Pixel));
        dest += W;
        src  += TILE_SIZE * sizeof(Pixel);
    }
}
/// @brief Update step: receives one packet and writes it to the shadow buffer.
/// @return false when the connection ends or the packet is invalid.
bool receive_packet(void *data) {
    PacketHeader packet;
    TileHeader   tile;

    // Header
    if (TCP_read(ctx.tcp_conn, packet.enc, sizeof packet)) return false;
    if (!is_magic(packet.dec.magic) || packet.dec.n_tiles > TILE_NUMBER)
        return false;

    // All tiles
    size_t to_read = (size_t) packet.dec.n_tiles * (TILE_BYTES + sizeof tile);
    if (TCP_read(ctx.tcp_conn, ctx.payload, to_read)) return false;

    // Fresh stale map
    ctx.parity = !ctx.parity;
    memset(ctx.stale[ctx.parity], 0, sizeof ctx.stale[ctx.parity]);

    // Unpack to shadow
    for (uint32_t i = 0; i < packet.dec.n_tiles; i++) {
        const uint8_t *cursor =
            ctx.payload + (size_t) i * (TILE_BYTES + sizeof tile);
        memcpy(&tile.enc, cursor, sizeof tile);

        if (tile.dec.tx < TILE_WIDTH && tile.dec.ty < TILE_HEIGHT) {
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

    for (int ty = 0; ty < TILE_HEIGHT; ty++) {
        for (int tx = 0; tx < TILE_WIDTH; tx++) {
            if (ctx.stale[0][tx][ty] || ctx.stale[1][tx][ty]) {
                if (Display_blit(d, ctx.shadow, tx * TILE_SIZE, ty * TILE_SIZE,
                                 TILE_SIZE, TILE_SIZE)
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
    TCP_setReadTimeout(conn, 10 * FRAME_DURATION);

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
    return err >= 0 && !Display_wasInterruptIntercepted(d);
}

int main(void) {
    // Display must support exactly W x H, the tiling depends on it
    const Display *d = Display_open((Display_Resolution){W, H});
    if (!d || d->res.w != W || d->res.h != H) {
        Display_close(d);
        return 1;
    }

    // Serve senders one after another until Ctrl+C or an error
    int err = TCP_dispatchConnection(DISPLAY_BOLT_PORT, dispatch_connection,
                                     (void *) d);
    if (err < 0 && err != -EINTR)
        fprintf(stderr, "Server stopped: %s\n", strerror(-err));

    Display_close(d); // restores the original screen
    return err < 0 && err != -EINTR;
}
