#ifndef __PROTOCOL_H__
#define __PROTOCOL_H__


#include "common/protocol.h"
#include "net/tcp-conn.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// --------- Receiver dispatcher functions ---------

/// @brief Serves one video sender until it disconnects
/// @param data  The opened Display
bool DPB_serveVideo(const TCPConnection *conn, void *data);

/// @brief Serves one audio sender until it disconnects
/// @param data  The opened Audio
bool DPB_serveAudio(const TCPConnection *conn, void *data);


#endif // __PROTOCOL_H__
