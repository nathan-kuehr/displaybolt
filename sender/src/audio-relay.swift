//
//  audio-relay.swift
//  sender
//
//  Created by Nathan Kühr on 30.12.26.
//

import CoreAudio
import CxxStdlib

final class AudioRelay {
    private var task: Task<Void, Never>?
    private var plugin = DPB.AudioPluginClient()
    private var info: SessionInfo
    private var deviceID: AudioObjectID?
    private var oldDeviceID: AudioObjectID

    private var conn: TCPConnection<AudioPacket>?

    static let packetDurationNs: UInt64 = 2_000_000  // = 2 ms ~ 2 * 96 frames
    static let maxPacketSize: Int = 128 * Int(DPB_CHANNELS)  // 128 frames

    private var buffer = [AudioSample](repeating: 0, count: maxPacketSize)

    init(info: SessionInfo) throws {
        // Check if plugin & ring buffer
        if !plugin.initialized() {
            throw SenderError.pluginUnavailable
        }
        self.info = info
        self.oldDeviceID = DPB.AudioPluginClient.output()

        // Start TCP stream
        conn = .init(host: info.address, port: UInt16(DPB_AUDIO_PORT), onReady: {})

        // Start function
        try registerDevice()
        DPB.AudioPluginClient.output(deviceID!)
        try startRelay()
    }
    deinit {
        // Restore old device & delete device from list
        DPB.AudioPluginClient.output(oldDeviceID)
        unregisterDevice()
    }

    /// Starts relaying the samples from the shared buffer to the TCP stream
    func startRelay() throws {
        task = Task { [weak self] in
            // Skip all audio written to device before readout
            self?.plugin.ringBuffer()?.skipToLatest()

            do {
                while !Task.isCancelled, let self {
                    try await Task.sleep(nanoseconds: Self.packetDurationNs / 2)

                    let n = self.plugin.ringBuffer()!.read(&buffer, buffer.count)

                    var packet = AudioPacket()
                    packet.addSamples(from: buffer, num: UInt32(n))
                    if let conn { conn.transmit(packet: packet) }
                }
            } catch { return }
            return
        }
    }
    /// Registers the device in the coreaudiod plugin
    func registerDevice() throws {
        let id = plugin.show(std.string(info.name), std.string(info.entry!.uid))

        guard id != kAudioObjectUnknown && plugin.show() else {
            throw SenderError.audioDeviceNotRegistered
        }

        self.deviceID = id
    }
    /// Removes the device from the coreaudiod plugin
    func unregisterDevice() {
        plugin.hide()
    }
}
