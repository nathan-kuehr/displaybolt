
// main.swift
import Foundation
import ScreenCaptureKit
import Network
import CoreMedia

// MARK: - protocol

// Values come from common/protocol.h. C numbers arrive as Int32 -> Int
let W = Int(DPB_W), H = Int(DPB_H)
let TILE_SIZE      = Int(DPB_TILE_SIZE)
let TILE_WIDTH     = Int(DPB_TILE_WIDTH)
let TILE_HEIGHT    = Int(DPB_TILE_HEIGHT)
let TILE_ROW_BYTES = Int(DPB_TILE_ROW_BYTES)
let TILE_BYTES     = Int(DPB_TILE_BYTES)
let MAGIC          = Array(DPB_VIDEO_MAGIC.utf8)
let PORT           = NWEndpoint.Port(rawValue: UInt16(DPB_VIDEO_PORT))!
precondition(MAGIC.count == 4, "MAGIC muss genau 4 ASCII-Zeichen haben")

/*  packet:  [magic 4B][frameId u32][n_tiles u32]
            n_tiles × ( [tx u16][ty u16][32×32×4 B BGRA] )
    all little-endian.                                    */

extension Data {
    mutating func appendLE<I: FixedWidthInteger>(_ v: I) {
        Swift.withUnsafeBytes(of: v.littleEndian) { append(contentsOf: $0) }
    }
}

// MARK: - args

enum Mode: String { case extend, mirror }
let args = CommandLine.arguments
let mode = Mode(rawValue: args.count > 1 ? args[1] : "extend") ?? .extend
let host = NWEndpoint.Host(args.count > 2 ? args[2] : "10.0.0.2")
print("Modus: \(mode.rawValue), Ziel: \(host):\(PORT)")

// MARK: - virtual display

var virtualDisplay: CGVirtualDisplay?
if mode == .extend {
    let desc = CGVirtualDisplayDescriptor()
    desc.queue = .main
    desc.name = "iMac TB"
    desc.maxPixelsWide = UInt32(W)
    desc.maxPixelsHigh = UInt32(H)
    desc.sizeInMillimeters = CGSize(width: 597, height: 336)   // 27"
    desc.vendorID = 0x1234; desc.productID = 0x5678; desc.serialNum = 1

    let vd = CGVirtualDisplay(descriptor: desc)
    let settings = CGVirtualDisplaySettings()
    settings.hiDPI = 0
    settings.modes = [CGVirtualDisplayMode(width: UInt(W), height: UInt(H), refreshRate: CGFloat(DPB_REFRESH_RATE))]
    guard vd!.apply(settings) else { fatalError("Display-Einstellungen abgelehnt") }
    virtualDisplay = vd
}

// MARK: - capture + tile differences

final class Sender: NSObject, SCStreamOutput {
    let q = DispatchQueue(label: "capture")
    var prev = [UInt8](repeating: 0, count: W * H * 4)
    var first = true, busy = false
    var pending: CVPixelBuffer?
    var frameId: UInt32 = 0

    func stream(_ s: SCStream, didOutputSampleBuffer sb: CMSampleBuffer, of type: SCStreamOutputType) {
        guard type == .screen,
              let info = (CMSampleBufferGetSampleAttachmentsArray(sb, createIfNecessary: false)
                          as? [[SCStreamFrameInfo: Any]])?.first,
              let raw = info[.status] as? Int,
              let status = SCFrameStatus(rawValue: raw) else { return }

        // print(status.rawValue)   // debug: how often do .idle samples arrive?

        switch status {
        case .complete:
            guard let pb = CMSampleBufferGetImageBuffer(sb) else { return }
            if busy { pending = pb; return }
            send(pb)
        case .idle:
            if !busy { sendEmpty() }          // nothing changed → n_tiles = 0
        default:
            break
        }
    }

    func send(_ pb: CVPixelBuffer) {
        CVPixelBufferLockBaseAddress(pb, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(pb, .readOnly) }
        guard CVPixelBufferGetWidth(pb) == W, CVPixelBufferGetHeight(pb) == H else { return }
        let base = CVPixelBufferGetBaseAddress(pb)!.assumingMemoryBound(to: UInt8.self)
        let bpr  = CVPixelBufferGetBytesPerRow(pb)

        frameId &+= 1
        var msg = Data(capacity: 12 + 256 * (4 + TILE_BYTES))
        msg.append(contentsOf: MAGIC)
        msg.appendLE(frameId)
        msg.appendLE(UInt32(0)) // placeholder, for number of updated tiles

        var count: UInt32 = 0
        prev.withUnsafeMutableBufferPointer { p in
            let old = p.baseAddress!
            for ty in 0..<TILE_HEIGHT {
                for tx in 0..<TILE_WIDTH {
                    let x = tx * TILE_SIZE, y0 = ty * TILE_SIZE

                    var changed = first
                    if !changed {
                        for r in 0..<TILE_SIZE where memcmp(base + (y0 + r) * bpr + x * 4,
                                                            old + ((y0 + r) * W + x) * 4,
                                                            TILE_ROW_BYTES) != 0 {
                            changed = true; break
                        }
                    }
                    guard changed else { continue }

                    count += 1
                    msg.appendLE(UInt16(tx))
                    msg.appendLE(UInt16(ty))
                    for r in 0..<TILE_SIZE {
                        let src = base + (y0 + r) * bpr + x * 4
                        memcpy(old + ((y0 + r) * W + x) * 4, src, TILE_ROW_BYTES)
                        msg.append(src, count: TILE_ROW_BYTES)
                    }
                }
            }
        }
        first = false
        guard count > 0 else { return }

        withUnsafeBytes(of: count.littleEndian) { msg.replaceSubrange(8..<12, with: $0) }
        transmit(msg)
    }

    /// Empty packet (n_tiles = 0): tells the receiver the sender is still alive.
    func sendEmpty() {
        frameId &+= 1
        var msg = Data(capacity: 12)
        msg.append(contentsOf: MAGIC)
        msg.appendLE(frameId)
        msg.appendLE(UInt32(0))
        transmit(msg)
    }

    func transmit(_ msg: Data) {
        busy = true
        conn.send(content: msg, completion: .contentProcessed { [weak self] error in
            if let error { print("Senden fehlgeschlagen: \(error)") }
            self?.q.async {
                guard let self else { return }
                self.busy = false
                if let p = self.pending { self.pending = nil; self.send(p) }
            }
        })
    }
}
let sender = Sender()

// MARK: - tcp reconnecting
// Runs on sender.q, so `conn`, `first` and `busy` are only touched from one queue.

var conn: NWConnection!

func connect() {
    let params = NWParameters.tcp
    (params.defaultProtocolStack.transportProtocol as! NWProtocolTCP.Options).noDelay = true
    let c = NWConnection(host: host, port: PORT, using: params)
    c.stateUpdateHandler = { state in
        switch state {
        case .ready:
            print("verbunden")
            sender.first = true                          // next frame is sent in full
        case .waiting(let e):
            print("warte auf iMac: \(e)")
            sender.q.asyncAfter(deadline: .now() + 1) { c.restart() }
        case .failed(let e):
            print("Verbindung verloren: \(e)")           // e.g. after the Mac woke up
            c.cancel()
            sender.busy = false
            sender.pending = nil
            sender.q.asyncAfter(deadline: .now() + 1) { connect() }
        default:
            break
        }
    }
    conn = c
    c.start(queue: sender.q)
}

// MARK: - start stream

var stream: SCStream?
Task {
    var displayID = CGMainDisplayID()
    if let vd = virtualDisplay {
        try await Task.sleep(for: .seconds(2))
        displayID = vd.displayID
    }
    let content = try await SCShareableContent.current
    guard let d = content.displays.first(where: { $0.displayID == displayID })
    else { fatalError("Display \(displayID) nicht gefunden") }

    let cfg = SCStreamConfiguration()
    cfg.width = W
    cfg.height = H
    cfg.preservesAspectRatio = true
    cfg.pixelFormat = kCVPixelFormatType_32BGRA
    cfg.minimumFrameInterval = CMTime(value: 1, timescale: DPB_REFRESH_RATE)
    cfg.queueDepth = 4
    cfg.showsCursor = true

    let s = SCStream(filter: SCContentFilter(display: d, excludingWindows: []),
                     configuration: cfg, delegate: nil)
    try s.addStreamOutput(sender, type: .screen, sampleHandlerQueue: sender.q)
    try await s.startCapture()
    stream = s
    print("Capture läuft")
    sender.q.async { connect() }
}
dispatchMain()
