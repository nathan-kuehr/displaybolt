#ifndef __BRIDGE_DEVICE_H__
#define __BRIDGE_DEVICE_H__

#include "audio-relay.h"

#include <aspl/Device.hpp>

#include <functional>


namespace DPB {

class BridgeDevice: public aspl::Device {
public:
    using Device  = aspl::Device;
    using Context = aspl::Context;
    using Params  = aspl::DeviceParameters;
    using Factory =
        std::function<std::shared_ptr<BridgeDevice>(const std::string &,
                                                    const std::string &)>;

    BridgeDevice(std::shared_ptr<const Context> ctx, const std::string &name,
                 const std::string &uid);
    BridgeDevice(std::shared_ptr<const Context> ctx, const Params &p);

    unsigned int GetTransportType() const override {
        return kAudioDeviceTransportTypeRemoteScreen;
    }

    static Factory makeFactory(std::shared_ptr<const Context> ctx,
                               std::shared_ptr<AudioRelay>    relay) {
        return [=](const std::string &name, const std::string &uid) {
            auto d = std::make_shared<BridgeDevice>(ctx, name, uid);
            d->AddStreamWithControlsAsync(aspl::Direction::Output);
            d->SetIOHandler(relay);
            d->SetControlHandler(relay);
            return d;
        };
    }
};

} // namespace DPB


#endif //__BRIDGE_DEVICE_H__
