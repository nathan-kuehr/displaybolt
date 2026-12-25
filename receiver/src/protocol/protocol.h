#ifndef __PROTOCOL_H__
#define __PROTOCOL_H__


#include "net/tcp-conn.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// --------- Video stream ---------

#define DPB_VIDEO_PORT  7000
#define DPB_VIDEO_MAGIC "DPBV"

#define DPB_REFRESH_RATE 60                        // Hz
#define DPB_FRAME_MS     (1000 / DPB_REFRESH_RATE) // ms

#define DPB_W 2560 // display width in px
#define DPB_H 1440 // display height in px

#define DPB_BYTES_PER_PIXEL 4                              // BGRA / XRGB8888
#define DPB_TILE_SIZE       32                             // tile edge in px
#define DPB_TILE_WIDTH      (DPB_W / DPB_TILE_SIZE)        // tiles per row
#define DPB_TILE_HEIGHT     (DPB_H / DPB_TILE_SIZE)        // tiles per column
#define DPB_TILE_NUMBER (DPB_TILE_WIDTH * DPB_TILE_HEIGHT) // tiles per frame
#define DPB_TILE_BYTES  (DPB_TILE_SIZE * DPB_TILE_SIZE * DPB_BYTES_PER_PIXEL)

/// @brief Precedes each video packet
typedef union DPBVideoHeader {
    uint32_t enc[3];
    struct {
        uint8_t  magic[4]; // always DPB_VIDEO_MAGIC
        uint32_t frame_id; // running frame counter
        uint32_t n_tiles;  // number of tiles that follow
    } dec;
} DPBVideoHeader;
_Static_assert(sizeof(DPBVideoHeader) == 12, "DPBVideoHeader must be 12 bytes");

/// @brief Precedes each tile's pixel data
typedef union DPBTileHeader {
    uint32_t enc;
    struct {
        uint16_t tx; // tile column
        uint16_t ty; // tile row
    } dec;
} DPBTileHeader;
_Static_assert(sizeof(DPBTileHeader) == 4, "DPBTileHeader must be 4 bytes");

// --------- Audio stream ---------

#define DPB_AUDIO_PORT  7001
#define DPB_AUDIO_MAGIC "DPAA"

// TODO : AUDIO HEADER DECODER UNION

// --------- Helpers ---------

/// @brief True if the first 4 bytes at @p p equal @p magic
inline static bool DPB_isMagic(const void *p, const char *magic) {
    return memcmp(p, magic, 4) == 0;
}

// --------- Receiver dispatcher functions ---------

/// @brief Serves one video sender until it disconnects
/// @param data  The opened Display
bool DPB_serveVideo(const TCPConnection *conn, void *data);

/// @brief Serves one audio sender until it disconnects
/// @param data  The opened Audio
bool DPB_serveAudio(const TCPConnection *conn, void *data);


#endif // __PROTOCOL_H__
