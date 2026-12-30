//

import Network

final class TCPConnection<P: Packet> {
    /// Dispatch queue for network connections
    private let queue = DispatchQueue(label: "dpb.network", qos: .userInteractive)

    private let host: String
    private let port: UInt16

    private var conn: NWConnection?
    private var isReady = false

    private let onReady: () -> Void

    private var busy = false
    private var pending: P?


    /// Initializes a TCP connection
    /// - Parameters:
    ///   - host: host address
    ///   - port: port
    ///   - onReady: callback to be executed upo successfull connection
    init(host: String, port: UInt16, onReady: @escaping () -> Void) {
        self.host = host
        self.port = port
        self.onReady = onReady
        self.isReady = false
        queue.async { self.connect() }
    }
    deinit { conn?.cancel() }

    /// Transmits a packet to the host
    func transmit(packet p: P) {
        queue.async { self.enqueue(packet: p) }
    }
    private func enqueue(packet p: P) {
        // Allow execution only on network queue
        dispatchPrecondition(condition: .onQueue(queue))

        guard let conn, isReady, !busy else {
            addToPending(p)
            return
        }

        // Send pending first if not
        if let first = pending {
            pending = nil
            enqueue(packet: first)
        }

        // Start sending
        busy = true
        conn.send(
            content: p.serialize(),
            completion: .contentProcessed { [weak self] error in
                guard let self else { return }
                busy = false

                if let error {
                    print("Packet sending failure (\(host):\(port)): \(error)")
                }

                // Continue sending next if pending
                if let next = pending {
                    pending = nil
                    enqueue(packet: next)
                }
            })
    }
    /// Sets up state update handler and initializes connection
    private func connect() {
        let tcp = NWProtocolTCP.Options()
        tcp.noDelay = true


        let c = NWConnection(
            host: NWEndpoint.Host(host), port: NWEndpoint.Port(rawValue: port)!,
            using: NWParameters(tls: nil, tcp: tcp))

        c.stateUpdateHandler = { [weak self, weak c] state in
            guard let self, let c, c === conn else { return }

            switch state {
            case .ready:
                print("Established connection to \(host):\(port)!")
                isReady = true
                onReady()
            case .waiting(let e):
                print("Waiting on connection \(host):\(port): \(e)")
                isReady = false
                queue.asyncAfter(deadline: .now() + 1) { [weak self] in
                    if let self { self.conn?.restart() }
                }
            case .failed(let e):
                print("Lost connection to \(host):\(port): \(e)")
                isReady = false
                self.conn?.cancel()
                queue.asyncAfter(deadline: .now() + 1) { [weak self] in
                    self?.connect()
                }
            default:
                break
            }
        }

        // Reset
        isReady = false
        busy = false
        pending = nil

        self.conn = c
        c.start(queue: queue)
    }

    private func addToPending(_ p: P) {
        if let old = pending {
            pending = p.merging(old: old)
        } else {
            pending = p
        }
    }
}
