//
//  packet.swift
//  sender
//
//  Created by Nathan Kühr on 28.12.26.
//

import Foundation
import Synchronization

extension Data {
    /// Appends any fixed with integer in little endian format to the
    mutating func appendLittleEndian<I: FixedWidthInteger>(_ x: I) {
        Swift.withUnsafeBytes(of: x.littleEndian) { self.append(contentsOf: $0) }
    }
}


/// Shared counter by all packet instances of specific type
final class FrameID: Sendable {
    private let value = Atomic<UInt32>(0)

    var current: UInt32 { value.load(ordering: .relaxed) }

    func next() -> UInt32 {
        value.wrappingAdd(1, ordering: .relaxed).newValue
    }
}

// MARK: C union header extension

/// Marks raw C structs and unions from protocol.h
protocol PacketHeader {
    static var frameID: FrameID { get }
    static func make() -> Self
}
extension DPBVideoHeader: PacketHeader {
    static let frameID = FrameID()
    static func make() -> Self {
        var h = Self()
        h.dec.magic = dpb_video_magic()
        h.dec.packet_id = Self.frameID.next()
        h.dec.n_tiles = 0
        return h
    }
}
extension DPBAudioHeader: PacketHeader {
    static let frameID = FrameID()
    static func make() -> Self {
        var h = Self()
        h.dec.magic = dpb_audio_magic()
        h.dec.packet_id = Self.frameID.next()
        h.dec.n_frames = 0
    }
}
extension DPBTileHeader {
    init(tx: Int, ty: Int) {
        self.init()
        self.dec.tx = UInt16(tx)
        self.dec.ty = UInt16(ty)
    }
    func index() -> Int {
        return Tile.index(tx: Int(self.dec.tx), ty: Int(self.dec.ty))
    }
}

// MARK: Base for all packets

protocol Packet {
    associatedtype H: PacketHeader
    var header: H { get set }
    var body: Data { get set }

    init()
    /// Merging when bottleneck in TCP connection
    func merging(old: Self) -> Self
}
extension Packet {
    static var headerSize: Int { MemoryLayout<H>.size }
    static var emptyBody: Data { Data(count: headerSize) }

    /// Serializes the packet, preparing for sending over thunderbolt TCP/IP
    func serialize() -> Data {
        var out = body
        withUnsafeBytes(of: header) {
            out.replaceSubrange(0..<Self.headerSize, with: $0)
        }
        return out
    }
}

// MARK: Tiles & video

enum Tile {
    typealias Header = DPBTileHeader

    /// Size (side length) of an individual tile
    static let size = Int(DPB_TILE_SIZE)

    /// Display width in number of tiles
    static let width = Int(dpb_tile_width())
    /// Display height in number of tiles
    static let height = Int(dpb_tile_height())
    /// Number of tiles in the full display
    static let number = Int(dpb_tile_number())

    /// Bytes per tile content
    static let bytes = Int(dpb_tile_bytes())
    /// Bytes per tile header + content
    static let bytesWithHeader = MemoryLayout<DPBTileHeader>.size + bytes


    static func offset(tx: Int, ty: Int, stride: Int = width * size) -> Int {
        return (tx + ty * stride) * size
    }

    static func index(tx: Int, ty: Int) -> Int {
        return ty * Tile.width + tx
    }
}

struct VideoPacket: Packet {
    var header: DPBVideoHeader = .make()
    var body: Data = Self.emptyBody

    /// Keeping track of the updated tiles in flat tile map
    private var updating: [Bool] = [Bool](repeating: false, count: Tile.number)

    /// Appends the specified tile for sending
    mutating func addTile(_ base: UnsafePointer<Pixel>, _ stride: Int, _ tx: Int, _ ty: Int) {
        body.reserveCapacity(Tile.bytesWithHeader)

        // Send tile coordinates first
        body.appendLittleEndian(Tile.Header(tx: tx, ty: ty).enc)

        let start = base + Tile.offset(tx: tx, ty: ty, stride: stride)

        // Then the body
        for row in 0..<Tile.size {
            let src = UnsafeBufferPointer(start: start + row * stride, count: Tile.size)  // count is in px
            body.append(src)
        }
        header.dec.n_tiles += 1
        updating[Tile.index(tx: tx, ty: ty)] = true
    }

    func merging(old: VideoPacket) -> VideoPacket {
        // Append to new only the tiles that are not in new but in old
        let todo = zip(old.updating, updating).map { $0 && !$1 }

        var r = self
        withUnsafeBytes(of: old.body) { raw in
            for offset in stride(from: Self.headerSize, to: raw.count, by: Tile.bytesWithHeader) {
                let h = raw.loadUnaligned(fromByteOffset: offset, as: DPBTileHeader.self)
                let i = Int(h.dec.ty) * Tiles.Width + Int(h.dec.tx)
                guard todo[i] else { continue }

                r.body.append(contentsOf: raw[offset..<offset + Tile.bytesWithHeader])
                r.updating[i] = true
                r.header.dec.n_tiles += 1
            }
        }
        return r
    }
}

// Mark: Audio

struct AudioPacket: Packet {
    var header: DPBAudioHeader = .make()
    var body: Data = Self.emptyBody

    func merging(old: AudioPacket) -> AudioPacket {
        var r = old
        r.body.append(self.body)
        r.header.dec.n_frames &+= self.header.dec.n_frames
        return r
    }
}
