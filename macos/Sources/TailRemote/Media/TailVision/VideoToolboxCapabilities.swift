import CTailVision
import CoreVideo
import Foundation
import VideoToolbox
import os

final class VideoToolboxCapabilities {
    final class Probe: @unchecked Sendable {
        private enum State {
            case idle
            case running(DispatchGroup, DispatchTime)
            case stalled
            case completed(Bool)
        }

        private let state = OSAllocatedUnfairLock<State>(initialState: .idle)
        private let name: String
        private let timeout: DispatchTimeInterval
        private let wait: @Sendable (DispatchGroup, DispatchTime) -> Void
        private let run: @Sendable () -> Bool

        init(
            name: String,
            timeout: DispatchTimeInterval = .milliseconds(500),
            wait: @escaping @Sendable (DispatchGroup, DispatchTime) -> Void = { _ = $0.wait(timeout: $1) },
            run: @escaping @Sendable () -> Bool
        ) {
            self.name = name
            self.timeout = timeout
            self.wait = wait
            self.run = run
        }

        func value() -> Bool {
            enum Action {
                case resolved(Bool)
                case wait(DispatchGroup, DispatchTime, start: Bool)
            }
            let action: Action = state.withLockUnchecked { current in
                switch current {
                case .completed(let result):
                    return .resolved(result)
                case .stalled:
                    return .resolved(false)
                case .running(let group, let deadline):
                    return .wait(group, deadline, start: false)
                case .idle:
                    let group = DispatchGroup()
                    group.enter()
                    let deadline = DispatchTime.now() + timeout
                    current = .running(group, deadline)
                    return .wait(group, deadline, start: true)
                }
            }
            switch action {
            case .resolved(let result):
                return result
            case .wait(let group, let deadline, let start):
                if start {
                    let thread = Thread { [self] in
                        let supported = run()
                        state.withLockUnchecked { $0 = .completed(supported) }
                        group.leave()
                    }
                    thread.name = name
                    thread.qualityOfService = .userInitiated
                    thread.start()
                }
                wait(group, deadline)
                return state.withLockUnchecked { current in
                    switch current {
                    case .completed(let result):
                        return result
                    case .running:
                        current = .stalled
                        return false
                    case .stalled, .idle:
                        return false
                    }
                }
            }
        }
    }

    private final class ProbeSizes {
        private let counts = OSAllocatedUnfairLock<(low: Int, high: Int)>(initialState: (0, 0))

        func record(isHigh: Bool, bytes: Int) {
            counts.withLock {
                if isHigh { $0.high = bytes } else { $0.low = bytes }
            }
        }

        func snapshot() -> (low: Int, high: Int) {
            counts.withLock { $0 }
        }
    }

    private static let sdr = Probe(name: "TailRemote.vt-probe.sdr") { probe(hdr: false) }
    private static let hdr10 = Probe(name: "TailRemote.vt-probe.hdr") { probe(hdr: true) }

    static func supportsDynamicQuality(hdr: Bool) -> Bool {
        (hdr ? hdr10 : sdr).value()
    }

    private static func texture(width: Int, type: OSType, attributes: CFDictionary) -> CVPixelBuffer? {
        var image: CVPixelBuffer?
        guard CVPixelBufferCreate(nil, width, width, type, attributes, &image) == noErr,
              let image, CVPixelBufferLockBaseAddress(image, []) == kCVReturnSuccess else { return nil }
        defer { CVPixelBufferUnlockBaseAddress(image, []) }
        let tenBit = type == kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange
        for plane in 0...1 {
            guard let base = CVPixelBufferGetBaseAddressOfPlane(image, plane) else { return nil }
            let pitch = CVPixelBufferGetBytesPerRowOfPlane(image, plane)
            for y in 0..<(width >> plane) {
                let row = base + y * pitch
                for x in 0..<width {
                    let luma = 40 + ((17 * x + 31 * y + 19 * (x ^ y)) & 127)
                    let value = plane == 0 ? luma : 128
                    if tenBit {
                        row.storeBytes(of: UInt16(value << 8), toByteOffset: 2 * x, as: UInt16.self)
                    } else {
                        row.storeBytes(of: UInt8(value), toByteOffset: x, as: UInt8.self)
                    }
                }
            }
        }
        return image
    }

    private static func probe(hdr: Bool) -> Bool {
        let width = 128
        let type = hdr ? kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange
        let attributes = [kCVPixelBufferPixelFormatTypeKey: type, kCVPixelBufferIOSurfacePropertiesKey: [:]] as CFDictionary
        guard let image = texture(width: width, type: type, attributes: attributes) else { return false }
        let sizes = ProbeSizes()
        let refcon = Unmanaged.passRetained(sizes).toOpaque()
        var encoder: VTCompressionSession?
        let result = VTCompressionSessionCreate(
            allocator: nil, width: Int32(width), height: Int32(width), codecType: kCMVideoCodecType_HEVC,
            encoderSpecification: [kVTVideoEncoderSpecification_RequireHardwareAcceleratedVideoEncoder: true] as CFDictionary,
            imageBufferAttributes: attributes, compressedDataAllocator: nil,
            outputCallback: { context, frame, status, _, sample in
                guard status == noErr, let context, let sample else { return }
                let box = Unmanaged<ProbeSizes>.fromOpaque(context).takeUnretainedValue()
                box.record(isHigh: frame != nil, bytes: CMSampleBufferGetTotalSampleSize(sample))
            },
            refcon: refcon, compressionSessionOut: &encoder
        )
        guard result == noErr, let encoder else {
            Unmanaged<ProbeSizes>.fromOpaque(refcon).release()
            return false
        }
        defer {
            VTCompressionSessionInvalidate(encoder)
            Unmanaged<ProbeSizes>.fromOpaque(refcon).release()
        }
        VTSessionSetProperty(encoder, key: kVTCompressionPropertyKey_RealTime, value: kCFBooleanFalse)
        VTSessionSetProperty(encoder, key: kVTCompressionPropertyKey_AllowFrameReordering, value: kCFBooleanFalse)
        let profile = hdr ? kVTProfileLevel_HEVC_Main10_AutoLevel : kVTProfileLevel_HEVC_Main_AutoLevel
        guard VTSessionSetProperty(encoder, key: kVTCompressionPropertyKey_ProfileLevel, value: profile) == noErr,
              VTCompressionSessionPrepareToEncodeFrames(encoder) == noErr
        else { return false }
        let forceKey = [kVTEncodeFrameOptionKey_ForceKeyFrame: true] as CFDictionary
        for index in 0...1 {
            let quality = NSNumber(value: index == 0 ? 0.25 : 0.75)
            guard VTSessionSetProperty(encoder, key: kVTCompressionPropertyKey_Quality, value: quality) == noErr,
                  VTCompressionSessionEncodeFrame(
                      encoder, imageBuffer: image,
                      presentationTimeStamp: CMTime(value: Int64(index), timescale: 60),
                      duration: CMTime(value: 1, timescale: 60), frameProperties: forceKey,
                      sourceFrameRefcon: UnsafeMutableRawPointer(bitPattern: index), infoFlagsOut: nil
                  ) == noErr,
                  VTCompressionSessionCompleteFrames(encoder, untilPresentationTimeStamp: .invalid) == noErr
            else { return false }
        }
        let counts = sizes.snapshot()
        return tailvision_select_control(true, UInt32(clamping: counts.low), UInt32(clamping: counts.high)) == TAILVISION_QUALITY
    }
}
