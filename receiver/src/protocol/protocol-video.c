#include "protocol.h"
#include "display/display.h"

#include <errno.h>
#include <stdio.h>

_Static_assert(sizeof(Pixel) == DPB_BYTES_PER_PIXEL, "Pixel size must match "
                                                     "protocol");


typedef bool TileMap[DPB_TILE_WIDTH][DPB_TILE_HEIGHT];

typedef struct VideoContext {
    const TCPConnection *conn; // current sender
    uint8_t payload[DPB_TILE_NUMBER * (DPB_TILE_BYTES + sizeof(DPBTileHeader))];
    Pixel   shadow[DPB_W * DPB_H]; // full frame in RAM
    uint8_t parity;                // current stale map
    TileMap stale[2];              // changed tiles, last two frames
} VideoContext;

static VideoContext ctx;


/// @brief Pixel offset of tile ( @p tx, @p ty )'s top-left corner in the shadow
/// buffer
inline static size_t tileOffset(uint16_t tx, uint16_t ty) {
    return ((size_t) ty * DPB_W + tx) * DPB_TILE_SIZE;
}

/// @brief Copies one tile from @p src into the shadow buffer at ( @p tx, @p ty
/// )
inline static void blitTileToShadow(const uint8_t *src, uint16_t tx,
                                    uint16_t ty) {
    Pixel *dest = ctx.shadow + tileOffset(tx, ty);

    for (int i = 0; i < DPB_TILE_SIZE; i++) {
        memcpy(dest, src, DPB_TILE_SIZE * sizeof(Pixel));
        dest += DPB_W;
        src  += DPB_TILE_SIZE * sizeof(Pixel);
    }
}

int DPB_readVideoHeader(const TCPConnection *conn, DPBVideoHeader *header) {
    int err = TCP_read(conn, header->enc, sizeof *header);
    if (err) return err;

    if (header->dec.magic != DPB_VIDEO_MAGIC
        || header->dec.n_tiles > DPB_TILE_NUMBER)
        return -EPROTO;
    return 0;
}

static int handlePayload(const TCPConnection *conn, void *data,
                         const DPBVideoHeader *header) {
    VideoContext *ctx = data;
    DPBTileHeader tile;

    size_t to_read =
        (size_t) header->dec.n_tiles * (DPB_TILE_BYTES + sizeof tile);
    int err = TCP_read(conn, ctx->payload, to_read);
    if (err) return err;

    ctx->parity = !ctx->parity;
    memset(ctx->stale[ctx->parity], 0, sizeof ctx->stale[ctx->parity]);

    for (uint32_t i = 0; i < header->dec.n_tiles; i++) {
        const uint8_t *cursor =
            ctx->payload + (size_t) i * (DPB_TILE_BYTES + sizeof tile);
        memcpy(&tile.enc, cursor, sizeof tile);

        if (tile.dec.tx < DPB_TILE_WIDTH && tile.dec.ty < DPB_TILE_HEIGHT) {
            blitTileToShadow(cursor + sizeof tile, tile.dec.tx, tile.dec.ty);
            ctx->stale[ctx->parity][tile.dec.tx][tile.dec.ty] = true;
        }
    }
    return 0;
}

/// @brief Update step: receives one packet into the shadow buffer
static bool receivePacket(void *data) {
    VideoContext  *ctx = data;
    DPBVideoHeader header;

    int err;
    if ((err = DPB_readVideoHeader(ctx->conn, &header))
        || (err = handlePayload(ctx->conn, ctx, &header))) {
        fprintf(stderr, "Video receive: %s\n", strerror(-err));
        return false;
    }
    return true;
}

/// @brief Draw step: copies changed tiles into the back buffer
static bool drawTiles(const Display *d, uint64_t dt, void *data) {
    for (int ty = 0; ty < DPB_TILE_HEIGHT; ty++)
        for (int tx = 0; tx < DPB_TILE_WIDTH; tx++)
            if (ctx.stale[0][tx][ty] || ctx.stale[1][tx][ty])
                if (Display_blit(d, ctx.shadow, tx * DPB_TILE_SIZE,
                                 ty * DPB_TILE_SIZE, DPB_TILE_SIZE,
                                 DPB_TILE_SIZE)
                    < 0)
                    return false;
    return true;
}


bool DPB_serveVideo(const TCPConnection *conn, void *data) {
    const Display *d = data;

    printf("Video connected: %s:%s\n", conn->peer, conn->service);
    ctx.conn = conn;

    // Abort after 30 missed frames
    TCP_setReadTimeout(conn, 30 * DPB_FRAME_MS);

    int err;
    if ((err = Display_takeControl(d)) != 0) {
        fprintf(stderr, "Display_takeControl: %s\n", strerror(-err));
    } else if ((err = Display_run(d, receivePacket, drawTiles, &ctx)) != 0) {
        fprintf(stderr, "Display_run: %s\n", strerror(-err));
    }
    Display_yieldControl(d);

    ctx.conn = NULL;
    printf("Video disconnected.\n");

    // Keep serving unless the display failed or Ctrl+C was pressed
    return err >= 0 && !Display_isStopRequested(d);
}
