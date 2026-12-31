import CTailVision
import CoreVideo
import Foundation
import VideoToolbox
import os

typealias EncoderPropertyWriter = (VTCompressionSession, CFString, CFTypeRef?) -> OSStatus

final class VideoToolboxTailVision {
    struct Submission {
        let ticket: tailvision_ticket
        let refinement: Bool
        var status: OSStatus = noErr
        var seconds: Double = 0
    }

    private let analyzer: OpaquePointer?
    private let engine: OpaquePointer
    private let lock = OSAllocatedUnfairLock()
    private let streamID: UInt64
    private let peak: Double
    private let writeProperty: EncoderPropertyWriter
    private var needsFirstFrameDrain = VideoToolboxCapabilities.requiresRateControlDrain
    #if !TAILREMOTE_RELEASE_APP
    var onEncodedSample: ((UInt64, CMSampleBuffer) -> Void)?
    #endif
    var completeFrames = VTCompressionSessionCompleteFrames
    let constantRate: Bool

    init?(session: VTCompressionSession, width: Int32, height: Int32, bitsPerSecond: Int,
          fps: Int, hdr: Bool, dynamicQuality: Bool, writeProperty: @escaping EncoderPropertyWriter = VTSessionSetProperty) {
        self.writeProperty = writeProperty
        let identity = DispatchTime.now().uptimeNanoseconds
        var config = tailvision_config()
        config.stream_id = identity
        config.width = UInt32(clamping: width)
        config.height = UInt32(clamping: height)
        config.bits_per_second = UInt32(clamping: bitsPerSecond)
        config.fps = UInt16(clamping: fps)
        config.ten_bit = hdr
        config.control = dynamicQuality ? TAILVISION_QUALITY : TAILVISION_BITRATE
        guard let state = tailvision_create(&config) else { return nil }
        guard Self.apply(tailvision_current(state), to: session, write: writeProperty) == noErr else {
            tailvision_destroy(state)
            return nil
        }
        constantRate = !dynamicQuality
        streamID = identity
        engine = state
        analyzer = tailvision_analyzer_create()
        peak = hdr ? 1023 : 255
        if #available(macOS 14.4, *) {
            VTSessionSetProperty(session, key: kVTCompressionPropertyKey_CalculateMeanSquaredError,
                                 value: kCFBooleanTrue)
        }
    }

    deinit {
        tailvision_analyzer_destroy(analyzer)
        tailvision_destroy(engine)
    }

    private static func apply(_ value: tailvision_setting, to session: VTCompressionSession, write: EncoderPropertyWriter) -> OSStatus {
        if value.bits_per_second > 0 {
            return write(session, kVTCompressionPropertyKey_ConstantBitRate,
                                        NSNumber(value: Int(value.bits_per_second)))
        }
        return write(session, kVTCompressionPropertyKey_Quality,
                                    NSNumber(value: value.quality))
    }

    func prepare(session: VTCompressionSession, image: CVPixelBuffer, bitsPerSecond: Int, rateLimit: Int, fps: Int,
                 refresh: Bool, keyframe: Bool, timestamp: UInt32, sourceNs: UInt64) -> Submission? {
        var frame = tailvision_frame()
        frame.time_ns = DispatchTime.now().uptimeNanoseconds
        frame.source_ns = sourceNs
        frame.timestamp = timestamp
        frame.bits_per_second = UInt32(clamping: bitsPerSecond)
        frame.rate_limit_bps = UInt32(clamping: rateLimit)
        frame.fps = UInt16(clamping: fps)
        frame.refresh = refresh
        frame.keyframe = keyframe
        if !refresh, let analyzer { frame.content = analyze(image, using: analyzer) }

        var decision = tailvision_decision()
        guard lock.withLockUnchecked({ tailvision_decide(engine, &frame, &decision) }) else { return nil }
        let staticKeyframe = keyframe && !constantRate && decision.ticket.sequence > 1 &&
            frame.content.available && frame.content.changed == 0
        var item = Submission(ticket: decision.ticket, refinement: refresh || staticKeyframe)
        if !decision.needs_write { return item }
        if VideoToolboxCapabilities.requiresRateControlDrain {
            item.status = completeFrames(session, .invalid)
            guard item.status == noErr else { return item }
        }
        let before = DispatchTime.now().uptimeNanoseconds
        item.status = Self.apply(decision.setting, to: session, write: writeProperty)
        item.seconds = Double(DispatchTime.now().uptimeNanoseconds - before) * 1e-9
        return item
    }

    private func analyze(_ image: CVPixelBuffer, using analyzer: OpaquePointer) -> tailvision_content {
        let size: UInt8
        switch CVPixelBufferGetPixelFormatType(image) {
        case kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange,
             kCVPixelFormatType_420YpCbCr10BiPlanarFullRange: size = 2
        case kCVPixelFormatType_420YpCbCr8BiPlanarFullRange,
             kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange: size = 1
        default: return tailvision_content()
        }
        guard CVPixelBufferLockBaseAddress(image, .readOnly) == kCVReturnSuccess else { return tailvision_content() }
        defer { CVPixelBufferUnlockBaseAddress(image, .readOnly) }
        guard let plane = CVPixelBufferGetBaseAddressOfPlane(image, 0) else { return tailvision_content() }
        let width = CVPixelBufferGetWidthOfPlane(image, 0)
        let height = CVPixelBufferGetHeightOfPlane(image, 0)
        let pitch = CVPixelBufferGetBytesPerRowOfPlane(image, 0)
        return tailvision_analyze(analyzer, plane.assumingMemoryBound(to: UInt8.self), pitch * height, pitch,
                                  UInt32(clamping: width), UInt32(clamping: height), size)
    }

    func submit(_ item: Submission, tag: UInt64) -> Bool {
        lock.withLockUnchecked {
            tailvision_submit(engine, item.ticket, item.status == noErr, item.seconds, tag)
        }
    }

    private func ticket(_ sequence: UInt64) -> tailvision_ticket {
        tailvision_ticket(stream_id: streamID, sequence: sequence)
    }

    func tag(for sequence: UInt64) -> UInt64? {
        var tag: UInt64 = 0
        let live = lock.withLockUnchecked { tailvision_tag(engine, ticket(sequence), &tag) }
        return live ? tag : nil
    }

    func nextRefresh() -> Refresh {
        lock.withLockUnchecked {
            var seconds = 0.0
            guard tailvision_next_refresh(engine, DispatchTime.now().uptimeNanoseconds, &seconds)
            else { return .done }
            return seconds > 0 ? .wait(seconds) : .ready
        }
    }

    enum Refresh {
        case done, ready, wait(Double)
    }

    func drainFirstFrameIfNeeded(_ session: VTCompressionSession) {
        guard needsFirstFrameDrain else { return }
        _ = completeFrames(session, .invalid)
        needsFirstFrameDrain = false
    }

    func failed(_ sequence: UInt64) {
        var result = tailvision_result()
        result.time_ns = DispatchTime.now().uptimeNanoseconds
        _ = lock.withLockUnchecked { tailvision_complete(engine, ticket(sequence), &result) }
    }

    func observe(bytes: Int, sent: Bool, sample: CMSampleBuffer, timeNs: UInt64, sequence: UInt64) {
        #if !TAILREMOTE_RELEASE_APP
        onEncodedSample?(sequence, sample)
        #endif
        let error = Self.rmsError(sample, peak: peak)
        var result = tailvision_result()
        result.time_ns = timeNs
        result.bytes = UInt32(clamping: bytes)
        result.sent = sent
        result.has_error = error != nil
        result.rms_error = error ?? 0
        _ = lock.withLockUnchecked { tailvision_complete(engine, ticket(sequence), &result) }
    }
}

extension TailRTCSession {
    var usesTailVision: Bool { encodeLock.withLock { vtEncoder?.callbackBox.tailVision != nil } }

    func refinement() -> VideoToolboxTailVision.Refresh? {
        let engine = encodeLock.withLock { vtEncoder?.callbackBox.tailVision }
        return engine?.nextRefresh()
    }
}
