#ifndef __COMMON_PROTOCOL_H__
#define __COMMON_PROTOCOL_H__

#include "magic.h"

#include <assert.h>
#include <stdint.h>

// --------- Video stream (network, little-endian) ---------

#define DPB_VIDEO_PORT  7000
#define DPB_VIDEO_MAGIC MAGIC_4CC("dpbv")

#define DPB_REFRESH_RATE 60                        // Hz
#define DPB_FRAME_MS     (1000 / DPB_REFRESH_RATE) // ms

#define DPB_W 2560 // display width in px
#define DPB_H 1440 // display height in px

#define DPB_BYTES_PER_PIXEL 4                       // BGRA / XRGB8888
#define DPB_TILE_SIZE       32                      // tile edge in px
#define DPB_TILE_WIDTH      (DPB_W / DPB_TILE_SIZE) // tiles per row
#define DPB_TILE_HEIGHT     (DPB_H / DPB_TILE_SIZE) // tiles per column
#define DPB_TILE_NUMBER     (DPB_TILE_WIDTH * DPB_TILE_HEIGHT)    // per frame
#define DPB_TILE_ROW_BYTES  (DPB_TILE_SIZE * DPB_BYTES_PER_PIXEL) // one px row
#define DPB_TILE_BYTES      (DPB_TILE_SIZE * DPB_TILE_ROW_BYTES)  // whole tile

/// @brief Pixel data type
typedef uint32_t Pixel;


/// @brief Precedes each video packet
typedef union DPBVideoHeader {
    uint32_t enc[3];
    struct {
        uint32_t magic;     // always DPB_VIDEO_MAGIC
        uint32_t packet_id; // running frame counter
        uint32_t n_tiles;   // number of tiles that follow
    } dec;
} DPBVideoHeader;
static_assert(sizeof(DPBVideoHeader) == 12, "DPBVideoHeader must be 12 bytes");

/// @brief Precedes each tile's pixel data
typedef union DPBTileHeader {
    uint32_t enc;
    struct {
        uint16_t tx; // tile column
        uint16_t ty; // tile row
    } dec;
} DPBTileHeader;
static_assert(sizeof(DPBTileHeader) == 4, "DPBTileHeader must be 4 bytes");


// --------- Audio stream (network, little-endian) ---------

#define DPB_AUDIO_PORT  7001
#define DPB_AUDIO_MAGIC MAGIC_4CC("dpba")

#define DPB_SAMPLE_RATE 48000 // Hz
#define DPB_CHANNELS    2     // left, right
#define DPB_AUDIO_BLOCK 256   // frames per block

/// @brief Audio sample (signed 16 bit, little-endian).
typedef int16_t AudioSample;

/// @brief Audio frame: one sample per channel (left, right).
typedef AudioSample AudioFrame[2];

/// @brief Precedes each video packet
typedef union DPBAudioHeader {
    uint32_t enc[3];
    struct {
        uint32_t magic;
        uint32_t packet_id; // running frame counter
        uint32_t n_samples; // number of samples that follow
    } dec;
} DPBAudioHeader;
static_assert(sizeof(DPBAudioHeader) == 12, "DPBAudioHeader must be 12 bytes");

// TODO : AUDIO HEADER DECODER UNION

// --------- Audio plugin (properties, through coreaudiod) ---------

#define DPB_PROP_INITIALIZED MAGIC_4CC("dpbi") // "1" / "0", read-only
#define DPB_PROP_VISIBLE     MAGIC_4CC("dpbs") // "1" / "0", device is shown
#define DPB_PROP_DEVICE      MAGIC_4CC("dpbu") // dictionary {"Name", "UID"}

#endif // __COMMON_PROTOCOL_H__
