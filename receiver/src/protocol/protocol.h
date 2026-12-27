#ifndef __PROTOCOL_H__
#define __PROTOCOL_H__

// Receiver side, the protocol itself is in common/protocol.h

#include "common/protocol.h"
#include "net/tcp-conn.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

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
