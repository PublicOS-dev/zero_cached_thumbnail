import Cocoa
import FlutterMacOS
import AVFoundation

public class ZeroCachedThumbnailPlugin: NSObject, FlutterPlugin {
    public static func register(with registrar: FlutterPluginRegistrar) {
        let channel = FlutterMethodChannel(
            name: "zero_cached_thumbnail",
            binaryMessenger: registrar.messenger
        )
        let instance = ZeroCachedThumbnailPlugin()
        registrar.addMethodCallDelegate(instance, channel: channel)
    }

    public func handle(_ call: FlutterMethodCall, result: @escaping FlutterResult) {
        switch call.method {
        case "extractThumbnail":
            guard let args = call.arguments as? [String: Any],
                  let videoPath = args["videoPath"] as? String,
                  let destPath = args["destPath"] as? String else {
                result(FlutterError(code: "BAD_ARGS", message: "Missing required args", details: nil))
                return
            }
            let timeMs = (args["timeMs"] as? Int) ?? 0
            let maxWidth = (args["maxWidth"] as? Int) ?? 256
            let maxHeight = (args["maxHeight"] as? Int) ?? 256
            let quality = (args["quality"] as? Int) ?? 80

            DispatchQueue.global(qos: .userInitiated).async {
                do {
                    try Self.extract(
                        videoPath: videoPath,
                        destPath: destPath,
                        timeMs: timeMs,
                        maxWidth: maxWidth,
                        maxHeight: maxHeight,
                        quality: quality
                    )
                    DispatchQueue.main.async { result(nil) }
                } catch {
                    DispatchQueue.main.async {
                        result(FlutterError(
                            code: "EXTRACT_FAILED",
                            message: error.localizedDescription,
                            details: nil
                        ))
                    }
                }
            }
        default:
            result(FlutterMethodNotImplemented)
        }
    }

    private static func extract(
        videoPath: String,
        destPath: String,
        timeMs: Int,
        maxWidth: Int,
        maxHeight: Int,
        quality: Int
    ) throws {
        let asset = AVURLAsset(url: URL(fileURLWithPath: videoPath))
        let generator = AVAssetImageGenerator(asset: asset)
        generator.appliesPreferredTrackTransform = true
        generator.requestedTimeToleranceBefore = .positiveInfinity
        generator.requestedTimeToleranceAfter = .positiveInfinity
        if maxWidth > 0 && maxHeight > 0 {
            generator.maximumSize = CGSize(width: maxWidth, height: maxHeight)
        }

        let time = CMTime(value: CMTimeValue(timeMs), timescale: 1000)
        let cgImage = try generator.copyCGImage(at: time, actualTime: nil)

        let rep = NSBitmapImageRep(cgImage: cgImage)
        let q = Double(max(1, min(100, quality))) / 100.0
        guard let data = rep.representation(
            using: .jpeg,
            properties: [.compressionFactor: NSNumber(value: q)]
        ) else {
            throw NSError(
                domain: "zero_cached_thumbnail",
                code: 1,
                userInfo: [NSLocalizedDescriptionKey: "JPEG encode failed"]
            )
        }
        try data.write(to: URL(fileURLWithPath: destPath), options: .atomic)
    }
}
