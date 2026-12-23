# Random Info.plist files and the settings that change them.

import datetime
import os
import plistlib
import random
import re

from generated.project import quote

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))))
# The names of the INFOPLIST_KEY_ settings from the program, and one that
# does not exist.
with open(ROOT + "/src/exec/info-plist.cpp", encoding="utf-8") as f:
    KEYS = re.findall(r'^    {"(\w+)", (?:TEXT|FLAG|LIST)},', f.read(),
                      re.M) + ["Unknown"]
KEY_VALUES = ["YES", "NO", "text", "a b 'c d'", "1", "", "$(PRODUCT_NAME) x",
              "no", "UIInterfaceOrientationPortrait "
              "UIInterfaceOrientationLandscapeLeft"]
VALUES = [
    "$(PRODUCT_NAME)", "${EXECUTABLE_NAME}", "$(PRODUCT_BUNDLE_IDENTIFIER)",
    "$(MARKETING_VERSION)", "$(CURRENT_PROJECT_VERSION)", "$(UNDEFINED)",
    "x$(UNDEFINED)y", "$(PRODUCT_NAME:rfc1034identifier)",
    "$(PRODUCT_NAME:c99extidentifier)", "$(PRODUCT_NAME:upper)",
    "$(PRODUCT_BUNDLE_PACKAGE_TYPE)", "$(DEVELOPMENT_LANGUAGE)",
    "$(MACOSX_DEPLOYMENT_TARGET)", "plain", "", "a & b < c > \"d\" 'e'",
    "\u00fc\u65e5\U0001f600", "$", "$(", "$()", "$(A", "$$(PRODUCT_NAME)",
    "@executable_path", "$PRODUCT_NAME", "$(FOO)$(BAR)", "a\nb\tc",
    " lead ", "$(SDK_NAME)", "$(PRODUCT_TYPE)", "$(inherited)", "%@",
    "$(CONFIGURATION)", "$(TARGET_NAME)", "$(OTHER)"]


def value(r, depth=0):
    k = r.random()
    if k < .62 or depth > 2:
        return r.choice(VALUES)
    if k < .68:
        return r.choice([True, False])
    if k < .74:
        return r.choice([0, 1, -5, 2**40, 4294967295])
    if k < .78:
        return r.choice([1.5, 0.1, -2.0, 1e30])
    if k < .81:
        return datetime.datetime(2020, 1, 2, 3, 4, 5)
    if k < .84:
        return bytes(r.randrange(256) for _ in range(r.randrange(60)))
    if k < .92:
        return [value(r, depth + 1) for _ in range(r.randrange(4))]
    keys = ["a", "b", "$(PRODUCT_NAME)", "key c", "$(UNDEFINED)", ""]
    return {r.choice(keys): value(r, depth + 1)
            for _ in range(r.randrange(4))}


PLIST_KEYS = """
BuildMachineOSBuild CFBundleDevelopmentRegion CFBundleDisplayName
CFBundleExecutable CFBundleIdentifier CFBundleInfoDictionaryVersion
CFBundleName CFBundlePackageType CFBundleShortVersionString
CFBundleSignature CFBundleSupportedPlatforms CFBundleURLTypes CFBundleVersion
Custom DTCompiler DTSDKName DTXcode ITSAppUsesNonExemptEncryption
LSApplicationCategoryType LSMinimumSystemVersion LSRequiresIPhoneOS
LSUIElement MinimumOSVersion NSCameraUsageDescription
NSHumanReadableCopyright NSMainNibFile NSPrincipalClass
UIApplicationSceneManifest UIDeviceFamily UILaunchScreen
UILaunchStoryboardName UIRequiredDeviceCapabilities
UISupportedInterfaceOrientations UISupportedInterfaceOrientations~ipad
$(PRODUCT_NAME)
""".split() + ["Other Key"]
# Keys for which other values make Apple's build fail.
KNOWN_VALUES = {
    "CFBundleExecutable": ["$(EXECUTABLE_NAME)"],
    "CFBundleIdentifier": ["$(PRODUCT_BUNDLE_IDENTIFIER)", "org.x.y"],
    "CFBundlePackageType": ["$(PRODUCT_BUNDLE_PACKAGE_TYPE)", "APPL",
                            "BNDL", "XYZW"],
    "CFBundleSignature": ["????", "ABCD", "ab"],
    "CFBundleInfoDictionaryVersion": ["6.0"],
    "CFBundleSupportedPlatforms": [["MacOSX"], ["iPhoneOS", "X"]],
    "UIDeviceFamily": [[1], [1, 2], ["2"]],
    "UIRequiredDeviceCapabilities": [["armv7"], {"arm64": True}, []],
    "LSMinimumSystemVersion": ["10.9", "$(MACOSX_DEPLOYMENT_TARGET)",
                               "12.0"],
    "MinimumOSVersion": ["9.0", "$(IPHONEOS_DEPLOYMENT_TARGET)"],
    "CFBundleVersion": ["1", "$(CURRENT_PROJECT_VERSION)", "3.4"],
    "CFBundleShortVersionString": ["1.0", "$(MARKETING_VERSION)"]}


def openstep(v):
    if isinstance(v, dict):
        return "{" + "".join("%s = %s;\n" % (quote(k), openstep(x))
                             for k, x in v.items()) + "}"
    if isinstance(v, list):
        return "(" + ", ".join(map(openstep, v)) + ")"
    if isinstance(v, bytes):
        return "<" + v.hex() + ">"
    return quote(str(v))


def plist_file(r):
    d = {}
    for k in r.sample(PLIST_KEYS, r.randrange(1, 14)):
        d[k] = r.choice(KNOWN_VALUES[k]) if k in KNOWN_VALUES else value(r)
    d.setdefault("CFBundleExecutable", "$(EXECUTABLE_NAME)")
    d.setdefault("CFBundleIdentifier", "$(PRODUCT_BUNDLE_IDENTIFIER)")
    if r.random() < .3:
        d["CFBundlePackageType"] = "$(PRODUCT_BUNDLE_PACKAGE_TYPE)"
    kind = r.choice(["xml", "xml", "xml", "binary", "openstep"])
    if kind == "openstep":
        return {"text": openstep(d) + "\n"}
    fmt = plistlib.FMT_XML if kind == "xml" else plistlib.FMT_BINARY
    return {"hex": plistlib.dumps(d, fmt=fmt, sort_keys=False).hex()}


SETTINGS = {
    "MARKETING_VERSION": ["1.2.3", "2"],
    "CURRENT_PROJECT_VERSION": ["7", "1.0.1"],
    "INFOPLIST_OUTPUT_FORMAT": ["xml", "binary", "same-as-input"],
    "TARGETED_DEVICE_FAMILY": ["1", "2", "1,2", "1 2", "1,2,6", ""],
    "DEVELOPMENT_LANGUAGE": ["de"],
    "PRODUCT_NAME": ["$(TARGET_NAME) x-y", "$(TARGET_NAME)_\u00e4"],
    "OTHER": ["$(PRODUCT_NAME) $(BAR)", "a  b"],
    "GENERATE_PKGINFO_FILE": ["YES", "NO"],
    "PRODUCT_BUNDLE_IDENTIFIER": [
        "", "org.example.$(PRODUCT_NAME:rfc1034identifier)",
        "org.with space"],
    "MACOSX_DEPLOYMENT_TARGET": ["12.3", "10.13"],
    "IPHONEOS_DEPLOYMENT_TARGET": ["16.4"],
    "INFOPLIST_ENFORCE_MINIMUM_OS": ["YES", "NO"],
    "CREATE_INFOPLIST_SECTION_IN_BINARY": ["YES"]}


def info(r, files, name):
    s = {}
    mode = r.choice(["gen", "file", "both", "both"])
    if mode != "file":
        s["GENERATE_INFOPLIST_FILE"] = "YES"
    if mode != "gen":
        files[name + "-Info.plist"] = plist_file(r)
        s["INFOPLIST_FILE"] = "@@/%s-Info.plist" % name
    for k in r.sample(KEYS, r.choice([0, 2, 6, 12])):
        s["INFOPLIST_KEY_" + k] = r.choice(KEY_VALUES)
    for k, vs in SETTINGS.items():
        if r.random() < .12:
            s[k] = r.choice(vs)
    return s


def random_case(seed):
    r = random.Random("info-plist-%d" % seed)
    files = {}
    targets = []
    for kind, name in (("app", "App"), ("framework", "Fw"), ("bundle", "Bu"),
                       ("tool", "Tl")):
        targets.append({"type": kind, "name": name,
                        "settings": info(r, files, name)})
    return {"targets": targets, "files": files}
