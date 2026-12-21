#ifndef __DISPLAY_H__
#define __DISPLAY_H__

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// @brief Pixel data type
typedef uint32_t Pixel;

/// @brief Resolution width x height
typedef struct Display_Resolution {
    uint16_t w, h;
} Display_Resolution;

/// @brief Display handle
typedef struct Display {
    Pixel             *px;          ///< Backbuffer, valid until next page flip
    uint32_t           stride;      ///< Row stride in pixels
    Display_Resolution res;         ///< Display resolution
    bool               has_control; ///< Display is currently shown
} Display;

/// @brief Update callback for Display_run
/// @param data User data from Display_run
/// @return false terminates the loop
typedef bool (*Display_UpdateFn)(void *data);
/// @brief Drawing callback for Display_run
/// @param d     Display whose backbuffer is being drawn to
/// @param dt_us Time elapsed since the last frame in µs (0 in the first frame)
/// @param data  User data from Display_run
/// @return false terminates the loop
typedef bool (*Display_DrawFn)(const Display *d, uint64_t dt_us, void *data);

/// @brief Open display
/// @param r Desired resolution; {0, 0} = auto mode
/// @return Handle or NULL if an error occurs
const Display *Display_open(Display_Resolution r);
/// @brief Close the display and restore the original image
void Display_close(const Display *d);

int Display_takeControl(const Display *d);
int Display_yieldControl(const Display *d);

/// @brief Waits until the backbuffer is free
/// @note Blocking.
/// @return 0 or -errno
int Display_acquireBuffer(const Display *d);
/// @brief Swaps to displaying the backbuffer during the next v-blank
/// @return 0 or -errno
int Display_flipBuffer(const Display *d);

/// @brief Drawing loop until Display_stop or false is returned by one of the
/// callbacks
/// @param update Update callback that is run during the waiting time for
/// v-blank. Unsafe to write to the px buffer.
/// @param draw Update callack that can be used to draw into the backbuf
/// @return 0 or -errno
int Display_run(const Display *d, Display_UpdateFn update, Display_DrawFn draw,
                void *data);
/// @brief Terminates Display_run after the current frame
/// @note Thread-safe and signal-safe
void Display_stop(const Display *d);
/// @brief Uses @p flag as stop flag instead of the display's own one
/// @param flag Must stay valid until Display_close or the next call; NULL =
/// back to the display's own flag
void Display_setStopFlag(const Display *d, atomic_bool *flag);
/// @brief Returns the stop flag currently in use
atomic_bool *Display_getStopFlag(const Display *d);

/// @brief Copies a rectangle from @p shadow into the back buffer at the same
/// position.
/// @note Call after acquire or in the run's draw callback.
/// @param d       Open display.
/// @param shadow  Full-frame source, `res.w * res.h` pixels, no row padding.
/// @param x, y    Top-left corner in pixels.
/// @param dx, dy  Width and height in pixels.
/// @return 0 on success, -EINVAL on invalid arguments (e.g. off-screen).
int Display_blit(const Display *d, const Pixel *shadow, uint16_t x, uint16_t y,
                 uint16_t dx, uint16_t dy);
/// @brief Returns true if the stop flag is set (Display_stop or the flag given
/// to Display_setStopFlag)
/// @note Thread-safe
bool Display_isStopRequested(const Display *d);

/// @brief Returns the display handle if the display is opened, otherwise NULL
const Display *Display_getHandle(void);

#endif
