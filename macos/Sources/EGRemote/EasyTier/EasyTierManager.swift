import AppKit
import Foundation

/// Detects and controls the official `easytier-core` binary. EGRemote does not
/// bundle or download EasyTier; it only launches the binary the user installed,
/// with the TOML config the user chooses.
@MainActor
final class EasyTierManager {
    enum State: Equatable {
        case unknown
        case notInstalled
        case stopped
        case running
        case failed(Int32)
    }

    /// Directory where the one-click installer places `easytier-core`.
    static let installDirectoryURL = URL(fileURLWithPath: NSHomeDirectory())
        .appendingPathComponent("Library/Application Support/EGRemote/EasyTier", isDirectory: true)

    private static let bundledSearchPaths = [
        "\(installDirectoryURL.path)/easytier-core",
        "/usr/local/bin/easytier-core",
        "/opt/homebrew/bin/easytier-core",
        "\(NSHomeDirectory())/.local/bin/easytier-core"
    ]

    private(set) var state: State = .unknown
    private(set) var lastExitCode: Int32?
    private(set) var detectedBinary: String?

    private var process: Process?
    private var terminationObserver: NSObjectProtocol?
    private var drainedPipes: [Pipe] = []

    var configPath: String? {
        get { UserDefaults.standard.string(forKey: "EasyTierConfigPath") }
        set { UserDefaults.standard.set(newValue, forKey: "EasyTierConfigPath") }
    }

    var onChange: (() -> Void)?

    func refresh() {
        detectedBinary = Self.resolveBinary()
        state = detectedBinary == nil ? .notInstalled : (process == nil ? .stopped : .running)
        onChange?()
    }

    static func resolveBinary() -> String? {
        for path in bundledSearchPaths {
            if FileManager.default.isExecutableFile(atPath: path) { return path }
        }
        // One-click archives may keep easytier-core in a nested architecture folder.
        if let enumerator = FileManager.default.enumerator(
            at: installDirectoryURL,
            includingPropertiesForKeys: [.isRegularFileKey],
            options: [.skipsHiddenFiles]
        ) {
            for case let item as URL in enumerator {
                if item.lastPathComponent == "easytier-core",
                   FileManager.default.isExecutableFile(atPath: item.path) {
                    return item.path
                }
            }
        }
        // PATH lookup via `which easytier-core`.
        let which = Process()
        which.executableURL = URL(fileURLWithPath: "/usr/bin/which")
        which.arguments = ["easytier-core"]
        let pipe = Pipe()
        which.standardOutput = pipe
        which.standardError = Pipe()
        do {
            try which.run()
            which.waitUntilExit()
            guard which.terminationStatus == 0 else { return nil }
            let output = String(data: pipe.fileHandleForReading.readDataToEndOfFile(), encoding: .utf8)?
                .trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
            return output.isEmpty ? nil : output
        } catch {
            return nil
        }
    }

    func pickConfig() {
        let panel = NSOpenPanel()
        panel.allowsMultipleSelection = false
        panel.canChooseDirectories = false
        panel.canChooseFiles = true
        panel.allowedFileTypes = ["toml", "ini", "conf"]
        if let existing = configPath, !existing.isEmpty {
            panel.directoryURL = URL(fileURLWithPath: existing).deletingLastPathComponent()
        }
        guard panel.runModal() == .OK, let url = panel.url else { return }
        configPath = url.path
        onChange?()
    }

    private func drain(_ pipe: Pipe) {
        pipe.fileHandleForReading.readabilityHandler = { handle in
            if handle.availableData.isEmpty {
                handle.readabilityHandler = nil
            }
        }
    }

    private func stopDrainingPipes() {
        for pipe in drainedPipes {
            pipe.fileHandleForReading.readabilityHandler = nil
        }
        drainedPipes.removeAll()
    }

    private func clearTerminationObserver() {
        if let terminationObserver {
            NotificationCenter.default.removeObserver(terminationObserver)
            self.terminationObserver = nil
        }
    }

    func start() {
        clearTerminationObserver()
        stopDrainingPipes()
        guard let binary = detectedBinary ?? Self.resolveBinary() else {
            state = .notInstalled
            onChange?()
            return
        }
        detectedBinary = binary
        guard let configPath, !configPath.isEmpty,
              FileManager.default.fileExists(atPath: configPath) else {
            state = .failed(1)
            lastExitCode = 1
            onChange?()
            return
        }
        let proc = Process()
        proc.executableURL = URL(fileURLWithPath: binary)
        proc.arguments = ["-c", configPath]
        let stdout = Pipe()
        let stderr = Pipe()
        proc.standardOutput = stdout
        proc.standardError = stderr
        proc.standardInput = FileHandle.nullDevice
        terminationObserver = NotificationCenter.default.addObserver(
            forName: Process.didTerminateNotification, object: proc, queue: .main
        ) { [weak self] _ in
            MainActor.assumeIsolated {
                guard let self, self.process === proc else { return }
                self.clearTerminationObserver()
                self.stopDrainingPipes()
                self.process = nil
                let code = proc.terminationStatus
                self.lastExitCode = code
                self.state = code == 0 ? .stopped : .failed(code)
                self.onChange?()
            }
        }
        do {
            try proc.run()
            process = proc
            drainedPipes = [stdout, stderr]
            drain(stdout)
            drain(stderr)
            state = .running
            lastExitCode = nil
        } catch {
            clearTerminationObserver()
            stopDrainingPipes()
            process = nil
            state = .failed(1)
            lastExitCode = 1
        }
        onChange?()
    }

    func stop() {
        guard let proc = process else { return }
        clearTerminationObserver()
        proc.terminate()
        stopDrainingPipes()
        process = nil
        lastExitCode = nil
        state = .stopped
        onChange?()
    }

    deinit {
        if let terminationObserver {
            NotificationCenter.default.removeObserver(terminationObserver)
        }
        for pipe in drainedPipes {
            pipe.fileHandleForReading.readabilityHandler = nil
        }
        process?.terminate()
    }
}
