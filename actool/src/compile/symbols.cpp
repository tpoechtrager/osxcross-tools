/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include "compile/symbols.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>

#include "common/base/plist/plist.h"
#include "common/base/util/text.h"
#include "compile/symbol-names.h"

namespace compile {
namespace {

const char *getWord(SymbolKind kind) {
  return kind == COLOR_SYMBOL ? "color" : "image";
}

std::string getLeaf(const std::string &name) {
  const size_t slash = name.rfind('/');
  return slash == std::string::npos ? name : name.substr(slash + 1);
}

// The text of a name in a string literal and in a comment.
std::string quote(const std::string &text, bool swift) {
  std::string result;
  for (char c : text) {
    const unsigned char byte = c;
    if (c == '"' || c == '\'' || c == '\\') {
      result += '\\';
      result += c;
    } else if (c == '\n') {
      result += "\\n";
    } else if (c == '\r') {
      result += "\\r";
    } else if (c == '\t') {
      result += "\\t";
    } else if (byte < 0x20 || byte == 0x7F) {
      char buffer[12];
      snprintf(buffer, sizeof(buffer), swift ? "\\u{%x}" : "\\%03o", byte);
      result += buffer;
    } else {
      result += c;
    }
  }
  return result;
}

// Whether XML 1.0 can hold the text.
bool isXMLText(const std::string &text) {
  if (!util::isUTF8(text) || text.find("\xEF\xBF\xBE") != std::string::npos ||
      text.find("\xEF\xBF\xBF") != std::string::npos)
    return false;
  for (const unsigned char c : text)
    if (c < 0x20 && c != '\t' && c != '\n' && c != '\r')
      return false;
  return true;
}

// A warning about the symbol of a name; 'symbol' is empty or taken. The text
// is for the #warning of Swift, which takes a literal, and of C.
std::string makeWarning(const std::string &name, const std::string &what,
                        const std::string &symbol, bool isNamespace,
                        bool swift) {
  std::string text =
      "The \"" + name + "\" " + what + " resolves to " +
      (symbol.empty() ? "an empty symbol"
                      : "the symbol \"" + symbol + "\" which already exists") +
      ". Try renaming the " + (isNamespace ? "namespace." : "asset.");
  if (swift)
    return "#warning(\"" + quote(text, true) + "\")";
  // The name is the only part that can hold a line break or a quote.
  text.replace(text.find(name), name.size(), quote(name, false));
  return "#warning " + text;
}

// A folder of the symbols: assets and namespaces, in the order of their names.
struct Node {
  // The second part of the key is true for a namespace.
  std::map<std::pair<std::string, bool>, Node> children;
  std::string name; // the full name of the asset or namespace
};

Node makeTree(const std::vector<SymbolAsset> &assets, bool colors) {
  Node root;
  for (const SymbolAsset &asset : assets) {
    if ((asset.kind == COLOR_SYMBOL) != colors)
      continue;
    Node *node = &root;
    size_t start = 0;
    for (size_t slash;
         (slash = asset.name.find('/', start)) != std::string::npos;
         start = slash + 1) {
      node = &node->children[std::make_pair(
          asset.name.substr(start, slash - start), true)];
      node->name = asset.name.substr(0, slash);
    }
    node->children[std::make_pair(asset.name.substr(start), false)].name =
        asset.name;
  }
  return root;
}

// What one Swift type gets for the assets.
enum Extension { RESOURCE, APPKIT, UIKIT, SWIFTUI, SHAPE_STYLE };

// The name of the resource type, which systems with DeveloperToolsSupport
// have.
std::string getResourceType(bool colors, bool backDeploy) {
  return std::string(backDeploy ? "" : "DeveloperToolsSupport.") +
         (colors ? "ColorResource" : "ImageResource");
}

// Which framework's availability an extension has.
std::string getAvailability(bool colors, Extension extension, bool backDeploy) {
  std::string text;
  switch (extension) {
  case RESOURCE:
    text = !backDeploy ? "iOS 17.0, macOS 14.0, tvOS 17.0, watchOS 10.0"
           : colors    ? "iOS 11.0, macOS 10.13, tvOS 11.0"
                       : "iOS 11.0, macOS 10.7, tvOS 11.0";
    break;
  case APPKIT:
    text = !backDeploy ? "macOS 14.0" : colors ? "macOS 10.13" : "macOS 10.7";
    break;
  case UIKIT:
    text = backDeploy ? "iOS 11.0, tvOS 11.0" : "iOS 17.0, tvOS 17.0";
    break;
  case SWIFTUI:
  case SHAPE_STYLE:
    text = backDeploy ? "iOS 13.0, macOS 10.15, tvOS 13.0, watchOS 6.0"
                      : "iOS 17.0, macOS 14.0, tvOS 17.0, watchOS 10.0";
    break;
  }

  std::string result = "@available(" + text + ", *)\n";
  if (extension == APPKIT)
    result += "@available(macCatalyst, unavailable)\n";
  else if (extension == UIKIT)
    result += "@available(watchOS, unavailable)\n";
  return result;
}

struct SwiftWriter {
  std::string &out;
  bool colors;
  Extension extension;
  bool backDeploy;
  const std::string &bundle; // the variable with the resource bundle
  std::vector<std::string> *dropped;

  void line(size_t depth, const std::string &text) {
    out += std::string(depth * 4, ' ') + text + "\n";
  }

  std::string getTypeName() const {
    switch (extension) {
    case RESOURCE:
      return getResourceType(colors, backDeploy);
    case APPKIT:
      return colors ? "AppKit.NSColor" : "AppKit.NSImage";
    case UIKIT:
      return colors ? "UIKit.UIColor" : "UIKit.UIImage";
    case SWIFTUI:
    case SHAPE_STYLE:
      break;
    }
    return "SwiftUI.Color";
  }

  void member(size_t depth, const std::string &symbol, const std::string &path,
              const std::string &name) {
    const std::string type = getTypeName();
    std::string comment = "/// The \"" + quote(name, true) +
                          "\" asset catalog " + (colors ? "color" : "image");
    if (extension == RESOURCE)
      comment += " resource";
    line(depth, comment + ".");

    if (extension == RESOURCE) {
      line(depth, "static let " + symbol + " = " + type + "(name: \"" +
                      quote(name, true) + "\", bundle: " + bundle + ")");
    } else if (extension == SWIFTUI || extension == SHAPE_STYLE) {
      line(depth, "static var " + symbol + ": " + type + " { .init(." + path +
                      symbol + ") }");
    } else {
      line(depth, "static var " + symbol + ": " + type + " {");
      out += extension == APPKIT ? "#if !targetEnvironment(macCatalyst)\n"
                                 : "#if !os(watchOS)\n";
      line(depth + 1, ".init(resource: ." + path + symbol + ")");
      out += "#else\n";
      line(depth + 1, ".init()");
      out += "#endif\n";
      line(depth, "}");
    }
  }

  void write(const Node &node, size_t depth, const std::string &path) {
    std::set<std::string> assets, namespaces;

    // An asset with the name of a namespace beside it would be declared twice.
    // actool leaves it out.
    std::set<std::string> enums;
    for (const auto &child : node.children)
      if (child.first.second)
        enums.insert(getSwiftNamespaceSymbol(child.first.first));

    for (const auto &child : node.children) {
      const std::string &component = child.first.first;
      const bool isNamespace = child.first.second;
      if (isNamespace && extension == SHAPE_STYLE)
        continue;

      const std::string symbol = isNamespace
                                     ? getSwiftNamespaceSymbol(component)
                                     : getSwiftAssetSymbol(component);
      std::set<std::string> &used = isNamespace ? namespaces : assets;
      if (!isNamespace && enums.count(symbol)) {
        if (dropped && extension == RESOURCE)
          dropped->push_back(child.second.name);
        continue;
      }

      if (symbol.empty() || !used.insert(symbol).second) {
        // The accessors repeat the warnings about namespaces only.
        if (isNamespace || extension == RESOURCE) {
          line(depth, makeWarning(component,
                                  isNamespace ? std::string("namespace")
                                              : std::string(colors ? "color"
                                                                   : "image") +
                                                    " asset name",
                                  symbol, isNamespace, true));
          out += "\n";
        }
        continue;
      }

      if (!isNamespace) {
        member(depth, symbol, path, child.second.name);
        out += "\n";
        continue;
      }

      line(depth, "/// The \"" + quote(child.second.name, true) +
                      "\" asset catalog resource namespace.");
      line(depth, "enum " + symbol + " {");
      out += "\n";
      write(child.second, depth + 1, path + symbol + ".");
      line(depth, "}");
      out += "\n";
    }
  }
};

void writeExtension(std::string &out, const Node &tree, bool colors,
                    Extension extension, bool backDeploy,
                    const std::string &bundle,
                    std::vector<std::string> *dropped) {
  SwiftWriter writer{out, colors, extension, backDeploy, bundle, dropped};
  out += getAvailability(colors, extension, backDeploy);
  out += "extension " +
         (extension == SHAPE_STYLE
              ? std::string("SwiftUI.ShapeStyle where Self == SwiftUI.Color")
              : writer.getTypeName()) +
         " {\n\n";
  writer.write(tree, 1, "");
  out += "}\n";
}

void writeAccessors(std::string &out, const Node &tree, bool colors,
                    SymbolFrameworks frameworks, bool backDeploy) {
  const std::string none; // accessors do not name the bundle
  if (frameworks.appKit) {
    out += "#if canImport(AppKit)\n";
    writeExtension(out, tree, colors, APPKIT, backDeploy, none,
                   nullptr);
    out += "#endif\n\n";
  }
  if (frameworks.uiKit) {
    out += "#if canImport(UIKit)\n";
    writeExtension(out, tree, colors, UIKIT, backDeploy, none,
                   nullptr);
    out += "#endif\n\n";
  }
  if (colors && frameworks.swiftUI) {
    out += "#if canImport(SwiftUI)\n";
    writeExtension(out, tree, colors, SWIFTUI, backDeploy, none, nullptr);
    out += "\n";
    writeExtension(out, tree, colors, SHAPE_STYLE, backDeploy, none,
                   nullptr);
    out += "#endif\n\n";
  }
}

// The initializers for the code that Xcode puts into an app whose catalogs it
// thins.
void writeThinnable(std::string &out, bool colors, bool hasAssets,
                    SymbolFrameworks frameworks, bool backDeploy) {
  const std::string what = colors ? "Color" : "Image";
  const std::string resource = getResourceType(colors, backDeploy);

  out += getAvailability(colors, RESOURCE, backDeploy);
  out += "@available(watchOS, unavailable)\nextension " + resource +
         " {\n\n    private init?(thinnableName: Swift.String, "
         "bundle: Foundation.Bundle) {\n";

  const std::string create =
      "            self.init(name: thinnableName, bundle: bundle)\n"
      "        } else {\n            return nil\n        }\n";
  if (frameworks.appKit)
    out += "#if canImport(AppKit) && os(macOS)\n        if " +
           std::string(colors ? "AppKit.NSColor(named: NSColor.Name("
                                "thinnableName), bundle: bundle)"
                              : "bundle.image(forResource: NSImage.Name("
                                "thinnableName))") +
           " != nil {\n" + create;
  if (frameworks.uiKit)
    out += std::string(frameworks.appKit ? "#elseif" : "#if") +
           " canImport(UIKit) && !os(watchOS)\n        if UIKit.UI" + what +
           "(named: thinnableName, in: bundle, compatibleWith: nil) != nil "
           "{\n" +
           create;
  if (frameworks.appKit || frameworks.uiKit)
    out += "#else\n        return nil\n#endif\n";
  else
    out += "        return nil\n";
  out += "    }\n\n}\n\n";

  for (int appKit = 1; appKit >= 0; --appKit) {
    // actool writes that of AppKit only if there is an asset of the kind.
    if (appKit ? !frameworks.appKit || !hasAssets : !frameworks.uiKit)
      continue;
    const std::string type = (appKit ? "AppKit.NS" : "UIKit.UI") + what;
    const std::string condition =
        appKit ? "#if !targetEnvironment(macCatalyst)\n" : "#if !os(watchOS)\n";
    out += appKit ? "#if canImport(AppKit)\n" : "#if canImport(UIKit)\n";
    out += getAvailability(colors, appKit ? APPKIT : UIKIT, backDeploy);
    out +=
        "extension " + type +
        " {\n\n    private convenience init?(thinnableResource: " + resource +
        "?) {\n" + condition +
        "        if let resource = thinnableResource {\n"
        "            self.init(resource: resource)\n"
        "        } else {\n            return nil\n        }\n"
        "#else\n        return nil\n#endif\n    }\n\n}\n#endif\n\n";
  }

  if (colors && frameworks.swiftUI) {
    const std::string body =
        " {\n\n    private init?(thinnableResource: " + resource +
        "?) {\n        if let resource = thinnableResource {\n"
        "            self.init(resource)\n        } else {\n"
        "            return nil\n        }\n    }\n\n}\n";
    out += "#if canImport(SwiftUI)\n";
    out += getAvailability(colors, SWIFTUI, backDeploy);
    out += "extension SwiftUI.Color" + body + "\n";
    out += getAvailability(colors, SWIFTUI, backDeploy);
    out += "extension SwiftUI.ShapeStyle where Self == SwiftUI.Color" + body;
    out += "#endif\n\n";
  }
}

// The resource types and their initializers for systems without
// DeveloperToolsSupport, at the end of the file without a newline.
void writeBackDeployment(std::string &out, SymbolFrameworks frameworks) {
  out += "// MARK: - Backwards Deployment Support -\n\n";

  for (int colors = 1; colors >= 0; --colors) {
    const std::string type = colors ? "ColorResource" : "ImageResource";
    const std::string what = colors ? "color" : "image";
    out += std::string(colors ? "/// A color resource."
                              : "/// An image resource.") +
           "\nstruct " + type +
           ": Swift.Hashable, Swift.Sendable {\n\n"
           "    /// An asset catalog " +
           what +
           " resource name.\n"
           "    fileprivate let name: Swift.String\n\n"
           "    /// An asset catalog " +
           what +
           " resource bundle.\n"
           "    fileprivate let bundle: Foundation.Bundle\n\n"
           "    /// Initialize " +
           (colors ? "a `" : "an `") + type +
           "` with `name` and `bundle`.\n"
           "    init(name: Swift.String, bundle: Foundation.Bundle) {\n"
           "        self.name = name\n        self.bundle = bundle\n"
           "    }\n\n}\n\n";
  }

  if (frameworks.appKit)
    out += "#if canImport(AppKit)\n" + getAvailability(true, APPKIT, true) +
           "extension AppKit.NSColor {\n\n"
           "    /// Initialize a `NSColor` with a color resource.\n"
           "    convenience init(resource: ColorResource) {\n"
           "        self.init(named: NSColor.Name(resource.name), bundle: "
           "resource.bundle)!\n    }\n\n}\n\n"
           "protocol _ACResourceInitProtocol {}\n"
           "extension AppKit.NSImage: _ACResourceInitProtocol {}\n\n" +
           getAvailability(false, APPKIT, true) +
           "extension _ACResourceInitProtocol {\n\n"
           "    /// Initialize a `NSImage` with an image resource.\n"
           "    init(resource: ImageResource) {\n"
           "        self = resource.bundle.image(forResource: "
           "NSImage.Name(resource.name))! as! Self\n    }\n\n}\n"
           "#endif\n\n";

  if (frameworks.uiKit) {
    out += "#if canImport(UIKit)\n";
    for (int colors = 1; colors >= 0; --colors) {
      const std::string name = colors ? "UIColor" : "UIImage";
      out += getAvailability(colors != 0, UIKIT, true) + "extension UIKit." +
             name + " {\n\n    /// Initialize a `" + name + "` with " +
             (colors ? "a color" : "an image") + " resource.\n" +
             "    convenience init(resource: " +
             (colors ? "ColorResource" : "ImageResource") +
             ") {\n#if !os(watchOS)\n"
             "        self.init(named: resource.name, in: resource.bundle, "
             "compatibleWith: nil)!\n#else\n        self.init()\n#endif\n"
             "    }\n\n}\n" +
             (colors ? "\n" : "");
    }
    out += "#endif\n\n";
  }

  if (frameworks.swiftUI) {
    out += "#if canImport(SwiftUI)\n";
    for (int colors = 1; colors >= 0; --colors) {
      const std::string name = colors ? "Color" : "Image";
      out += getAvailability(colors != 0, SWIFTUI, true) +
             "extension SwiftUI." + name + " {\n\n    /// Initialize " +
             (colors ? "a `Color` with a color" : "an `Image` with an image") +
             " resource.\n    init(_ resource: " + name +
             "Resource) {\n"
             "        self.init(resource.name, bundle: resource.bundle)\n"
             "    }\n\n}\n" +
             (colors ? "\n" : "");
    }
    out += "#endif\n\n";
  }

  while (!out.empty() && out.back() == '\n')
    out.pop_back();
}

// In the order of the last component, as actool lists them in the header and
// the index.
std::vector<const SymbolAsset *>
sortByLeaf(const std::vector<SymbolAsset> &assets, bool colors) {
  std::vector<const SymbolAsset *> sorted;
  for (const SymbolAsset &asset : assets)
    if ((asset.kind == COLOR_SYMBOL) == colors)
      sorted.push_back(&asset);
  std::stable_sort(sorted.begin(), sorted.end(),
                   [](const SymbolAsset *a, const SymbolAsset *b) {
                     const std::string x = getLeaf(a->name);
                     const std::string y = getLeaf(b->name);
                     return x != y ? x < y : a->name < b->name;
                   });
  return sorted;
}

std::string getObjcName(const std::string &name) {
  std::string result;
  size_t start = 0;
  for (size_t slash; (slash = name.find('/', start)) != std::string::npos;
       start = slash + 1)
    result += getObjcSymbol(name.substr(start, slash - start));
  const std::string leaf = getObjcSymbol(name.substr(start));
  return leaf.empty() ? std::string() : result + leaf;
}

} // unnamed namespace

std::string makeSwiftSymbols(const std::vector<SymbolAsset> &assets,
                             bool extensions, SymbolFrameworks frameworks,
                             bool backDeploy,
                             std::vector<std::string> *dropped) {
  // The initializers of older systems need the frameworks in every case.
  if (!extensions && !backDeploy)
    frameworks = {false, false, false};

  const Node colors = makeTree(assets, true);
  const Node images = makeTree(assets, false);

  std::string out = "import Foundation\n";
  const auto import = [&](bool wanted, const char *name) {
    if (wanted)
      out += std::string("#if canImport(") + name + ")\nimport " + name +
             "\n#endif\n";
  };
  import(frameworks.appKit, "AppKit");
  import(frameworks.uiKit, "UIKit");
  import(frameworks.swiftUI, "SwiftUI");
  import(true, "DeveloperToolsSupport");

  // A member of that name would hide the variable, also from its own
  // initializer, which Swift refuses; actool's file does not compile then.
  std::set<std::string> symbols;
  for (const SymbolAsset &asset : assets)
    symbols.insert(getSwiftAssetSymbol(getLeaf(asset.name)));
  std::string bundle = "resourceBundle";
  while (symbols.count(bundle))
    bundle += "_";

  out += "\n#if SWIFT_PACKAGE\n"
         "private let " +
         bundle +
         " = Foundation.Bundle.module\n"
         "#else\n"
         "private class ResourceBundleClass {}\n"
         "private let " +
         bundle +
         " = Foundation.Bundle(for: ResourceBundleClass.self)\n"
         "#endif\n\n";

  out += "// MARK: - Color Symbols -\n\n";
  writeExtension(out, colors, true, RESOURCE, backDeploy, bundle, dropped);
  out += "\n// MARK: - Image Symbols -\n\n";
  writeExtension(out, images, false, RESOURCE, backDeploy, bundle, dropped);
  out += "\n";

  if (extensions) {
    out += "// MARK: - Color Symbol Extensions -\n\n";
    writeAccessors(out, colors, true, frameworks, backDeploy);
    out += "// MARK: - Image Symbol Extensions -\n\n";
    writeAccessors(out, images, false, frameworks, backDeploy);
    out += "// MARK: - Thinnable Asset Support -\n\n";
    writeThinnable(out, true, !colors.children.empty(), frameworks, backDeploy);
    writeThinnable(out, false, !images.children.empty(), frameworks,
                   backDeploy);
  }

  if (backDeploy)
    writeBackDeployment(out, frameworks);
  return out;
}

std::string makeObjcSymbols(const std::vector<SymbolAsset> &assets,
                            const std::string &bundleId) {
  std::string out = "#import <Foundation/Foundation.h>\n\n"
                    "#if __has_attribute(swift_private)\n"
                    "#define AC_SWIFT_PRIVATE __attribute__((swift_private))\n"
                    "#else\n"
                    "#define AC_SWIFT_PRIVATE\n"
                    "#endif\n\n";

  // actool writes the identifier with the colors only.
  const auto isColor = [](const SymbolAsset &asset) {
    return asset.kind == COLOR_SYMBOL;
  };
  if (std::any_of(assets.begin(), assets.end(), isColor))
    out += "/// The resource bundle ID.\n"
           "static NSString * const ACBundleID AC_SWIFT_PRIVATE = @\"" +
           quote(bundleId, false) + "\";\n\n";

  for (int colors = 1; colors >= 0; --colors) {
    std::set<std::string> used;
    for (const SymbolAsset *asset : sortByLeaf(assets, colors != 0)) {
      const std::string name = getObjcName(asset->name);
      const std::string symbol =
          name.empty() ? name : (colors ? "ACColorName" : "ACImageName") + name;

      if (symbol.empty() || !used.insert(symbol).second) {
        out += makeWarning(getLeaf(asset->name),
                           std::string(getWord(asset->kind)) + " asset name",
                           symbol, false, false) +
               "\n\n";
        continue;
      }

      const std::string quoted = quote(asset->name, false);
      out += "/// The \"" + quoted + "\" asset catalog " +
             getWord(asset->kind) + " resource.\n" +
             "static NSString * const " + symbol + " AC_SWIFT_PRIVATE = @\"" +
             quoted + "\";\n\n";
    }
  }

  return out + "#undef AC_SWIFT_PRIVATE\n";
}

std::string makeSymbolIndex(const std::vector<SymbolAsset> &assets,
                            std::vector<std::string> *skipped) {
  plist::Value lists[3] = {plist::makeArray(), plist::makeArray(),
                           plist::makeArray()};

  for (int colors = 1; colors >= 0; --colors)
    for (const SymbolAsset *asset : sortByLeaf(assets, colors != 0)) {
      const std::string leaf = getLeaf(asset->name);
      const std::string swift = getSwiftAssetSymbol(leaf);
      const std::string objc = getObjcSymbol(leaf);
      if (swift.empty() && objc.empty())
        continue;

      // A property list in XML cannot hold these; actool writes them as they
      // are.
      if (!isXMLText(asset->catalog) || !isXMLText(asset->path)) {
        if (skipped)
          skipped->push_back(asset->name);
        continue;
      }

      plist::Value entry = plist::makeDict();
      entry.set("catalogPath", plist::makeString(asset->catalog));
      if (!objc.empty())
        entry.set(
            "objcSymbol",
            plist::makeString((colors ? "ACColorName" : "ACImageName") + objc));
      entry.set("relativePath", plist::makeString("./" + asset->path));
      entry.set("swiftSymbol", plist::makeString(swift));
      lists[asset->kind].append(entry);
    }

  plist::Value root = plist::makeDict();
  root.set("colors", std::move(lists[COLOR_SYMBOL]));
  root.set("images", std::move(lists[IMAGE_SYMBOL]));
  root.set("symbols", std::move(lists[SYMBOL_SET_SYMBOL]));
  return plist::writeXML(root);
}

} // namespace compile
