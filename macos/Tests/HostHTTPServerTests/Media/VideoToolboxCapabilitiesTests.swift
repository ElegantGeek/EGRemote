import Foundation
import XCTest
import os
@testable import TailRemote

final class VideoToolboxCapabilitiesTests: XCTestCase {
    private final class BroadcastGate: @unchecked Sendable {
        private let condition = NSCondition()
        private var opened = false

        func wait() {
            condition.lock()
            while !opened {
                condition.wait()
            }
            condition.unlock()
        }

        func open() {
            condition.lock()
            opened = true
            condition.broadcast()
            condition.unlock()
        }
    }

    func testFastCompletionCachesResultAndRunsOnce() {
        let trueRuns = OSAllocatedUnfairLock(initialState: 0)
        let trueProbe = VideoToolboxCapabilities.Probe(name: "test.true", timeout: .milliseconds(200)) {
            trueRuns.withLock { $0 += 1 }
            return true
        }
        XCTAssertTrue(trueProbe.value())
        XCTAssertTrue(trueProbe.value())
        XCTAssertEqual(trueRuns.withLock { $0 }, 1)

        let falseRuns = OSAllocatedUnfairLock(initialState: 0)
        let falseProbe = VideoToolboxCapabilities.Probe(name: "test.false", timeout: .milliseconds(200)) {
            falseRuns.withLock { $0 += 1 }
            return false
        }
        XCTAssertFalse(falseProbe.value())
        XCTAssertFalse(falseProbe.value())
        XCTAssertEqual(falseRuns.withLock { $0 }, 1)
    }

    func testConcurrentCallersShareSingleFlightProbe() {
        let runs = OSAllocatedUnfairLock(initialState: 0)
        let started = DispatchSemaphore(value: 0)
        let waitEntered = DispatchSemaphore(value: 0)
        let gate = BroadcastGate()
        defer { gate.open() }

        let probe = VideoToolboxCapabilities.Probe(
            name: "test.singleflight",
            timeout: .seconds(5),
            wait: { group, _ in
                waitEntered.signal()
                _ = group.wait(timeout: .now() + .seconds(5))
            }
        ) {
            runs.withLock { $0 += 1 }
            started.signal()
            gate.wait()
            return true
        }
        let results = OSAllocatedUnfairLock(initialState: [Bool]())
        let group = DispatchGroup()
        for _ in 0..<8 {
            group.enter()
            DispatchQueue.global(qos: .userInitiated).async {
                let value = probe.value()
                results.withLock { $0.append(value) }
                group.leave()
            }
        }
        guard started.wait(timeout: .now() + .seconds(2)) == .success else {
            XCTFail("Probe worker did not start")
            return
        }
        for _ in 0..<8 {
            guard waitEntered.wait(timeout: .now() + .seconds(2)) == .success else {
                XCTFail("Concurrent caller did not join pending probe")
                return
            }
        }
        gate.open()
        XCTAssertEqual(group.wait(timeout: .now() + .seconds(2)), .success)
        XCTAssertEqual(runs.withLock { $0 }, 1)
        XCTAssertEqual(results.withLock { $0 }, Array(repeating: true, count: 8))
    }

    func testConcurrentCallersShareOriginalDeadlineWhenStalled() {
        let runs = OSAllocatedUnfairLock(initialState: 0)
        let started = DispatchSemaphore(value: 0)
        let waitEntered = DispatchSemaphore(value: 0)
        let probeGate = BroadcastGate()
        let waitGate = BroadcastGate()
        let probeGroup = OSAllocatedUnfairLock<DispatchGroup?>(initialState: nil)
        defer {
            waitGate.open()
            probeGate.open()
            if let group = probeGroup.withLockUnchecked({ $0 }) {
                _ = group.wait(timeout: .now() + .seconds(2))
            }
        }

        let deadlines = OSAllocatedUnfairLock(initialState: [UInt64]())
        let probe = VideoToolboxCapabilities.Probe(
            name: "test.shared-deadline",
            timeout: .milliseconds(200),
            wait: { group, deadline in
                probeGroup.withLockUnchecked { $0 = group }
                deadlines.withLock { $0.append(deadline.uptimeNanoseconds) }
                waitEntered.signal()
                waitGate.wait()
            }
        ) {
            runs.withLock { $0 += 1 }
            started.signal()
            probeGate.wait()
            return true
        }

        let firstResult = OSAllocatedUnfairLock<Bool?>(initialState: nil)
        let secondResult = OSAllocatedUnfairLock<Bool?>(initialState: nil)
        let group = DispatchGroup()

        group.enter()
        DispatchQueue.global(qos: .userInitiated).async {
            let value = probe.value()
            firstResult.withLock { $0 = value }
            group.leave()
        }

        guard started.wait(timeout: .now() + .seconds(2)) == .success,
              waitEntered.wait(timeout: .now() + .seconds(2)) == .success else {
            XCTFail("First caller did not enter shared wait")
            return
        }

        group.enter()
        DispatchQueue.global(qos: .userInitiated).async {
            let value = probe.value()
            secondResult.withLock { $0 = value }
            group.leave()
        }

        guard waitEntered.wait(timeout: .now() + .seconds(2)) == .success else {
            XCTFail("Second caller did not join shared wait")
            return
        }

        waitGate.open()
        guard group.wait(timeout: .now() + .seconds(2)) == .success else {
            XCTFail("Callers did not finish after wait released")
            return
        }
        let observedDeadlines = deadlines.withLock { $0 }
        XCTAssertEqual(observedDeadlines.count, 2)
        XCTAssertEqual(observedDeadlines.first, observedDeadlines.last)
        XCTAssertEqual(firstResult.withLock { $0 }, false)
        XCTAssertEqual(secondResult.withLock { $0 }, false)
        XCTAssertEqual(runs.withLock { $0 }, 1)

        probeGate.open()
        guard let completionGroup = probeGroup.withLockUnchecked({ $0 }),
              completionGroup.wait(timeout: .now() + .seconds(2)) == .success else {
            XCTFail("Probe worker did not complete")
            return
        }
        XCTAssertTrue(probe.value())
        XCTAssertEqual(runs.withLock { $0 }, 1)
    }

    func testStalledProbeFallsBackAndBecomesNonBlockingThenPreservesLateCompletion() {
        let runs = OSAllocatedUnfairLock(initialState: 0)
        let waitCalls = OSAllocatedUnfairLock(initialState: 0)
        let started = DispatchSemaphore(value: 0)
        let gate = BroadcastGate()
        let probeGroup = OSAllocatedUnfairLock<DispatchGroup?>(initialState: nil)
        defer {
            gate.open()
            if let group = probeGroup.withLockUnchecked({ $0 }) {
                _ = group.wait(timeout: .now() + .seconds(2))
            }
        }
        let probe = VideoToolboxCapabilities.Probe(
            name: "test.stalled",
            timeout: .milliseconds(60),
            wait: { group, deadline in
                probeGroup.withLockUnchecked { $0 = group }
                waitCalls.withLock { $0 += 1 }
                _ = group.wait(timeout: deadline)
            }
        ) {
            runs.withLock { $0 += 1 }
            started.signal()
            gate.wait()
            return true
        }

        let firstResult = OSAllocatedUnfairLock<Bool?>(initialState: nil)
        let firstDone = DispatchGroup()
        firstDone.enter()
        DispatchQueue.global(qos: .userInitiated).async {
            let value = probe.value()
            firstResult.withLock { $0 = value }
            firstDone.leave()
        }
        guard started.wait(timeout: .now() + .seconds(2)) == .success else {
            XCTFail("Probe worker did not start")
            return
        }
        guard firstDone.wait(timeout: .now() + .seconds(2)) == .success else {
            XCTFail("First caller did not time out")
            return
        }
        XCTAssertEqual(firstResult.withLock { $0 }, false)
        XCTAssertEqual(runs.withLock { $0 }, 1)
        XCTAssertEqual(waitCalls.withLock { $0 }, 1)

        let repeatValues = OSAllocatedUnfairLock(initialState: [Bool]())
        let repeatDone = DispatchGroup()
        repeatDone.enter()
        DispatchQueue.global(qos: .userInitiated).async {
            var values: [Bool] = []
            values.reserveCapacity(50)
            for _ in 0..<50 {
                values.append(probe.value())
            }
            let snapshot = values
            repeatValues.withLock { $0 = snapshot }
            repeatDone.leave()
        }
        guard repeatDone.wait(timeout: .now() + .seconds(2)) == .success else {
            XCTFail("Follow-up calls blocked after probe stalled")
            return
        }
        XCTAssertEqual(repeatValues.withLock { $0 }, Array(repeating: false, count: 50))
        XCTAssertEqual(waitCalls.withLock { $0 }, 1)
        XCTAssertEqual(runs.withLock { $0 }, 1)

        gate.open()
        guard let completionGroup = probeGroup.withLockUnchecked({ $0 }),
              completionGroup.wait(timeout: .now() + .seconds(2)) == .success else {
            XCTFail("Probe worker did not complete")
            return
        }
        XCTAssertTrue(probe.value())
        XCTAssertEqual(waitCalls.withLock { $0 }, 1)
        XCTAssertEqual(runs.withLock { $0 }, 1)
    }

    func testDefaultWaitTimesOutBeforeWorkerUnblocks() {
        let runs = OSAllocatedUnfairLock(initialState: 0)
        let started = DispatchSemaphore(value: 0)
        let finished = DispatchSemaphore(value: 0)
        let gate = BroadcastGate()
        defer {
            gate.open()
            _ = finished.wait(timeout: .now() + .seconds(2))
        }
        let probe = VideoToolboxCapabilities.Probe(name: "test.default-wait", timeout: .milliseconds(40)) {
            runs.withLock { $0 += 1 }
            started.signal()
            gate.wait()
            defer { finished.signal() }
            return true
        }
        let result = OSAllocatedUnfairLock<Bool?>(initialState: nil)
        let done = DispatchGroup()
        done.enter()
        DispatchQueue.global(qos: .userInitiated).async {
            let value = probe.value()
            result.withLock { $0 = value }
            done.leave()
        }
        guard started.wait(timeout: .now() + .seconds(2)) == .success else {
            XCTFail("Probe worker did not start")
            return
        }
        guard done.wait(timeout: .now() + .seconds(2)) == .success else {
            XCTFail("Default wait did not time out while worker was blocked")
            return
        }
        XCTAssertEqual(result.withLock { $0 }, false)
        XCTAssertEqual(runs.withLock { $0 }, 1)
    }
}
