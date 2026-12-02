import XCTest

/// Runs the app in demo mode (a made-up English / German / Russian screen read by the real OCR)
/// and keeps screenshots of every screen for review.
final class ScreenshotTests: XCTestCase {
    override func setUp() {
        continueAfterFailure = true
    }

    func testDemoScreens() throws {
        let app = XCUIApplication()
        app.launchArguments = ["-demo"]
        app.launch()

        let note = app.staticTexts["result.note"]
        XCTAssertTrue(note.waitForExistence(timeout: 120), "the demo screen was not translated")
        snap("01_ekran_turkce")

        app.buttons["Orijinal"].tap()
        sleep(1)
        snap("02_ekran_orijinal")
        app.buttons["Türkçe"].tap()

        app.buttons["result.texts"].tap()
        sleep(1)
        snap("03_metinler")
        if app.buttons["Bitti"].waitForExistence(timeout: 5) {
            app.buttons["Bitti"].tap()
        }

        app.tabBars.buttons["Metin"].tap()
        _ = app.staticTexts["text.output"].waitForExistence(timeout: 30)
        snap("04_metin")

        app.tabBars.buttons["Kurulum"].tap()
        sleep(2)
        snap("05_kurulum")
        app.swipeUp()
        sleep(1)
        snap("06_kurulum_devam")
    }

    private func snap(_ name: String) {
        let shot = XCTAttachment(screenshot: XCUIScreen.main.screenshot())
        shot.name = name
        shot.lifetime = .keepAlways
        add(shot)
    }
}
