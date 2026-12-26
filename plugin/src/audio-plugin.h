#ifndef __AUDIO_PLUGIN_H__
#define __AUDIO_PLUGIN_H__

#include "audio-relay.h"
#include "bridge-device.h"

#include "common/magic.h"

#include "aspl/Context.hpp"
#include "aspl/Plugin.hpp"

#include <shared_mutex>


namespace DPB {

using Context = aspl::Context;
using Plugin  = aspl::Plugin;

class AudioPlugin: public Plugin {
public:
    static const AudioObjectPropertySelector InitializedProperty =
        MAGIC_4CC("dpbi");
    static const AudioObjectPropertySelector VisibleProperty = MAGIC_4CC("dpb"
                                                                         "s");
    static const AudioObjectPropertySelector DeviceUIDNameProperty =
        MAGIC_4CC("dpbu");

    // Constructor
    AudioPlugin(std::shared_ptr<const Context> ctx);

    inline bool initialized() const { return relay_->valid(); }
    inline bool visible() const {
        auto lock = std::shared_lock(mutex_);
        return device_ && HasDevice(device_);
    }

private:
    void replaceDevice(const std::string &name, const std::string &uid);

private:
    CFStringRef       getInitialized() const;
    CFStringRef       getVisible() const;
    void              setVisible(CFStringRef v);
    CFPropertyListRef getDeviceUIDName() const;
    void              setDeviceUIDName(CFPropertyListRef v);

    const std::shared_ptr<AudioRelay> relay_;
    const BridgeDevice::Factory       new_device_;
    std::shared_ptr<BridgeDevice>     device_;
    mutable std::shared_mutex         mutex_;
};

} // namespace DPB


#endif // __AUDIO_PLUGIN_H__
