#include "plugin-client.h"

#include "common/product.h"
#include "common/protocol.h"

#include <unistd.h>

namespace DPB {


AudioPluginClient::AudioPluginClient(): plugin(getPluginID()), ring_buf_(std::make_unique<SharedAudioRingBuffer>(SharedAudioRingBuffer::Role::Open)) {}


bool AudioPluginClient::visible() const noexcept  {
    return cfbridge::as<bool>(get<CFStringRef>(plugin, DPB_PROP_VISIBLE));
}

bool AudioPluginClient::visible(bool s) const noexcept {
    return set(plugin, DPB_PROP_VISIBLE, cfbridge::make<CFStringRef>(s));
}

bool AudioPluginClient::initialized() const noexcept {
    return ring_buf_->valid() && plugin != kAudioObjectUnknown && cfbridge::as<bool>(get<CFStringRef>(plugin, DPB_PROP_INITIALIZED));
}

AudioObjectID AudioPluginClient::show(const std::string &name, const std::string &uid) const {
    auto map = cfbridge::make<CFPropertyListRef>(cfbridge::Dict{{"Name", name}, {"UID", uid}});
    set(plugin, DPB_PROP_DEVICE, map);
    show();

    std::optional<AudioObjectID> id = std::nullopt;

    for (int i = 0; i < 100 && !id.has_value(); i++) {
        if (i) usleep(50000); // 50 ms
        id = find(kAudioHardwarePropertyTranslateUIDToDevice, uid);
    }

    return id.value_or(kAudioObjectUnknown);
}

AudioObjectID AudioPluginClient::output() {
    return get<AudioObjectID>(kAudioObjectSystemObject,
                                kAudioHardwarePropertyDefaultOutputDevice).value_or(kAudioObjectUnknown);
}

bool AudioPluginClient::output(AudioObjectID device) {
    return set(kAudioObjectSystemObject,
                kAudioHardwarePropertyDefaultOutputDevice, device);
}


std::optional<AudioObjectID> AudioPluginClient::find(
    Selector sel, const std::string &xid) {
    AudioObjectPropertyAddress addr = {
        .mSelector = sel,
        .mScope = kAudioObjectPropertyScopeGlobal,
        .mElement = kAudioObjectPropertyElementMain
    };

    auto xid_ref = cfbridge::make<CFStringRef>(xid);
    CFStringRef xid_cf = xid_ref.get();

    AudioObjectID id;
    UInt32 size = sizeof(id);

    OSStatus err = AudioObjectGetPropertyData(kAudioObjectSystemObject, &addr, sizeof(xid_cf), &xid_cf, &size, &id);

    return (err || id == kAudioObjectUnknown) ? std::nullopt : std::optional(id);
}

AudioObjectID AudioPluginClient::getPluginID()  {
    return find(kAudioHardwarePropertyTranslateBundleIDToPlugIn, DPB_BUNDLE_ID).value_or(kAudioObjectUnknown);
}
}
