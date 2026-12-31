//
//  video-capture.swift
//  sender
//
//  Created by Nathan Kühr on 28.12.26.
//

import Foundation
import ScreenCaptureKit

struct VirtualDisplay {
    private var display: CGVirtualDisplay
    let info: SessionInfo
    let id: CGDirectDisplayID

    init?(from info: SessionInfo) {
        guard info.entry != nil else { return nil }

        // Setup settings
        let s = CGVirtualDisplaySettings()
        s.hiDPI = 0
        s.modes = [
            CGVirtualDisplayMode(
                width: info.pxSize.x, height: info.pxSize.y, refreshRate: info.refreshRate)
        ]

        // Setup the descriptor
        let d = CGVirtualDisplayDescriptor()
        d.queue = .main
        d.name = info.name
        d.serialNum = info.entry!.serialNum
        d.vendorID = 0x1234
        d.productID = 0x5678
        d.maxPixelsHigh = UInt32(info.pxSize.y)
        d.maxPixelsWide = UInt32(info.pxSize.x)
        d.sizeInMillimeters = info.mmSize

        self.display = CGVirtualDisplay(descriptor: d)
        self.display.apply(s)

        self.info = info
        self.id = display.displayID
    }

    /// Extends the desktop, if macOS restored this display as a mirror
    ///
    /// macOS remembers the arrangement per vendor, product and serial number.
    /// A mirroring display is inactive and never listed by ScreenCaptureKit.
    func extendIfMirrored() {
        guard CGDisplayMirrorsDisplay(id) != kCGNullDirectDisplay else { return }

        let main = CGMainDisplayID()
        let bounds = CGDisplayBounds(main)

        var cfg: CGDisplayConfigRef?
        guard CGBeginDisplayConfiguration(&cfg) == .success else { return }

        // Set the origins, otherwise this display would become the main one
        CGConfigureDisplayMirrorOfDisplay(cfg, id, kCGNullDirectDisplay)
        CGConfigureDisplayOrigin(cfg, main, 0, 0)
        CGConfigureDisplayOrigin(cfg, id, Int32(bounds.maxX), Int32(bounds.minY))

        let err = CGCompleteDisplayConfiguration(cfg, .forSession)
        if err != .success { print("Failed to extend display \(id): \(err.rawValue)") }
    }
}


final class VideoCapture: NSObject, SCStreamOutput {
    private static let queue = DispatchQueue(label: "dpb.video-capture")

    /// Network connection to receiver - video port
    private var conn: TCPConnection<VideoPacket>?

    private var sendFullFrame = true
    private let display: VirtualDisplay
    private var stream: SCStream

    private var isFirstFrame = true
    private var stride = Int(DPB_W)

    init(info: SessionInfo) async throws {
        display = .init(from: info)!
        stream = try await Self.captureStream(from: display)

        super.init()

        try stream.addStreamOutput(self, type: .screen, sampleHandlerQueue: Self.queue)
        conn = .init(
            host: info.address, port: UInt16(DPB_VIDEO_PORT),
            onReady: { [weak self] in self?.resendFullFrame() }
        )
        try await stream.startCapture()
    }
    deinit {
        stream.stopCapture(completionHandler: { _ in })
    }

    /// Resends a full frame
    func resendFullFrame() {
        Self.queue.async { [weak self] in self?.sendFullFrame = true }
    }
    /// Stream callback - main function
    func stream(
        _ s: SCStream, didOutputSampleBuffer sb: CMSampleBuffer, of type: SCStreamOutputType
    ) {
        dispatchPrecondition(condition: .onQueue(Self.queue))
        guard type == .screen else { return }

        // Get the suppl info
        let info =
            (CMSampleBufferGetSampleAttachmentsArray(sb, createIfNecessary: false)
            as? [[SCStreamFrameInfo: Any]])?.first

        // Extract status and dirty rects
        guard let raw = info?[.status] as? Int else { return }
        guard let status = SCFrameStatus(rawValue: raw) else { return }
        let dirty = info?[.dirtyRects] as? [CGRect]

        var packet: VideoPacket? = nil

        // Fill packet, either with data, either idle (no tile, still header)
        switch status {
        case .complete, .started:
            guard let buf = CMSampleBufferGetImageBuffer(sb) else { return }

            if isFirstFrame {
                onFirstFrame(buf)
                isFirstFrame = false
            }
            packet = packFromBuffer(buf, dirty: dirty)
        case .idle:
            packet = VideoPacket()
        default:
            break
        }

        if let packet, let conn { conn.transmit(packet: packet) }
    }
    /// Check internal pitch / stride
    func onFirstFrame(_ buf: CVPixelBuffer) {
        stride = CVPixelBufferGetBytesPerRow(buf) / MemoryLayout<Pixel>.size
    }
    /// Wraps up the pixel buffer to a video packet
    func packFromBuffer(_ buf: CVPixelBuffer, dirty: [CGRect]?) -> VideoPacket? {
        // Lock access to pixel buffer
        CVPixelBufferLockBaseAddress(buf, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(buf, .readOnly) }

        guard let raw = CVPixelBufferGetBaseAddress(buf) else { return nil }
        let base = raw.assumingMemoryBound(to: Pixel.self)

        var packet = VideoPacket()

        for (tx, ty) in Tile.listFromDirty(sendFullFrame ? nil : dirty) {
            packet.addTile(base, stride, tx, ty)
        }
        sendFullFrame = false
        return packet
    }

    /// Creates a video stream from virtual device
    private static func captureStream(from display: VirtualDisplay) async throws -> SCStream {
        let info = display.info

        let cfg = SCStreamConfiguration()
        cfg.width = Int(info.pxSize.x)
        cfg.height = Int(info.pxSize.y)
        cfg.preservesAspectRatio = true
        cfg.pixelFormat = kCVPixelFormatType_32BGRA
        cfg.minimumFrameInterval = CMTime(value: 1, timescale: CMTimeScale(info.refreshRate))
        cfg.queueDepth = 4
        cfg.showsCursor = true

        let handle = try await Self.findSCDisplay(of: display)

        return SCStream(
            filter: SCContentFilter(display: handle, excludingWindows: []),
            configuration: cfg, delegate: nil)
    }
    /// Finds the SC display associated to the given virtual display
    private static func findSCDisplay(of display: VirtualDisplay) async throws -> SCDisplay {
        for _ in 0..<50 {
            display.extendIfMirrored()
            let content = try await SCShareableContent.current
            if let h = content.displays.first(where: { $0.displayID == display.id }) {
                return h
            }
            try await Task.sleep(for: .milliseconds(200))
        }
        throw SenderError.displayNotFound(id: display.id)
    }
}
