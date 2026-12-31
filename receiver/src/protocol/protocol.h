#ifndef __PROTOCOL_H__
#define __PROTOCOL_H__


#include "common/protocol.h"
#include "net/tcp-conn.h"

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// --------- Packet headers ---------

/// @brief Reads and checks the next packet header
/// @return 0, -EPROTO if the header is invalid, otherwise see TCP_read
inline static int DPB_readVideoHeader(const TCPConnection *conn,
                                      DPBVideoHeader      *header) {
    int err = TCP_read(conn, header->enc, sizeof *header);
    if (err) return err;

    if (header->dec.magic != DPB_VIDEO_MAGIC
        || header->dec.n_tiles > DPB_TILE_NUMBER)
        return -EPROTO;
    return 0;
}

inline static int DPB_readAudioHeader(const TCPConnection *conn,
                                      DPBAudioHeader      *header) {
    int err = TCP_read(conn, header->enc, sizeof *header);
    if (err) return err;

    if (header->dec.magic != DPB_AUDIO_MAGIC
        || header->dec.n_samples % DPB_CHANNELS != 0)
        return -EPROTO;
    return 0;
}

// --------- Receiver dispatcher functions ---------

/// @brief Serves one video sender until it disconnects
/// @param data  The opened Display
bool DPB_serveVideo(const TCPConnection *conn, void *data);

/// @brief Serves one audio sender until it disconnects
/// @param data  The opened Audio
bool DPB_serveAudio(const TCPConnection *conn, void *data);


#endif // __PROTOCOL_H__
