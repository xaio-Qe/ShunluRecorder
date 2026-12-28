import Foundation
import AVFoundation
import AudioToolbox
import ScreenCaptureKit
import CoreMedia
import CoreVideo
import CoreGraphics

/// Captures a display or window with ScreenCaptureKit and writes H.264 + AAC to MP4 using
/// AVAssetWriter (hardware VideoToolbox encoding on Apple Silicon and Intel Macs).
final class ScreenRecorder: NSObject, SCStreamOutput, SCStreamDelegate {
    var onStopped: ((Result<URL, Error>) -> Void)?

    private let captureQueue = DispatchQueue(label: "com.shunlu.recorder.capture")
    private var stream: SCStream?
    private var configuration: RecordingConfiguration?

    private var assetWriter: AVAssetWriter?
    private var videoInput: AVAssetWriterInput?
    private var audioInput: AVAssetWriterInput?

    // All properties below are only touched on captureQueue (after setup).
    private var hasBaseTime = false
    private var basePTS: CMTime = .zero
    private var hasVideoSample = false
    private var lastVideoSampleBuffer: CMSampleBuffer?
    private var finishStarted = false
    private var lastWriterError: Error?
    private var droppedVideoFrames = 0
    private var droppedAudioBuffers = 0

    // MARK: - Start

    func start(configuration: RecordingConfiguration, completion: @escaping (Result<Void, Error>) -> Void) {
        self.configuration = configuration
        Task { [weak self] in
            guard let self else { return }
            do {
                let content = try await SCShareableContent.excludingDesktopWindows(false, onScreenWindowsOnly: true)
                try self.prepare(configuration: configuration, content: content)
            } catch {
                DispatchQueue.main.async { completion(.failure(error)) }
            }
        }
    }

    private func prepare(configuration: RecordingConfiguration, content: SCShareableContent) throws {
        guard CGPreflightScreenCaptureAccess() else {
            throw RecorderError.permissionDenied
        }

        let filter: SCContentFilter
        switch configuration.target {
        case .display(let displayID):
            guard let display = content.displays.first(where: { $0.displayID == displayID }) else {
                throw RecorderError.targetNotFound
            }
            filter = SCContentFilter(display: display, excludingWindows: [])
        case .window(let windowID):
            guard let window = content.windows.first(where: { $0.windowID == windowID }) else {
                throw RecorderError.targetNotFound
            }
            filter = SCContentFilter(desktopIndependentWindow: window)
        }

        let outW = configuration.outputWidth
        let outH = configuration.outputHeight
        let writer = try AVAssetWriter(outputURL: configuration.outputURL, fileType: .mp4)
        writer.shouldOptimizeForNetworkUse = true

        guard let assistant = AVOutputSettingsAssistant(preset: .preset3840x2160) else {
            throw RecorderError.writerFailed("无法创建视频编码预设")
        }
        assistant.sourceVideoFormat = try CMVideoFormatDescription(
            videoCodecType: .h264,
            width: Int32(outW),
            height: Int32(outH)
        )
        guard var videoSettings = assistant.videoSettings else {
            throw RecorderError.writerFailed("视频编码预设为空")
        }
        videoSettings[AVVideoCodecKey] = AVVideoCodecType.h264
        videoSettings[AVVideoWidthKey] = outW
        videoSettings[AVVideoHeightKey] = outH
        videoSettings[AVVideoColorPropertiesKey] = [
            AVVideoTransferFunctionKey: AVVideoTransferFunction_ITU_R_709_2,
            AVVideoColorPrimariesKey: AVVideoColorPrimaries_ITU_R_709_2,
            AVVideoYCbCrMatrixKey: AVVideoYCbCrMatrix_ITU_R_709_2,
        ]
        var compression = videoSettings[AVVideoCompressionPropertiesKey] as? [String: Any] ?? [:]
        compression[AVVideoAverageBitRateKey] = configuration.bitrate
        compression[AVVideoProfileLevelKey] = AVVideoProfileLevelH264HighAutoLevel
        compression[AVVideoExpectedSourceFrameRateKey] = configuration.fps
        compression[AVVideoMaxKeyFrameIntervalKey] = max(30, configuration.fps * 2)
        videoSettings[AVVideoCompressionPropertiesKey] = compression

        let vInput = AVAssetWriterInput(mediaType: .video, outputSettings: videoSettings)
        vInput.expectsMediaDataInRealTime = true
        guard writer.canAdd(vInput) else {
            throw RecorderError.writerFailed("无法添加视频轨道")
        }
        writer.add(vInput)

        var aInput: AVAssetWriterInput?
        if configuration.recordAudio {
            let audioSettings: [String: Any] = [
                AVFormatIDKey: kAudioFormatMPEG4AAC,
                AVSampleRateKey: 48000,
                AVNumberOfChannelsKey: 2,
                AVEncoderBitRateKey: 256000,
            ]
            let input = AVAssetWriterInput(mediaType: .audio, outputSettings: audioSettings)
            input.expectsMediaDataInRealTime = true
            guard writer.canAdd(input) else {
                throw RecorderError.writerFailed("无法添加系统音频轨道")
            }
            writer.add(input)
            aInput = input
        }

        guard writer.startWriting() else {
            throw writer.error ?? RecorderError.writerFailed("无法启动编码器")
        }
        // Sample buffers are retimed relative to the first sample, so the session starts at zero.
        writer.startSession(atSourceTime: .zero)

        let config = SCStreamConfiguration()
        config.width = outW
        config.height = outH
        config.minimumFrameInterval = CMTime(value: 1, timescale: CMTimeScale(max(1, configuration.fps)))
        config.queueDepth = 6
        config.showsCursor = configuration.showCursor
        config.capturesAudio = configuration.recordAudio
        config.sampleRate = 48000
        config.channelCount = 2
        config.excludesCurrentProcessAudio = true
        config.pixelFormat = kCVPixelFormatType_32BGRA
        config.colorSpaceName = CGColorSpace.sRGB

        let stream = SCStream(filter: filter, configuration: config, delegate: self)
        try stream.addStreamOutput(self, type: .screen, sampleHandlerQueue: captureQueue)
        if configuration.recordAudio {
            try stream.addStreamOutput(self, type: .audio, sampleHandlerQueue: captureQueue)
        }

        self.stream = stream
        self.assetWriter = writer
        self.videoInput = vInput
        self.audioInput = aInput

        stream.startCapture { [weak self] error in
            guard let self else { return }
            if let error {
                self.captureQueue.async {
                    self.assetWriter?.cancelWriting()
                    self.videoInput = nil
                    self.audioInput = nil
                }
                DispatchQueue.main.async { completion(.failure(error)) }
            } else {
                DispatchQueue.main.async { completion(.success(())) }
            }
        }
    }

    // MARK: - Stop

    func stop() {
        guard let stream else { return }
        stream.stopCapture { [weak self] error in
            guard let self else { return }
            self.captureQueue.async {
                self.finishCapture(streamError: error)
            }
        }
    }

    func stream(_ stream: SCStream, didStopWithError error: Error) {
        captureQueue.async { [weak self] in
            self?.finishCapture(streamError: error)
        }
    }

    private func finishCapture(streamError: Error?) {
        guard !finishStarted else { return }
        finishStarted = true
        guard let writer = assetWriter else {
            notifyStopped(.failure(streamError ?? RecorderError.writerFailed("编码器未初始化")))
            return
        }
        let resultError: Error? = streamError ?? lastWriterError

        // Extend the last video frame to the stop time so a static screen still produces a video
        // track whose duration matches the recorded audio.
        if hasVideoSample, let last = lastVideoSampleBuffer, let input = videoInput {
            let nowRelative = CMClock.hostTimeClock.time - basePTS
            if nowRelative > last.presentationTimeStamp {
                let timing = CMSampleTimingInfo(
                    duration: last.duration,
                    presentationTimeStamp: nowRelative,
                    decodeTimeStamp: .invalid
                )
                if let extended = try? CMSampleBuffer(copying: last, withNewTiming: [timing]) {
                    var waited = 0
                    while !input.isReadyForMoreMediaData && waited < 200 {
                        Thread.sleep(forTimeInterval: 0.005)
                        waited += 5
                    }
                    if input.isReadyForMoreMediaData, input.append(extended) {
                        lastVideoSampleBuffer = extended
                    }
                }
            }
        }

        let endTime = lastVideoSampleBuffer?.presentationTimeStamp ?? .zero
        writer.endSession(atSourceTime: endTime)
        videoInput?.markAsFinished()
        audioInput?.markAsFinished()

        if hasVideoSample, writer.status == .writing {
            writer.finishWriting { [weak self] in
                guard let self else { return }
                let result: Result<URL, Error>
                if let resultError {
                    result = .failure(resultError)
                } else if writer.status == .completed, let url = self.configuration?.outputURL {
                    result = .success(url)
                } else {
                    result = .failure(writer.error ?? RecorderError.writerFailed("封装 MP4 失败"))
                }
                DispatchQueue.main.async { self.notifyStopped(result) }
            }
        } else {
            writer.cancelWriting()
            DispatchQueue.main.async { [weak self] in
                self?.notifyStopped(.failure(resultError ?? RecorderError.noVideoFrames))
            }
        }
    }

    private func notifyStopped(_ result: Result<URL, Error>) {
        let callback = onStopped
        onStopped = nil
        callback?(result)
    }

    // MARK: - SCStreamOutput

    func stream(_ stream: SCStream, didOutputSampleBuffer sampleBuffer: CMSampleBuffer, of type: SCStreamOutputType) {
        guard sampleBuffer.isValid else { return }
        switch type {
        case .screen:
            guard let attachmentsArray = CMSampleBufferGetSampleAttachmentsArray(sampleBuffer, createIfNecessary: false) as? [[SCStreamFrameInfo: Any]],
                  let attachments = attachmentsArray.first,
                  let statusRawValue = attachments[SCStreamFrameInfo.status] as? Int,
                  let status = SCFrameStatus(rawValue: statusRawValue),
                  status == .complete
            else { return }
            appendVideo(sampleBuffer)
        case .audio:
            appendAudio(sampleBuffer)
        @unknown default:
            break
        }
    }

    private func appendVideo(_ sampleBuffer: CMSampleBuffer) {
        guard !finishStarted, let writer = assetWriter, writer.status == .writing, let input = videoInput else { return }
        guard input.isReadyForMoreMediaData else {
            droppedVideoFrames += 1
            return
        }
        let pts = CMSampleBufferGetPresentationTimeStamp(sampleBuffer)
        if !hasBaseTime {
            basePTS = pts
            hasBaseTime = true
        }
        guard pts >= basePTS else { return }
        guard let retimed = retimedSampleBuffer(sampleBuffer, offset: basePTS) else {
            droppedVideoFrames += 1
            return
        }
        if input.append(retimed) {
            lastVideoSampleBuffer = retimed
            hasVideoSample = true
        } else {
            lastWriterError = writer.error
            droppedVideoFrames += 1
        }
    }

    private func appendAudio(_ sampleBuffer: CMSampleBuffer) {
        guard !finishStarted, let writer = assetWriter, writer.status == .writing, let input = audioInput else { return }
        guard input.isReadyForMoreMediaData else {
            droppedAudioBuffers += 1
            return
        }
        let pts = CMSampleBufferGetPresentationTimeStamp(sampleBuffer)
        if !hasBaseTime {
            basePTS = pts
            hasBaseTime = true
        }
        guard pts >= basePTS else { return }
        guard let retimed = retimedSampleBuffer(sampleBuffer, offset: basePTS) else {
            droppedAudioBuffers += 1
            return
        }
        if !input.append(retimed) {
            lastWriterError = writer.error
            droppedAudioBuffers += 1
        }
    }

    /// Copies a sample buffer with timestamps shifted by `offset`.
    /// Video buffers contain one sample; audio buffers contain many, so an entry per sample is built.
    private func retimedSampleBuffer(_ sampleBuffer: CMSampleBuffer, offset: CMTime) -> CMSampleBuffer? {
        let sampleCount = CMSampleBufferGetNumSamples(sampleBuffer)
        if sampleCount <= 1 {
            let timing = CMSampleTimingInfo(
                duration: CMSampleBufferGetDuration(sampleBuffer),
                presentationTimeStamp: CMSampleBufferGetPresentationTimeStamp(sampleBuffer) - offset,
                decodeTimeStamp: .invalid
            )
            return try? CMSampleBuffer(copying: sampleBuffer, withNewTiming: [timing])
        }
        var timings: [CMSampleTimingInfo] = []
        timings.reserveCapacity(sampleCount)
        for index in 0..<sampleCount {
            var info = CMSampleTimingInfo()
            let status = CMSampleBufferGetSampleTimingInfo(sampleBuffer, at: index, timingInfoOut: &info)
            if status != noErr {
                let fallback = CMSampleTimingInfo(
                    duration: CMSampleBufferGetDuration(sampleBuffer),
                    presentationTimeStamp: CMSampleBufferGetPresentationTimeStamp(sampleBuffer) - offset,
                    decodeTimeStamp: .invalid
                )
                return try? CMSampleBuffer(copying: sampleBuffer, withNewTiming: [fallback])
            }
            info.presentationTimeStamp = info.presentationTimeStamp - offset
            info.decodeTimeStamp = .invalid
            timings.append(info)
        }
        return try? CMSampleBuffer(copying: sampleBuffer, withNewTiming: timings)
    }
}
