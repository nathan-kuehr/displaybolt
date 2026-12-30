#ifndef __PLUGIN_CLIENT_H__
#define __PLUGIN_CLIENT_H__

#include "common/cfbridge.h"
#include "common/shared-mem.h"

#include <CoreAudio/CoreAudio.h>

#include <optional>
#include <string>


namespace DPB {

/// @brief Controls the installed plugin from another process (sender, tests)
class AudioPluginClient {
public:
    using Selector = AudioObjectPropertySelector;

    // Constructor
    AudioPluginClient();

    /// @brief Checks if the device is shown
    bool visible() const noexcept;
    /// @brief Shows / hides the device, false on error
    bool visible(bool s) const noexcept;

    /// @brief Shows the current device, false on error
    inline bool show() const { return visible(true); }
    /// @brief Hides the current device, false on error
    inline bool hide() const { return visible(false); }

    /// @brief True if plugin is loaded and its shared mem works
    bool initialized() const noexcept;

    /// @brief Sets name and UID, shows the device, returns its ID (0 on
    /// timeout)
    AudioObjectID show(const std::string &name, const std::string &uid) const;


    /// @brief ID of the default output device (0 on error)
    static AudioObjectID output();
    /// @brief Sets the default output device, false on error
    static bool output(AudioObjectID device);

    /// @brief Returns the ring buffer
    inline SharedAudioRingBuffer *ringBuffer() const noexcept {
        return ring_buf_.get();
    }

private:
    /// @brief Reads a property: Ref<T> for CF reference types, else optional<T>
    template<class T> static auto get(AudioObjectID id, Selector sel);

    /// @brief Writes a property, false on error
    template<class T>
    static bool set(AudioObjectID id, Selector sel, const T &value);

    /// @brief Finds ID of plugin (bundle ID) or device (UID)
    static std::optional<AudioObjectID> find(Selector           sel,
                                             const std::string &xid);

    /// @brief Gets the ID of the plugin (0 if not installed)
    static AudioObjectID getPluginID();

public:
    /// @brief ID of the plugin (0 if not installed)
    const AudioObjectID plugin;

private:
    std::unique_ptr<SharedAudioRingBuffer> ring_buf_;
};

template<class T>
inline auto AudioPluginClient::get(AudioObjectID id, Selector sel) {
    AudioObjectPropertyAddress addr = {.mSelector = sel,
                                       .mScope =
                                           kAudioObjectPropertyScopeGlobal,
                                       .mElement =
                                           kAudioObjectPropertyElementMain};

    T      value;
    UInt32 size = sizeof(T);

    OSStatus err =
        AudioObjectGetPropertyData(id, &addr, 0, nullptr, &size, &value);

    if constexpr (cfbridge::isCFReferenceType<T>) {
        return cfbridge::Ref<T>(err ? nullptr : value);
    } else {
        return err ? std::nullopt : std::optional(value);
    }
}

template<class T>
inline bool AudioPluginClient::set(AudioObjectID id, Selector sel,
                                   const T &value) {
    AudioObjectPropertyAddress addr = {.mSelector = sel,
                                       .mScope =
                                           kAudioObjectPropertyScopeGlobal,
                                       .mElement =
                                           kAudioObjectPropertyElementMain};

    if constexpr (cfbridge::isRef<T>) {
        auto p = value.get();
        return !AudioObjectSetPropertyData(id, &addr, 0, nullptr, sizeof(p),
                                           &p);
    } else {
        return !AudioObjectSetPropertyData(id, &addr, 0, nullptr, sizeof(T),
                                           &value);
    }
}


} // namespace DPB


#endif // __PLUGIN_CLIENT_H__
