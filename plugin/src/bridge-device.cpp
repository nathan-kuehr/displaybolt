#include "bridge-device.h"

#include "common/product.h"
#include "common/protocol.h"

namespace DPB {

static aspl::DeviceParameters default_params = {
    .Manufacturer = DPB_MANUFACTURER,
    .ModelUID     = DPB_MODEL_UID,
    .SerialNumber = "",
    .FirmwareVersion = "",
    .IconURL = "", // TODO
    .ConfigurationApplicationBundleID = "",

    .CanBeDefault                = true,
    .CanBeDefaultForSystemSounds = true,

    .SampleRate   = DPB_SAMPLE_RATE,
    .ChannelCount = DPB_CHANNELS,

    .Latency             = 0, // TODO: later impl feedback from receiver
    .SafetyOffset        = 0,
    .ZeroTimeStampPeriod = 0,

    .ClockIsStable = true,
    .ClockAlgorithm = kAudioDeviceClockAlgorithmSimpleIIR,
    .ClockDomain = 0,

    .EnableMixing          = true,
    .EnableRealtimeTracing = false,
};


BridgeDevice::BridgeDevice(std::shared_ptr<const aspl::Context> ctx, const std::string &name, const std::string &uid):
Device(std::move(ctx), [&]() -> Params {
    Params p = default_params;
    p.Name = name;
    p.DeviceUID = uid;
    return p;
}()) {}

BridgeDevice::BridgeDevice(std::shared_ptr<const aspl::Context> ctx, const Params &p):
Device(std::move(ctx), p) {}

} // namespace DPB
