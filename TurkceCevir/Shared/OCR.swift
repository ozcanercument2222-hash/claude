import CoreGraphics
import Foundation
import Vision

enum OCR {
    /// The text lines in a picture: Vision, accurate mode, the language found automatically.
    static func lines(in image: CGImage) async throws -> [TextLine] {
        try await withCheckedThrowingContinuation { continuation in
            DispatchQueue.global(qos: .userInitiated).async {
                let request = VNRecognizeTextRequest()
                request.recognitionLevel = .accurate
                request.usesLanguageCorrection = true
                request.automaticallyDetectsLanguage = true
                let handler = VNImageRequestHandler(cgImage: image, options: [:])
                do {
                    try handler.perform([request])
                    let width = CGFloat(image.width), height = CGFloat(image.height)
                    let lines: [TextLine] = (request.results ?? []).compactMap { observation in
                        guard let best = observation.topCandidates(1).first, best.confidence > 0.25 else { return nil }
                        let b = observation.boundingBox                  // normalised, origin bottom-left
                        let box = CGRect(x: b.minX * width, y: (1 - b.maxY) * height, width: b.width * width, height: b.height * height)
                        return TextLine(text: best.string, box: box)
                    }
                    continuation.resume(returning: lines)
                } catch {
                    continuation.resume(throwing: error)
                }
            }
        }
    }
}
