
// test.swift – streams a stereo test tone (raw S16LE, 48 kHz) to the DisplayBolt audio receiver.
//
// Usage (in sender/test/):
//   swift -import-objc-header ../../common/protocol.h audio-test.swift [host] [port] [ppm]
//   host  receiver IP            (default 10.0.0.2)
//   port  receiver audio port    (default 7001)
//   ppm   artificial clock drift (default 0), e.g. 500 = send 0.05 % too fast
//
// Left channel 440 Hz, right channel 660 Hz – so you can check the channel order.
// swift -import-objc-header ../../common/protocol.h audio-test.swift 10.0.0.2 7001

import Foundation
import Network

// MARK: - Config

let args   = CommandLine.arguments
let host   = args.count > 1 ? args[1] : "10.0.0.2"
let port   = NWEndpoint.Port(rawValue: (args.count > 2 ? UInt16(args[2]) : nil) ?? UInt16(DPB_AUDIO_PORT))!
let ppm    = args.count > 3 ? (Double(args[3]) ?? 0) : 0

let rate           = Double(DPB_SAMPLE_RATE)
let framesPerBlock = Int(DPB_AUDIO_BLOCK)    // ≈ 5.3 ms
let freqL          = 440.0
let freqR          = 660.0
let amplitude      = 0.2 * Double(Int16.max) // -14 dBFS, not too loud

// MARK: - Connection

let params = NWParameters.tcp
(params.defaultProtocolStack.transportProtocol as! NWProtocolTCP.Options).noDelay = true
let conn = NWConnection(host: NWEndpoint.Host(host), port: port, using: params)

let ready = DispatchSemaphore(value: 0)
conn.stateUpdateHandler = { state in
    switch state {
    case .ready:          print("connected to \(host):\(port)"); ready.signal()
    case .waiting(let e): print("waiting for receiver: \(e)")
    case .failed(let e):  print("connection failed: \(e)"); exit(1)
    default:              break
    }
}
conn.start(queue: DispatchQueue(label: "net"))
ready.wait()

// MARK: - Tone generator, paced in real time

let blocksPerSecond = rate / Double(framesPerBlock)
let intervalNs = UInt64(1e9 / blocksPerSecond / (1 + ppm * 1e-6))   // ppm > 0 → slightly faster
print(String(format: "streaming %.0f Hz / %.0f Hz, %d frames per block, drift %+.0f ppm",
             freqL, freqR, framesPerBlock, ppm))

let incL = 2 * Double.pi * freqL / rate
let incR = 2 * Double.pi * freqR / rate
var phaseL = 0.0, phaseR = 0.0
var block  = [Int16](repeating: 0, count: framesPerBlock * 2)   // interleaved L R L R …

var next = DispatchTime.now().uptimeNanoseconds
var sent = 0

while true {
    for i in 0..<framesPerBlock {
        block[2 * i]     = Int16(amplitude * sin(phaseL)).littleEndian
        block[2 * i + 1] = Int16(amplitude * sin(phaseR)).littleEndian
        phaseL += incL; if phaseL >= 2 * Double.pi { phaseL -= 2 * Double.pi }
        phaseR += incR; if phaseR >= 2 * Double.pi { phaseR -= 2 * Double.pi }
    }

    let data = block.withUnsafeBytes { Data($0) }
    conn.send(content: data, completion: .contentProcessed { error in
        if let error { print("send error: \(error)"); exit(1) }
    })

    sent += 1
    if sent % Int(blocksPerSecond.rounded()) == 0 { print("\(sent / Int(blocksPerSecond.rounded())) s") }

    // Sleep until the next absolute deadline (no accumulating timing error)
    next += intervalNs
    let now = DispatchTime.now().uptimeNanoseconds
    if next > now { usleep(useconds_t((next - now) / 1000)) }
}
