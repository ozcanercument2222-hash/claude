import UIKit
import XCTest
@testable import TurkceCevir

final class BlockBuilderTests: XCTestCase {
    private func line(_ text: String, _ x: CGFloat, _ y: CGFloat, _ width: CGFloat, _ height: CGFloat = 40) -> TextLine {
        TextLine(text: text, box: CGRect(x: x, y: y, width: width, height: height))
    }

    func testParagraphLinesBecomeOneBlock() {
        let blocks = BlockBuilder.build([
            line("Allow notifications to stay", 60, 100, 900),
            line("up to date with messages from", 60, 152, 940),
            line("your friends.", 60, 204, 400)
        ])
        XCTAssertEqual(blocks.count, 1)
        XCTAssertEqual(blocks.first?.text, "Allow notifications to stay up to date with messages from your friends.")
        XCTAssertEqual(blocks.first?.centered, false)
    }

    func testListRowsStaySeparate() {
        let blocks = BlockBuilder.build([line("Sounds", 60, 100, 300), line("Badges", 60, 232, 300)])
        XCTAssertEqual(blocks.count, 2)
    }

    func testLabelsSideBySideStaySeparate() {
        let blocks = BlockBuilder.build([line("Home", 40, 2000, 160), line("Search", 400, 2000, 200), line("Profile", 800, 2000, 200)])
        XCTAssertEqual(blocks.count, 3)
    }

    func testTitleAndBodyStaySeparate() {
        let blocks = BlockBuilder.build([line("Settings", 60, 100, 500, 90), line("General", 60, 200, 300, 40)])
        XCTAssertEqual(blocks.count, 2)
    }

    func testCentredLines() {
        let blocks = BlockBuilder.build([line("Welcome back to", 340, 100, 500), line("the app", 440, 152, 300)], imageWidth: 1180)
        XCTAssertEqual(blocks.count, 1)
        XCTAssertEqual(blocks.first?.centered, true)
    }

    func testHyphenatedWordIsJoined() {
        XCTAssertEqual(BlockBuilder.join(["This is an inter-", "national example"]), "This is an international example")
        XCTAssertEqual(BlockBuilder.join(["Well-", "Known"]), "Well- Known")
    }

    func testWhatIsNotTranslated() {
        XCTAssertFalse(BlockBuilder.isTranslatable("12:45"))
        XCTAssertFalse(BlockBuilder.isTranslatable("€ 4,99"))
        XCTAssertFalse(BlockBuilder.isTranslatable("https://example.com/page"))
        XCTAssertFalse(BlockBuilder.isTranslatable("name@example.com"))
        XCTAssertTrue(BlockBuilder.isTranslatable("OK"))
        XCTAssertTrue(BlockBuilder.isTranslatable("Доставка"))
    }
}

final class LanguageTests: XCTestCase {
    func testLanguagesAreRecognised() {
        XCTAssertEqual(LanguageDetection.language(of: "Willkommen zurück! Deine Bestellung ist unterwegs.", screen: nil), .german)
        XCTAssertEqual(LanguageDetection.language(of: "Доставка ожидается завтра до обеда.", screen: .english), .russian)
        XCTAssertEqual(LanguageDetection.language(of: "Bugün hava çok güzel, dışarı çıkalım mı?", screen: nil), .turkish)
    }

    func testShortLabelTakesTheScreenLanguage() {
        XCTAssertEqual(LanguageDetection.language(of: "Start", screen: .english), .english)
    }

    func testNamesAreTurkish() {
        XCTAssertEqual(LanguageDetection.name(.english), "İngilizce")
        XCTAssertEqual(LanguageDetection.name(.german), "Almanca")
    }

    func testPlanSkipsTurkishAndNumbers() {
        let blocks = [
            TextBlock(id: 0, lines: [], box: .zero, text: "Your order has been shipped and will arrive soon.", centered: false),
            TextBlock(id: 1, lines: [], box: .zero, text: "Siparişin kargoya verildi, yakında elinde olacak.", centered: false),
            TextBlock(id: 2, lines: [], box: .zero, text: "12:45", centered: false)
        ]
        let plan = TranslationPlan(blocks: blocks)
        XCTAssertEqual(plan.groups.count, 1)
        XCTAssertEqual(plan.groups.first?.language, .english)
        XCTAssertEqual(plan.groups.first?.blocks.map(\.id), [0])
        XCTAssertEqual(plan.alreadyTurkish, 1)
    }
}

final class PictureTests: XCTestCase {
    private func picture(background: UIColor, text: UIColor) -> UIImage {
        let size = CGSize(width: 1000, height: 600)
        let format = UIGraphicsImageRendererFormat()
        format.scale = 1
        format.opaque = true
        return UIGraphicsImageRenderer(size: size, format: format).image { _ in
            background.setFill()
            UIRectFill(CGRect(origin: .zero, size: size))
            let attributes: [NSAttributedString.Key: Any] = [.font: UIFont.systemFont(ofSize: 44), .foregroundColor: text]
            ("Good morning, everyone" as NSString).draw(at: CGPoint(x: 60, y: 80), withAttributes: attributes)
            ("The meeting starts at ten." as NSString).draw(at: CGPoint(x: 60, y: 300), withAttributes: attributes)
        }
    }

    func testTextIsReadAndGrouped() async throws {
        let image = picture(background: .white, text: .black)
        let lines = try await OCR.lines(in: try XCTUnwrap(image.cgImage))
        let all = lines.map(\.text).joined(separator: " ")
        XCTAssertTrue(all.contains("Good morning"), all)
        XCTAssertTrue(all.contains("meeting starts"), all)
        XCTAssertEqual(BlockBuilder.build(lines).count, 2)
    }

    func testColoursOfDarkTextOnLight() throws {
        let reader = try XCTUnwrap(PixelReader(try XCTUnwrap(picture(background: .white, text: .black).cgImage)))
        let colors = reader.colors(around: CGRect(x: 60, y: 80, width: 470, height: 56))
        XCTAssertGreaterThan(PixelReader.luminance(colors.background), 0.8)
        XCTAssertLessThan(PixelReader.luminance(colors.text), 0.2)
    }

    func testColoursOfLightTextOnDark() throws {
        let reader = try XCTUnwrap(PixelReader(try XCTUnwrap(picture(background: .black, text: .white).cgImage)))
        let colors = reader.colors(around: CGRect(x: 60, y: 80, width: 470, height: 56))
        XCTAssertLessThan(PixelReader.luminance(colors.background), 0.2)
        XCTAssertGreaterThan(PixelReader.luminance(colors.text), 0.8)
    }

    func testLongerTranslationOfOneLineGrowsSideways() {
        let box = CGRect(x: 100, y: 100, width: 120, height: 40)
        let block = TextBlock(id: 0, lines: [TextLine(text: "Save", box: box)], box: box, text: "Save", centered: false)
        let layout = TextFitter.layout("Değişiklikleri kaydet", block: block, emphasis: false, imageWidth: 1000)
        XCTAssertGreaterThan(layout.rect.width, 120)
        XCTAssertLessThanOrEqual(layout.rect.maxX, 1000)
        XCTAssertLessThan(layout.rect.height, 80)              // still one line
    }

    func testParagraphTranslationShrinksToFit() {
        let lines = (0..<3).map { TextLine(text: "line", box: CGRect(x: 60, y: 100 + CGFloat($0) * 52, width: 800, height: 40)) }
        let box = lines.dropFirst().reduce(lines[0].box) { $0.union($1.box) }
        let block = TextBlock(id: 0, lines: lines, box: box, text: "x", centered: false)
        let text = "Arkadaşlarından ve ailenden gelen mesajlardan haberdar olmak için bildirimlere izin ver; ayarları istediğin zaman değiştirebilirsin."
        let layout = TextFitter.layout(text, block: block, emphasis: false, imageWidth: 1000)
        XCTAssertLessThanOrEqual(layout.rect.height, box.height * 1.05)
        XCTAssertLessThan(layout.font.pointSize, TextFitter.originalFontSize(block))   // it had to shrink
    }

    func testOriginalFontSizeFromTheLineWidth() {
        let width = TextFitter.measure("Sounds", size: 51, weight: .regular, paragraph: NSParagraphStyle(), width: .greatestFiniteMagnitude).width
        let box = CGRect(x: 60, y: 100, width: width, height: 47)
        let block = TextBlock(id: 0, lines: [TextLine(text: "Sounds", box: box)], box: box, text: "Sounds", centered: false)
        XCTAssertEqual(TextFitter.originalFontSize(block), 51, accuracy: 1.5)
    }

    func testCapitalsAreKept() {
        XCTAssertEqual(TextFitter.matchCase(original: "NOTIFICATIONS", translation: "Bildirimler"), "BİLDİRİMLER")
        XCTAssertEqual(TextFitter.matchCase(original: "Notifications", translation: "Bildirimler"), "Bildirimler")
        XCTAssertEqual(TextFitter.matchCase(original: "OK", translation: "Tamam"), "Tamam")
    }

    func testRendererPaintsTheTranslation() throws {
        let image = picture(background: .white, text: .black)
        let box = CGRect(x: 60, y: 80, width: 470, height: 56)
        let block = TextBlock(id: 7, lines: [TextLine(text: "Good morning, everyone", box: box)], box: box, text: "Good morning, everyone", centered: false)
        let out = OverlayRenderer.render(image, blocks: [block], translations: [7: "Herkese günaydın"])
        let before = try XCTUnwrap(PixelReader(try XCTUnwrap(image.cgImage)))
        let after = try XCTUnwrap(PixelReader(try XCTUnwrap(out.cgImage)))
        XCTAssertEqual(after.width, before.width)
        XCTAssertEqual(after.height, before.height)
        var changed = 0
        for y in stride(from: 80, to: 136, by: 2) {
            for x in stride(from: 60, to: 530, by: 2) where PixelReader.distance(before.rgb(x, y), after.rgb(x, y)) > 0.1 {
                changed += 1
            }
        }
        XCTAssertGreaterThan(changed, 100)
        // the second line was not translated: untouched
        XCTAssertLessThan(PixelReader.distance(before.rgb(200, 320), after.rgb(200, 320)), 0.001)
    }
}
