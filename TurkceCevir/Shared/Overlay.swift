import UIKit

/// Reads the original picture's pixels: the colour behind each block's text and of the text itself.
final class PixelReader {
    struct RGB {
        var r: Double
        var g: Double
        var b: Double

        var uiColor: UIColor { UIColor(red: r, green: g, blue: b, alpha: 1) }
    }

    let width: Int
    let height: Int
    private let pixels: [UInt8]

    init?(_ image: CGImage) {
        let w = image.width, h = image.height
        guard w > 0, h > 0 else { return nil }
        var buffer = [UInt8](repeating: 0, count: w * h * 4)
        let drawn = buffer.withUnsafeMutableBytes { raw -> Bool in
            guard let context = CGContext(data: raw.baseAddress, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4,
                                          space: CGColorSpaceCreateDeviceRGB(),
                                          bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue) else { return false }
            context.draw(image, in: CGRect(x: 0, y: 0, width: w, height: h))
            return true
        }
        guard drawn else { return nil }
        width = w
        height = h
        pixels = buffer
    }

    func rgb(_ x: Int, _ y: Int) -> RGB {
        let cx = min(max(x, 0), width - 1), cy = min(max(y, 0), height - 1)
        let i = (cy * width + cx) * 4
        return RGB(r: Double(pixels[i]) / 255, g: Double(pixels[i + 1]) / 255, b: Double(pixels[i + 2]) / 255)
    }

    /// The background around a box (the median of a ring just outside it), the text colour inside
    /// it (the pixels that differ most from that background; one too close to the background is
    /// replaced by black or white), and the share of the box covered by ink (bold text has more).
    func colors(around box: CGRect) -> (background: RGB, text: RGB, ink: Double) {
        let ring = box.insetBy(dx: -3, dy: -3)
        let x0 = Int(ring.minX.rounded(.down)), x1 = Int(ring.maxX.rounded(.up))
        let y0 = Int(ring.minY.rounded(.down)), y1 = Int(ring.maxY.rounded(.up))
        var around: [RGB] = []
        let stepX = max(1, (x1 - x0) / 60), stepY = max(1, (y1 - y0) / 20)
        for x in stride(from: x0, through: x1, by: stepX) {
            around.append(rgb(x, y0))
            around.append(rgb(x, y1))
        }
        for y in stride(from: y0, through: y1, by: stepY) {
            around.append(rgb(x0, y))
            around.append(rgb(x1, y))
        }
        let background = Self.median(around)

        var inside: [(color: RGB, distance: Double)] = []
        let ix0 = Int(box.minX), ix1 = Int(box.maxX), iy0 = Int(box.minY), iy1 = Int(box.maxY)
        let step = max(1, min(ix1 - ix0, iy1 - iy0) / 24)
        for y in stride(from: iy0, through: iy1, by: step) {
            for x in stride(from: ix0, through: ix1, by: step) {
                let c = rgb(x, y)
                inside.append((c, Self.distance(c, background)))
            }
        }
        inside.sort { $0.distance > $1.distance }
        let strongest = inside.prefix(max(1, inside.count / 8))
        var text = RGB(r: 0, g: 0, b: 0)
        for entry in strongest {
            text.r += entry.color.r
            text.g += entry.color.g
            text.b += entry.color.b
        }
        let n = Double(max(1, strongest.count))
        text = RGB(r: text.r / n, g: text.g / n, b: text.b / n)
        let inkCount = inside.filter { Self.distance($0.color, text) < Self.distance($0.color, background) }.count
        let ink = Double(inkCount) / Double(max(1, inside.count))
        if Self.contrast(text, background) < 2.2 {
            text = Self.luminance(background) > 0.45 ? RGB(r: 0.08, g: 0.08, b: 0.09) : RGB(r: 1, g: 1, b: 1)
        }
        return (background: background, text: text, ink: ink)
    }

    static func median(_ colors: [RGB]) -> RGB {
        guard !colors.isEmpty else { return RGB(r: 1, g: 1, b: 1) }
        func middle(_ values: [Double]) -> Double {
            let sorted = values.sorted()
            return sorted[sorted.count / 2]
        }
        return RGB(r: middle(colors.map(\.r)), g: middle(colors.map(\.g)), b: middle(colors.map(\.b)))
    }

    static func distance(_ a: RGB, _ b: RGB) -> Double {
        let dr = a.r - b.r, dg = a.g - b.g, db = a.b - b.b
        return dr * dr + dg * dg + db * db
    }

    static func luminance(_ c: RGB) -> Double {
        func linear(_ v: Double) -> Double { v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4) }
        return 0.2126 * linear(c.r) + 0.7152 * linear(c.g) + 0.0722 * linear(c.b)
    }

    static func contrast(_ a: RGB, _ b: RGB) -> Double {
        let la = luminance(a), lb = luminance(b)
        return (max(la, lb) + 0.05) / (min(la, lb) + 0.05)
    }
}

/// Fits a translation into the area of the original text.
enum TextFitter {
    struct Layout {
        let font: UIFont
        /// Where the text is drawn.
        let rect: CGRect
        /// What is painted with the background colour first (the original text and the new one).
        let cover: CGRect
        let paragraph: NSParagraphStyle
    }

    /// The original text's font size. Screens are mostly set in the system font, so a line's width
    /// against the same text's width in that font gives its size; the line's height keeps the
    /// guess within reason (another font, an OCR slip). A line box is about one font size tall.
    static func originalFontSize(_ block: TextBlock) -> CGFloat {
        let plain = NSMutableParagraphStyle()
        var sizes: [CGFloat] = []
        for line in block.lines {
            let width = measure(line.text, size: 100, weight: .regular, paragraph: plain, width: .greatestFiniteMagnitude).width
            guard width > 0 else { continue }
            let byWidth = line.box.width / width * 100
            sizes.append(min(max(byWidth, line.box.height * 0.75), line.box.height * 1.3))
        }
        guard !sizes.isEmpty else { return block.lineHeight }
        sizes.sort()
        return sizes[sizes.count / 2]
    }

    /// A translation in capitals when the original was all capitals (Turkish casing: i -> İ).
    static func matchCase(original: String, translation: String) -> String {
        let letters = original.unicodeScalars.filter { CharacterSet.letters.contains($0) }
        guard letters.count >= 3, !letters.contains(where: { CharacterSet.lowercaseLetters.contains($0) }) else { return translation }
        return translation.uppercased(with: Locale(identifier: "tr_TR"))
    }

    static func layout(_ text: String, block: TextBlock, emphasis: Bool, imageWidth: CGFloat) -> Layout {
        let paragraph = NSMutableParagraphStyle()
        paragraph.alignment = block.centered ? .center : .natural
        paragraph.lineBreakMode = .byWordWrapping
        let start = max(7, originalFontSize(block))
        let minimum = max(7, start * 0.62)
        let weight: UIFont.Weight = emphasis ? .semibold : .regular
        var box = block.box

        if block.lines.count == 1 {
            // one line stays one line: shrink a little, then grow sideways if it is still longer
            var size = start
            var width = measure(text, size: size, weight: weight, paragraph: paragraph, width: .greatestFiniteMagnitude).width
            let room = box.width * 1.3
            if width > room {
                size = max(minimum, size * room / width)
                width = measure(text, size: size, weight: weight, paragraph: paragraph, width: .greatestFiniteMagnitude).width
            }
            if width > box.width {
                let extra = min(width - box.width, max(0, imageWidth - box.width))
                if block.centered { box.origin.x -= extra / 2 }
                box.size.width += extra
                box.origin.x = min(max(0, box.minX), max(0, imageWidth - box.width))
            }
            let height = measure(text, size: size, weight: weight, paragraph: paragraph, width: box.width).height
            let rect = CGRect(x: box.minX, y: box.midY - height / 2, width: box.width, height: height)
            return Layout(font: .systemFont(ofSize: size, weight: weight), rect: rect, cover: box.union(rect), paragraph: paragraph)
        }

        // several lines: wrap; shrink until it fits the block, at the smallest size grow downwards
        var size = start
        while true {
            let height = measure(text, size: size, weight: weight, paragraph: paragraph, width: box.width).height
            if height <= box.height * 1.04 || size <= minimum {
                let rect = CGRect(x: box.minX, y: box.minY + max(0, (box.height - height) / 2), width: box.width, height: height)
                return Layout(font: .systemFont(ofSize: size, weight: weight), rect: rect, cover: box.union(rect), paragraph: paragraph)
            }
            size = max(minimum, size * 0.93)
        }
    }

    static func measure(_ text: String, size: CGFloat, weight: UIFont.Weight, paragraph: NSParagraphStyle, width: CGFloat) -> CGSize {
        let attributes: [NSAttributedString.Key: Any] = [.font: UIFont.systemFont(ofSize: size, weight: weight), .paragraphStyle: paragraph]
        let bounds = (text as NSString).boundingRect(with: CGSize(width: width, height: .greatestFiniteMagnitude),
                                                     options: [.usesLineFragmentOrigin, .usesFontLeading],
                                                     attributes: attributes, context: nil)
        return CGSize(width: ceil(bounds.width), height: ceil(bounds.height))
    }
}

enum OverlayRenderer {
    /// The picture with each translated block painted over its original text, in the original's
    /// colours, the font size fitted to the space.
    static func render(_ image: UIImage, blocks: [TextBlock], translations: [Int: String]) -> UIImage {
        guard let cg = image.cgImage else { return image }
        let size = CGSize(width: cg.width, height: cg.height)
        let reader = PixelReader(cg)
        let heights = blocks.map(\.lineHeight).sorted()
        let typical = heights.isEmpty ? 0 : heights[heights.count / 2]
        let format = UIGraphicsImageRendererFormat()
        format.scale = 1
        format.opaque = true
        let fallback = (background: PixelReader.RGB(r: 1, g: 1, b: 1), text: PixelReader.RGB(r: 0, g: 0, b: 0), ink: 0.0)
        let translated = blocks.compactMap { block -> (block: TextBlock, text: String, colors: (background: PixelReader.RGB, text: PixelReader.RGB, ink: Double))? in
            guard let text = translations[block.id]?.trimmingCharacters(in: .whitespacesAndNewlines), !text.isEmpty else { return nil }
            return (block, TextFitter.matchCase(original: block.text, translation: text), reader?.colors(around: block.box) ?? fallback)
        }
        let inks = translated.map { $0.colors.ink }.sorted()
        let typicalInk = inks.isEmpty ? 0 : inks[inks.count / 2]
        return UIGraphicsImageRenderer(size: size, format: format).image { _ in
            UIImage(cgImage: cg).draw(in: CGRect(origin: .zero, size: size))
            for entry in translated {
                let block = entry.block, text = entry.text, colors = entry.colors
                let letters = block.text.unicodeScalars.filter { CharacterSet.letters.contains($0) }.count
                let bold = (letters >= 3 && typicalInk > 0 && colors.ink > typicalInk * 1.3) || block.lineHeight > typical * 1.45
                let layout = TextFitter.layout(text, block: block, emphasis: bold, imageWidth: size.width)
                let pad = max(2, block.lineHeight * 0.14)
                colors.background.uiColor.setFill()
                UIBezierPath(roundedRect: layout.cover.insetBy(dx: -pad, dy: -pad * 0.7), cornerRadius: pad).fill()
                let attributes: [NSAttributedString.Key: Any] = [.font: layout.font, .foregroundColor: colors.text.uiColor,
                                                                 .paragraphStyle: layout.paragraph]
                (text as NSString).draw(with: layout.rect, options: [.usesLineFragmentOrigin, .usesFontLeading],
                                        attributes: attributes, context: nil)
            }
        }
    }
}
