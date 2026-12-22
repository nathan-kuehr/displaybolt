#include "audio/audio.h"
#include "display/display.h"
#include "net/tcp-conn.h"
#include "protocol/protocol.h"

#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AUDIO_THREAD 0
#define VIDEO_THREAD 1
#define N_THREADS    2

#define SIG_THREAD_END SIGUSR1 // worker -> main: "I'm done"

static const char *const thread_name[N_THREADS] = {"Audio", "Video"};

static pthread_t  main_thread;
static pthread_t  threads[N_THREADS];
static TCPServer *server[N_THREADS] = {NULL, NULL};

static const Display *display = NULL;
static const Audio   *audio   = NULL;


/// @brief Wakes main's sigwait when a worker ends
static void notify_main(void *ctx) {
    pthread_kill(main_thread, SIG_THREAD_END);
}

/// @brief Stops all workers, also wakes blocked accept/read
static void stop_all(void) {
    Display_stop(display);
    TCP_stop(server[AUDIO_THREAD]);
    TCP_stop(server[VIDEO_THREAD]);
}

static void *audio_thread_main(void *ctx) {
    int err;
    pthread_cleanup_push(notify_main, NULL);

    // Realtime priority against audio dropouts (needs root)
    err = pthread_setschedparam(pthread_self(), SCHED_FIFO,
                                &(struct sched_param){.sched_priority = 20});
    if (err)
        fprintf(stderr, "Audio thread: no realtime priority (%s)\n",
                strerror(err));

    err = TCP_run(server[AUDIO_THREAD], DPB_serveAudio, (void *) audio);

    pthread_cleanup_pop(1);
    return (void *) err;
}

static void *video_thread_main(void *ctx) {
    int err;
    pthread_cleanup_push(notify_main, NULL);

    err = TCP_run(server[VIDEO_THREAD], DPB_serveVideo, (void *) display);

    pthread_cleanup_pop(1);
    return (void *) err;
}

static void *(*const thread_main[N_THREADS])(void *) = {
    [AUDIO_THREAD] = audio_thread_main,
    [VIDEO_THREAD] = video_thread_main,
};


int main(void) {
    bool had_error = false;
    int  started   = 0;
    int  err, sig;

    main_thread = pthread_self();

    // Block before any thread exists: all inherit it, only sigwait gets them
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGINT);
    sigaddset(&set, SIGTERM);
    sigaddset(&set, SIG_THREAD_END);
    pthread_sigmask(SIG_BLOCK, &set, NULL);

    // Open devices
    if (!(audio = Audio_open())) {
        fprintf(stderr, "Cannot open sound card!\n");
        had_error = true;
        goto cleanup;
    }
    // Tiling needs exactly DPB_W x DPB_H
    display = Display_open((Display_Resolution){DPB_W, DPB_H});
    if (!display || display->res.w != DPB_W || display->res.h != DPB_H) {
        fprintf(stderr, "Cannot open graphics card!\n");
        had_error = true;
        goto cleanup;
    }

    // Open servers
    server[AUDIO_THREAD] = TCP_open(DPB_AUDIO_PORT);
    server[VIDEO_THREAD] = TCP_open(DPB_VIDEO_PORT);
    if (!server[AUDIO_THREAD] || !server[VIDEO_THREAD]) {
        fprintf(stderr, "Cannot open TCP server!\n");
        had_error = true;
        goto cleanup;
    }

    // One stop flag for display and servers
    atomic_bool *stop_flag = Display_getStopFlag(display);
    TCP_setStopFlag(server[AUDIO_THREAD], stop_flag);
    TCP_setStopFlag(server[VIDEO_THREAD], stop_flag);

    // Start workers
    for (; started < N_THREADS; started++) {
        err =
            pthread_create(&threads[started], NULL, thread_main[started], NULL);
        if (err) {
            fprintf(stderr, "Cannot create %s thread: %s\n",
                    thread_name[started], strerror(err));
            had_error = true;
            break;
        }
    }

    // Wait for Ctrl+C, SIGTERM or a worker ending
    if (!had_error) sigwait(&set, &sig);
    stop_all();

    // Join started workers
    for (int i = 0; i < started; i++) {
        void *res;
        pthread_join(threads[i], &res);

        err = (int) (intptr_t) res;
        if (err < 0) {
            fprintf(stderr, "%s thread: %s\n", thread_name[i], strerror(-err));
            had_error = true;
        }
    }

cleanup:
    // Only after join, NULL-safe
    TCP_close(server[VIDEO_THREAD]);
    TCP_close(server[AUDIO_THREAD]);
    Display_close(display);
    Audio_close(audio);
    return had_error ? EXIT_FAILURE : EXIT_SUCCESS;
}
