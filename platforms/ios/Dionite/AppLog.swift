// ============================================================================
// Dionite — AppLog.
//
// Local, on-device logging for the iOS host. Every line is appended to
// Documents/Logs/dionite.log, which (together with the save files in
// Documents/) is visible in the Files app under On My iPhone > Dionite.
//
// Fatal signal crashes are written to Documents/Logs/crash.log by a minimal
// async-signal-safe handler (pre-opened descriptor + write(2) only), then the
// signal is re-raised with the default action so the system report still runs.
// Uncaught Objective-C exceptions are recorded the same way.
// ============================================================================
import Foundation
import Darwin
import UIKit
import os

/// File descriptor for Documents/Logs/crash.log, opened once at install so the
/// signal handler never has to allocate or open anything.
private var gCrashDescriptor: Int32 = -1

private func writeCrashStatic(_ text: StaticString) {
    guard gCrashDescriptor >= 0 else { return }
    text.withUTF8Buffer { buffer in
        guard let base = buffer.baseAddress else { return }
        _ = write(gCrashDescriptor, base, buffer.count)
    }
}

private func crashSignalName(_ sig: Int32) -> StaticString {
    switch sig {
    case SIGABRT: return "SIGABRT"
    case SIGILL: return "SIGILL"
    case SIGSEGV: return "SIGSEGV"
    case SIGFPE: return "SIGFPE"
    case SIGBUS: return "SIGBUS"
    case SIGTRAP: return "SIGTRAP"
    default: return "UNKNOWN"
    }
}

private func appCrashSignalHandler(_ sig: Int32) {
    writeCrashStatic("\n=== CRASH: fatal signal ")
    writeCrashStatic(crashSignalName(sig))
    writeCrashStatic(" ===\n")
    _ = signal(sig, SIG_DFL)
    _ = raise(sig)
}

final class AppLog {
    static let shared = AppLog()

    private let directoryURL: URL
    private let fileURL: URL
    private let previousURL: URL
    private let crashURL: URL
    private let queue = DispatchQueue(label: "com.dionite.shatteredwilds.log")
    private let timestamp: DateFormatter
    private let logger = Logger(subsystem: "com.dionite.shatteredwilds", category: "app")
    private let maxBytes: UInt64 = 512 * 1024

    /// Documents/Logs on the device.
    var directoryPath: String { return directoryURL.path }
    var filePath: String { return fileURL.path }

    private init() {
        let base = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask).first
            ?? URL(fileURLWithPath: NSTemporaryDirectory(), isDirectory: true)
        directoryURL = base.appendingPathComponent("Logs", isDirectory: true)
        fileURL = directoryURL.appendingPathComponent("dionite.log")
        previousURL = directoryURL.appendingPathComponent("dionite.previous.log")
        crashURL = directoryURL.appendingPathComponent("crash.log")
        timestamp = DateFormatter()
        timestamp.locale = Locale(identifier: "en_US_POSIX")
        timestamp.dateFormat = "yyyy-MM-dd HH:mm:ss.SSS"
        try? FileManager.default.createDirectory(at: directoryURL,
                                                 withIntermediateDirectories: true)
    }

    /// Must be called once at launch, before any other game code runs.
    func install() {
        guard gCrashDescriptor < 0 else { return }
        gCrashDescriptor = open(crashURL.path, O_WRONLY | O_CREAT | O_APPEND, 0o644)

        NSSetUncaughtExceptionHandler { exception in
            AppLog.shared.recordException(exception)
        }
        let signals: [Int32] = [SIGABRT, SIGILL, SIGSEGV, SIGFPE, SIGBUS, SIGTRAP]
        for sig in signals {
            _ = signal(sig, appCrashSignalHandler)
        }

        let plist = Bundle.main.infoDictionary
        let version = plist?["CFBundleShortVersionString"] as? String ?? "?"
        let build = plist?["CFBundleVersion"] as? String ?? "?"
        let device = UIDevice.current
        let documents = directoryURL.deletingLastPathComponent().path
        info("===== Dionite \(version) (\(build)) | iOS \(device.systemVersion) | "
            + "\(device.model) =====")
        info("Documents: \(documents)")
        info("Log file: \(fileURL.path)")
    }

    func info(_ message: String) { emit("INFO", message) }
    func warn(_ message: String) { emit("WARN", message) }
    func error(_ message: String) { emit("ERROR", message) }

    func recordException(_ exception: NSException) {
        let symbols = exception.callStackSymbols.joined(separator: "\n")
        let text = "\n=== CRASH: uncaught exception \(exception.name.rawValue) ===\n"
            + "reason: \(exception.reason ?? "none")\n"
            + "\(symbols)\n"
        guard let data = text.data(using: .utf8) else { return }
        data.withUnsafeBytes { raw in
            guard let base = raw.baseAddress else { return }
            _ = write(gCrashDescriptor, base, raw.count)
        }
    }

    private func emit(_ level: String, _ message: String) {
        let line = "\(timestamp.string(from: Date())) [\(level)] \(message)\n"
        logger.info("\(line, privacy: .public)")
        queue.sync {
            append(line)
        }
    }

    private func append(_ line: String) {
        guard let data = line.data(using: .utf8) else { return }
        let fm = FileManager.default
        if let attrs = try? fm.attributesOfItem(atPath: fileURL.path),
           let size = attrs[.size] as? NSNumber,
           size.uint64Value > maxBytes {
            try? fm.removeItem(at: previousURL)
            try? fm.moveItem(at: fileURL, to: previousURL)
        }
        if !fm.fileExists(atPath: fileURL.path) {
            _ = fm.createFile(atPath: fileURL.path, contents: nil, attributes: nil)
        }
        guard let handle = try? FileHandle(forWritingTo: fileURL) else { return }
        defer { _ = try? handle.close() }
        _ = try? handle.seekToEnd()
        _ = try? handle.write(contentsOf: data)
    }
}
