# Test data for "xc-unpack x": the archives and what must be in the target
# directory afterwards, written from the model of unpack.py (never by reading
# what the tool wrote). A case is <name>.in (the archive) and <name>.x:
#
#   args TAB <path>...        the paths to extract (optional)
#   status TAB <n>            the exit status
#   error TAB <text>          a text that the message must have (optional)
#   T TAB path TAB kind TAB perm TAB size TAB data TAB mtime
#                             one line for each entry that must be in the
#                             target, and no others
#
# kind is file, dir or symlink. perm is the permission bits in octal (the
# umask is removed by the test), "-" for a symbolic link. data is
# "sha256:<hex>" or "sha1:<hex>" for a file, the target for a symbolic link
# and "-" for a directory. mtime is the time in seconds, "?" if it is not
# known (a directory that was made for what is in it), or "-" if the archive
# has none and the time must be that of the extraction.
#
#   H TAB path TAB path...    paths that must be one file (hard links); all
#                             other files must be separate ones
#   anylinks                  the links are not checked (disk images)
#
# x-cases.list names the cases. The test makes the layout
#
#   work/target      the directory that is extracted into
#   work/sentinel    "sentinel"
#   work/outside/victim   "victim"
#
# and checks that nothing outside the target changed.

import bz2
import gzip
import hashlib
import lzma
import zlib
import os
import struct

from . import aar, apfs, common, hfsplus, unpack
from .unpack import E

SENTINEL_NAMES = ["../sentinel", "../outside/victim"]


def sha256(data):
    return "sha256:" + hashlib.sha256(data).hexdigest()


def t_line(e, mtime="same", perm=None):
    """The expectation of one entry of the model."""
    when = e.mtime if mtime == "same" else mtime
    path = unpack.escape(e.path)
    if e.kind == "dir":
        p = e.perm if perm is None else perm
        return ["T", path, "dir", "%o" % (p & 0o777), "0", "-", str(when)]
    if e.kind == "symlink":
        return ["T", path, "symlink", "-", "0", unpack.escape(e.link),
                str(when)]
    p = e.perm if perm is None else perm
    return ["T", path, "file", "%o" % (p & 0o777), str(len(e.data)),
            sha256(e.data), str(when)]


def hard(*paths):
    """The line that says that the paths are one file."""
    return ["H"] + [unpack.escape(p) for p in paths]


def as_links(entries, of):
    """The entries with the mode and time of 'of', which hard links share."""
    return [E(e.path, "file", of.perm, of.data, mtime=of.mtime)
            for e in entries]


def one_file(entries, of=None, others=()):
    """The lines for hard links of one file with the mode and time of 'of'
    (the first of 'entries'), and for the files 'others' beside them."""
    of = of or entries[0]
    lines = expected(as_links(entries, of) + list(others))
    if len(entries) > 1:
        lines.append(hard(*[e.path for e in entries]))
    return lines


def selected(path, selection):
    return not selection or any(path == s or path.startswith(s + "/")
                                for s in selection)


def expected(entries, selection=(), mtime="same", failed=False, skip=()):
    """The T lines for the entries of the model. Directories above a
    selected path that are not selected themselves are private. After a
    failure (failed) the directories are not finished: 0700, no time, and
    symbolic links do not exist."""
    lines = []
    seen = set()
    for e in entries:
        if e.path in skip or not selected(e.path, selection):
            continue
        if failed and e.kind == "symlink":
            continue
        if e.kind == "dir" and failed:
            line = t_line(e, "?", 0o700)
        else:
            line = t_line(e, mtime)
        lines.append(line)
        seen.add(e.path)
    for e in entries:
        parts = e.path.split("/")
        for i in range(1, len(parts)):
            parent = "/".join(parts[:i])
            if e.path in seen and parent not in seen:
                lines.append(["T", parent, "dir", "700", "0", "-", "?"])
                seen.add(parent)
    return lines


class Case:
    def __init__(self, directory):
        self.directory = directory
        self.names = []

    def add(self, name, data, status=0, lines=(), error=None, args=(),
            options=()):
        with open(os.path.join(self.directory, name + ".in"), "wb") as f:
            f.write(data)
        text = []
        if args:
            text.append("\t".join(["args"] + list(args)))
        if options:
            text.append("\t".join(["options"] + list(options)))
        text.append("status\t%d" % status)
        if error:
            text.append("error\t" + error)
        text.extend("\t".join(line) for line in lines)
        with open(os.path.join(self.directory, name + ".x"), "wb") as f:
            f.write(("\n".join(text) + "\n").encode("utf-8"))
        self.names.append(name)


def item(name, mode, data=b"", ino=0, nlink=1, mtime=1700000000, dev=7):
    return dict(name=name, mode=mode, data=data, uid=501, gid=20,
                mtime=mtime, ino=ino, nlink=nlink, dev=dev)


def newc(items):
    return unpack.newc(items)


def hfs_expected(model, selection):
    """T lines from the listing of the volume model: the permission bits,
    the size, the SHA-1 and the target are those of the model."""
    lines = [["anylinks"]]
    for row in model.listing().splitlines():
        f = row.split("\t")
        path, kind, mode, mtime, size, extra = f[0], f[1], int(f[2], 8), \
            f[5], f[6], f[9]
        if not selected(path, selection):
            continue
        if kind == "dir":
            lines.append(["T", path, "dir", "%o" % (mode & 0o777), "0", "-",
                          mtime])
        elif kind == "symlink":
            lines.append(["T", path, "symlink", "-", "0", extra, mtime])
        else:
            lines.append(["T", path, "file", "%o" % (mode & 0o777), size,
                          "sha1:" + extra, mtime])
    have = set(line[1] for line in lines[1:])
    for line in list(lines[1:]):
        parts = line[1].split("/")
        for i in range(1, len(parts)):
            parent = "/".join(parts[:i])
            if parent not in have:
                lines.append(["T", parent, "dir", "700", "0", "-", "?"])
                have.add(parent)
    return lines


def model_cases(case):
    entries = unpack.tree()
    items = unpack.cpio_entries(entries)
    tree = expected(entries)
    nc = newc(items)
    case.add("x-cpio-newc", nc, lines=tree)
    case.add("x-cpio-odc", unpack.cpio_odc(items), lines=tree)
    case.add("x-cpio-crc", unpack.newc(items, crc=True), lines=tree)
    case.add("x-gzip-cpio", gzip.compress(nc, 6, mtime=0), lines=tree)
    case.add("x-xz-cpio", lzma.compress(nc), lines=tree)
    case.add("x-bzip2-cpio", bz2.compress(nc), lines=tree)
    case.add("x-xz-cpio-select", lzma.compress(nc), args=["d/a.txt"],
             lines=expected(entries, ["d/a.txt"]))
    case.add("x-aar", unpack.aar_stream(entries), lines=tree)
    case.add("x-aea", unpack.aea.build(unpack.aar_stream(entries, False),
                                       4096, 4),
             lines=expected(entries, mtime="-"))
    ordered = unpack.xar_document_order(entries)
    case.add("x-xar", unpack.xar_archive(ordered), lines=tree)
    # A selection: one directory, one file, a prefix that is not a path.
    case.add("x-select-dir", nc, args=["d"],
             lines=expected(entries, ["d"]))
    case.add("x-select-file", nc, args=["./d/a.txt", "big.bin"],
             lines=expected(entries, ["d/a.txt", "big.bin"]))
    case.add("x-select-prefix", nc, args=["d/a"], status=1,
             error="no such entry", lines=[])
    case.add("x-select-missing", nc, args=["big.bin", "nope"], status=1,
             error="no such entry: 'nope'", lines=[])
    case.add("x-select-xar", unpack.xar_archive(ordered), args=["d/lnk"],
             lines=expected(entries, ["d/lnk"]))

    # Hard links.
    data = common.text_bytes("link", 500)
    pair = [E("one", "file", 0o644, data), E("two", "file", 0o640, data,
                                             mtime=1700000500)]
    two_links = [item("one", 0o100644, data, 9, 2),
                 item("two", 0o100640, data, 9, 2, 1700000500)]
    # Every link has the data: the file has the mode and time of the first.
    case.add("x-cpio-odc-links", unpack.cpio_odc(two_links),
             lines=one_file(pair))
    # newc: the data is with the last link, whose mode and time count.
    first = dict(two_links[0], data=b"")
    case.add("x-cpio-newc-links", newc([first, two_links[1]]),
             lines=one_file(pair, pair[1]))
    # The carrier is the first link, or one in the middle.
    third = dict(two_links[1], name="three", mtime=1700000900, mode=0o100600)
    mid = dict(two_links[0], name="mid")
    tri = [E("one", "file", 0o644, data), E("mid", "file", 0o644, data),
           E("three", "file", 0o600, data, mtime=1700000900)]
    case.add("x-cpio-links-first-carrier",
             newc([two_links[0], dict(mid, data=b""),
                   dict(third, data=b"")]), lines=one_file(tri))
    case.add("x-cpio-links-middle-carrier",
             newc([dict(two_links[0], data=b""), mid,
                   dict(third, data=b"")]), lines=one_file(tri, tri[1]))
    # The carrier is not selected: the selected links still get the data.
    case.add("x-cpio-links-carrier-not-selected",
             newc([dict(two_links[0], data=b""), two_links[1]]),
             args=["one"], lines=expected(pair, ["one"]))
    # Several links with data and a selected one without: ambiguous.
    amb = [item("a", 0o100644, b"xx", 4, 3), item("b", 0o100644, b"yy", 4, 3),
           item("c", 0o100644, b"", 4, 3)]
    case.add("x-cpio-links-ambiguous", newc(amb), status=1,
             error="hard link without data", lines=[])
    case.add("x-cpio-links-ambiguous-unselected", newc(amb), args=["a"],
             lines=expected([E("a", "file", 0o644, b"xx")]))
    # The links of an Xcode .xip: the later links have the size of the file
    # and the data "NULLcanary" and zeros, and get the data of the first. A
    # link with other data of the same size has its own.
    canary = b"NULLcanary" + bytes(len(data) - 10)
    xip = [item("a", 0o100644, data, 9, 3), item("b", 0o100755, canary, 9, 3,
                                                  1700000100),
           item("c", 0o100600, canary, 9, 3, 1700000200)]
    abc = [E("a", "file", 0o644, data),
           E("b", "file", 0o755, data, mtime=1700000100),
           E("c", "file", 0o600, data, mtime=1700000200)]
    case.add("x-cpio-odc-canary", unpack.cpio_odc(xip), lines=one_file(abc))
    case.add("x-cpio-odc-canary-selected", unpack.cpio_odc(xip),
             args=["c"], lines=expected([E("c", "file", 0o600, data,
                                           mtime=1700000200)]))
    other = common.text_bytes("other", 500)
    own = [item("a", 0o100644, data, 9, 2), item("b", 0o100644, other, 9, 2)]
    case.add("x-cpio-odc-own-data", unpack.cpio_odc(own),
             lines=expected([E("a", "file", 0o644, data),
                             E("b", "file", 0o644, other)]))
    short = [item("a", 0o100644, b"xyz", 4, 2),
             item("b", 0o100644, b"NUL", 4, 2)]
    case.add("x-cpio-odc-short-canary", unpack.cpio_odc(short),
             lines=expected([E("a", "file", 0o644, b"xyz"),
                             E("b", "file", 0o644, b"NUL")]))
    # Data that starts like the placeholder but is the link's own.
    near = b"NULLcanary" + bytes(len(data) - 11) + b"x"
    case.add("x-cpio-odc-near-canary", unpack.cpio_odc(
        [item("a", 0o100644, data, 9, 2), item("b", 0o100644, near, 9, 2)]),
        lines=expected([E("a", "file", 0o644, data),
                        E("b", "file", 0o644, near)]))
    # A pbzx file with a cpio archive in it.
    case.add("x-pbzx", unpack.pbzx.stream(unpack.pbzx.chunk_bytes(nc, 16384)),
             lines=tree)
    case.add("x-pbzx-select", unpack.pbzx.stream(
        unpack.pbzx.chunk_bytes(nc, 16384)), args=["d/a.txt"],
        lines=expected(entries, ["d/a.txt"]))
    links = newc([dict(e, nlink=3) for e in
                  (first, mid, dict(third, data=b""))])
    wrapped = unpack.pbzx.stream(unpack.pbzx.chunk_bytes(links, 200))
    case.add("x-pbzx-newc-links", wrapped, lines=one_file(tri, tri[1]))
    case.add("x-pbzx-newc-selected", wrapped, args=["one"],
             lines=expected(tri, ["one"]))
    case.add("x-pbzx-odc-links", unpack.pbzx.stream(
        unpack.pbzx.chunk_bytes(unpack.cpio_odc(xip), 200)),
        lines=one_file(abc))
    # Apple Archive and cpio streams in pbzz chunks.
    archive = unpack.aar_stream(entries)
    chunks = [(len(archive[i:i + 20000]), zlib.compress(archive[i:i + 20000]),
               False) for i in range(0, len(archive), 20000)]
    case.add("x-pbzz-aar", unpack.pbzx.stream(chunks, 4 << 20, b"pbzz"),
             lines=tree)
    case.add("x-pbzz-aar-select", unpack.pbzx.stream(chunks, 4 << 20,
                                                      b"pbzz"),
             args=["d/a.txt"], lines=expected(entries, ["d/a.txt"]))
    # Streams whose first chunks are shorter than the magic.
    case.add("x-pbzx-split-newc", unpack.pbzx.stream(
        [(1, b"0", True), (1, b"7", True),
         (len(nc) - 2, lzma.compress(nc[2:]), False)]), lines=tree)
    case.add("x-pbzz-split-aar", unpack.pbzx.stream(
        [(2, zlib.compress(archive[:2]), False),
         (len(archive) - 2, zlib.compress(archive[2:]), False)],
        4 << 20, b"pbzz"), lines=tree)
    # An Xcode .xip: the Content is a pbzx stream of an odc cpio archive.
    odc_all = unpack.cpio_odc(items)
    case.add("x-xip", unpack.xip_archive(odc_all), lines=tree)
    case.add("x-xip-select", unpack.xip_archive(odc_all), args=["d/a.txt"],
             lines=expected(entries, ["d/a.txt"]))
    case.add("x-xip-links", unpack.xip_archive(unpack.cpio_odc(xip)),
             lines=one_file(abc))
    # A selected link whose first link is not selected gets the data of the
    # first link after the first pass.
    linked_c = E("c", "file", 0o600, data, mtime=1700000200)
    case.add("x-xip-links-carrier-not-selected",
             unpack.xip_archive(unpack.cpio_odc(xip)), args=["c"],
             lines=expected([linked_c]))
    case.add("x-pbzx-odc-links-carrier-not-selected", unpack.pbzx.stream(
        unpack.pbzx.chunk_bytes(unpack.cpio_odc(xip), 200)), args=["c"],
        lines=expected([linked_c]))
    case.add("x-xip-links-max-size", unpack.xip_archive(unpack.cpio_odc(xip)),
             args=["b", "c"], options=["--max-size", "499"], status=1,
             error="--max-size", lines=[])
    # The data of the selected link is its own, so the first link is not
    # needed.
    case.add("x-xip-own-data-carrier-not-selected",
             unpack.xip_archive(unpack.cpio_odc(own)), args=["b"],
             lines=expected([E("b", "file", 0o644, other)]))
    # Two files with links: two of one and one of the other need the data,
    # then only one of the two first links is selected. The second file is in
    # the middle of unrelated data.
    canary2 = b"NULLcanary" + bytes(len(other) - 10)
    filler = common.random_bytes("filler", 3000)
    two = xip + [item("fill", 0o100644, filler, 3),
                 item("x", 0o100640, other, 11, 2, 1700000300),
                 item("y", 0o100700, canary2, 11, 2, 1700000400)]
    linked_b = E("b", "file", 0o755, data, mtime=1700000100)
    linked_y = E("y", "file", 0o700, other, mtime=1700000400)
    first_a = E("a", "file", 0o644, data)
    for chunk in (64, 200, 1 << 20):
        suffix = "-%d" % chunk
        archive = unpack.xip_archive(unpack.cpio_odc(two), chunk)
        case.add("x-xip-links-two-files" + suffix, archive,
                 args=["b", "c", "y"],
                 lines=one_file([linked_b, linked_c], others=[linked_y]))
        case.add("x-xip-links-mixed" + suffix, archive, args=["a", "b", "y"],
                 lines=one_file([first_a, linked_b], others=[linked_y]))
    # The data of the first link starts at a chunk border and spans several
    # chunks.
    stream = unpack.cpio_odc(xip)
    case.add("x-xip-links-chunk-border",
             unpack.xip_archive(stream, stream.find(data)), args=["c"],
             lines=expected([linked_c]))
    # A placeholder link that is shorter than its first link: copying the
    # first link would give another size.
    short_link = [xip[0], item("b", 0o100644, b"NULLcanary" + bytes(10), 9, 3)]
    case.add("x-xip-link-other-size", unpack.xip_archive(unpack.cpio_odc(
        short_link)), status=1, error="has another size",
        lines=expected([E("a", "file", 0o644, data)]))
    case.add("x-xip-link-other-size-not-selected", unpack.xip_archive(
        unpack.cpio_odc(short_link)), args=["b"], status=1,
        error="has another size", lines=[])
    # A link without data before any link with data.
    case.add("x-xip-link-first", unpack.xip_archive(unpack.cpio_odc(
        [xip[1], xip[0]])), status=1, error="before the link that has it",
        lines=[])
    # The checksum of the Content is wrong: everything is written first.
    case.add("x-xip-bad-sha1", unpack.xip_archive(odc_all,
                                                  bad_archived=True),
             status=1, error="SHA-1", lines=expected(entries))
    case.add("x-xip-bad-sha1-skipped", unpack.xip_archive(
        odc_all, bad_archived=True), options=["--no-verify"], lines=tree)

    # XAR members in every encoding.
    case.add("x-xar-encodings", unpack.xar_archive(
        ordered, bzip_paths=("d/a.txt",), xz_paths=("big.bin",),
        lzma_paths=("d/tab\tname",), compress_paths=("d/back\\slash",)),
        lines=tree)
    case.add("x-xar-compressed-select", unpack.xar_archive(
        ordered, compress_paths=("d/a.txt", "big.bin")),
        args=["d/a.txt"], lines=expected(entries, ["d/a.txt"]))
    # A member whose size, stored checksum or content checksum is wrong: x
    # stops at it, before anything is written (stored checksum) or without
    # the file that was being written (the others).
    case.add("x-xar-bad-archived", unpack.xar_archive(
        ordered, compress_paths=("d/a.txt",), bad_archived="d/a.txt"),
        status=1, error="stored", lines=[["T", "d", "dir", "700", "0", "-",
                                          "?"]])
    case.add("x-xar-bad-extracted", unpack.xar_archive(
        ordered, compress_paths=("d/a.txt",), bad_checksum="d/a.txt"),
        status=1, error="decoded content", lines=[["T", "d", "dir", "700",
                                                   "0", "-", "?"]])
    case.add("x-xar-bad-extracted-skipped", unpack.xar_archive(
        ordered, compress_paths=("d/a.txt",), bad_checksum="d/a.txt"),
        options=["--no-verify"], lines=tree)
    case.add("x-xar-bad-size", unpack.xar_archive(
        ordered, compress_paths=("d/a.txt",), size_lie="d/a.txt",
        no_checksums=True), status=1, error="but its size is",
        lines=[["T", "d", "dir", "700", "0", "-", "?"]])
    case.add("x-xar-unknown-encoding", unpack.xar_archive(
        ordered, unknown_paths=("d/a.txt",)), status=4,
        error="not supported", lines=[])

    # Installer packages: Payload and Scripts are directories with the tree
    # of their cpio archives.
    for name, (data, view) in (
            ("x-pkg-flat", unpack.flat_package()),
            ("x-pkg-flat-xz-plain", unpack.flat_package("xz", "plain")),
            ("x-pkg-flat-pbzx-bzip2", unpack.flat_package("pbzx", "bzip2")),
            ("x-pkg-product", unpack.product_archive())):
        case.add(name, data, lines=expected(view))
    flat, view = unpack.flat_package()
    case.add("x-pkg-select-file", flat, args=["Payload/d/a.txt", "Bom"],
             lines=expected(view, ["Payload/d/a.txt", "Bom"]))
    case.add("x-pkg-select-dir", flat, args=["Scripts"],
             lines=expected(view, ["Scripts"]))
    case.add("x-pkg-select-missing", flat, args=["Payload/none"], status=1,
             error="no such entry", lines=[])
    product, view = unpack.product_archive()
    case.add("x-pkg-select-component", product, args=["Foo.pkg/Payload/d"],
             lines=expected(view, ["Foo.pkg/Payload/d"]))
    members = [unpack.text_member("PackageInfo", "<pkg-info/>"),
               E("Payload", "file", 0o644, gzip.compress(
                   common.text_bytes("pkgtext", 5000), 6, mtime=0)),
               E("Scripts", "file", 0o644, unpack.payload_bytes(
                   unpack.tree(), "gzip"))]
    case.add("x-pkg-opaque", unpack.xar_archive(
        members, compress_paths=("Scripts",)), lines=expected(members))
    members = [unpack.text_member("PackageInfo", "<pkg-info/>"),
               E("Payload", "file", 0o644, unpack.cpio_odc([]))]
    case.add("x-pkg-empty-payload", unpack.xar_archive(members),
             lines=expected(unpack.pkg_view(
                 members, {"Payload": ([], False, 1700000000)})))

    # The members of a product inside a product stay files.
    members = [unpack.text_member("Distribution", "<installer-gui-script/>"),
               E("a.pkg", "dir", 0o755), E("a.pkg/b.pkg", "dir", 0o755),
               E("a.pkg/b.pkg/Payload", "file", 0o644, unpack.payload_bytes(
                   unpack.tree(), "gzip"))]
    case.add("x-pkg-nested", unpack.xar_archive(members),
             lines=expected(members))

    # XAR hard links.
    case.add("x-xar-hardlinks", unpack.xar_archive(
        pair, links={"two": "one"}), lines=one_file(pair))

    # The model of the HFS+ volume. The entry with a compression type that
    # is not known cannot be read, so it is not selected.
    model = hfsplus.model()
    top = ["attrs-only", "bin", "docs", "frag", "links", "many", "zip/attr",
           "zip/attr-empty", "zip/attr-stored", "zip/rsrc-blocks",
           "zip/rsrc-exact-blocks", "zip/rsrc-one-block",
           "zip/rsrc-stored-first", "zip/rsrc-stored-last",
           "zip/lzvn-attr", "zip/lzvn-attr-stored", "zip/lzvn-rsrc",
           "zip/lzvn-rsrc-exact", "zip/lzvn-rsrc-stored-first",
           "zip/type10", "zip/type10-exact", "zip/type13",
           "zip/type13-stored", "zip/type14", "zip/type9", "zip/with-attrs"]
    dmg = unpack.hfs_image(model)[0]
    case.add("x-udif", dmg, args=top, lines=hfs_expected(model, top))
    case.add("x-macbinary", unpack.macbinary_of(dmg), args=top,
             lines=hfs_expected(model, top))
    # Files of several pieces and more data than the threads may hold at once.
    big = hfsplus.Builder()
    big.add("big", "dir")
    for i in range(5):
        big.add("big/%d" % i, "file",
                content=common.text_bytes("big%d" % i, (3 << 20) + 7 * i))
    big.add("big/link", "symlink", target="0")
    big.add("small", "dir")
    for i in range(60):
        big.add("small/%02d" % i, "file",
                content=common.text_bytes("small%d" % i, 100 * i))
    big.add("big/shared", "file", content=common.text_bytes("shared", 5000),
            is_inode=9, mtime=1450000000)
    big.add("small/linked-1", "file", inode=9)
    big.add("small/linked-2", "file", inode=9)
    case.add("x-udif-big", unpack.hfs_image(big)[0],
             lines=hfs_expected(big, []))
    # Each hard link of a directory gets the entries of the directory.
    links = hfsplus.directory_link_model(cr_names=False)
    linked = unpack.hfs_image(links)[0]
    case.add("x-udif-dirlinks", linked, lines=hfs_expected(links, []))
    case.add("x-udif-dirlinks-one", linked, args=["second/again"],
             lines=hfs_expected(links, ["second/again"]))
    # APFS: the same model in a container without a disk image and in one.
    volume = unpack.apfs_model()
    container = unpack.apfs_disk([volume])
    case.add("x-apfs-raw", container, lines=hfs_expected(volume, []))
    case.add("x-apfs-udif", apfs.udif_image(container), args=["d", "two"],
             lines=hfs_expected(volume, ["d", "two"]))
    case.add("x-apfs-sealed",
             unpack.apfs_disk([unpack.apfs_model(sealed=True)]),
             lines=hfs_expected(volume, []))
    # The volume has a file that cannot be read; what comes before it stays,
    # and the directories are not finished.
    case.add("x-udif-unreadable", dmg, args=["zip/type5"], status=1,
             error="zip/type5",
             lines=[["T", "zip", "dir", "700", "0", "-", "?"]])


def aar_link(name, data, cluster, perm=0o644, mtime=1700000000, times=True):
    """A file record of an Apple Archive with the hard link cluster
    'cluster' (None: none). 'data' None: no DAT field."""
    fields = [aar.u("TYP1", ord("F")), aar.p("PATP", name),
              aar.u("MOD2", 0o100000 | perm)]
    if times:
        fields.append(("MTMT", struct.pack("<qI", mtime, 0)))
    if cluster is not None:
        fields.append(aar.u("HLC4", cluster))
    if data is None:
        return aar.record(fields)
    fields.append(aar.blob(len(data)))
    return aar.record(fields) + data


def pbzz(stream, size):
    chunks = [(len(stream[i:i + size]), zlib.compress(stream[i:i + size]),
               False) for i in range(0, len(stream), size)]
    return unpack.pbzx.stream(chunks, max(size, 64), b"pbzz")


def aar_link_cases(case):
    data = common.text_bytes("link", 5000)
    other = common.text_bytes("other", 700)
    a = E("a", "file", 0o644, data)
    b = E("b", "file", 0o755, data, mtime=1700000100)
    c = E("c", "file", 0o600, data, mtime=1700000200)
    filler = aar_link("fill", other, None)
    first_data = (filler + aar_link("a", data, 5) +
                  aar_link("b", None, 5, 0o755, 1700000100) +
                  aar_link("c", None, 5, 0o600, 1700000200))
    middle = (aar_link("a", None, 5) +
              aar_link("b", data, 5, 0o755, 1700000100) + filler +
              aar_link("c", None, 5, 0o600, 1700000200))
    fill = E("fill", "file", 0o644, other)
    # The containers differ in how the data is read a second time: from the
    # file itself, from pbzz chunks and from AEA segments.
    for suffix, wrap in (("", lambda s: s),
                         ("-pbzz", lambda s: pbzz(s, 700)),
                         ("-aea", lambda s: unpack.aea.build(s, 4096, 4))):
        for name, stream in (("first", first_data), ("middle", middle)):
            prefix = "x-aar-links-" + name + suffix
            archive = wrap(stream)
            # The mode and time are those of the record with the data, or
            # of the first selected one if that is not selected.
            carrier = a if name == "first" else b
            case.add(prefix, archive,
                     lines=one_file([a, b, c], carrier, [fill]))
            for part in (["c"], ["a"], ["b"], ["a", "c"]):
                chosen = [e for e in (a, b, c) if e.path in part]
                of = carrier if carrier in chosen else chosen[0]
                case.add(prefix + "-" + "".join(part), archive, args=part,
                         lines=one_file(chosen, of))
    # Data of more than one piece of 1 MiB, so that the second read of the
    # file itself crosses a border.
    big = common.random_bytes("aarbig", 2500000)
    case.add("x-aar-links-big",
             aar_link("x", b"x" * 1000, None) + aar_link("a", big, 5) +
             aar_link("c", None, 5), args=["c"],
             lines=expected([E("c", "file", 0o644, big)]))
    # Two clusters, and only one of the records with the data selected.
    two = (first_data + aar_link("x", other, 6) +
           aar_link("y", None, 6, 0o700))
    y = E("y", "file", 0o700, other)
    case.add("x-aar-links-two", two, args=["b", "x", "y"],
             lines=one_file([E("x", "file", 0o644, other), y], others=[b]))
    case.add("x-aar-links-two-pending", two, args=["c", "y"],
             lines=expected([c, y]))
    # A record with data of its own keeps it.
    case.add("x-aar-links-own-data",
             aar_link("a", data, 5) + aar_link("b", other, 5),
             lines=expected([a, E("b", "file", 0o644, other)]))
    # An empty DAT is data, and a record without one outside a cluster is
    # an empty file.
    case.add("x-aar-links-empty",
             aar_link("e", None, 8) + aar_link("a", b"", 8) +
             aar_link("b", None, 8) + aar_link("n", None, None),
             lines=one_file([E(n, "file", 0o644, b"") for n in "eab"],
                          others=[E("n", "file", 0o644, b"")]))
    case.add("x-aar-links-empty-dat",
             aar_link("a", data, 5) + aar_link("b", b"", 5),
             lines=expected([a, E("b", "file", 0o644, b"")]))
    case.add("x-aar-links-empty-not-selected",
             aar_link("a", b"", 8) + aar_link("b", None, 8), args=["b"],
             lines=expected([E("b", "file", 0o644, b"")]))
    # No record of the cluster has data.
    case.add("x-aar-links-no-data",
             aar_link("a", None, 5) + aar_link("b", None, 5) + filler,
             status=1, error="'a' is a hard link without data, and no entry",
             lines=expected([fill]))
    case.add("x-aar-links-no-data-selected",
             aar_link("a", data, 4) + aar_link("b", None, 5), args=["b"],
             status=1, error="'b' is a hard link without data, and no entry",
             lines=[])
    # Several records have data: which one a record without would get is
    # not known.
    case.add("x-aar-links-several",
             aar_link("a", data, 5) + aar_link("b", other, 5) +
             aar_link("c", None, 5), status=1,
             error="'c' is a hard link without data, but several",
             lines=expected([a, E("b", "file", 0o644, other)]))
    case.add("x-aar-links-several-after",
             aar_link("c", None, 5) + aar_link("a", data, 5) +
             aar_link("b", other, 5), status=1,
             error="'b' is a hard link without data, but several",
             lines=expected([a]))
    case.add("x-aar-links-max-size", first_data, args=["b", "c"],
             options=["--max-size", "4999"], status=1, error="--max-size",
             lines=[])


def link_cases(case):
    """What makes paths one file, and what does not."""
    data = common.text_bytes("same", 500)
    other = common.text_bytes("diff", 500)
    a, b, c = (E(n, "file", 0o644, data) for n in "abc")
    odd = E("b", "file", 0o644, other)
    # The same inode number with one link says nothing.
    single = [item("a", 0o100644, data, 0), item("b", 0o100644, data, 0)]
    case.add("x-cpio-single-inode", newc(single), lines=expected([a, b]))
    case.add("x-pbzx-single-inode", unpack.pbzx.stream(
        unpack.pbzx.chunk_bytes(unpack.cpio_odc(single), 200)),
        lines=expected([a, b]))
    # One link of three has other data, of the same size.
    mixed = [item("a", 0o100644, data, 9, 3), item("b", 0o100644, other, 9, 3),
             item("c", 0o100644, data, 9, 3)]
    for name, wrap in (
            ("cpio-odc", unpack.cpio_odc), ("cpio-newc", newc),
            ("xip", lambda i: unpack.xip_archive(unpack.cpio_odc(i))),
            ("pbzx", lambda i: unpack.pbzx.stream(
                unpack.pbzx.chunk_bytes(unpack.cpio_odc(i), 200)))):
        case.add("x-" + name + "-one-differs", wrap(mixed),
                 lines=one_file([a, c], others=[odd]))
    case.add("x-cpio-one-differs-max-size", unpack.cpio_odc(mixed),
             options=["--max-size", "999"], status=1, error="--max-size",
             lines=expected([a]))
    aar_mixed = (aar_link("a", data, 5) + aar_link("b", other, 5) +
                 aar_link("c", data, 5))
    case.add("x-aar-one-differs", aar_mixed,
             lines=one_file([a, c], others=[odd]))
    # A later link of more than one piece of 1 MiB that differs in its last
    # byte, and one that does not: what was equal is copied from the first.
    big = common.random_bytes("samebig", 2500000)
    near = big[:-1] + bytes([big[-1] ^ 1])
    large = [item("a", 0o100644, big, 9, 3), item("b", 0o100644, near, 9, 3),
             item("c", 0o100644, big, 9, 3)]
    want = one_file([E("a", "file", 0o644, big), E("c", "file", 0o644, big)],
                  others=[E("b", "file", 0o644, near)])
    case.add("x-cpio-big-differs", unpack.cpio_odc(large), lines=want)
    case.add("x-aar-big-differs", aar_link("a", big, 5) +
             aar_link("b", near, 5) + aar_link("c", big, 5), lines=want)
    # A file that its owner may not read is written at each path.
    closed = [item("a", 0o100200, data, 9, 2), item("b", 0o100200, data, 9, 2)]
    want = expected([E("a", "file", 0o200, data),
                     E("b", "file", 0o200, data)])
    case.add("x-cpio-unreadable-links", unpack.cpio_odc(closed), lines=want)
    case.add("x-cpio-unreadable-carrier",
             newc([dict(closed[0], data=b""), closed[1]]), lines=want)
    xip = [closed[0], dict(closed[1], data=b"NULLcanary" + bytes(490))]
    case.add("x-xip-unreadable-links",
             unpack.xip_archive(unpack.cpio_odc(xip)), lines=want)
    case.add("x-aar-unreadable-links",
             aar_link("a", data, 5, 0o200) + aar_link("b", None, 5, 0o200),
             lines=want)
    case.add("x-cpio-unreadable-max-size", unpack.cpio_odc(closed),
             options=["--max-size", "999"], status=1, error="--max-size",
             lines=expected([E("a", "file", 0o200, data)]))
    # A link to a file in a directory, and one that comes before the
    # directory has an entry.
    dirs = [item("d", 0o040755), item("d/a", 0o100644, data, 9, 2),
            item("e/f/b", 0o100644, data, 9, 2)]
    want = one_file([E("d/a", "file", 0o644, data),
                   E("e/f/b", "file", 0o644, data)],
                  others=[E("d", "dir", 0o755)])
    case.add("x-cpio-links-dirs", newc(dirs), lines=want)
    # The path of the first file again, as a link of it: nothing is linked.
    for name, path in (("x-cpio-link-to-itself", "a"),
                       ("x-cpio-link-to-itself-dir", "d/a")):
        again = item(path, 0o100644, data, 9, 2)
        case.add(name, unpack.cpio_odc([again, again]), status=1,
                 error="collides" if "/" in path else "",
                 lines=expected([E(path, "file", 0o644, data)]))
    # Cut off in the data of the second link: no link is made, and nothing
    # is left of it.
    pair = [item("a", 0o100644, data, 9, 2), item("b", 0o100644, data, 9, 2)]
    odc = unpack.cpio_odc(pair)
    cut = odc[:odc.index(data, odc.index(data) + 1) + 250]
    # Two passes read a cpio file: nothing is written. One pass reads an .xip.
    case.add("x-cpio-links-cut", cut, status=1, lines=[])
    case.add("x-xip-links-cut", unpack.xip_archive(cut), status=1,
             lines=expected([a]))
    stream = aar_link("a", data, 5) + aar_link("b", data, 5)
    case.add("x-aar-links-cut", stream[:-250], status=1, lines=expected([a]))
    # XAR: the link can come before the entry with the data.
    two = [E("one", "file", 0o640, data, mtime=1700000500),
           E("two", "file", 0o644, data)]
    case.add("x-xar-hardlinks-link-first", unpack.xar_archive(
        two, links={"one": "two"}), lines=one_file(two))
    case.add("x-xar-hardlinks-closed", unpack.xar_archive(
        [E("one", "file", 0o200, data), E("two", "file", 0o200, data)],
        links={"two": "one"}),
        lines=expected([E("one", "file", 0o200, data),
                        E("two", "file", 0o200, data)]))
    # Packages: Payload and Scripts are archives of their own, and the same
    # numbers in both mean nothing. The whole package is counted before
    # anything is written.
    info = unpack.text_member("PackageInfo", "<pkg-info/>")

    def package(payload, scripts=None):
        members = [info, E("Payload", "file", 0o644,
                           gzip.compress(payload, 6, mtime=0))]
        if scripts:
            members.append(E("Scripts", "file", 0o644,
                             gzip.compress(scripts, 6, mtime=0)))
        return unpack.xar_archive(members)

    def view(*names):
        return [E("PackageInfo", "file", info.perm, info.data,
                  mtime=info.mtime)] + [
            E(n, "file", 0o644, other if n == "Payload/b" else data)
            for n in names] + [
            E(n, "dir", 0o755) for n in sorted(set(
                x.split("/")[0] for x in names))]

    pair = [item("a", 0o100644, data, 9, 2), item("b", 0o100644, data, 9, 2)]
    odc = unpack.cpio_odc(pair)
    want = expected(view("Payload/a", "Payload/b", "Scripts/a", "Scripts/b"))
    want = [line if line[1] != "Payload/b" else
            t_line(E("Payload/b", "file", 0o644, data)) for line in want]
    want += [hard("Payload/a", "Payload/b"), hard("Scripts/a", "Scripts/b")]
    case.add("x-pkg-links", package(odc, odc), lines=want)
    want = expected(view("Payload/a", "Payload/b"))
    want[[line[1] for line in want].index("Payload/b")] = t_line(
        E("Payload/b", "file", 0o644, data))
    want.append(hard("Payload/a", "Payload/b"))
    once = len(info.data) + len(data)
    case.add("x-pkg-links-max-size", package(odc),
             options=["--max-size", str(once)], lines=want)
    case.add("x-pkg-links-max-size-over", package(odc),
             options=["--max-size", str(once - 1)], status=1,
             error="--max-size", lines=[])
    differ = [pair[0], item("b", 0o100644, other, 9, 2)]
    case.add("x-pkg-differs-max-size", package(unpack.cpio_odc(differ)),
             options=["--max-size", str(once + len(other) - 1)], status=1,
             error="--max-size", lines=[])
    want = expected(view("Payload/a", "Payload/b"))
    case.add("x-pkg-differs", package(unpack.cpio_odc(differ)),
             options=["--max-size", str(once + len(other))], lines=want)
    # newc: the carrier is not selected, one copy is counted.
    last = [item(n, 0o100644, b"", 9, 3) for n in "bc"]
    last.append(item("d", 0o100644, data, 9, 3))
    want = one_file([E("Payload/b", "file", 0o644, data),
                   E("Payload/c", "file", 0o644, data)])
    case.add("x-pkg-newc-links-selected", package(newc(last)),
             args=["Payload/b", "Payload/c"],
             options=["--max-size", str(len(data))], lines=want)


def hostile_cases(case):
    f = lambda name, data=b"x": item(name, 0o100644, data, 1)  # noqa: E731
    d = lambda name, mode=0o755: item(name, 0o040000 | mode)  # noqa: E731
    s = lambda name, target: item(name, 0o120777, target.encode())  # noqa: E731

    # Names. All of these fail before anything is written.
    for name, path in (("abs", "/xc-unpack-test-absolute"),
                       ("dotdot", "../sentinel"),
                       ("dotdot-mid", "a/../../sentinel"),
                       ("dotdot-end", "a/.."),
                       ("dot-mid", "a/./b"),
                       ("empty-component", "a//b"),
                       ("long-component", "a/" + "x" * 256)):
        case.add("h-name-" + name,
                 newc([f("fine"), f(path), f("later")]), status=1,
                 lines=[])
    deep = "/".join(["d"] * 1025)
    case.add("h-name-deep", newc([f(deep)]), status=1, error="deeper",
             lines=[])
    case.add("h-name-nul", unpack.aar_stream([E("a\0b", "file", 0o644,
                                                b"x")]), status=1,
             error="NUL", lines=[])
    case.add("h-name-empty-file", newc([f("")]), status=1, lines=[])
    # The names are checked also if they are not selected.
    case.add("h-name-unselected", newc([f("good"), f("../sentinel")]),
             args=["good"], status=1, lines=[])

    case.add("h-name-dash", newc([f("-dash", b"d"), f("other")]),
             args=["-dash"],
             lines=[["T", "-dash", "file", "644", "1", sha256(b"d"),
                     "1700000000"]])

    # The names that are fine: a leading ./ and a trailing / of a directory.
    case.add("h-name-dot-slash",
             newc([d("./"), d("./a/"), f("./a/b"), f(".//c")]),
             lines=[["T", "a", "dir", "755", "0", "-", "1700000000"],
                    ["T", "a/b", "file", "644", "1", sha256(b"x"),
                     "1700000000"],
                    ["T", "c", "file", "644", "1", sha256(b"x"),
                     "1700000000"]])

    # Types.
    for name, mode in (("char", 0o020644), ("block", 0o060644),
                       ("fifo", 0o010644), ("socket", 0o140644),
                       ("unknown", 0o070644)):
        case.add("h-type-" + name, newc([f("fine"), item("dev", mode)]),
                 status=1, error="not extracted", lines=[])
    case.add("h-type-unselected", newc([f("fine"), item("dev", 0o010644)]),
             args=["fine"], lines=[["T", "fine", "file", "644", "1",
                                    sha256(b"x"), "1700000000"]])

    # A link that points out, and names below it.
    for name, order in (("link-first", 0), ("link-last", 1)):
        pair = [s("a", "../outside"), f("a/victim", b"overwritten")]
        if order:
            pair.reverse()
        case.add("h-" + name, newc(pair), status=1, error="collides",
                 lines=[["T", "a", "dir", "700", "0", "-", "?"],
                        ["T", "a/victim", "file", "644", "11",
                         sha256(b"overwritten"), "1700000000"]])
    case.add("h-link-abs", newc([s("a", "/tmp"), f("a/b")]), status=1,
             error="collides",
             lines=[["T", "a", "dir", "700", "0", "-", "?"],
                    ["T", "a/b", "file", "644", "1", sha256(b"x"),
                     "1700000000"]])
    # A link that is only a link may point anywhere.
    case.add("h-link-outside-ok",
             newc([s("out", "../outside"), s("abs", "/etc"),
                   s("up", "../../..")]),
             lines=[["T", "out", "symlink", "-", "0", "../outside",
                     "1700000000"],
                    ["T", "abs", "symlink", "-", "0", "/etc", "1700000000"],
                    ["T", "up", "symlink", "-", "0", "../../..",
                     "1700000000"]])
    case.add("h-link-empty-target", newc([s("a", "")]), status=1,
             error="empty", lines=[])

    # Collisions inside the archive.
    case.add("h-dup-file", newc([f("x", b"one"), f("x", b"two")]), status=1,
             error="collides",
             lines=[["T", "x", "file", "644", "3", sha256(b"one"),
                     "1700000000"]])
    case.add("h-file-then-dir", newc([f("a", b"one"), f("a/b", b"two")]),
             status=1, error="collides",
             lines=[["T", "a", "file", "644", "3", sha256(b"one"),
                     "1700000000"]])
    case.add("h-dir-then-file", newc([d("a"), f("a", b"two")]), status=1,
             error="collides",
             lines=[["T", "a", "dir", "700", "0", "-", "?"]])
    case.add("h-dup-dir", newc([d("a"), d("a")]), status=1, error="twice",
             lines=[["T", "a", "dir", "700", "0", "-", "?"]])
    case.add("h-dir-after-content", newc([f("a/b"), d("a", 0o750)]),
             lines=[["T", "a", "dir", "750", "0", "-", "1700000000"],
                    ["T", "a/b", "file", "644", "1", sha256(b"x"),
                     "1700000000"]])
    case.add("h-dup-link", newc([s("a", "x"), s("a", "y")]), status=1,
             error="collides",
             lines=[["T", "a", "symlink", "-", "0", "x", "1700000000"]])
    # Names that a case-insensitive or normalizing file system treats as one.
    # The test checks that nothing was overwritten.
    case.add("h-case", newc([f("Foo", b"upper"), f("foo", b"lower")]),
             lines=[])
    case.add("h-case-dir",
             newc([f("Dir/one", b"upper"), f("dir/two", b"lower")]),
             lines=[])
    case.add("h-unicode",
             newc([f("é", b"composed"), f("é", b"decomposed")]),
             lines=[])

    # Modes: the special bits are not set, a directory can have no access.
    case.add("h-modes",
             newc([item("suid", 0o104755, b"s"), item("sgid", 0o102755, b"g"),
                   item("sticky", 0o101777, b"t"),
                   item("all", 0o107777, b"a"), d("tmp", 0o1777),
                   d("sg", 0o2755)]),
             lines=[["T", "suid", "file", "755", "1", sha256(b"s"),
                     "1700000000"],
                    ["T", "sgid", "file", "755", "1", sha256(b"g"),
                     "1700000000"],
                    ["T", "sticky", "file", "777", "1", sha256(b"t"),
                     "1700000000"],
                    ["T", "all", "file", "777", "1", sha256(b"a"),
                     "1700000000"],
                    ["T", "tmp", "dir", "777", "0", "-", "1700000000"],
                    ["T", "sg", "dir", "755", "0", "-", "1700000000"]])
    case.add("h-dir-0000",
             newc([d("a", 0), f("a/f"), d("a/b", 0o500), d("a/b/c", 0),
                   f("a/b/c/g"), s("a/lnk", "f")]),
             lines=[["T", "a", "dir", "0", "0", "-", "1700000000"],
                    ["T", "a/f", "file", "644", "1", sha256(b"x"),
                     "1700000000"],
                    ["T", "a/b", "dir", "500", "0", "-", "1700000000"],
                    ["T", "a/b/c", "dir", "0", "0", "-", "1700000000"],
                    ["T", "a/b/c/g", "file", "644", "1", sha256(b"x"),
                     "1700000000"],
                    ["T", "a/lnk", "symlink", "-", "0", "f", "1700000000"]])
    case.add("h-file-0000", newc([item("f", 0o100000, b"data")]),
             lines=[["T", "f", "file", "0", "4", sha256(b"data"),
                     "1700000000"]])

    # Apple Archive: a declared size that is not available.
    huge = aar.record([aar.u("TYP1", ord("F")), aar.p("PATP", "huge"),
                       aar.u("MOD2", 0o100644),
                       ("DATC", struct.pack("<Q", 1 << 40))])
    case.add("h-huge-size", huge, status=1, error="--max-size", lines=[])
    # Entries of an Apple Archive of an unknown type.
    odd = aar.record([aar.u("TYP1", ord("P")), aar.p("PATP", "pipe"),
                      aar.u("MOD2", 0o010644)])
    case.add("h-aar-type", odd, status=1, error="not extracted", lines=[])

    # XAR: hard links that do not lead to a regular file.
    ents = [E("target", "symlink", 0o777, link="/etc/passwd"),
            E("dir", "dir", 0o755), E("copy", "file", 0o644, b"")]
    case.add("h-xar-link-to-symlink",
             xar_with_link_id(ents, {"copy": "1"}), status=1,
             error="does not refer to the original", lines=[])
    case.add("h-xar-link-to-dir", xar_with_link_id(ents, {"copy": "2"}),
             status=1, error="does not refer to the original", lines=[])
    case.add("h-xar-link-missing", xar_with_link_id(ents, {"copy": "999"}),
             status=1, error="does not exist", lines=[])
    cyc = [E("a", "file", 0o644, b""), E("b", "file", 0o644, b"")]
    case.add("h-xar-link-cycle", xar_with_link_id(cyc, {"a": "2", "b": "1"}),
             status=1, error="does not refer to the original", lines=[])
    # A symbolic link in a XAR archive that is named like a directory above.
    case.add("h-xar-dotdot", unpack.xar_archive(
        [E("..", "dir", 0o755), E("../x", "file", 0o644, b"x")]), status=1,
        lines=[])

    # Failures. The CRC of a gzip file is found by the first pass, before
    # anything is written.
    entries = unpack.tree()
    items = unpack.cpio_entries(entries)
    nc = newc(items)
    gz = gzip.compress(nc, 6, mtime=0)
    case.add("h-gzip-cut", gz[:len(gz) - 40000], status=1,
             error="ends too early", lines=[], options=["--format",
                                                        "gzip-cpio"])
    bad = bytearray(gz)
    bad[-8] ^= 1
    case.add("h-gzip-bad-crc", bytes(bad), status=1, lines=[])
    # A segment of an AEA file that is wrong when it is decoded, in the data
    # of the last file: the files before it stay, the file that was being
    # written is removed, and the directories are not finished.
    notime = unpack.aar_stream(entries, with_time=False)
    raw = unpack.aea.build(notime, 4096, 4, raw=True)
    at = raw.find(entries[-1].data[1000:1032])
    assert at > 0
    damaged = bytearray(raw)
    damaged[at] ^= 0xff
    done = [e for e in entries if e.path in ("d", "d/a.txt", "d/empty",
                                             "d/run", "d/tab\tname",
                                             "d/back\\slash")]
    case.add("h-aea-bad-segment", bytes(damaged), status=1,
             lines=expected(done, mtime="-", failed=True))
    ordered = unpack.xar_document_order(entries)
    case.add("h-xar-bad-member", unpack.xar_archive(
        ordered, bad_checksum="big.bin"), status=1, error="damaged",
        lines=expected([e for e in ordered if e.path != "big.bin"],
                       failed=True))

    # Packages: the names of a cpio archive are checked before anything is
    # written, and what cannot be read stops the first pass.
    info = [unpack.text_member("PackageInfo", "<pkg-info/>")]
    for name, path in (("dotdot", "../sentinel"), ("deep-dotdot", "a/../../x"),
                       ("empty", "a//b")):
        members = info + [E("Payload", "file", 0o644, unpack.payload_bytes(
            [E("fine", "file", 0o644, b"x"), E(path, "file", 0o644, b"x")],
            "gzip"))]
        case.add("h-pkg-name-" + name, unpack.xar_archive(members),
                 status=1, lines=[])
    raw = unpack.cpio_odc([item("/xc-unpack-test-absolute", 0o100644, b"x",
                                1)])
    case.add("h-pkg-name-abs", unpack.xar_archive(info + [
        E("Payload", "file", 0o644, gzip.compress(raw, 6, mtime=0))]),
        status=1, lines=[])
    good = unpack.payload_bytes(unpack.tree(), "gzip")
    case.add("h-pkg-cut-payload", unpack.xar_archive(info + [
        E("Payload", "file", 0o644, good[:len(good) // 2])]), status=1,
        error="cannot be decoded", lines=[])
    # A cpio archive that is cut off late (after the first 64 KiB, so that
    # it is recognized): the first pass finds it, nothing is written.
    case.add("h-pkg-late-cut", unpack.xar_archive(info + [
        E("Payload", "file", 0o644, good[:len(good) * 3 // 4])]), status=1,
        lines=[])
    # The second cpio archive is bad, so the first one is not written either.
    case.add("h-pkg-second-cut", unpack.xar_archive(
        [info[0], E("Payload", "file", 0o644, good),
         E("Scripts", "file", 0o644, good[:len(good) // 2])]), status=1,
        lines=[])
    # The same name twice: in the archive and from a member of the table.
    twice = unpack.payload_bytes([E("a", "file", 0o644, b"1"),
                                  E("a", "file", 0o644, b"2")], "plain")
    case.add("h-pkg-collision", unpack.xar_archive(
        [E("Payload", "file", 0o644, twice)]), status=1, error="collides",
        lines=[])
    for part in ("Payload", "Scripts"):
        members = info + [E("Payload", "file", 0o644, good)]
        if part == "Scripts":
            members.append(E(part, "file", 0o644, good))
        for field in ("bad_archived", "bad_checksum", "size_lie"):
            data = unpack.xar_archive(members, **{field: part})
            case.add("h-pkg-" + part + "-" + field, data, status=1)
            if field == "size_lie":
                case.add("h-pkg-" + part + "-size-unchecked", data,
                         status=1, options=["--no-verify"])

    def package(items):
        return unpack.xar_archive(info + [
            E("Payload", "file", 0o644, newc(items))])

    for key, name, mode in (("dot", ".", 0o100644), ("root", "/", 0o40755),
                            ("slashes", "a//", 0o100644)):
        case.add("h-pkg-" + key, package([item(name, mode)]), status=1)
    first = item("a", 0o100644, b"1")
    for key, target in (("empty", b""), ("nul", b"a\0b")):
        case.add("h-pkg-link-" + key, package([
            first, item("link", 0o120777, target)]), status=1)
    case.add("h-pkg-root-last", package([first, item(".", 0o40751)]),
             lines=expected(info + [E("Payload", "dir", 0o751),
                                    E("Payload/a", "file", 0o644, b"1")]))
    members = info + [E("Payload", "file", 0o644, good),
                      E("Bom", "file", 0o644, b"data")]
    case.add("h-pkg-range", unpack.xar_archive(members)[:-1], status=1)
    case.add("h-pkg-decoded", unpack.xar_archive(
        members, compress_paths=("Bom",), bad_checksum="Bom"), status=1)
    case.add("h-pkg-limit-links", package([
        item("a", 0o100644, b"", 3, 2),
        item("b", 0o100644, b"hello", 3, 2)]),
        options=["--max-size", "4"], args=["Payload"], status=1)

    # A hard-link group whose carrier is not selected is in the model cases.
    # A deep tree that is still allowed.
    path = "/".join(["x%d" % i for i in range(200)])
    case.add("h-deep-ok", newc([f(path + "/file", b"deep")]),
             lines=expected([E(path + "/file", "file", 0o644, b"deep")]))


def xar_with_link_id(entries, links):
    """A XAR archive in which the paths of 'links' are hard links to the ids
    that it maps them to, which need not exist."""
    return unpack.xar_archive(entries, raw_links=links)


def write(directory):
    os.makedirs(directory, exist_ok=True)
    case = Case(directory)
    model_cases(case)
    link_cases(case)
    aar_link_cases(case)
    hostile_cases(case)
    with open(os.path.join(directory, "x-cases.list"), "w") as f:
        f.write("\n".join(case.names) + "\n")
