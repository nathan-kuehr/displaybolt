#ifndef __AUDIO_H__
#define __AUDIO_H__

#include <stddef.h>
#include <stdint.h>

/// @brief Audio sample (signed 16 bit, little-endian).
typedef int16_t AudioSample;

/// @brief Audio frame: one sample per channel (left, right).
typedef AudioSample AudioFrame[2];

/// @brief Read-only info about the opened audio device.
typedef struct Audio {
    uint32_t rate; ///< Sample rate [Hz]
} Audio;

/// @brief Opens and configures the sound card (48 kHz, stereo, S16_LE).
/// @return Audio handle, or NULL on error
const Audio *Audio_open(void);

/// @brief Plays @p n frames, applying drift correction
/// @note Blocking
/// @return 0 on success, negative errno on error
int Audio_write(const Audio *a, const AudioFrame *buf, size_t n);

/// @brief Discards queued audio and resets device
/// @return 0 on success, negative errno on error.
int Audio_reset(const Audio *a);

/// @brief Closes the sound card
void Audio_close(const Audio *a);


#endif // __AUDIO_H__
