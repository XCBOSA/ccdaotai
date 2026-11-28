import XCTest
import UIKit

final class CCDAotaiAcceptance: XCTestCase {
    func testActualTrail() throws {try exerciseTrail(onlyVegetation:false)}
    func testDenseForestAndCamp() throws {try exerciseTrail(onlyVegetation:true)}

    private func exerciseTrail(onlyVegetation:Bool) throws {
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
        func openDebugMap() {
            debug("Debug")
            debug("地图瞬移")
            XCTAssertTrue(app.buttons["确认瞬移"].firstMatch.waitForExistence(timeout:10))
        }
        func visit(_ place:String, settle:TimeInterval=6.5) {
            openDebugMap()
            debug(place)
            XCTAssertTrue(containing("已选中落点").waitForExistence(timeout:6))
            debug("确认瞬移")
            Thread.sleep(forTimeInterval:settle)
        }
        func walkIntoForest() {
            debug("Debug")
            debug("20×")
            debug("返回游戏")
            debug("沿路前行")
            let woods = XCTNSPredicateExpectation(predicate: NSPredicate { _,_ in
                let status = containing("林下上坡 ·")
                guard status.exists, let distance = status.label.split(separator:"·").last?
                    .split(separator:"/").first?.trimmingCharacters(in:.whitespaces),
                    let m = Int(distance) else { return false }
                return m>=140 && m<=350
            },object:nil)
            XCTAssertEqual(XCTWaiter.wait(for:[woods],timeout:48),.completed)
            debug("暂停前行")
            debug("Debug")
            debug("1×")
            debug("返回游戏")
            Thread.sleep(forTimeInterval:8)
            shot("15-dense-forest-path")
            let glance=surface.coordinate(withNormalizedOffset:CGVector(dx:0.70,dy:0.52))
            glance.press(forDuration:0.06,thenDragTo:glance.withOffset(CGVector(dx:9,dy:-43)),
                         withVelocity:.fast,thenHoldForDuration:0.15)
            Thread.sleep(forTimeInterval:2)
            shot("16-canopy-from-below")
            glance.press(forDuration:0.06,thenDragTo:glance.withOffset(CGVector(dx:-9,dy:43)),
                         withVelocity:.fast,thenHoldForDuration:0.15)
        }
        func reachCamp() {
            shot("13-2900-first-view")
            debug("沿路前行")
            XCTAssertTrue(containing("已到达 · 2900 营地").waitForExistence(timeout:30))
            Thread.sleep(forTimeInterval:7)
            shot("14-2900-arrival")
        }
        if onlyVegetation {
            walkIntoForest()
            visit("2900",settle:14)
            reachCamp()
            let log=terminal()
            XCTAssertTrue(log.contains("complete progress="))
            for tier in 0...3 {XCTAssertTrue(log.contains("vegetation LOD\(tier) ready"))}
            XCTAssertFalse(log.contains("LONGWANG runtime:"))
            XCTAssertFalse(log.contains("vegetation tile unavailable"))
            return
        }

        debug("Debug")
        debug("查看人物正面")
        debug("返回游戏")
        Thread.sleep(forTimeInterval: 2)
        shot("03-hiker-front")
        let view=surface.coordinate(withNormalizedOffset: CGVector(dx:0.66,dy:0.52))
        view.press(forDuration:0.06,thenDragTo:view.withOffset(CGVector(dx:162,dy:2)),
                    withVelocity:.fast,thenHoldForDuration:0.15)
        let stick=any("移动摇杆")
        XCTAssertTrue(stick.waitForExistence(timeout: 7))
        let start=stick.coordinate(withNormalizedOffset: CGVector(dx:0.5,dy:0.5))
        start.press(forDuration:0.06,thenDragTo:start.withOffset(CGVector(dx:0,dy:-38)),
                    withVelocity:.fast,thenHoldForDuration:1.65)
        shot("04-hiker-touch-walk")
        tap(app.buttons["沿路前行"].firstMatch)
        Thread.sleep(forTimeInterval: 1.85)
        shot("05-hiker-motion-a")
        Thread.sleep(forTimeInterval: 0.25)
        shot("06-hiker-motion-b")

        // The minimap is drawn by CCDUI, not an AX button carrying a title.
        // Touch the center of the visible minimap in the actual SDL viewport.
        let mini=surface.coordinate(withNormalizedOffset:CGVector(dx:0.945,dy:0.09))
        mini.tap()
        XCTAssertTrue(containing("主线周边 3 公里").waitForExistence(timeout: 10))
        XCTAssertFalse(app.buttons["确认瞬移"].exists)
        shot("02-map-overview")
        debug("关闭地图")

        openDebugMap()
        let board=any("区域地图画布")
        func mapTouch(_ x:CGFloat,_ y:CGFloat) {
            if board.exists && board.frame.width>50 {
                board.coordinate(withNormalizedOffset:CGVector(dx:x,dy:y)).tap()
                return
            }
            let f=surface.frame
            let w=min(f.width-26,720),h=min(f.height-140,620)
            surface.coordinate(withNormalizedOffset:CGVector(dx:0.5+(x-0.5)*w/f.width,
                dy:0.5+(y-0.5)*h/f.height-13/f.height)).tap()
        }
        mapTouch(0.015,0.035)
        XCTAssertTrue(containing("超出可探索区域").waitForExistence(timeout: 5))
        shot("07-map-outside")
        mapTouch(0.56,0.51)
        XCTAssertTrue(containing("已选中落点").waitForExistence(timeout: 5))
        shot("08-map-teleport")
        debug("确认瞬移")
        Thread.sleep(forTimeInterval: 4)
        shot("09-off-route")

        visit("入口")
        shot("10-entry-house")
        walkIntoForest()
        visit("火烧坡")
        shot("11-open-slope")
        visit("药棚")
        shot("12-yaopeng-logs")
        visit("2900")
        reachCamp()
        let log=terminal()
        XCTAssertTrue(log.contains("input touch-move"))
        XCTAssertTrue(log.contains("input touch-look"))
        XCTAssertTrue(log.contains("poses=21"))
        XCTAssertTrue(log.contains("map teleport"))
        for tier in 0...3 { XCTAssertTrue(log.contains("vegetation LOD\(tier) ready")) }
        XCTAssertFalse(log.contains("LONGWANG runtime:"))
        XCTAssertFalse(log.contains("vegetation tile unavailable"))
    }
}
