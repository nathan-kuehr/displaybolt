//
//  session.swift
//  sender
//
//  Created by Nathan Kühr on 30.12.26.
//

import CoreGraphics
import Foundation

/// Errors that prevent a session from starting
enum SenderError: Error, CustomStringConvertible {
    case displayNotFound(id: CGDirectDisplayID)
    case pluginUnavailable
    case audioDeviceNotRegistered

    var description: String {
        switch self {
        case .displayNotFound(let id): "Display \(id) not found"
        case .pluginUnavailable: "Audio plugin is not installed or not ready"
        case .audioDeviceNotRegistered: "Could not register the audio device in coreaudiod"
        }
    }
}

struct HostEntry: Codable {
    var serialNum: UInt32
    var uid: String

    /// Key for querying in the user defaults
    private static let key = "dpb.known-imacs"

    // Entries are auto loaded and saved
    static var entries: [String: HostEntry] = load() { didSet { save() } }

    /// Registers any iMac with given id in the known hosts
    static func registrate(id: String) -> HostEntry {
        if let entry = entries[id] { return entry }

        // Create new serial num + audio decide UID
        let nextSerialNum = (entries.values.map(\.serialNum).max() ?? 0) + 1
        let e = HostEntry(serialNum: nextSerialNum, uid: UUID().uuidString)

        entries[id] = e
        return e
    }

    /// Loads the entries
    static func load() -> [String: HostEntry] {
        guard let data = UserDefaults.standard.data(forKey: key) else { return [:] }
        do {
            return try JSONDecoder().decode([String: HostEntry].self, from: data)
        } catch {
            print("UserDefault entries unreadble: \(error)")
            return [:]
        }
    }
    /// Saves the entries
    static func save() {
        do {
            let data = try JSONEncoder().encode(entries)
            UserDefaults.standard.set(data, forKey: key)
        } catch {
            print("UserDefault entries unwriteable: \(error)")
        }
    }
}

struct SessionInfo {
    var address: String

    var name: String
    var id: String

    var entry: HostEntry?

    var pxSize: (x: UInt, y: UInt)
    var mmSize: CGSize

    var refreshRate: CGFloat

    /// Registrates self for the list of known iMacs, updating the entry
    mutating func registrate() { entry = HostEntry.registrate(id: id) }
}


final class Session {
    private var videoCapture: VideoCapture?
    private var audioRelay: AudioRelay?

    func start(with info: inout SessionInfo) async {
        // Make sure iMac is registered
        info.registrate()

        // Try to create video handle
        do {
            videoCapture = try await VideoCapture(info: info)
        } catch {
            print("Failed to create screen capture handle: \(error)")
            return
        }
        // Try to create audio handle
        do {
            audioRelay = try AudioRelay(info: info)
        } catch {
            videoCapture = nil
            print("Failed to create audio relay handle: \(error)")
            return
        }
    }

    func stop() {
        videoCapture = nil
        audioRelay = nil
    }
}
