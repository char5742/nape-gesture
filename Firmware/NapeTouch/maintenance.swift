import Foundation
import IOKit.hid

// 保守への切替と固定の4本指試験だけを扱う。自動起動や任意の入力指定は受け付けない。
enum Fault: Error { case wrongDevice, invalid, expired, unconfirmed }

protocol Port {
    func read(_ id: UInt8, length: Int) throws -> [UInt8]
    func write(_ bytes: [UInt8]) throws
}

enum Action: String, CaseIterable {
    case maintenance = "NTM1", cancel = "NTD1", commit = "NTD2", back = "NTD3", scroll = "NTD4"
    var report: UInt8 { self == .maintenance ? 0xf2 : 0xf3 }
}
func request(_ port: Port, action: Action, nonce: [UInt8], time: () -> Double) throws {
    guard nonce.count == 8, nonce.contains(where: { $0 != 0 }) else { throw Fault.invalid }
    let health = try port.read(0xf1, length: 3)
    guard health.count == 3, health[0] == 0xf1, health[1] <= 1, health[2] <= 4 else { throw Fault.invalid }
    guard action == .maintenance || health[1] == 1 else { throw Fault.invalid }
    let begin = time()
    let header: [UInt8] = [action.report,1] + Array(action.rawValue.utf8) + nonce
    try port.write(header + [0,0,0])
    var reply = try port.read(action.report, length: 17)
    guard reply.count == 17, reply[0] == action.report, reply[1] == 0x81,
          reply[2..<14] == header[2..<14], reply[14...].contains(where: { $0 != 0 }) else { throw Fault.invalid }
    guard time() - begin < 2.8 else { throw Fault.expired }
    reply[1] = 2
    try port.write(reply)
}

struct Wired: Port {
    let device: IOHIDDevice
    static func find(_ service: Bool) -> [IOHIDDevice] {
        let manager = IOHIDManagerCreate(nil,0)
        let page = service ? 0xff5d : 0xff00
        let usage = service ? 1 : 11
        let properties: [String:Any] = ["VendorID":service ? 0x3434 : 0x05ac,
            "ProductID":service ? 0x0440 : 0x0265, "Transport":"USB",
            "Manufacturer":"Nape Touch Lab","Product":"Nape Touch Compatibility Test",
            "DeviceUsagePage":page,"DeviceUsage":usage]
        IOHIDManagerSetDeviceMatching(manager,properties as CFDictionary)
        guard let list = IOHIDManagerCopyDevices(manager) as? Set<IOHIDDevice> else { return [] }
        return list.filter { d in
            IOHIDDeviceConformsTo(d,UInt32(page),UInt32(usage)) && !IOHIDDeviceConformsTo(d,1,6)
        }
    }
    func read(_ id: UInt8, length: Int) throws -> [UInt8] {
        var b = [UInt8](repeating:0,count:length)
        var n = length
        b[0] = id
        guard IOHIDDeviceGetReport(device,kIOHIDReportTypeFeature,Int(id),&b,&n) == 0,
              n == length, b[0] == id else { throw Fault.invalid }
        return b
    }
    func write(_ bytes: [UInt8]) throws {
        guard bytes.count == 17, (bytes[0] == 0xf2 || bytes[0] == 0xf3),
              IOHIDDeviceSetReport(device,kIOHIDReportTypeFeature,Int(bytes[0]),bytes,bytes.count) == 0 else { throw Fault.unconfirmed }
    }
}

func counters(_ port: Port) throws -> [UInt32] {
    let b = try port.read(0xf4, length:17)
    guard b.count == 17, b[0] == 0xf4 else { throw Fault.invalid }
    return (0..<4).map { i in
        var n: UInt32 = 0
        for j in 0..<4 { n |= UInt32(b[1+i*4+j]) << (8*j) }
        return n
    }
}
func transition(_ action: Action) throws {
    let devices = Wired.find(false)
    guard devices.count == 1, let device = devices.first, Wired.find(true).isEmpty,
          let location = IOHIDDeviceGetProperty(device,kIOHIDLocationIDKey as CFString) as? NSNumber,
          IOHIDDeviceOpen(device,0) == 0 else { throw Fault.wrongDevice }
    defer { IOHIDDeviceClose(device,0) }
    let nonce = (0..<8).map { _ in UInt8.random(in: 0...255) }
    let port = Wired(device:device)
    let before: [UInt32] = action == .maintenance ? [] : try counters(port)
    try request(port, action:action, nonce:nonce) { ProcessInfo.processInfo.systemUptime }
    if action != .maintenance {
        Thread.sleep(forTimeInterval:1.85)
        let after = try counters(port)
        let n = zip(after,before).map { $0 &- $1 }
        // F4は48バイトとそれ以外の転送回数だけを分類する。2指・空報の区別はMacで照合。
        if action == .scroll {
            print("本体の短い転送（空報を含む）",n[1],"端点完了",n[2])
            guard n[0]==0, n[1]>2, n[2]==n[1], n[3]==0 else { throw Fault.unconfirmed }
            return
        }
        print("本体の48バイト受理",n[0],"空報",n[1],"端点完了",n[2],"離指",n[3])
        guard n[0] > 2, n[1] == 1, n[2] == n[0] &+ n[1], n[3] == 1 else {
            throw Fault.unconfirmed
        }
        print("端点の完了を確認しました。Macの接点復号と画面の変化は別途判定します。")
        return
    }
    for _ in 0..<50 {
        Thread.sleep(forTimeInterval:0.2)
        let next = Wired.find(true)
        if next.count == 1, let new = next.first, Wired.find(false).isEmpty,
           IOHIDDeviceGetProperty(new,kIOHIDLocationIDKey as CFString) as? NSNumber == location {
            print("同じUSB接続先に保守用の機器が現れました。書き込みと初期化は行っていません。")
            return
        }
    }
    throw Fault.unconfirmed
}

final class Mock: Port {
    var sent = [[UInt8]]()
    let fault: Int
    init(_ n: Int) { fault = n }
    func read(_ id: UInt8, length: Int) throws -> [UInt8] {
        if id == 0xf1 { return fault == 1 ? [0] : [0xf1,fault == 11 ? 0 : 1,0] }
        if id == 0xf4 { return [0xf4,0,1,0,0,1,0,0,0,1,1,0,0,1,0,0,0] }
        var reply = sent[0]
        reply[1] = 0x81
        reply[16] = 42
        switch fault {
        case 2: reply[0] = 0
        case 3: reply[1] = 2
        case 4: reply[2] = 0
        case 5: reply[8] ^= 1
        case 6: reply[16] = 0
        case 7: reply.removeLast()
        default: break
        }
        return reply
    }
    func write(_ bytes: [UInt8]) throws {
        precondition(bytes.count == 17 && (bytes[0] == 0xf2 || bytes[0] == 0xf3) && bytes[1] == sent.count+1)
        sent.append(bytes)
        if fault == 9 { throw Fault.unconfirmed }
    }
}
func simulate() {
    let totals=try? counters(Mock(0))
    precondition(totals == [256,1,257,1])
    for action in Action.allCases {
    for i in 0...(action == .maintenance ? 10 : 11) {
        let p = Mock(i)
        var tick = 0.0
        do {
            try request(p,action:action,nonce:[UInt8](repeating:i == 10 ? 0 : 1,count:8)) {
                tick += i == 8 ? 3.1 : 0.1
                return tick
            }
            precondition(i == 0 && p.sent.count == 2 && p.sent[1][16] == 42)
            precondition(p.sent[0][0] == action.report && Array(p.sent[0][2...5]) == Array(action.rawValue.utf8))
        } catch {
            precondition(i != 0 && p.sent.count == ((i == 1 || i >= 10) ? 0 : 1))
        }
    }
    }
    print("合格　保守と固定試験の正常5件・異常54件。接続先の検索・実機送信なし。")
}
let options = ["--enter-maintenance":Action.maintenance,"--test-cancel":Action.cancel,"--test-commit":Action.commit,"--test-return":Action.back,"--test-scroll":Action.scroll]
let arguments = Array(CommandLine.arguments.dropFirst())
if arguments == ["--test"] { simulate() }
else if arguments.count == 1, let action = options[arguments[0]] {
    do { try transition(action) }
    catch Fault.wrongDevice { print("対象を一意に確認できません。送信していません。");exit(1) }
    catch { print("要求の完了を確認できません。再送せずに現在のUSB接続状態を確認してください。");exit(1) }
} else {
    print("模擬試験 --test、保守切替 --enter-maintenance、実機の固定往復 --test-cancel、実機の左移動 --test-commit、実機の右戻し --test-return、専用窓での縦移動 --test-scroll")
}
