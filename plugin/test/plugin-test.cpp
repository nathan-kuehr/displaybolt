#include "common/product.h"
#include "common/shared-mem.h"
#include "plugin-client.h"

#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <vector>

// SharedAudioRingBuffer would take Role::Create in C++, and delete the memory
// of the running plugin. So open it through the base class
using Ring  = SharedAudioRingBuffer::SharedRingBuffer;
using Clock = std::chrono::steady_clock;

static volatile std::sig_atomic_t stop = 0;

/// @brief Peak of one channel, in dB (0 = full scale)
static double peakDB(const std::vector<int16_t> &s, size_t channel) {
    int peak = 0;
    for (size_t i = channel; i < s.size(); i += 2) {
        peak = std::max(peak, std::abs(int(s[i])));
    }
    return 20 * std::log10(peak / 32768.0); // -inf if silent
}

/// @brief Prints the level until Ctrl+C or the time is over
static size_t printLevel(const Ring &ring, double seconds) {
    std::vector<int16_t> chunk(1 << 16), samples;
    size_t               total = 0;

    ring.skipToLatest();
    auto start = Clock::now(), last = start;

    while (!stop) {
        size_t n = ring.read(chunk.data(), chunk.size());
        samples.insert(samples.end(), chunk.begin(), chunk.begin() + n);
        total += n;

        auto now = Clock::now();
        if (now - last >= std::chrono::milliseconds(100)) {
            if (samples.empty()) {
                printf("\r\033[KNo app is playing");
            } else {
                printf("\r\033[KL %6.1f dB   R %6.1f dB", peakDB(samples, 0),
                       peakDB(samples, 1));
            }
            samples.clear();
            last = now;
        }
        if (seconds > 0
            && std::chrono::duration<double>(now - start).count() >= seconds) {
            break;
        }
        usleep(5000);
    }
    return total / 2;
}

int main(int argc, char **argv) {
    setbuf(stdout, nullptr);
    signal(SIGINT, [](int) { stop = 1; });
    signal(SIGTERM, [](int) { stop = 1; });

    DPB::AudioPluginClient plugin;
    if (!plugin.initialized()) {
        printf("Plugin is not loaded or has no shared memory\n");
        return EXIT_FAILURE;
    } else {
        printf("Plugin found (ID %u) and created the shared memory\n",
               plugin.plugin);
    }
    Ring ring(SharedAudioRingBuffer::AudioName, Ring::Role::Open);
    if (!ring.valid()) {
        printf("Cannot open the shared buffer - check permissions or if it's corrupt\n");
        return EXIT_FAILURE;
    } else {
        printf("Opened the shared buffer and verified magic sign\n");
    }



    AudioObjectID old    = plugin.output();
    AudioObjectID device = plugin.show(DPB_NAME " Test", DPB_BUNDLE_ID ".test");

    bool ok = device && plugin.output(device);
    if (ok) {
        printf("Added test device \"" DPB_NAME " Test\" and routing audio to it\n");
        printf("Play something, stop with Ctrl+C\n");
        size_t frames = printLevel(ring, argc > 1 ? std::atof(argv[1]) : 0);
        printf("\n%zu frames received\n", frames);
        plugin.output(old);
    } else {
        printf("Device did not appear or can't be the output\n");
    }

    plugin.hide();
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
