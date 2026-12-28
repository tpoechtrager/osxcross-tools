import CLib
import Foundation
public func hi() -> String { "hi \(clib()) " + (Bundle.module.url(forResource: "data", withExtension: "txt")?.lastPathComponent ?? "-") }
