// ============================================================================
// Dionite — XCUITest for the offline first-run flow on a real iOS Simulator.
//
// Starts at the account gate, chooses PLAY OFFLINE, lands on the class
// selection grid, proves all twelve cards exist and the last one is reachable
// when the grid overflows (small iPhone), selects a class, then checks that the
// gameplay HUD appears and the app stays alive. It backgrounds the app at the
// end so the host can pull the save file and logs from the simulator app
// container.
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

    private func dragUp(_ scroll: XCUIElement) {
        let start = scroll.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.72))
        let end = scroll.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.25))
        start.press(forDuration: 0.05, thenDragTo: end)
    }

    private func isFullyVisible(_ element: XCUIElement, in container: XCUIElement) -> Bool {
        let frame = element.frame
        let bounds = container.frame.insetBy(dx: -1, dy: -1)
        return frame.width > 0 && frame.height > 0 && bounds.contains(frame)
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
        print("DIAG grid: scroll=\(scroll.frame) first=\(firstCard.frame) "
            + "last=\(lastCard.frame) lastHittable=\(lastCard.isHittable)")

        // On the small phone the fourth row starts below the fold. Scroll until
        // the last card is fully inside the scroll view bounds (isHittable alone
        // reports off-screen cards as hittable on some XCUITest versions).
        // Alternate a finger drag and a swipe so a gesture-synthesis quirk on
        // one path cannot hide a real scroll bug.
        var gestures = 0
        while !isFullyVisible(lastCard, in: scroll) && gestures < 10 {
            if gestures % 2 == 0 {
                dragUp(scroll)
            } else {
                scroll.swipeUp()
            }
            gestures += 1
            Thread.sleep(forTimeInterval: 0.4)
            print("DIAG after gesture \(gestures): last=\(lastCard.frame) "
                + "visible=\(isFullyVisible(lastCard, in: scroll)) "
                + "lastHittable=\(lastCard.isHittable)")
            if gestures == 1 {
                saveScreenshot("02b-class-mid")
            }
        }
        saveScreenshot("03-class-bottom")
        let lastVisible = isFullyVisible(lastCard, in: scroll)
        print("DIAG before tap: gestures=\(gestures) last=\(lastCard.frame) "
            + "visible=\(lastVisible) hittable=\(lastCard.isHittable)")
        XCTAssertTrue(lastVisible && lastCard.isHittable,
                      "Last class card was not reachable after \(gestures) gestures")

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
