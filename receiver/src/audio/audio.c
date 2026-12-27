#include "audio.h"

#include "common/protocol.h"

#include <alsa/asoundlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>


// Audio device config
#define ACCESS_FMT      SND_PCM_ACCESS_RW_INTERLEAVED
#define SAMPLE_TYPE     SND_PCM_FORMAT_S16
#define STREAM_RATE     DPB_SAMPLE_RATE
#define SOUND_CARD_PATH "plughw:0,0"

#define PERIOD_TIME_MS 5
#define BUFFER_TIME_MS 40

// Drift control (DC) config
#define DC_ALPHA                  0.02
#define DC_TARGET_BUFFER_LEVEL_MS 15
#define DC_KP                     16.0                         // fps / ms
#define DC_KI   (DC_KP * DC_KP / (4.0 * STREAM_RATE / 1000.0)) // fps / ms*s
#define DC_UMAX 50.0                                           // fps

#ifdef AUDIO_DC_DEBUG
#define DC_DEBUG
#define DC_DEBUG_FREQ 2 // Hz
#endif                  // AUDIO_DC_DEBUG

#define frames_to_ms(f, as_type)  (as_type)((double) (f) * 1000 / STREAM_RATE)
#define ms_to_frames(ms, as_type) (as_type)((double) (ms) * STREAM_RATE / 1000)

#define guard(err, ...)                                                        \
    do {                                                                       \
        int _err = (err);                                                      \
        if (_err < 0) {                                                        \
            fprintf(stderr, __VA_ARGS__);                                      \
            return _err;                                                       \
        }                                                                      \
    } while (0)

#define clamp(x, _min, _max)                                                   \
    ({                                                                         \
        __typeof__(x)    _x  = (x);                                            \
        __typeof__(_min) _mn = (_min);                                         \
        __typeof__(_max) _mx = (_max);                                         \
        _x < _mn ? _mn : (_x > _mx ? _mx : _x);                                \
    })

typedef struct AudioDriftCtrl {
    bool   init;
    double avg_level_ms;
    double e_int; // [ms*s]
    double accum_frames;

#ifdef DC_DEBUG
    struct {
        double t; // [s] since last print
        int    drops, dups;
    } debug;
#endif
} AudioDriftCtrl;

typedef struct AudioALSAContext {
    snd_pcm_t        *handle;
    snd_pcm_uframes_t buffer_size;
    snd_pcm_uframes_t period;
} AudioALSAContext;

typedef struct AudioImpl {
    Audio public;
    bool  init;

    /// @brief ALSA context handle
    AudioALSAContext alsa;

    /// @brief Drift control & state vars
    AudioDriftCtrl drift_ctrl;
} AudioImpl;

static AudioImpl audio = {.init = false};

/* =============================================================================
 */

static int setupSWParams(AudioALSAContext *ctx) {
    int                  err;
    snd_pcm_sw_params_t *sw;
    snd_pcm_sw_params_alloca(&sw);

    err = snd_pcm_sw_params_current(ctx->handle, sw);
    guard(err, "No configs found: %s\n", snd_strerror(err));

    err = snd_pcm_sw_params_set_start_threshold(
        ctx->handle, sw,
        ms_to_frames(DC_TARGET_BUFFER_LEVEL_MS, snd_pcm_uframes_t));
    guard(err, "Unable to set start threshold: %s\n", snd_strerror(err));

    err = snd_pcm_sw_params_set_avail_min(ctx->handle, sw, ctx->period);
    guard(err, "Unable to set avail min: %s\n", snd_strerror(err));

    err = snd_pcm_sw_params(ctx->handle, sw);
    guard(err, "Unable to set sw params: %s\n", snd_strerror(err));
    return 0;
}
static int setupHWParams(AudioALSAContext *ctx) {
    int                  err;
    snd_pcm_hw_params_t *p;
    snd_pcm_hw_params_alloca(&p);

    err = snd_pcm_hw_params_any(ctx->handle, p);
    guard(err, "No configs found: %s\n", snd_strerror(err));


    // Set interleaved format
    err = snd_pcm_hw_params_set_access(ctx->handle, p, ACCESS_FMT);
    guard(err, "Interleaved unavailable: %s\n", snd_strerror(err));

    // Set sample format
    err = snd_pcm_hw_params_set_format(ctx->handle, p, SAMPLE_TYPE);
    guard(err, "Sample format not available: %s\n", snd_strerror(err));

    // Set stereo sound
    err = snd_pcm_hw_params_set_channels(ctx->handle, p, 2);
    guard(err, "2 channels unavailable: %s\n", snd_strerror(err));

    // Set the stream rate
    unsigned int rate = STREAM_RATE;
    err = snd_pcm_hw_params_set_rate_near(ctx->handle, p, &rate, 0);
    guard(err, "Rate %uHz not available: %s\n", STREAM_RATE, snd_strerror(err));
    if (STREAM_RATE != rate) {
        fprintf(stderr, "Rate doesn't match (requested %uHz, get %uHz)\n",
                STREAM_RATE, rate);
        return -EINVAL;
    }

    // Set buffer time
    snd_pcm_uframes_t buffer_size;
    unsigned int      buffer_time_us = BUFFER_TIME_MS * 1000;
    err = snd_pcm_hw_params_set_buffer_time_near(ctx->handle, p,
                                                 &buffer_time_us, NULL);
    guard(err, "Unable to set buffer time %u ms: %s\n", BUFFER_TIME_MS,
          snd_strerror(err));
    err = snd_pcm_hw_params_get_buffer_size(p, &buffer_size);
    guard(err, "Unable to get buffer size: %s\n", snd_strerror(err));

    // Set period time
    snd_pcm_uframes_t period_size;
    unsigned int      period_time_us = PERIOD_TIME_MS * 1000;
    err = snd_pcm_hw_params_set_period_time_near(ctx->handle, p,
                                                 &period_time_us, NULL);
    guard(err, "Unable to set period time %u ms: %s\n", PERIOD_TIME_MS,
          snd_strerror(err));
    err = snd_pcm_hw_params_get_period_size(p, &period_size, NULL);
    guard(err, "Unable to get period size: %s\n", snd_strerror(err));

    // Write to device
    err = snd_pcm_hw_params(ctx->handle, p);
    guard(err, "Unable to set hw params: %s\n", snd_strerror(err));

    *ctx = (AudioALSAContext){.handle      = ctx->handle,
                              .buffer_size = buffer_size,
                              .period      = period_size};
    return 0;
}

static snd_pcm_sframes_t AudioDriftCtrl_getFillLevel(AudioImpl *a,
                                                     size_t pending_frames) {
    snd_pcm_sframes_t delay;
    int               err = snd_pcm_delay(a->alsa.handle, &delay);
    if (err < 0) return err;

    // Sawtooth fill profile, so add half the triangle's height as a mean fill
    // level
    return delay + (snd_pcm_sframes_t) (pending_frames / 2);
}
static int AudioDriftCtrl_update(AudioDriftCtrl *d, double level_ms,
                                 size_t n_frames) {
    const double dt = (double) n_frames / STREAM_RATE; // [s]

    if (!d->init) {
        *d = (AudioDriftCtrl){.init = true, .avg_level_ms = level_ms};
        return 0;
    }

    /*  < CONTROL THEORETIC PART > :
     * L : level [ms]
     * e : error [ms] : level - target_level
     *
     * d : drift [fps]
     * u : rate of change command [fps]
     *
     * L' = (d-u) / STREAM_RATE * 1000
     *    = (d-u) / 48
     *
     * u = PI control = Kp * e + Ki * ∫e*dt
     *
     * ==> e'' + Kp/48 * e' + Ki/48 * e = 0
     *
     * aperiodic limit: Kp^2 / (4*48) = Ki
     *
     * --> choose Kp and adapt Ki
     */

    d->avg_level_ms += DC_ALPHA * (level_ms - d->avg_level_ms);
    const double e   = d->avg_level_ms - DC_TARGET_BUFFER_LEVEL_MS; // [ms]

    const double u_p = DC_KP * e, u_i = DC_KI * d->e_int; // [fps]
    const double u       = u_p + u_i;
    const double u_apply = clamp(u, -DC_UMAX, DC_UMAX);

    // Anti-windup: integrate only if not saturated or if e and u of different
    // sign
    if (u == u_apply || (e * u < 0)) d->e_int += e * dt;

    int correct      = 0;
    d->accum_frames += u_apply * dt;
    if (d->accum_frames >= +1.0) {
        d->accum_frames -= 1.0;
        correct          = +1;
    } else if (d->accum_frames <= -1.0) {
        d->accum_frames += 1.0;
        correct          = -1;
    }

#ifdef DC_DEBUG
    d->debug.t += dt;
    if (correct) *((correct > 0) ? &d->debug.drops : &d->debug.dups) += 1;
    if (d->debug.t >= 1.0 / DC_DEBUG_FREQ) {
        fprintf(stderr,
                "[Drift Control] level %5.2f ms   avg %5.2f ms   e %+5.2f ms  "
                "|  P %+6.2f   I %+6.2f   u %+6.2f fps  |  drift ≈ %+6.1f ppm  "
                "|  drop %d   dup %d\n",
                level_ms, d->avg_level_ms, e, u_p, u_i, u_apply,
                u_i / STREAM_RATE * 1e6, d->debug.drops, d->debug.dups);
        memset(&d->debug, 0, sizeof(d->debug));
    }
#endif

    return correct;
}
static void AudioDriftCtrl_reset(AudioDriftCtrl *d) {
    *d = (AudioDriftCtrl){
        .init         = false,
        .avg_level_ms = 0,
        .e_int        = 0,
    };
}
static int AudioDriftCtrl_run(AudioImpl *a, size_t n_frames) {
    double level_ms =
        frames_to_ms(AudioDriftCtrl_getFillLevel(a, n_frames), double);
    if (level_ms < 0) return 0;
    return AudioDriftCtrl_update(&a->drift_ctrl, level_ms, n_frames);
}

static int writeAll(AudioImpl *a, const AudioFrame *buf, size_t n) {
    while (n > 0) {
        snd_pcm_sframes_t wf = snd_pcm_writei(a->alsa.handle, buf, n);

        if (wf == -EPIPE)
            AudioDriftCtrl_reset(&a->drift_ctrl); // Underrun occurred
        if (wf < 0) {
            int err = snd_pcm_recover(a->alsa.handle, wf, 0);
            if (err < 0) return err;
            continue;
        }
        buf += wf;
        n   -= (size_t) wf;
    }
    return 0;
}


const Audio *Audio_open(void) {
    if (audio.init) return &audio.public;

    AudioImpl a = {0};
    int       err;

    // Open sound card in alsa
    err = snd_pcm_open(&a.alsa.handle, SOUND_CARD_PATH, SND_PCM_STREAM_PLAYBACK,
                       0);
    if (err < 0) {
        fprintf(stderr, "Cannot open sound card '%s': %s\n", SOUND_CARD_PATH,
                snd_strerror(err));
        return NULL;
    }

    // Setup hardware & software params for the device
    if (setupHWParams(&a.alsa) < 0 || setupSWParams(&a.alsa) < 0) {
        snd_pcm_close(a.alsa.handle);
        return NULL;
    }
    if (snd_pcm_state(a.alsa.handle) != SND_PCM_STATE_PREPARED) {
        snd_pcm_close(a.alsa.handle);
        return NULL;
    }

    AudioDriftCtrl_reset(&a.drift_ctrl);
    a.public = (Audio){.rate = STREAM_RATE};
    a.init   = true;

    audio = a;
    return &audio.public;
}

int Audio_reset(const Audio *public) {
    AudioImpl *a = (AudioImpl *) public;
    if (!a || !a->init) return -EINVAL;

    snd_pcm_drop(a->alsa.handle);
    AudioDriftCtrl_reset(&a->drift_ctrl);

    return snd_pcm_prepare(a->alsa.handle);
}

void Audio_close(const Audio *public) {
    AudioImpl *a = (AudioImpl *) public;
    if (!a || !a->init) return;

    snd_pcm_drop(a->alsa.handle);
    snd_pcm_close(a->alsa.handle);

    *a = (AudioImpl){0};
}

int Audio_write(const Audio *public, const AudioFrame *buf, size_t n_frames) {
    AudioImpl *a = (AudioImpl *) public;
    if (!a || !a->init) return -EINVAL;
    if (n_frames == 0) return 0;

    int correct = AudioDriftCtrl_run(a, n_frames);
    if (correct > 0) n_frames -= 1; // drop last frame

    int err = writeAll(a, buf, n_frames);
    if (err < 0) return err;

    if (correct < 0)
        err = writeAll(a, &buf[n_frames - 1], 1); // play last frame twice
    return err;
}
