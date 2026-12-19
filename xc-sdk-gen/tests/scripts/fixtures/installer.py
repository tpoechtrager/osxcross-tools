# Test data for the installer of Xcode 4 for Lion in a disk image: an HFS+
# volume with one flat installer package, whose Payload is a gzip stream of an
# odc cpio archive with Applications/Install Xcode.app. The installer packages
# of the SDKs in it are copied as they are.
#
#   <name>.in                  the .dmg
#   <name>.pkgs                the packages that are written, "name<TAB>sha256"

import gzip
import hashlib
import os

from . import clt, common, xip

APP = "Applications/Install Xcode.app"
PACKAGES = APP + "/Contents/Resources/Packages/"


def payload(extra=()):
    """The gzip cpio payload: directories, a large file that comes before
    the packages (to make the stream longer than the buffers of the reader),
    the packages, and files that are not SDK packages."""
    packages = {
        "MacOSX10.6.pkg": common.random_bytes("lion6", 300000),
        "MacOSX10.7.pkg": common.random_bytes("lion7", 70000),
        "MacOSX10.7.Patch.pkg": b"a patch",
        "iPhoneSDK4_3.pkg": common.random_bytes("ios", 5000),
        "MacOSXSupportPlugin.pkg": b"not an SDK",
    }
    entries = clt.directory_chain(PACKAGES.rstrip("/"))
    entries.append((APP + "/Contents/MacOS/Install Xcode", xip.FILE, 0o755,
                    common.random_bytes("big", 3000000), "", 5, 1))
    ino = 10
    for name in sorted(packages):
        entries.append((PACKAGES + name, xip.FILE, 0o644, packages[name], "",
                        ino, 1))
        ino += 1
    # A package in a subdirectory of Packages is not one of the SDKs.
    entries.append((PACKAGES + "Sub/MacOSX10.9.pkg", xip.FILE, 0o644,
                    b"nested", "", ino, 1))
    entries += list(extra)
    return gzip.compress(clt.odc(entries), 6), packages


def installer_image(payload_data, style="SHA1", damaged=False,
                    checksums=True, short=False):
    members = [("InstallXcodeLion.pkg", {"Payload": payload_data,
                                         "PackageInfo": b"<pkg-info/>"})]
    pkg = clt.xar_package(members, ("InstallXcodeLion.pkg", "Payload")
                          if damaged else None, checksums=checksums,
                          style=style, short=short)
    return clt.image({"InstallXcodeLion.pkg": pkg}, "Install Xcode")


def write(directory):
    m = common.Manifest(directory)
    data, packages = payload()
    m.add("lion", "dmg", installer_image(data), b"")
    m.add("lion-lowercase", "dmg", installer_image(data, style="sha1"), b"")
    m.add("lion-damaged", "dmg", installer_image(data, damaged=True), b"")
    # No checksum of the payload, one of another kind, and a SHA-1 of 39
    # digits: none of them can be verified.
    m.add("lion-no-checksum", "dmg", installer_image(data, checksums=False),
          b"")
    m.add("lion-md5", "dmg", installer_image(data, style="md5"), b"")
    m.add("lion-short-checksum", "dmg", installer_image(data, short=True),
          b"")
    # More packages of SDKs than the tool handles, all empty.
    flood, _ = payload([(PACKAGES + "MacOSX10.%d.pkg" % i, xip.FILE, 0o644,
                         b"", "", 1000 + i, 1) for i in range(70)])
    m.add("lion-flood", "dmg", installer_image(flood), b"")
    with open(os.path.join(directory, "lion.pkgs"), "w") as f:
        for name in sorted(packages):
            if name in ("MacOSX10.6.pkg", "MacOSX10.7.pkg"):
                f.write("%s\t%s\n" % (name,
                                      hashlib.sha256(
                                          packages[name]).hexdigest()))

    # A flat package whose payload has no Install Xcode.app is not the
    # installer.
    other = gzip.compress(clt.odc(
        clt.directory_chain("Library/Foo") +
        [("Library/Foo/data", xip.FILE, 0o644, b"data", "", 2, 1)]), 6)
    m.add("lion-not", "dmg", installer_image(other), b"")

    # A payload that is not gzip.
    m.add("lion-not-gzip", "dmg", installer_image(b"plain text" * 100), b"")
    m.close()
