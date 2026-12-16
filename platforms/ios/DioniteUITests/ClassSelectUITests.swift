// ============================================================================
// Dionite — XCUITest for the offline first-run flow on a real iOS Simulator.
//
// Starts at the account gate, chooses PLAY OFFLINE, lands on the class
// selection grid, proves all twelve cards exist and the last one is reachable
// by scrolling, selects a class, then checks that the gameplay HUD appears and
// the app stays alive. It backgrounds the app at the end so the host can pull
// the save file and logs from the simulator app container.
// ============================================================================
import XCTest

final class ClassSelectUITests: XCTestCase {
    private let launchTimeout: TimeInterval = 60

    override func setUpWithError() throws {
        continueAfterFailure = false
        XCUIDevice.shared.orientation = .landscapeLeft
    }

    private func saveScreenshot(_ name: String) {
        let shot = XCUIScreen.main.screenshot()
        let attachment = XCTAttachment(screenshot: shot)
        attachment.name = name
        attachment.lifetime = .keepAlways
        add(attachment)
        let docs = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
        try? shot.pngRepresentation.write(to: docs.appendingPathComponent(name + ".png"))
    }

    func testOfflineClassSelectBootsGame() throws {
        let app = XCUIApplication()
        app.launch()

        let offline = app.buttons.matching(
            NSPredicate(format: "label CONTAINS[c] 'PLAY OFFLINE'")).firstMatch
        XCTAssertTrue(offline.waitForExistence(timeout: launchTimeout),
                      "Offline button did not appear (app state \(app.state.rawValue))")
        saveScreenshot("01-auth")
        offline.tap()

        let firstCard = app.descendants(matching: .any)["class-card-0"]
        XCTAssertTrue(firstCard.waitForExistence(timeout: launchTimeout),
                      "Class selection card 0 did not appear (app state \(app.state.rawValue))")
        Thread.sleep(forTimeInterval: 0.8)
        saveScreenshot("02-class-top")

        for index in 0..<12 {
            let card = app.descendants(matching: .any)["class-card-\(index)"]
            XCTAssertTrue(card.exists, "Class card \(index) is missing from the grid")
        }

        let scroll = app.scrollViews["class-select-scroll"]
        XCTAssertTrue(scroll.exists, "Class selection scroll view is missing")
        let lastCard = app.descendants(matching: .any)["class-card-11"]
        var swipes = 0
        while !lastCard.isHittable && swipes < 10 {
            scroll.swipeUp()
            swipes += 1
            Thread.sleep(forTimeInterval: 0.35)
        }
        XCTAssertTrue(lastCard.isHittable,
                      "Last class card was not reachable after \(swipes) swipes")
        saveScreenshot("03-class-bottom")

        lastCard.tap()

        let fire = app.buttons["FIRE"]
        XCTAssertTrue(fire.waitForExistence(timeout: launchTimeout),
                      "Gameplay HUD did not appear after choosing a class " +
                      "(app state \(app.state.rawValue))")
        Thread.sleep(forTimeInterval: 4.0)
        XCTAssertEqual(app.state, .runningForeground,
                       "App is not running in the foreground after class selection")
        XCTAssertTrue(fire.exists, "Gameplay HUD disappeared")
        saveScreenshot("04-gameplay")

        // Backgrounding triggers AppDelegate's save path for the offline run.
        XCUIDevice.shared.press(.home)
        Thread.sleep(forTimeInterval: 2.0)
    }
}
