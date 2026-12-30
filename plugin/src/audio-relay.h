#ifndef __AUDIO_RELAY_H__
#define __AUDIO_RELAY_H__

#include "common/shared-mem.h"

#include <aspl/ControlRequestHandler.hpp>
#include <aspl/IORequestHandler.hpp>

namespace DPB {

/// @brief Relay class, connecting the CoreAudio output to the shared ring
/// memory
class AudioRelay: public aspl::ControlRequestHandler,
                  public aspl::IORequestHandler {
public:
    AudioRelay()                   = default;
    AudioRelay(const AudioRelay &) = delete;
    AudioRelay(AudioRelay &&)      = delete;

    /// @brief True if shared mem buf works
    inline bool valid() const { return shared_buf_ && shared_buf_->valid(); }

    // ControlReqHandler overrides
    inline virtual OSStatus OnStartIO() override {
        return shared_buf_->valid() ? kAudioHardwareNoError
                                    : kAudioHardwareNotReadyError;
    }
    // IOReqHandler overrides
    inline void OnWriteMixedOutput(const std::shared_ptr<aspl::Stream> &,
                                   Float64, Float64, const void *buf,
                                   UInt32 bufsize) override {
        shared_buf_->write(
            reinterpret_cast<const SharedAudioRingBuffer::SampleType *>(buf),
            bufsize / sizeof(SharedAudioRingBuffer::SampleType));
    }

private:
    const std::unique_ptr<SharedAudioRingBuffer> shared_buf_ =
        std::make_unique<SharedAudioRingBuffer>(
            SharedAudioRingBuffer::Role::Create);
};

} // namespace DPB


#endif //__AUDIO_RELAY_H__
