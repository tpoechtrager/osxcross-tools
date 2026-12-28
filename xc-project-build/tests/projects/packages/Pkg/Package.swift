// swift-tools-version:5.9
import PackageDescription
let package = Package(name: "Pkg",
  platforms: [.macOS(.v13)],
  products: [.library(name: "Lib", targets: ["Lib"]),
             .library(name: "Dyn", type: .dynamic, targets: ["Util"])],
  targets: [
    .target(name: "CLib", cSettings: [.define("CLIB_VALUE", to: "7")]),
    .target(name: "Lib", dependencies: ["CLib"], resources: [.copy("data.txt"), .process("info.json")]),
    .target(name: "Util")])
