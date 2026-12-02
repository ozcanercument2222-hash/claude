import CoreGraphics
import Foundation

/// A line of text found in a picture. Pixel coordinates of the picture, origin top-left.
struct TextLine: Equatable {
    var text: String
    var box: CGRect
}

/// Lines that belong together: a paragraph, a label, a chat bubble. A block is translated as one
/// piece, so a sentence keeps its context across line breaks, and its translation is drawn back
/// into the area its lines covered.
struct TextBlock: Identifiable, Equatable {
    let id: Int
    var lines: [TextLine]
    var box: CGRect
    var text: String
    /// The lines share a centre rather than a left edge (titles, buttons): the translation is centred too.
    var centered: Bool

    var lineHeight: CGFloat {
        guard !lines.isEmpty else { return box.height }
        return lines.reduce(0) { $0 + $1.box.height } / CGFloat(lines.count)
    }
}

enum BlockBuilder {
    /// Groups lines into blocks. A line joins the block above it when it continues it: a similar
    /// height (the same font), a small gap (the next line, not the next paragraph or list row), the
    /// same left edge or centre, overlapping horizontally. Lines side by side (columns, tab bars,
    /// buttons in a row) stay separate.
    static func build(_ input: [TextLine], imageWidth: CGFloat? = nil) -> [TextBlock] {
        let lines = input
            .filter { !$0.text.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty && $0.box.width > 0 && $0.box.height > 0 }
            .sorted { a, b in
                if a.box.minY != b.box.minY { return a.box.minY < b.box.minY }
                return a.box.minX < b.box.minX
            }
        var groups: [[TextLine]] = []
        for line in lines {
            var target: Int?
            for index in groups.indices.reversed() {
                if let last = groups[index].last, continues(last, line) {
                    target = index
                    break
                }
            }
            if let target {
                groups[target].append(line)
            } else {
                groups.append([line])
            }
        }
        return groups.enumerated().map { index, group in
            let box = group.dropFirst().reduce(group[0].box) { $0.union($1.box) }
            return TextBlock(id: index, lines: group, box: box, text: join(group.map(\.text)),
                             centered: isCentred(group, box: box, imageWidth: imageWidth))
        }
    }

    static func continues(_ above: TextLine, _ line: TextLine) -> Bool {
        let small = min(above.box.height, line.box.height), big = max(above.box.height, line.box.height)
        guard big / max(small, 1) < 1.4 else { return false }               // another font size
        let gap = line.box.minY - above.box.maxY
        guard gap > -0.35 * small, gap < 0.8 * big else { return false }    // the next line, not the next paragraph
        let overlap = min(above.box.maxX, line.box.maxX) - max(above.box.minX, line.box.minX)
        guard overlap > 0.25 * min(above.box.width, line.box.width) else { return false }
        let sameLeft = abs(above.box.minX - line.box.minX) < big
        let sameCentre = abs(above.box.midX - line.box.midX) < big
        return sameLeft || sameCentre
    }

    static func isCentred(_ group: [TextLine], box: CGRect, imageWidth: CGFloat?) -> Bool {
        if group.count > 1 {
            let allCentre = group.allSatisfy { abs($0.box.midX - box.midX) < 0.6 * $0.box.height }
            let allLeft = group.allSatisfy { abs($0.box.minX - box.minX) < 0.6 * $0.box.height }
            return allCentre && !allLeft
        }
        // one line: centred on the screen and not starting at the left margin (a title, a button)
        guard let width = imageWidth, width > 0 else { return false }
        return abs(box.midX - width / 2) < 0.02 * width && box.minX > 0.12 * width
    }

    /// The lines of a block as one text; a word hyphenated at a line end is joined again.
    static func join(_ parts: [String]) -> String {
        var out = ""
        for raw in parts {
            let part = raw.trimmingCharacters(in: .whitespaces)
            if part.isEmpty { continue }
            if out.isEmpty {
                out = part
                continue
            }
            if out.hasSuffix("-"), let previous = out.dropLast().last, previous.isLetter, let next = part.first, next.isLowercase {
                out.removeLast()
                out += part
            } else {
                out += " " + part
            }
        }
        return out
    }

    /// Text worth translating: at least two letters, not a link or an address.
    static func isTranslatable(_ text: String) -> Bool {
        let trimmed = text.trimmingCharacters(in: .whitespacesAndNewlines)
        let letters = trimmed.unicodeScalars.filter { CharacterSet.letters.contains($0) }.count
        guard letters >= 2 else { return false }
        let lower = trimmed.lowercased()
        if lower.hasPrefix("http://") || lower.hasPrefix("https://") || lower.hasPrefix("www.") { return false }
        if !trimmed.contains(" "), trimmed.contains("@") || lower.hasSuffix(".com") || lower.hasSuffix(".net") || lower.hasSuffix(".org") {
            return false
        }
        return true
    }
}
