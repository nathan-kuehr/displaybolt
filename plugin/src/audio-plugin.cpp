#include "audio-plugin.h"
#include "bridge-device.h"

#include "common/cfbridge.h"
#include "common/product.h"
#include "common/protocol.h"


namespace DPB {

AudioPlugin::AudioPlugin(std::shared_ptr<const aspl::Context> ctx):
  aspl::Plugin(ctx, {.Manufacturer = DPB_MANUFACTURER}),
  relay_(std::make_shared<AudioRelay>()),
  new_device_(BridgeDevice::makeFactory(ctx, relay_)),
  device_(nullptr),
  mutex_() {
    RegisterCustomProperty(DPB_PROP_INITIALIZED, *this, &AudioPlugin::getInitialized);
    RegisterCustomProperty(DPB_PROP_VISIBLE, *this, &AudioPlugin::getVisible, &AudioPlugin::setVisible);
    RegisterCustomProperty(DPB_PROP_DEVICE, *this, &AudioPlugin::getDeviceUIDName, &AudioPlugin::setDeviceUIDName);
}

void AudioPlugin::replaceDevice(const std::string &name, const std::string &uid)  {
    if (name.empty() || uid.empty()) return;

    bool was_visible = false;

    auto lock = std::unique_lock(mutex_);
    if (device_) {
        if (device_->GetName() == name && device_->GetDeviceUID() == uid) {
            return;
        }
        was_visible = HasDevice(device_);
        RemoveDevice(device_);
    }

    device_ = new_device_(name, uid);
    if (was_visible) AddDevice(device_);
}

CFStringRef AudioPlugin::getInitialized() const {
    return cfbridge::as<CFStringRef>(initialized());
}
CFStringRef AudioPlugin::getVisible() const {
    return cfbridge::as<CFStringRef>(visible());
}
void AudioPlugin::setVisible(CFStringRef v) {
    auto lock = std::shared_lock(mutex_);

    if (device_) {
        auto op = cfbridge::as<bool>(v) ? &Plugin::AddDevice : &Plugin::RemoveDevice;
        (this->*op)(device_);
    }
}
CFPropertyListRef AudioPlugin::getDeviceUIDName() const {
    cfbridge::Dict map = {{"Name", "-"}, {"UID", "-"}};

    auto lock = std::shared_lock(mutex_);
    if (device_) {
        map = {{"Name", device_->GetName()}, {"UID", device_->GetDeviceUID()}};
    }
    // No Ref here: the caller of a getter takes ownership
    return cfbridge::as<CFPropertyListRef>(map);
}
void AudioPlugin::setDeviceUIDName(CFPropertyListRef v) {
    auto map = cfbridge::as<cfbridge::Dict>(v);

    if (map.count("Name") && map.count("UID")) {
        replaceDevice(map["Name"], map["UID"]);
    }
}

}
