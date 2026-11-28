import XCTest
import UIKit

final class CCDAotaiAcceptance: XCTestCase {
    func testActualTrail() throws {try exerciseTrail(onlyVegetation:false)}
    func testDenseForestAndCamp() throws {try exerciseTrail(onlyVegetation:true)}
    func testDayehaiPreview() throws {try exerciseTrail(onlyVegetation:false,dayehai:true)}
    func testDayehaiLakeFast() throws {try exerciseTrail(onlyVegetation:false,dayehai:true,lakeOnly:true)}
    func testAutomaticProgressSurvivesStop() throws {try exerciseTrail(onlyVegetation:false,autosave:true)}
    func testStoneSeaSteps() throws {try exerciseTrail(onlyVegetation:false,stations:["九层石海"])}
    func testCorrectedScenicViews() throws {try exerciseTrail(onlyVegetation:false,stations:["飞机梁","三官殿峰","二爷海"])}
    func testWaterAndMemorialViews() throws {
        try exerciseTrail(onlyVegetation:false,stations:["水窝子水源营地","2800水源","南天门季节水源","西塬季节水源","老边墓","大石河"])
    }
    func test2800SpringPhotoView() throws {
        try exerciseTrail(onlyVegetation:false,stations:["2800水源"])
    }
    func testDashiheSourcePhotoView() throws {
        try exerciseTrail(onlyVegetation:false,stations:["大石河"])
    }
    func testFeijiRidgePhotoViews() throws {
        try exerciseTrail(onlyVegetation:false,stations:["飞机梁","梁1","梁2","梁3"],stationSettle:16)
    }
    func testFeijiArchivedLedges() throws {
        try exerciseTrail(onlyVegetation:false,stations:["梁1 岩壁","梁2 刃脊","梁3"],
                          stationSettle:17,walkArchivedLedges:true)
    }
    func testPyramidRidgePhotoViews() throws {
        try exerciseTrail(onlyVegetation:false,stations:["金字塔","金字塔垭口","塔1","塔2","塔3"],
                          stationSettle:17,checkWalkingAltitude:true)
    }
    func testTowerPhotoTraverses() throws {
        try exerciseTrail(onlyVegetation:false,stations:["塔2","远望塔3","塔3"],stationSettle:18,warmWalking:true)
    }
    func testTowerWarmWalk() throws {
        try exerciseTrail(onlyVegetation:false,stations:["塔3"],stationSettle:23,warmWalking:true)
    }
    func testXiyuanPhotoViews() throws {
        try exerciseTrail(onlyVegetation:false,
                          stations:["西塬垭口","西塬营地","西塬营地草甸","西塬季节水源"],stationSettle:16)
    }
    func testDayehaiFeatureTour() throws {try exerciseTrail(onlyVegetation:false,photos:true)}
    func testWesternRidgeLandmarks() throws {
        try exerciseTrail(onlyVegetation:false, stations:[
            "盆景园营地","鳌山","鳌头","西跑马梁","药王庙营地","麦秸岭路段","荞麦梁",
            "水窝子营地","水窝子水源营地","飞机梁"
        ])
    }
    func testCentralRidgeLandmarks() throws {
        try exerciseTrail(onlyVegetation:false, stations:[
            "梁1","梁2","梁3","2800营地","2800水源","南天门营地","南天门季节水源","金字塔",
            "金字塔垭口","塔1","塔2","塔3","西塬垭口","西塬营地","西塬季节水源"
        ])
    }
    func testEasternRidgeLandmarks() throws {
        try exerciseTrail(onlyVegetation:false, stations:[
            "太白梁","老边墓","大石河","东塬营地","万仙阵","雷公庙遗址","东跑马梁","三官殿峰","二爷海","拔仙台"
        ])
    }

    private func exerciseTrail(onlyVegetation:Bool,dayehai:Bool=false,photos:Bool=false,lakeOnly:Bool=false,
                               autosave:Bool=false,stations:[String]=[],stationSettle:TimeInterval=9,
                               walkArchivedLedges:Bool=false,checkWalkingAltitude:Bool=false,
                               warmWalking:Bool=false) throws {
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
            XCTAssertTrue(e.exists || e.waitForExistence(timeout: seconds),e.debugDescription)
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
        XCTAssertTrue(containing("海拔 18").exists || containing("海拔 19").exists)
        shot("01-trailhead")
        if checkWalkingAltitude {
            let initial=containing("海拔 ").label
            debug("沿路前行")
            let updated=XCTNSPredicateExpectation(predicate:NSPredicate { _,_ in
                let altitude=containing("海拔 ")
                return altitude.exists && altitude.label != initial && altitude.label.hasSuffix(" m")
            },object:nil)
            XCTAssertEqual(XCTWaiter.wait(for:[updated],timeout:42),.completed)
            debug("暂停前行")
            shot("01b-walking-altitude")
        }
        if autosave {
            debug("沿路前行")
            XCTAssertTrue(containing("0.02 / 51.46 km").waitForExistence(timeout:48))
            XCTAssertFalse(containing("进度保存失败").exists)
            shot("save-01-before-forced-stop")
            // No in-game pause or exit handler. Only a periodic checkpoint
            // can survive this interruption.
            app.terminate()
            app.open(project)
            tap(any("Project.Run"),45)
            XCTAssertTrue(surface.waitForExistence(timeout:110),terminal())
            let resumed=XCTNSPredicateExpectation(predicate:NSPredicate { _,_ in
                containing("0.02 / 51.46 km").exists || containing("0.03 / 51.46 km").exists
            },object:nil)
            XCTAssertEqual(XCTWaiter.wait(for:[resumed],timeout:55),.completed)
            XCTAssertTrue(containing("旧入口").exists)
            XCTAssertTrue(app.buttons["沿路前行"].firstMatch.exists)
            shot("save-02-restored")
            let log=terminal()
            XCTAssertTrue(log.contains("AOTAI progress restored"),log)
            XCTAssertFalse(log.contains("AOTAI progress not saved"))
            return
        }
        func openDebugMap() {
            debug("Debug")
            debug("地图瞬移")
            let confirmation=app.buttons["确认瞬移"].firstMatch
            XCTAssertTrue(confirmation.exists || confirmation.waitForExistence(timeout:10))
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
                    let km = Double(distance) else { return false }
                return km>=0.14 && km<=0.35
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
            XCTAssertTrue(containing("2900 营地 · 5.58").waitForExistence(timeout:30))
            Thread.sleep(forTimeInterval:7)
            shot("14-2900-arrival")
        }
        func visitUsingCatalog(_ name:String,_ shotName:String, _ settle:TimeInterval=10) {
            openDebugMap()
            debug("景点目录")
            let menu=app.buttons[name].firstMatch
            for _ in 0..<6 where !menu.exists || !menu.isHittable { debug("下一组") }
            tap(menu)
            let selection=containing("已选景点附近落点")
            XCTAssertTrue(selection.exists || selection.waitForExistence(timeout:10),name)
            debug("确认瞬移")
            Thread.sleep(forTimeInterval:settle)
            shot(shotName)
        }
        if !stations.isEmpty {
            debug("Debug")
            debug("第三人称")
            debug("返回游戏")
            for (n,name) in stations.enumerated() {
                visitUsingCatalog(name,String(format:"station-%02d-%@",n+1,name),stationSettle)
                if walkArchivedLedges && n<2 {
                    let from=["25.39 / 51.46 km","26.96 / 51.46 km"][n]
                    let reached=["25.40 / 51.46 km","26.97 / 51.46 km"][n]
                    XCTAssertTrue(containing(from).exists,"Not at the archived viewpoint: "+name)
                    debug("沿路前行")
                    XCTAssertTrue(containing(reached).waitForExistence(timeout:26),"Blocked in "+name)
                    debug("暂停前行")
                    shot("walked-"+name)
                }
            }
            if warmWalking {
                let routeStatus=containing(" / 51.46 km")
                XCTAssertTrue(routeStatus.exists)
                let before=routeStatus.label
                shot("warm-ridge-before-walk")
                debug("沿路前行")
                let glance=surface.coordinate(withNormalizedOffset:CGVector(dx:0.74,dy:0.51))
                // Touch gestures during ordinary 1× walking. There is no
                // teleport, resize, debug panel or wait for cold assets here.
                for n in 0..<8 {
                    let offset=CGVector(dx:n%2==0 ? -96:96,dy:0)
                    glance.press(forDuration:0.06,thenDragTo:glance.withOffset(offset),
                        withVelocity:.slow,thenHoldForDuration:0.18)
                    Thread.sleep(forTimeInterval:1.6)
                }
                debug("暂停前行")
                XCTAssertNotEqual(routeStatus.label,before,"Warm test never moved along the ridge")
                shot("warm-ridge-after-walk")
            }
            let log=terminal()
            XCTAssertEqual(log.components(separatedBy:"map teleport").count-1,stations.count)
            XCTAssertFalse(log.contains("AOTAI site batch"))
            XCTAssertFalse(log.contains("LONGWANG runtime:"))
            return
        }
        if photos {
            walkIntoForest()
            debug("Debug")
            debug("第三人称")
            debug("返回游戏")
            visitUsingCatalog("松树林营地","31-pine-camp")
            visitUsingCatalog("盆景园","32-penjing")
            visitUsingCatalog("白起庙","33-baiqi")
            visitUsingCatalog("鳌山导航架","34-old-navigation")
            visitUsingCatalog("新导航架","35-steel-navigation")
            visitUsingCatalog("药王庙","36-yaowang")
            visitUsingCatalog("九层石海","37-stone-sea")
            openDebugMap()
            debug("大爷海")
            XCTAssertTrue(containing("大爷海观景坡").waitForExistence(timeout:10))
            debug("确认瞬移")
            Thread.sleep(forTimeInterval:18)
            shot("38-dayehai-overlook")
            let look=surface.coordinate(withNormalizedOffset:CGVector(dx:0.69,dy:0.53))
            look.press(forDuration:0.05,thenDragTo:look.withOffset(CGVector(dx:74,dy:21)),
                       withVelocity:.fast,thenHoldForDuration:0.16)
            Thread.sleep(forTimeInterval:4)
            shot("39-dayehai-waterside-turn")
            let log=terminal()
            XCTAssertFalse(log.contains("AOTAI site batch"))
            XCTAssertFalse(log.contains("AOTAI terrain upload failed"))
            XCTAssertFalse(log.contains("LONGWANG runtime:"))
            return
        }
        if dayehai {
            if !lakeOnly {
                walkIntoForest()
                let map = surface.coordinate(withNormalizedOffset:CGVector(dx:0.945,dy:0.09))
                map.tap()
                XCTAssertTrue(containing("主线周边 3 公里").waitForExistence(timeout:10))
                shot("20-entire-trail-map")
                debug("关闭地图")
            }
            openDebugMap()
            debug("大爷海")
            XCTAssertTrue(containing("已选景点附近落点").waitForExistence(timeout:10))
            shot("21-dayehai-confirm")
            debug("确认瞬移")
            Thread.sleep(forTimeInterval:18)
            XCTAssertTrue(containing("海拔 36").exists || containing("海拔 35").exists)
            shot("22-dayehai-lake")
            if lakeOnly {
                debug("Debug")
                debug("第三人称")
                debug("返回游戏")
                Thread.sleep(forTimeInterval:5)
                shot("22b-dayehai-full-basin")
                debug("Debug")
                debug("第一人称")
                debug("返回游戏")
            }
            debug("Debug")
            debug("20×")
            debug("返回游戏")
            debug("沿路前行")
            XCTAssertTrue(containing("已到达 · 大爷海").waitForExistence(timeout:60))
            Thread.sleep(forTimeInterval:5)
            shot("23-dayehai-arrival")
            let log=terminal()
            XCTAssertTrue(log.contains("map teleport"))
            XCTAssertTrue(log.contains("complete progress="))
            XCTAssertTrue(log.contains("AOTAI terrain reflection atlas loaded"))
            XCTAssertFalse(log.contains("AOTAI site batch"))
            XCTAssertFalse(log.contains("AOTAI terrain upload failed"))
            XCTAssertFalse(log.contains("AOTAI lake reflection unavailable"))
            XCTAssertFalse(log.contains("LONGWANG runtime:"))
            return
        }
        if onlyVegetation {
            walkIntoForest()
            visit("2900",settle:14)
            reachCamp()
            let log=terminal()
            XCTAssertTrue(log.contains("map teleport"))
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
            let w=min(f.width-26,720),h=min(f.height-184,max(155,w*0.48))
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
