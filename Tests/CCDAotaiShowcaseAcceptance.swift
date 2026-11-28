import XCTest
import UIKit

final class CCDAotaiShowcaseAcceptance: XCTestCase {
    func testPublicCatalogAndDownload() {
        continueAfterFailure = false
        let app=XCUIApplication()
        app.launchEnvironment["CCD_PROJECT_UI_TEST_DISABLE_RESTORATION"]="1"
        app.launchArguments += ["-AppleLanguages","(zh-Hans)","-AppleLocale","zh_CN"]
        XCUIDevice.shared.orientation = .landscapeLeft
        app.launch()
        func shot(_ name: String) {
            let attachment=XCTAttachment(screenshot:XCUIScreen.main.screenshot())
            attachment.name=name;attachment.lifetime = .keepAlways;add(attachment)
        }
        let ranking=app.buttons["Showcase.Ranking"].firstMatch
        XCTAssertTrue(ranking.waitForExistence(timeout:25))
        ranking.tap()
        let entry=app.buttons["Showcase.Row.ccdaotai"].firstMatch
        if !entry.waitForExistence(timeout:20) {
            app.swipeUp(velocity:.slow)
            XCTAssertTrue(entry.waitForExistence(timeout:8))
        }
        XCTAssertTrue(app.buttons["Showcase.Row.ccdmc"].exists)
        XCTAssertTrue(app.buttons["Showcase.Row.ccdcf"].exists)
        entry.tap()
        let download=app.buttons["Showcase.Get.detail.ccdaotai"].firstMatch
        XCTAssertTrue(download.waitForExistence(timeout:15))
        let preview=app.staticTexts["预览"].firstMatch
        XCTAssertTrue(preview.waitForExistence(timeout:15))
        Thread.sleep(forTimeInterval:5)
        shot("published-valley-detail")
        app.swipeUp(velocity:.slow)
        Thread.sleep(forTimeInterval:2)
        shot("published-valley-gallery")
        app.swipeDown(velocity:.slow)
        if download.label != "已下载" {download.tap()}
        let installed=XCTNSPredicateExpectation(predicate:NSPredicate { _,_ in
            return app.alerts.firstMatch.exists || (download.exists && download.label=="已下载")
        },object:nil)
        _=XCTWaiter.wait(for:[installed],timeout:50)
        shot("published-valley-installed")
        XCTAssertEqual(download.label,"已下载",app.alerts.firstMatch.debugDescription)
    }
}
