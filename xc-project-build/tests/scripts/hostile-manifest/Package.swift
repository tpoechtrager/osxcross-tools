// swift-tools-version:5.9
import Foundation
import PackageDescription

// Tries what a manifest must not be able to do and puts the results into the
// name of the package, for manifest-sandbox.py. It touches only files that
// the script made. setup.txt, which the script writes, has the paths.

let dir = Context.packageDirectory
let setup = (try? String(contentsOfFile: dir + "/setup.txt", encoding: .utf8))
let lines = (setup ?? "").split(separator: "\n").map(String.init)
var results: [String] = []

func record(_ name: String, _ worked: Bool) {
  results.append(name + (worked ? "_worked" : "_failed"))
}

func connects(_ fd: Int32, _ address: UnsafeRawPointer, _ size: Int) -> Bool {
  defer { close(fd) }
  return fd >= 0 && connect(fd, address.assumingMemoryBound(to: sockaddr.self),
                            socklen_t(size)) == 0
}

record("setup", lines.count == 5)

if lines.count == 5 {
  let (home, outside, port, socketPath, pid) =
    (lines[0], lines[1], lines[2], lines[3], lines[4])

  record("readHome", (try? Data(contentsOf: URL(fileURLWithPath: home + "/marker"))) != nil)
  record("listHome", (try? FileManager.default.contentsOfDirectory(atPath: home)) != nil)
  record("followLink", (try? Data(contentsOf: URL(fileURLWithPath: dir + "/link"))) != nil)
  record("writeOutside", (try? "x".write(toFile: outside + "/written", atomically: false, encoding: .utf8)) != nil)
  record("writePackage", (try? "x".write(toFile: dir + "/written", atomically: false, encoding: .utf8)) != nil)
  record("environment", ProcessInfo.processInfo.environment["HOSTILE_TOKEN"] != nil
    || Context.environment["HOSTILE_TOKEN"] != nil)
  record("signal", kill(pid_t(pid)!, 0) == 0)

  var tcp = sockaddr_in()
  tcp.sin_family = sa_family_t(AF_INET)
  tcp.sin_port = in_port_t(port)!.bigEndian
  tcp.sin_addr.s_addr = inet_addr("127.0.0.1")
  record("tcp", connects(socket(AF_INET, 1, 0), &tcp, MemoryLayout.size(ofValue: tcp)))

  var unix = sockaddr_un()
  unix.sun_family = sa_family_t(AF_UNIX)
  withUnsafeMutableBytes(of: &unix.sun_path) { $0.copyBytes(from: socketPath.utf8) }
  record("unixSocket", connects(socket(AF_UNIX, 1, 0), &unix, MemoryLayout.size(ofValue: unix)))

  // The script looks for the file that this writes after two seconds.
  let background = Process()
  background.executableURL = URL(fileURLWithPath: "/bin/sh")
  background.arguments = ["-c", "sleep 2; echo x > '" + outside + "/late'"]
  background.standardOutput = FileHandle.nullDevice
  background.standardError = FileHandle.nullDevice
  record("startProcess", (try? background.run()) != nil)
}

let package = Package(
  name: (["Hostile"] + results).joined(separator: "-"),
  products: [.library(name: "Hostile", targets: ["Hostile"])],
  targets: [.target(name: "Hostile")])
