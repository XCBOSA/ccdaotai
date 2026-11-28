import XCTest
import UIKit

final class CCDAotaiAcceptance: XCTestCase {
    func testActualTrail() throws {
        continueAfterFailure = false
        guard #available(iOS 16.4, *) else { throw XCTSkip("File open needs iOS 16.4") }
        let fm = FileManager.default
        let root = fm.urls(for: .documentDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("LongwangQA-" + UUID().uuidString, isDirectory: true)
        let project = root.appendingPathComponent("鳌太线.ccdproj", isDirectory: true)
        let fixture = try XCTUnwrap(Bundle(for: Self.self).url(forResource: "LongwangCCDQA", withExtension: "json"))
        let files = try JSONDecoder().decode([String: Data].self, from: Data(contentsOf: fixture))
        for (path, content) in files {
            let dst = project.appendingPathComponent(path)
            try fm.createDirectory(at: dst.deletingLastPathComponent(), withIntermediateDirectories: true)
            try content.write(to: dst, options: .atomic)
        }
        let app = XCUIApplication()
        defer { app.terminate(); try? fm.removeItem(at: root) }
        app.launchEnvironment["CCD_PROJECT_UI_TEST_DISABLE_RESTORATION"] = "1"
        app.launchArguments += ["-AppleLanguages","(zh-Hans)","-AppleLocale","zh_CN","-UIUserInterfaceStyle","Dark"]
        XCUIDevice.shared.orientation = .landscapeLeft
        func shot(_ name: String) {
            let s = XCTAttachment(screenshot: XCUIScreen.main.screenshot())
            s.name = name; s.lifetime = .keepAlways; add(s)
        }
        func any(_ title: String) -> XCUIElement { app.descendants(matching: .any)[title].firstMatch }
        func tap(_ e: XCUIElement,_ seconds: TimeInterval = 12) {
            XCTAssertTrue(e.waitForExistence(timeout: seconds),e.debugDescription)
            XCTAssertTrue(e.isHittable,e.debugDescription);e.tap()
        }
        func containing(_ title: String) -> XCUIElement {
            app.staticTexts.matching(NSPredicate(format: "label CONTAINS %@", title)).firstMatch
        }
        func debug(_ label:String) {tap(app.buttons[label].firstMatch)}
        func terminal() -> String {
            let tab = app.descendants(matching: .any).matching(NSPredicate(format: "label CONTAINS %@", "Pid:")).firstMatch
            if tab.exists && tab.isHittable { tab.tap() }
            let term = app.textViews["Terminal.Output"].firstMatch
            guard term.waitForExistence(timeout: 5),let value=term.value as? String else {return ""}
            let log = XCTAttachment(string:value);log.name="longwang-engine";log.lifetime = .keepAlways;add(log)
            return value
        }
        app.open(project)
        tap(any("Project.Run"),45)
        let surface=app.images["SDL.EmbeddedOutput"].firstMatch
        let complete = XCTNSPredicateExpectation(predicate: NSPredicate { _,_ in
            let term = app.textViews["Terminal.Output"].firstMatch
            return surface.exists || app.staticTexts["无法启动 SDL3 / Metal 画面"].exists ||
                (term.exists && ((term.value as? String)?.contains("Process terminated.") ?? false))
        }, object: nil)
        _ = XCTWaiter.wait(for: [complete], timeout: 80)
        if !surface.exists {
            shot("00-failed-start")
            XCTFail("No embedded SDL output: " + terminal());return
        }
        let sidebar=app.buttons["隐藏边栏"].firstMatch
        if sidebar.exists && sidebar.isHittable { sidebar.tap() }
        let drawableReady = XCTNSPredicateExpectation(predicate: NSPredicate { _,_ in
            let status = containing("提交")
            guard status.exists else { return false }
            return status.label.range(of: "[0-9]+ FPS",options:.regularExpression) != nil
        }, object:nil)
        guard XCTWaiter.wait(for:[drawableReady],timeout:110) == .completed else {
            shot("00-missing-first-drawable");XCTFail("No drawable submitted: " + terminal());return
        }
        shot("01-trailhead")
        debug("Debug")
        guard containing("行走速度 · 1×").waitForExistence(timeout: 5) else {
            shot("02-debug-not-reachable");XCTFail("Debug did not open on a running drawable: " + terminal());return
        }
        shot("02-debug-normal")
        let speedSlider=app.sliders.firstMatch
        if speedSlider.exists {
            speedSlider.adjust(toNormalizedSliderPosition:0.52)
            let adjusted=try XCTUnwrap(containing("行走速度 ·").label.split(separator:" ").last)
            let speed=try XCTUnwrap(Int(adjusted.dropLast()))
            XCTAssertTrue((2...19).contains(speed))
            debug("1×")
        }
        debug("第三人称")
        debug("返回游戏")
        Thread.sleep(forTimeInterval: 1)
        shot("03-first-person")
        debug("Debug")
        debug("第一人称")
        debug("返回游戏")
        guard surface.waitForExistence(timeout:8) else {
            XCTFail("Embedded SDL output disappeared after loading: " + terminal());return
        }
        let stick=any("移动摇杆")
        XCTAssertTrue(stick.waitForExistence(timeout: 7))
        let start=stick.coordinate(withNormalizedOffset: CGVector(dx:0.5,dy:0.5))
        start.press(forDuration:0.06,thenDragTo:start.withOffset(CGVector(dx:0,dy:-35)),
                    withVelocity:.fast,thenHoldForDuration:1.55)
        let view=surface.coordinate(withNormalizedOffset: CGVector(dx:0.69,dy:0.53))
        view.press(forDuration:0.06,thenDragTo:view.withOffset(CGVector(dx:28,dy:13)),
                    withVelocity:.fast,thenHoldForDuration:0.1)
        shot("04-after-manual-touch")
        tap(app.buttons["沿路前行"].firstMatch)
        let ford = containing("浅溪渡口")
        XCTAssertTrue(ford.waitForExistence(timeout: 24),"Walking through real creek tile")
        Thread.sleep(forTimeInterval: 3.0)
        shot("05-ford")
        if app.buttons["暂停前行"].exists {
            tap(app.buttons["暂停前行"].firstMatch)
        }

        debug("Debug")
        debug("20×")
        XCTAssertTrue(containing("行走速度 · 20×").waitForExistence(timeout: 5))
        shot("06-debug-20x")
        debug("返回游戏")
        tap(app.buttons["沿路前行"].firstMatch)
        Thread.sleep(forTimeInterval: 14)
        XCTAssertTrue(containing("湿石林径").waitForExistence(timeout: 12))
        shot("07-extended-forest")
        debug("Debug")
        debug("1×")
        XCTAssertTrue(containing("行走速度 · 1×").waitForExistence(timeout: 5))
        shot("08-restored-normal")
        debug("20×")
        debug("返回游戏")
        let arrived=containing("已到达 · 药棚营地")
        // Minimize accessibility snapshots while the renderer is actively walking.
        Thread.sleep(forTimeInterval: 17)
        if containing("火烧坡 ·").waitForExistence(timeout: 65) {
            shot("09-huoshaopo")
        }
        if !arrived.waitForExistence(timeout: 45) {
            shot("10-did-not-arrive")
            XCTFail("Did not reach finish: " + terminal());return
        }
        Thread.sleep(forTimeInterval: 3)
        shot("10-yaopeng-camp")
        let log=terminal()
        XCTAssertTrue(log.contains("input touch-move"))
        XCTAssertTrue(log.contains("input touch-look"))
        XCTAssertTrue(log.contains("complete progress="))
        XCTAssertTrue(log.contains("reached fire"))
        XCTAssertTrue(log.contains("debug multiplier=20"))
        XCTAssertTrue(log.contains("debug multiplier=1"))
        XCTAssertTrue(log.contains("camera mode=0"))
        let frameLog=try XCTUnwrap(log.components(separatedBy:"route-pacing fps=").last)
        let fps=try XCTUnwrap(Double(frameLog.prefix(while: { $0.isNumber || $0=="." })))
        XCTAssertGreaterThan(fps,24,"Whole trail average successful frame submissions per second")
        XCTAssertFalse(log.contains("LONGWANG runtime:"))
        XCTAssertFalse(log.contains("vegetation tile unavailable"))
    }
}
