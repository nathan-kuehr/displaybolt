#include "audio-plugin.h"

#include <aspl/Driver.hpp>


/// @brief Builds the object tree: Driver -> Plugin (devices are added later by the app)
static std::shared_ptr<aspl::Driver> createDriver() {
    auto context = std::make_shared<aspl::Context>();
    auto plugin  = std::make_shared<DPB::AudioPlugin>(context);
    return std::make_shared<aspl::Driver>(context, plugin);
}

/// @brief Entry point, called by coreaudiod. Name has to match DRIVER_ENTRYPOINT in CMakeLists.txt
extern "C" void* CoreAudioEntryPoint(CFAllocatorRef, CFUUIDRef typeUUID) {
    if (!CFEqual(typeUUID, kAudioServerPlugInTypeUUID)) {
        return nullptr;
    }

    // Everything is created once. A second AudioPlugin would replace the shared memory of the first
    static auto driver = createDriver();
    return driver->GetReference();
}
