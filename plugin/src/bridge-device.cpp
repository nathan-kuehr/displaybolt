#include "bridge-device.h"

namespace DPB {

static aspl::DeviceParameters default_params = {
    .Manufacturer = "nathankuehr",
    .ModelUID     = "de.displaybolt.audio.model",
    .SerialNumber = "",
    .FirmwareVersion = "",
    .IconURL = "", // TODO
    .ConfigurationApplicationBundleID = "",

    .CanBeDefault                = true,
    .CanBeDefaultForSystemSounds = true,

    .SampleRate   = 48000,
    .ChannelCount = 2,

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
