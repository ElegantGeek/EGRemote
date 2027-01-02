import AppKit
import CommonCrypto
import Foundation

/// One-click installer for the two optional dependencies: Tailscale and EasyTier.
///
/// The installer stays in-process: it downloads from the vendor's official
/// sources, verifies what it can verify, performs any privileged step, and
/// exposes a small observable state machine (idle → downloading → verifying →
/// installing → done / error) consumed by the panel UI and the host status API.
///
/// All mutable state is isolated to the main actor; network and subprocess work
/// is dispatched off the main thread and reported back through continuations /
/// main-actor closures.
@MainActor
final class DependencyInstaller {
    enum Target: String, CaseIterable {
        case tailscale
        case easytier

        var officialSiteURL: URL? {
            switch self {
            case .tailscale: return URL(string: "https://tailscale.com/download/mac")
            case .easytier: return URL(string: "https://easytier.cn/guide/download.html")
            }
        }
    }

    enum State: String, Equatable {
        case idle
        case downloading
        case verifying
        case installing
        case done
        case error
    }

    struct Snapshot: Equatable {
        let target: Target
        var state: State
        var progress: Double
        var error: String?
    }

    private struct EasyTierAsset {
        let name: String
        let url: URL
        let digest: String?
    }

    private struct EasyTierRelease {
        let tag: String
        let assets: [EasyTierAsset]
    }

    private struct ProcessResult {
        let terminationStatus: Int32
        let output: String
    }

    private var snapshots: [Target: Snapshot] = [:]
    private var activeTask: [Target: Task<Void, Never>] = [:]
    private var activeDownload: [Target: URLSessionDownloadTask] = [:]

    /// Called whenever any snapshot changes so the panel can refresh.
    var onChange: (() -> Void)?
    /// Called once a target finishes successfully; the UI layer refreshes its
    /// own detection state afterwards.
    var onFinished: ((Target) -> Void)?

    init() {
        for target in Target.allCases {
            snapshots[target] = Snapshot(target: target, state: .idle, progress: 0, error: nil)
        }
    }

    func snapshot(_ target: Target) -> Snapshot {
        snapshots[target] ?? Snapshot(target: target, state: .idle, progress: 0, error: nil)
    }

    /// JSON payload for the host `/api/status` `installers` object. Field names
    /// match the Windows/Linux counterparts: `state`, `progress`, `error`.
    /// `error` is always a string (empty when there is no error).
    func payload() -> [String: Any] {
        var out: [String: Any] = [:]
        for target in Target.allCases {
            let snap = snapshot(target)
            out[target.rawValue] = [
                "state": snap.state.rawValue,
                "progress": min(1, max(0, snap.progress)),
                "error": snap.error ?? ""
            ]
        }
        return out
    }

    func install(_ target: Target) {
        if let previous = activeTask[target], !previous.isCancelled {
            return
        }
        activeDownload[target]?.cancel()
        activeDownload[target] = nil
        snapshots[target] = Snapshot(target: target, state: .downloading, progress: 0, error: nil)
        notify()
        let task = Task { [weak self] in
            guard let self else { return }
            await self.run(target)
        }
        activeTask[target] = task
    }

    func retry(_ target: Target) {
        install(target)
    }

    // MARK: - State machine

    private func run(_ target: Target) async {
        defer { activeTask[target] = nil }
        do {
            switch target {
            case .tailscale: try await installTailscale()
            case .easytier: try await installEasyTier()
            }
            snapshots[target] = Snapshot(target: target, state: .done, progress: 1, error: nil)
            notify()
            onFinished?(target)
        } catch {
            let previous = snapshot(target)
            snapshots[target] = Snapshot(
                target: target,
                state: .error,
                progress: previous.progress,
                error: error.localizedDescription
            )
            notify()
        }
    }

    private func apply(_ state: State, target: Target, progress: Double? = nil, error: String? = nil) {
        var snap = snapshot(target)
        // Late progress callbacks (URLSession KVO or queued main-queue hops) can
        // arrive after the state machine moved on to verifying/installing; never
        // let them pull the UI back to "downloading".
        if state == .downloading, progress != nil, snap.state != .downloading {
            return
        }
        snap.state = state
        if let progress { snap.progress = min(1, max(0, progress)) }
        if let error { snap.error = error }
        snapshots[target] = snap
        notify()
    }

    private func notify() {
        onChange?()
    }

    // MARK: - Tailscale

    private func installTailscale() async throws {
        guard let pkgURL = URL(string: "https://pkgs.tailscale.com/stable/Tailscale-latest-macos.pkg") else {
            throw InstallerError("Tailscale download URL is unavailable.")
        }
        apply(.downloading, target: .tailscale, progress: 0)
        let pkg = try await downloadFile(from: pkgURL, target: .tailscale) { [weak self] progress in
            guard let self else { return }
            self.apply(.downloading, target: .tailscale, progress: progress)
        }
        defer { try? FileManager.default.removeItem(at: pkg) }

        apply(.verifying, target: .tailscale)
        try await verifyTailscalePackage(pkg)

        apply(.installing, target: .tailscale)
        try await runPrivilegedTailscaleInstaller(pkg: pkg)

        TSAccess.invalidateCachedExecutable()
    }

    private func verifyTailscalePackage(_ pkg: URL) async throws {
        let result = await runProcess(
            executable: "/usr/sbin/pkgutil",
            arguments: ["--check-signature", pkg.path]
        )
        guard result.terminationStatus == 0 else {
            throw InstallerError("Tailscale package signature check failed: \(result.output)")
        }
        guard result.output.localizedCaseInsensitiveContains("Tailscale") else {
            throw InstallerError("Downloaded package is not signed by Tailscale.")
        }
    }

    private func runPrivilegedTailscaleInstaller(pkg: URL) async throws {
        let shellCommand = "installer -pkg \(Self.shellQuoted(pkg.path)) -target /"
        let appleScript = "do shell script \(Self.appleScriptString(shellCommand)) with administrator privileges"
        let result = await runProcess(executable: "/usr/bin/osascript", arguments: ["-e", appleScript])
        guard result.terminationStatus == 0 else {
            throw InstallerError(result.output.isEmpty ? "Installation was cancelled or denied." : result.output)
        }
    }

    // MARK: - EasyTier

    private func installEasyTier() async throws {
        apply(.downloading, target: .easytier, progress: 0)
        let release: EasyTierRelease
        do {
            release = try await fetchEasyTierReleaseAPI()
        } catch {
            let tag = try await fetchEasyTierTagFromHTML()
            release = EasyTierRelease(tag: tag, assets: [])
        }

        let archCandidates = Self.easyTierArchCandidates()
        guard let asset = release.assets.first(where: { asset in
            guard asset.name.hasSuffix(".zip") else { return false }
            return archCandidates.contains { asset.name.contains("macos-\($0)-") }
        }) else {
            // Fall back to the conventional download URL using the resolved tag.
            guard let version = Self.versionString(fromTag: release.tag),
                  let arch = archCandidates.first,
                  let url = URL(string: "https://github.com/EasyTier/EasyTier/releases/download/\(release.tag)/easytier-macos-\(arch)-v\(version).zip") else {
                throw InstallerError("No EasyTier archive for this Mac architecture.")
            }
            let fallback = EasyTierAsset(name: url.lastPathComponent, url: url, digest: nil)
            try await downloadEasyTierAsset(asset: fallback, release: release)
            return
        }
        try await downloadEasyTierAsset(asset: asset, release: release)
    }

    private func downloadEasyTierAsset(asset: EasyTierAsset, release: EasyTierRelease) async throws {
        let zip = try await downloadFile(from: asset.url, target: .easytier) { [weak self] progress in
            guard let self else { return }
            self.apply(.downloading, target: .easytier, progress: progress)
        }
        defer { try? FileManager.default.removeItem(at: zip) }

        apply(.verifying, target: .easytier)
        let expectedHex = try await resolveEasyTierChecksum(asset: asset, release: release, zipName: asset.name)
        try Self.verifySHA256(of: zip, expectedHex: expectedHex)

        apply(.installing, target: .easytier)
        try Self.installEasyTierArchive(zip: zip, into: EasyTierManager.installDirectoryURL)
    }

    private func fetchEasyTierReleaseAPI() async throws -> EasyTierRelease {
        guard let url = URL(string: "https://api.github.com/repos/EasyTier/EasyTier/releases/latest") else {
            throw InstallerError("EasyTier release URL is unavailable.")
        }
        var request = URLRequest(url: url)
        request.setValue("application/vnd.github+json", forHTTPHeaderField: "Accept")
        request.cachePolicy = .reloadIgnoringLocalCacheData
        request.timeoutInterval = 20

        let (data, response) = try await Self.data(for: request)
        guard let http = response as? HTTPURLResponse, (200..<300).contains(http.statusCode) else {
            throw InstallerError("GitHub release API returned an unexpected response.")
        }
        guard let json = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
              let tag = json["tag_name"] as? String else {
            throw InstallerError("Could not parse the EasyTier release metadata.")
        }
        var assets: [EasyTierAsset] = []
        if let rawAssets = json["assets"] as? [[String: Any]] {
            for entry in rawAssets {
                guard let name = entry["name"] as? String,
                      let urlString = entry["browser_download_url"] as? String,
                      let url = URL(string: urlString) else { continue }
                let digest = entry["digest"] as? String
                assets.append(EasyTierAsset(name: name, url: url, digest: digest))
            }
        }
        return EasyTierRelease(tag: tag, assets: assets)
    }

    private func fetchEasyTierTagFromHTML() async throws -> String {
        guard let url = URL(string: "https://github.com/EasyTier/EasyTier/releases/latest") else {
            throw InstallerError("EasyTier releases page is unavailable.")
        }
        let (data, response) = try await Self.data(for: URLRequest(url: url))
        guard let http = response as? HTTPURLResponse, (200..<300).contains(http.statusCode) else {
            throw InstallerError("EasyTier releases page returned an unexpected response.")
        }
        let html = String(data: data, encoding: .utf8) ?? ""
        // Prefer the canonical/og:tag marker, otherwise the <title> text.
        let patterns = [
            #"og:tag"\s*content="([^"]+)"#,
            #"releases/tag/(v?\d+(?:\.\d+)+[^\s"?>#]*)"#,
            #"<title>[^<]*?v?\d+\.\d+\.\d+[^<]*</title>"#
        ]
        for pattern in patterns {
            guard let regex = try? NSRegularExpression(pattern: pattern, options: .caseInsensitive),
                  let match = regex.firstMatch(in: html, range: NSRange(html.startIndex..., in: html)),
                  let range = Range(match.range(at: min(1, match.numberOfRanges - 1)), in: html) else { continue }
            let candidate = String(html[range])
            if let tag = Self.versionTag(candidate) { return tag }
        }
        throw InstallerError("Could not determine the latest EasyTier version.")
    }

    private func resolveEasyTierChecksum(asset: EasyTierAsset, release: EasyTierRelease, zipName: String) async throws -> String {
        // 1. Official SHA256SUMS listing if the release metadata exposes it as an asset.
        if let sumsAsset = release.assets.first(where: { $0.name == "SHA256SUMS" || $0.name == "SHA256SUMS.txt" }) {
            if let hex = try await fetchChecksum(sumsAsset.url, zipName: zipName) {
                return hex
            }
            throw InstallerError("SHA256SUMS does not contain an entry for \(zipName).")
        }
        // 2. Conventional SHA256SUMS download URL for the resolved tag (used when the
        //    API was rate-limited and only the tag is known from the HTML fallback).
        for sumsName in ["SHA256SUMS", "SHA256SUMS.txt"] {
            guard let sumsURL = URL(string: "https://github.com/EasyTier/EasyTier/releases/download/\(release.tag)/\(sumsName)") else { continue }
            if let hex = try? await fetchChecksum(sumsURL, zipName: zipName) {
                return hex
            }
        }
        // 3. Per-asset digest provided by the official GitHub API.
        if let digest = asset.digest?.lowercased(), digest.hasPrefix("sha256:") {
            let hex = String(digest.dropFirst("sha256:".count))
            if Self.isHexSHA256(hex) { return hex }
        }
        // 4. No official checksum available: fail closed rather than skip the check.
        throw InstallerError("No official checksum is available to verify the EasyTier archive.")
    }

    /// Downloads a checksum listing and extracts the expected hash for `zipName`.
    /// Returns nil when the listing is unavailable or has no matching entry.
    private func fetchChecksum(_ sumsURL: URL, zipName: String) async throws -> String? {
        let (data, response) = try await Self.data(for: URLRequest(url: sumsURL))
        guard let http = response as? HTTPURLResponse, (200..<300).contains(http.statusCode) else {
            return nil
        }
        let sums = String(data: data, encoding: .utf8) ?? ""
        return Self.parseChecksum(sums: sums, fileName: zipName)
    }

    nonisolated static func parseChecksum(sums: String, fileName: String) -> String? {
        for line in sums.split(separator: "\n") {
            let trimmed = line.trimmingCharacters(in: .whitespacesAndNewlines)
            guard let space = trimmed.firstIndex(of: " ") else { continue }
            let hex = String(trimmed[..<space]).trimmingCharacters(in: .whitespaces)
            let remainder = trimmed[space...].trimmingCharacters(in: .whitespaces)
            let entryName = remainder.hasPrefix("*") ? String(remainder.dropFirst()) : remainder
            guard entryName == fileName, isHexSHA256(hex) else { continue }
            return hex
        }
        return nil
    }

    nonisolated static func isHexSHA256(_ hex: String) -> Bool {
        guard hex.count == 64 else { return false }
        return hex.allSatisfy { $0.isHexDigit }
    }

    private nonisolated static func verifySHA256(of fileURL: URL, expectedHex: String) throws {
        let handle = try FileHandle(forReadingFrom: fileURL)
        defer { try? handle.close() }
        var ctx = CC_SHA256_CTX()
        CC_SHA256_Init(&ctx)
        while autoreleasepool(invoking: {
            let chunk = (try? handle.read(upToCount: 256 * 1024)) ?? Data()
            if chunk.isEmpty { return false }
            chunk.withUnsafeBytes { ptr in
                if let base = ptr.baseAddress {
                    _ = CC_SHA256_Update(&ctx, base, CC_LONG(ptr.count))
                }
            }
            return true
        }) {}
        var digest = [UInt8](repeating: 0, count: Int(CC_SHA256_DIGEST_LENGTH))
        CC_SHA256_Final(&digest, &ctx)
        let actual = digest.map { String(format: "%02x", $0) }.joined()
        guard actual.caseInsensitiveCompare(expectedHex) == .orderedSame else {
            throw InstallerError("EasyTier archive failed SHA-256 integrity check.")
        }
    }

    private nonisolated static func installEasyTierArchive(zip: URL, into directory: URL) throws {
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        let unzip = Process()
        unzip.executableURL = URL(fileURLWithPath: "/usr/bin/ditto")
        unzip.arguments = ["-xk", zip.path, directory.path]
        unzip.standardInput = FileHandle.nullDevice
        let out = Pipe()
        let err = Pipe()
        unzip.standardOutput = out
        unzip.standardError = err
        do {
            try unzip.run()
            unzip.waitUntilExit()
        } catch {
            throw InstallerError("Could not extract EasyTier archive: \(error.localizedDescription)")
        }
        guard unzip.terminationStatus == 0 else {
            let detail = String(data: err.fileHandleForReading.readDataToEndOfFile(), encoding: .utf8) ?? ""
            throw InstallerError("Could not extract EasyTier archive: \(detail)")
        }
        guard let core = locateExecutable(named: "easytier-core", in: directory) else {
            throw InstallerError("EasyTier archive did not contain easytier-core.")
        }
        try FileManager.default.setAttributes([.posixPermissions: 0o755], ofItemAtPath: core.path)
        // Normalize to the documented install path so EasyTierManager can find it directly.
        let canonical = directory.appendingPathComponent("easytier-core")
        if core.standardizedFileURL != canonical.standardizedFileURL {
            if FileManager.default.fileExists(atPath: canonical.path) {
                try FileManager.default.removeItem(at: canonical)
            }
            try FileManager.default.copyItem(at: core, to: canonical)
            try FileManager.default.setAttributes([.posixPermissions: 0o755], ofItemAtPath: canonical.path)
        }
    }

    private nonisolated static func locateExecutable(named name: String, in directory: URL) -> URL? {
        guard let enumerator = FileManager.default.enumerator(
            at: directory,
            includingPropertiesForKeys: [.isRegularFileKey],
            options: [.skipsHiddenFiles]
        ) else { return nil }
        for case let item as URL in enumerator {
            if item.lastPathComponent == name { return item }
        }
        return nil
    }

    // MARK: - Shared helpers

    private nonisolated static func easyTierArchCandidates() -> [String] {
        #if arch(arm64)
        ["aarch64", "arm64"]
        #else
        ["x86_64"]
        #endif
    }

    nonisolated static func versionString(fromTag tag: String) -> String? {
        guard let tag = versionTag(tag) else { return nil }
        return String(tag.dropFirst())
    }

    nonisolated static func versionTag(_ raw: String) -> String? {
        let trimmed = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        guard let regex = try? NSRegularExpression(pattern: #"v?\d+\.\d+\.\d+(-[\w.]+)?"#) else { return nil }
        guard let match = regex.firstMatch(in: trimmed, range: NSRange(trimmed.startIndex..., in: trimmed)),
              let range = Range(match.range, in: trimmed) else { return nil }
        let version = String(trimmed[range])
        return version.hasPrefix("v") ? version : "v\(version)"
    }

    private func downloadFile(
        from url: URL,
        target: Target,
        onProgress: @escaping (Double) -> Void
    ) async throws -> URL {
        try await withCheckedThrowingContinuation { (cont: CheckedContinuation<URL, Error>) in
            let config = URLSessionConfiguration.ephemeral
            config.timeoutIntervalForRequest = 30
            config.timeoutIntervalForResource = 600
            let session = URLSession(configuration: config)

            final class ProgressState: @unchecked Sendable {
                var observation: NSKeyValueObservation?
            }
            let state = ProgressState()

            // URLSession callbacks arrive on a private queue; bounce UI progress
            // updates back to the main actor.
            let emitProgress: (Double) -> Void = { progress in
                DispatchQueue.main.async { onProgress(progress) }
            }

            let task = session.downloadTask(with: url) { [weak self] location, response, error in
                defer { session.finishTasksAndInvalidate() }
                state.observation?.invalidate()
                state.observation = nil
                DispatchQueue.main.async { [weak self] in
                    guard let self else { return }
                    self.activeDownload[target] = nil
                }
                if let error {
                    cont.resume(throwing: error)
                    return
                }
                guard let http = response as? HTTPURLResponse, (200..<300).contains(http.statusCode) else {
                    let status = (response as? HTTPURLResponse)?.statusCode ?? 0
                    cont.resume(throwing: InstallerError("Download failed with HTTP status \(status)."))
                    return
                }
                guard let location else {
                    cont.resume(throwing: InstallerError("Download did not produce a file."))
                    return
                }
                let dest = FileManager.default.temporaryDirectory
                    .appendingPathComponent("EGRemote-installer-\(target.rawValue)-\(UUID().uuidString)")
                do {
                    if FileManager.default.fileExists(atPath: dest.path) {
                        try FileManager.default.removeItem(at: dest)
                    }
                    try FileManager.default.moveItem(at: location, to: dest)
                    emitProgress(1.0)
                    cont.resume(returning: dest)
                } catch {
                    cont.resume(throwing: error)
                }
            }

            let obs = task.progress.observe(\.fractionCompleted) { progress, _ in
                guard progress.totalUnitCount > 0 else { return }
                emitProgress(min(1.0, progress.fractionCompleted))
            }
            state.observation = obs
            activeDownload[target] = task
            task.resume()
        }
    }

    private static func data(for request: URLRequest) async throws -> (Data, URLResponse) {
        try await withCheckedThrowingContinuation { (cont: CheckedContinuation<(Data, URLResponse), Error>) in
            let session = URLSession(configuration: .ephemeral)
            let task = session.dataTask(with: request) { data, response, error in
                defer { session.finishTasksAndInvalidate() }
                if let error {
                    cont.resume(throwing: error)
                } else if let data, let response {
                    cont.resume(returning: (data, response))
                } else {
                    cont.resume(throwing: InstallerError("Unexpected network response."))
                }
            }
            task.resume()
        }
    }

    private func runProcess(executable: String, arguments: [String]) async -> ProcessResult {
        await withCheckedContinuation { (cont: CheckedContinuation<ProcessResult, Never>) in
            DispatchQueue.global(qos: .userInitiated).async {
                let proc = Process()
                proc.executableURL = URL(fileURLWithPath: executable)
                proc.arguments = arguments
                let out = Pipe()
                let err = Pipe()
                proc.standardOutput = out
                proc.standardError = err
                proc.standardInput = FileHandle.nullDevice
                do {
                    try proc.run()
                    proc.waitUntilExit()
                    let outData = out.fileHandleForReading.readDataToEndOfFile()
                    let errData = err.fileHandleForReading.readDataToEndOfFile()
                    let output = String(data: outData + errData, encoding: .utf8)?
                        .trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
                    cont.resume(returning: ProcessResult(terminationStatus: proc.terminationStatus, output: output))
                } catch {
                    cont.resume(returning: ProcessResult(terminationStatus: -1, output: error.localizedDescription))
                }
            }
        }
    }

    private static func shellQuoted(_ value: String) -> String {
        "'" + value.replacingOccurrences(of: "'", with: "'\\''") + "'"
    }

    private static func appleScriptString(_ value: String) -> String {
        var escaped = value.replacingOccurrences(of: "\\", with: "\\\\")
        escaped = escaped.replacingOccurrences(of: "\"", with: "\\\"")
        return "\"\(escaped)\""
    }
}

struct InstallerError: LocalizedError {
    let message: String
    init(_ message: String) { self.message = message }
    var errorDescription: String? { message }
}
