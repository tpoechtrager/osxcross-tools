# Test data for image/apfs: APFS containers that a small writer makes from a
# description of the files, so that the expected result is known without the
# code that is tested. The writer follows the Apple File System Reference
# (2020-06-22) and what was measured on images of macOS 27 where the two
# differ: the directory hash has no terminating zero and no final complement,
# times are signed, hashed trees name their children relative to the root,
# the data hashes of a compressed file cover its uncompressed content, and
# attributes that are data streams have data hashes too.
#
# Containers have a ring of checkpoints, object maps and trees of as many
# levels as the node limits of a case ask for, plain and sealed volumes, both
# kinds of directory keys, extended fields, embedded attributes and data
# streams, HFS compression, hard links, clones and sparse files.
#
# The case files are the container (<name>.in) and the expected listing of its
# first volume (<name>.out) in the format of xc-unpack "ls -s": path, type,
# mode (octal), uid, gid, mtime, size, inode of a hard linked file, storage
# and the SHA-1 of the content (or the target of a symbolic link), separated
# by tabs. The other volumes of a case are in <name>.vol2.out and so on. The
# format column of the manifest says what a reader has to do:
#   apfs          read it and list it as expected
#   apfs-udif     the same, a container in a UDIF image with a GPT
#   apfs-damaged  fail: the container is malformed
#   apfs-refused  fail: the volume needs a feature that is not read
# A case that is refused or damaged in one file still has a listing when the
# rest can be read (<name>.out is missing then, as for the other errors).
#
# If 7z is installed, the writer checks that it reads the valid containers
# (7z checks the checksums and, of a sealed volume, the hashes of the nodes
# and of plain files, not those of compressed files). See SKIP_7Z for what it
# does not read.

import hashlib
import itertools
import plistlib
import shutil
import struct
import subprocess
import tempfile
import unicodedata
import uuid
import zlib

from . import common, hfsplus, lzfse, lzvn, udif

BS = 4096
XID = 100                  # transaction of the newest checkpoint
FIRST_INODE = 16
SECOND = 10 ** 9

# object types
NX_SUPERBLOCK, BTREE, NODE_TYPE, OMAP, CHECKPOINT_MAP = 1, 2, 3, 0xb, 0xc
FS, FSTREE, INTEGRITY, FEXT_TREE = 0xd, 0xe, 0x1e, 0x1f
PHYSICAL, EPHEMERAL = 0x40000000, 0x80000000
OMAP_SUBTYPE = OMAP

# record types
INODE, XATTR, SIBLING_LINK, DSTREAM_ID, FILE_EXTENT, DIR_REC = 3, 4, 5, 6, 8, 9
SIBLING_MAP, FILE_INFO = 12, 13

# flags of trees and nodes
BT_SEQUENTIAL, BT_PHYSICAL, BT_NONALIGNED = 0x2, 0x10, 0x40
BT_HASHED, BT_NOHEADER = 0x80, 0x100
NODE_ROOT, NODE_LEAF, NODE_FIXED, NODE_HASHED, NODE_NOHEADER = 1, 2, 4, 8, 16

# volume flags
CASE_INSENSITIVE, DATALESS_SNAPS, ENC_ROLLED = 0x1, 0x2, 0x4
NORM_INSENSITIVE, INCOMPLETE_RESTORE = 0x8, 0x10
SEALED, RESERVED_40 = 0x20, 0x40
FS_UNENCRYPTED, FS_ONEKEY = 0x1, 0x8
NX_VERSION2, NX_FUSION = 0x2, 0x100

# inode flags
INODE_WAS_CLONED, INODE_FINDER_INFO, INODE_SPARSE = 0x10, 0x100, 0x200
INODE_EVER_CLONED, INODE_HAS_RSRC, INODE_NO_RSRC = 0x400, 0x4000, 0x8000
INODE_UNCOMPRESSED = 0x40000
UF_COMPRESSED = 0x20
SF_DATALESS = 0x40000000

XF_NAME, XF_DSTREAM, XF_SPARSE_BYTES = 4, 8, 13
DREC_SIBLING_ID = 1

SYMLINK_ATTR = "com.apple.fs.symlink"
DECMPFS_ATTR = "com.apple.decmpfs"
RSRC_ATTR = "com.apple.ResourceFork"
MAX_EMBEDDED = 3804

IFMT = {"dir": 0o040000, "file": 0o100000, "symlink": 0o120000,
        "fifo": 0o010000}
DT = {"dir": 4, "file": 8, "symlink": 10, "fifo": 1}

APFS_TYPE_GUID = uuid.UUID("7C3457EF-0000-11AA-AA11-00306543ECAC")


def u16(n):
    return struct.pack("<H", n)


def u32(n):
    return struct.pack("<I", n)


def u64(n):
    return struct.pack("<Q", n & 0xffffffffffffffff)


def pad8(data):
    return data + bytes(-len(data) % 8)


def fletcher64(block):
    """The checksum of an object: of everything after the 8 bytes of it."""
    words = struct.unpack("<%dI" % ((len(block) - 8) // 4), block[8:])
    sums = list(itertools.accumulate(words))
    s1 = sums[-1] % 0xffffffff
    s2 = sum(sums) % 0xffffffff
    c1 = 0xffffffff - (s1 + s2) % 0xffffffff
    c2 = 0xffffffff - (s1 + c1) % 0xffffffff
    return u32(c1) + u32(c2)


def make_object(body, oid, xid, kind, subtype=0, size=BS):
    """body: the bytes after the 32 byte header."""
    block = bytearray(size)
    block[8:32] = u64(oid) + u64(xid) + u32(kind) + u32(subtype)
    block[32:32 + len(body)] = body
    block[0:8] = fletcher64(bytes(block))
    return bytes(block)


CRC_TABLE = []
for _n in range(256):
    for _ in range(8):
        _n = (_n >> 1) ^ (0x82f63b78 if _n & 1 else 0)
    CRC_TABLE.append(_n)


def name_hash(name, fold):
    """The 22 bit hash of a directory key: CRC-32C of the decomposed (and on
    a case-insensitive volume case folded) name as UTF-32, without the
    terminating zero and without the final complement."""
    text = unicodedata.normalize("NFD", name)
    if fold:
        text = unicodedata.normalize("NFD", text.casefold())
    crc = 0xffffffff
    for b in text.encode("utf-32-le"):
        crc = (crc >> 8) ^ CRC_TABLE[(crc ^ b) & 0xff]
    return crc & 0x3fffff


def xfields(fields):
    """An extended field blob from (type, flags, data)."""
    head = b""
    body = b""
    for kind, flags, data in fields:
        head += struct.pack("<BBH", kind, flags, len(data))
        body += pad8(data)
    return u16(len(fields)) + u16(len(body)) + head + body


def decmpfs(kind, size, payload):
    return b"fpmc" + struct.pack("<IQ", kind, size) + payload


class Item:
    """A file system object of the description."""

    def __init__(self, path, kind, **kw):
        self.path = path
        self.kind = kind                    # dir, file, symlink, fifo
        self.content = kw.pop("content", b"")
        self.target = kw.pop("target", "")
        self.mode = kw.pop("mode", 0o644 if kind == "file" else 0o755)
        self.uid = kw.pop("uid", 501)
        self.gid = kw.pop("gid", 20)
        self.mtime = kw.pop("mtime", 1400000000 * SECOND)   # nanoseconds
        # None, "zlib-attr", "zlib-attr-stored", "zlib-rsrc", "lzvn-attr",
        # "lzvn-attr-stored", "lzvn-rsrc", "lzfse-attr", "lzfse-rsrc",
        # "type9" (stored in the attribute), "unknown-type"
        self.compress = kw.pop("compress", None)
        self.stream_decmpfs = kw.pop("stream_decmpfs", False)
        self.attrs = kw.pop("attrs", [])            # [(name, value)]
        self.link = kw.pop("link", None)            # path of the first name
        self.clone_of = kw.pop("clone_of", None)    # path of the original
        # A clone that was written to: it has a data stream of its own and
        # shares the blocks that did not change with the original.
        self.changed_from = kw.pop("changed_from", None)
        self.holes = kw.pop("holes", [])            # [(start, end)] in bytes
        self.fragments = kw.pop("fragments", 1)
        self.bsd_flags = kw.pop("bsd_flags", 0)
        # Changes the resource fork of a compressed file.
        self.fork_hook = kw.pop("fork_hook", None)
        assert not kw, kw
        for start, end in self.holes:
            assert start % BS == 0 and (end % BS == 0 or
                                        end == len(self.content))
            assert not any(self.content[start:end])
        # set by the builder
        self.oid = 0
        self.private = 0
        self.extents = []                   # [(logical, length, block)]
        self.streams = {}                   # attribute name -> oid

    @property
    def name(self):
        return self.path.rpartition("/")[2]

    @property
    def parent(self):
        return self.path.rpartition("/")[0]


class Volume:
    def __init__(self, name="Fixture", case_sensitive=False, sealed=False,
                 **kw):
        self.name = name
        self.sealed = sealed
        self.case_sensitive = case_sensitive
        # The hashed directory keys are used when the volume is insensitive to
        # normalization (which includes case-insensitive volumes); "plain_keys"
        # is the volume with neither flag.
        self.plain_keys = kw.pop("plain_keys", False)
        self.leaf_max = kw.pop("leaf_max", 0)       # records per node, 0: all
        self.index_max = kw.pop("index_max", 0)
        self.omap_max = kw.pop("omap_max", 0)
        self.encrypted = kw.pop("encrypted", False)
        self.role = kw.pop("role", 0)
        self.snapshots = kw.pop("snapshots", 0)
        self.extra_incompat = kw.pop("extra_incompat", 0)
        self.hash_type = kw.pop("hash_type", 1)     # SHA-256
        self.broken_xid = kw.pop("broken_xid", 0)
        self.root_to_xid = kw.pop("root_to_xid", 0)
        self.revert_to_xid = kw.pop("revert_to_xid", 0)
        self.stale_omap = kw.pop("stale_omap", False)
        assert not kw, kw
        self.items = []
        # Damage hooks, all called before the checksums and hashes are made
        # except where noted: see the cases below.
        self.records_hook = None    # (builder, records) -> records
        self.inode_hook = None      # (item, fields dict)
        self.drec_hook = None       # (item, fields dict)
        self.extents_hook = None    # (item, list) -> list
        self.fext_hook = None       # (records) -> records
        self.node_hook = None       # (tree, level, index, bytearray)
        self.omap_hook = None       # (entries) -> entries, volume object map
        self.sb_hook = None         # (bytearray) of the superblock
        self.integrity_hook = None  # (bytearray) of the integrity object
        self.info_hook = None       # (records of data hashes) -> records

    def add(self, path, kind="file", **kw):
        item = Item(path, kind, **kw)
        self.items.append(item)
        return item

    def item(self, path):
        for item in self.items:
            if item.path == path:
                return item
        raise KeyError(path)

    @property
    def incompat(self):
        flags = self.extra_incompat
        if not self.plain_keys:
            flags |= (NORM_INSENSITIVE if self.case_sensitive
                      else CASE_INSENSITIVE)
        if self.sealed:
            flags |= SEALED
        return flags

    def key_order(self):
        return sorted(self.items, key=lambda i: i.path)

    # --- the expected listing
    def listing(self):
        children = {}
        for item in self.items:
            children.setdefault(item.parent, []).append(item)
        by_path = {i.path: i for i in self.items}
        rows = []

        def walk(path):
            for item in sorted(children.get(path, []),
                               key=lambda i: i.name.encode("utf-8")):
                src = by_path[item.link] if item.link else item
                rows.append(self.row(item, src, by_path))
                if src.kind == "dir":
                    walk(item.path)

        walk("")
        return "".join(rows)

    def row(self, item, src, by_path):
        names = 1 + sum(1 for i in self.items if i.link == src.path)
        inode = src.oid if names > 1 else 0
        storage, size, extra = "plain", 0, ""
        if src.kind == "symlink":
            size = len(src.target.encode())
            extra = src.target
        elif src.kind == "file":
            size = len(src.content)
            extra = hashlib.sha1(src.content).hexdigest()
            if src.compress:
                if src.compress == "unknown-type":
                    storage, extra = "unsupported", "ERROR"
                elif src.compress.endswith("-rsrc"):
                    storage = "decmpfs-rsrc"
                else:
                    storage = "decmpfs-attr"
            if src.bsd_flags & SF_DATALESS:
                extra = "ERROR"
        kind = src.kind if src.kind in ("dir", "file", "symlink") else "other"
        return "%s\t%s\t%o\t%d\t%d\t%d\t%d\t%d\t%s\t%s\n" % (
            item.path, kind, IFMT[src.kind] | src.mode, src.uid, src.gid,
            src.mtime // SECOND, size, inode, storage, extra)


class Container:
    """Builds the blocks of a container. 'history' is a list of older lists of
    volumes: they get the checkpoints before the newest one."""

    def __init__(self, volumes, history=(), ring=8, start=0, **kw):
        self.volumes = volumes
        self.history = list(history)
        self.ring = ring
        self.start = start                  # ring index of the oldest map
        self.block0 = kw.pop("block0", -1)  # which checkpoint block 0 copies
        self.nx_incompat = kw.pop("nx_incompat", NX_VERSION2)
        self.nx_features = kw.pop("nx_features", 0)
        self.noncontiguous = kw.pop("noncontiguous", False)
        assert not kw, kw
        self.nx_hook = None         # (state index, bytearray)
        self.ck_hook = None         # (bytes of the finished container)
        self.com_hook = None        # (entries) -> entries, container omap

    # --- blocks
    def alloc(self, count=1):
        at = len(self.blocks)
        self.blocks.extend(bytes(BS) for _ in range(count))
        return at

    def put(self, at, data):
        assert len(data) % BS == 0
        for i in range(len(data) // BS):
            self.blocks[at + i] = data[i * BS:(i + 1) * BS]

    def store(self, data):
        """New blocks with the data; returns the first."""
        count = max(1, (len(data) + BS - 1) // BS)
        at = self.alloc(count)
        self.put(at, data + bytes(count * BS - len(data)))
        return at

    # --- trees
    def btree(self, records, subtype, xid, fixed=None, leaf_max=0,
              index_max=0, hashed=False, oid_alloc=None, hook=None,
              tree_name=""):
        """A tree of the records [(key, value)], which are in order. 'fixed'
        is (key size, value size). With 'oid_alloc' the tree is virtual and
        the nodes get the object identifiers that it returns, else it is
        physical. Returns (root identifier, root block number, [(oid, block,
        flags)] of the nodes, root hash)."""
        header = 56
        footer = 40
        entry = 4 if fixed else 8
        index_size = 40 if hashed else 8

        def split(sizes, limit):
            groups, current, used = [], [], 0
            for i, size in enumerate(sizes):
                if current and (used + size > BS - header - footer or
                                (limit and len(current) >= limit)):
                    groups.append(current)
                    current, used = [], 0
                current.append(i)
                used += size
            groups.append(current)
            return groups

        # the structure: which record goes into which node
        keys = [k for k, _ in records]
        levels = [split([entry + len(k) + len(v) for k, v in records],
                        leaf_max)]
        level_keys = [keys]
        while len(levels[-1]) > 1:
            below = levels[-1]
            firsts = [level_keys[-1][g[0]] for g in below]
            level_keys.append(firsts)
            limit = index_max or 0
            levels.append(split([entry + len(k) + index_size for k in firsts],
                                limit))
            assert len(levels[-1]) < len(below), "index nodes do not shrink"

        # identifiers, the root first
        total = sum(len(l) for l in levels)
        first_block = self.alloc(total)
        ids = []
        block = first_block
        for level in reversed(range(len(levels))):
            row = []
            for _ in levels[level]:
                oid = oid_alloc() if oid_alloc else block
                row.append((oid, block))
                block += 1
            ids.insert(0, row)
        root_oid, root_block = ids[-1][0]

        nodes = []
        hashes = []
        for level, groups in enumerate(levels):
            new_hashes = []
            for n, group in enumerate(groups):
                oid, at = ids[level][n]
                root = level == len(levels) - 1
                if level == 0:
                    pairs = [records[i] for i in group]
                else:
                    pairs = []
                    for i in group:
                        child = ids[level - 1][i][0]
                        if hashed:
                            value = u64(child - root_oid) + hashes[i]
                        else:
                            value = u64(child)
                        pairs.append((level_keys[level][i], value))

                flags = (NODE_ROOT if root else 0) | \
                    (NODE_LEAF if level == 0 else 0) | \
                    (NODE_FIXED if fixed else 0)
                if hashed:
                    flags |= NODE_HASHED | NODE_NOHEADER
                toc = b""
                key_area = b""
                value_area = b""
                for key, value in pairs:
                    value_end = len(value_area) + len(value)
                    if fixed:
                        toc += struct.pack("<HH", len(key_area), value_end)
                    else:
                        toc += struct.pack("<HHHH", len(key_area), len(key),
                                           value_end, len(value))
                    key_area += key
                    value_area = value + value_area
                end = BS - (footer if root else 0)
                node = bytearray(BS)
                free = end - header - len(toc) - len(key_area) - \
                    len(value_area)
                assert free >= 0, "node is full"
                node[32:56] = struct.pack(
                    "<HHIHHHHHHHH", flags, level, len(pairs), 0, len(toc),
                    len(key_area), free, 0xffff, 0, 0xffff, 0)
                node[56:56 + len(toc)] = toc
                k = 56 + len(toc)
                node[k:k + len(key_area)] = key_area
                node[end - len(value_area):end] = value_area
                if root:
                    bt = BT_SEQUENTIAL
                    if not oid_alloc:
                        bt |= BT_PHYSICAL
                    if not fixed:
                        bt |= BT_NONALIGNED
                    if hashed:
                        bt |= BT_HASHED | BT_NOHEADER
                    ksize, vsize = fixed or (0, 0)
                    node[BS - footer:] = struct.pack(
                        "<IIIIIIQQ", bt, BS, ksize, vsize,
                        max([len(k) for k, _ in records] + [0]),
                        max([len(v) for _, v in records] + [0]),
                        len(records), total)
                if not hashed:
                    kind = (BTREE if root else NODE_TYPE) | \
                        (0 if oid_alloc else PHYSICAL)
                    node[8:32] = u64(oid) + u64(xid) + u32(kind) + \
                        u32(subtype)
                if hook:
                    hook(tree_name, level, n, node)
                if not hashed:
                    node[0:8] = fletcher64(bytes(node))
                node = bytes(node)
                self.put(at, node)
                self.node_blocks[(tree_name, level, n)] = at
                new_hashes.append(hashlib.sha256(node).digest())
                nodes.append((oid, at, 8 if hashed else 0))
            hashes = new_hashes
        return root_oid, root_block, nodes, hashes[0]

    def omap(self, entries, xid, flags=0, omap_max=0, hook=None,
             tree_name="omap"):
        """An object map of the entries [(oid, xid, flags, size, block)].
        Returns the block of the object."""
        records = [(u64(o) + u64(x), u32(f) + u32(s) + u64(p))
                   for o, x, f, s, p in sorted(entries)]
        _, root, _, _ = self.btree(records, OMAP_SUBTYPE, xid, fixed=(16, 16),
                                   leaf_max=omap_max, index_max=omap_max,
                                   hook=hook, tree_name=tree_name)
        at = self.alloc()
        body = u32(flags) + u32(0) + u32(PHYSICAL | BTREE) + \
            u32(PHYSICAL | BTREE) + u64(root) + u64(0) + u64(0) + u64(0)
        self.put(at, make_object(body, at, xid, PHYSICAL | OMAP))
        return at

    # --- a volume
    def allocate_data(self, item):
        """Extents for the content of a file, with the data in its blocks.
        'holes' become extents with block 0."""
        size = len(item.content)
        total = (size + BS - 1) // BS * BS
        cuts = [0]
        for start, end in item.holes:
            cuts += [start, (end + BS - 1) // BS * BS]
        cuts.append(total)
        cuts = sorted(set(c for c in cuts if c <= total))
        holes = [(s, (e + BS - 1) // BS * BS) for s, e in item.holes]
        extents = []
        for start, end in zip(cuts, cuts[1:]):
            if any(s <= start and end <= e for s, e in holes):
                extents.append((start, end - start, 0))
                continue
            blocks = (end - start) // BS
            per = max(1, blocks // item.fragments)
            done = 0
            count = 0
            while done < blocks:
                n = min(per, blocks - done) if count < item.fragments - 1 \
                    else blocks - done
                at = self.store(item.content[start + done * BS:
                                             start + (done + n) * BS])
                extents.append((start + done * BS, n * BS, at))
                if item.fragments > 1:
                    self.alloc()            # no neighbours
                done += n
                count += 1
        return extents

    def change_data(self, item, original):
        """Extents of a changed clone, one per block: the blocks of the
        original where the content is the same, new ones elsewhere."""
        assert not original.holes and original.fragments == 1
        assert len(item.content) == len(original.content)
        extents = []
        for at in range(0, len(item.content), BS):
            part = item.content[at:at + BS]
            if part == original.content[at:at + BS]:
                block = original.extents[0][2] + at // BS
            else:
                block = self.store(part)
            if extents and extents[-1][2] + extents[-1][1] // BS == block:
                extents[-1] = (extents[-1][0], extents[-1][1] + BS,
                               extents[-1][2])
            else:
                extents.append((at, BS, block))
        return extents

    def allocate_stream(self, value):
        total = (len(value) + BS - 1) // BS * BS
        if not total:
            return []
        return [(0, total, self.store(value))]

    def compressed(self, item):
        """The decmpfs attribute and the resource fork (or None)."""
        data = item.content
        size = len(data)
        kind = item.compress
        if kind == "zlib-attr":
            return decmpfs(3, size, zlib.compress(data)), None
        if kind == "zlib-attr-stored":
            return decmpfs(3, size, b"\xff" + data), None
        if kind == "lzvn-attr":
            return decmpfs(7, size, lzvn.compress(data)), None
        if kind == "lzvn-attr-stored":
            return decmpfs(7, size, b"\x06" + data), None
        if kind == "lzfse-attr":
            return decmpfs(11, size, lzfse.encode(data)), None
        if kind == "type9":
            return decmpfs(9, size, b"\xcc" + data), None
        if kind == "unknown-type":
            return decmpfs(99, size, data), None
        if kind == "zlib-rsrc":
            return decmpfs(4, size, b""), hfsplus.resource_fork(data)
        if kind == "lzvn-rsrc":
            return decmpfs(8, size, b""), hfsplus.chunk_fork(data,
                                                            lzvn.compress)
        if kind == "lzfse-rsrc":
            return decmpfs(12, size, b""), hfsplus.chunk_fork(
                data, lzfse.encode, marker=b"\xff")
        raise ValueError(kind)

    def build_volume(self, volume, index, xid):
        """Returns the block of the volume superblock."""
        next_oid = [0x1000 + 0x1000 * index]

        def new_oid():
            next_oid[0] += 1
            return next_oid[0]

        # inode numbers
        items = volume.items
        by_path = {i.path: i for i in items}
        number = FIRST_INODE
        for item in items:
            item.streams = {}
            item.extents = []
            if not item.link:
                item.oid = number
                number += 1
        for item in items:
            if item.link:
                item.oid = by_path[item.link].oid
        children = {}
        for item in items:
            children.setdefault(item.parent, []).append(item)
        names = {}                      # oid -> items with that inode
        for item in items:
            names.setdefault(item.oid, []).append(item)
        siblings = {}                   # item path -> sibling id
        for oid, group in names.items():
            if len(group) > 1:
                for item in group:
                    siblings[item.path] = number
                    number += 1

        records = []            # [sort key, key, value]
        fext = []               # (private id, logical, length, block)
        info = []               # (oid, lba, hashed blocks, hash)
        refcnt = {}

        def key(oid, kind, tail=b""):
            return u64(kind << 60 | oid) + tail

        def add(oid, kind, order, value, tail=b""):
            records.append([(oid, kind, order), key(oid, kind, tail), value])

        def data_hashes(oid, extents, content):
            """Hashes of 4 blocks of the content at a time. Only the ranges
            that have blocks are hashed."""
            total = (len(content) + BS - 1) // BS * BS
            padded = content + bytes(total - len(content))
            for start, length in extents:
                for at in range(start, start + length, 4 * BS):
                    part = padded[at:min(at + 4 * BS, start + length)]
                    info.append((oid, at, len(part) // BS,
                                 hashlib.sha256(part).digest()))

        def extent_records(owner, extents):
            for logical, length, block in extents:
                if volume.sealed:
                    fext.append((owner, logical, length, block))
                else:
                    add(owner, FILE_EXTENT, logical,
                        u64(length) + u64(block) + u64(0), u64(logical))

        def xattr(item, name, value, flags, stream=False, hashed=True):
            """'hashed': the stream has data hashes on a sealed volume. That
            is so for all but the forks of compressed files, whose hashes
            are those of the content. (The sealer of macOS 27 refuses a
            decmpfs attribute that is a stream.)"""
            raw = name.encode() + b"\0"
            if stream:
                oid = new_oid_low()
                item.streams[name] = oid
                extents = self.allocate_stream(value)
                extent_records(oid, extents)
                if volume.sealed and hashed:
                    data_hashes(oid, [e[:2] for e in extents], value)
                alloced = sum(e[1] for e in extents)
                xdata = u64(oid) + u64(len(value)) + u64(alloced) + \
                    u64(0) + u64(len(value)) + u64(0)
                flags |= 0x1
            else:
                xdata = value
                flags |= 0x2
            add(item.oid, XATTR, raw, u16(flags) + u16(len(xdata)) + xdata,
                u16(len(raw)) + raw)

        def new_oid_low():
            nonlocal number
            number += 1
            return number

        # the root directory and the private one, as macOS makes them
        for oid, parent, name in ((2, 1, "root"), (3, 1, "private-dir")):
            fields = dict(parent=parent, private=oid,
                          mtime=1400000000 * SECOND,
                          iflags=INODE_NO_RSRC, nlink=0, bsd=0, uid=0, gid=0,
                          mode=0o040755, usize=0,
                          xf=[(XF_NAME, 0x2, name.encode() + b"\0")])
            if oid == 2:
                fields["nlink"] = len(children.get("", []))
                fields.update(uid=501, gid=20)
            self.inode_record(records, oid, fields)
            self.drec_record(volume, records, parent, name, dict(
                child=oid, flags=DT["dir"], sibling=None), None)

        for item in items:
            parent = by_path[item.parent].oid if item.parent else 2
            fields = dict(child=item.oid,
                          flags=DT[by_path[item.link].kind if item.link
                                   else item.kind],
                          sibling=siblings.get(item.path), name=item.name)
            self.drec_record(volume, records, parent, item.name, fields, item)
            if item.path in siblings:
                sid = siblings[item.path]
                raw = item.name.encode() + b"\0"
                add(item.oid, SIBLING_LINK, sid,
                    u64(parent) + u16(len(raw)) + raw, u64(sid))
                add(sid, SIBLING_MAP, 0, u64(item.oid))

        for item in items:
            if item.link:
                continue
            group = names[item.oid]
            parent = by_path[item.parent].oid if item.parent else 2
            iflags = INODE_NO_RSRC
            bsd = item.bsd_flags
            private = item.oid
            usize = 0
            xf = [(XF_NAME, 0x2, item.name.encode() + b"\0")]
            dstream = None
            sparse = 0

            if item.kind == "file" and item.clone_of:
                original = by_path[item.clone_of]
                private = original.oid
                item.extents = original.extents
                iflags |= INODE_WAS_CLONED | INODE_EVER_CLONED
                refcnt[private] = refcnt.get(private, 1) + 1
                dstream = (len(item.content), item.extents)
            elif item.kind == "file" and item.changed_from:
                original = by_path[item.changed_from]
                item.extents = self.change_data(item, original)
                iflags |= INODE_EVER_CLONED
                dstream = (len(item.content), item.extents)
                refcnt.setdefault(private, 1)
            elif item.kind == "file" and item.compress:
                value, rsrc = self.compressed(item)
                bsd |= UF_COMPRESSED
                iflags |= INODE_UNCOMPRESSED
                usize = len(item.content)
                if rsrc is not None:
                    iflags = iflags & ~INODE_NO_RSRC | INODE_HAS_RSRC
                    if item.fork_hook:
                        rsrc = item.fork_hook(rsrc)
                    xattr(item, RSRC_ATTR, rsrc, 0, stream=True, hashed=False)
                    if volume.sealed:
                        total = (usize + BS - 1) // BS * BS
                        data_hashes(item.streams[RSRC_ATTR], [(0, total)],
                                    item.content)
                xattr(item, DECMPFS_ATTR, value, 0,
                      stream=item.stream_decmpfs or len(value) > MAX_EMBEDDED)
            elif item.kind == "file" and item.content \
                    and not item.bsd_flags & SF_DATALESS:
                item.extents = self.allocate_data(item)
                if volume.extents_hook:
                    item.extents = volume.extents_hook(item, item.extents)
                dstream = (len(item.content), item.extents)
                refcnt.setdefault(private, 1)
                sparse = sum(n for _, n, b in item.extents if not b)
            if item.kind == "symlink":
                xattr(item, SYMLINK_ATTR, item.target.encode() + b"\0", 0x4)
            for name, value in item.attrs:
                if name == "com.apple.FinderInfo":
                    iflags |= INODE_FINDER_INFO
                xattr(item, name, value, 0, stream=len(value) >= MAX_EMBEDDED)
                if name == RSRC_ATTR:
                    iflags = iflags & ~INODE_NO_RSRC | INODE_HAS_RSRC
            if any(item.path in (i.clone_of, i.changed_from) for i in items):
                iflags |= INODE_WAS_CLONED | INODE_EVER_CLONED
            if item.bsd_flags & SF_DATALESS and item.content:
                dstream = (len(item.content), [])
            if dstream:
                size, extents = dstream
                alloced = sum(n for _, n, _ in extents)
                written = sum(n for _, n, b in extents if b)
                xf.append((XF_DSTREAM, 0x20, struct.pack(
                    "<QQQQQ", size, alloced, 0, written, 0)))
            if sparse:
                iflags |= INODE_SPARSE
                xf.append((XF_SPARSE_BYTES, 0x20, u64(sparse)))
            nlink = len(group)
            if item.kind == "dir":
                nlink = len(children.get(item.path, []))
            fields = dict(parent=parent, private=private, mtime=item.mtime,
                          iflags=iflags, nlink=nlink, bsd=bsd, uid=item.uid,
                          gid=item.gid, mode=IFMT[item.kind] | item.mode,
                          usize=usize, xf=xf)
            if volume.inode_hook:
                volume.inode_hook(item, fields)
            self.inode_record(records, item.oid, fields)

        for item in items:
            if item.kind == "file" and item.extents and not item.link \
                    and not item.clone_of:
                extent_records(item.oid, item.extents)
                if volume.sealed:
                    data_hashes(item.oid,
                                [(l, n) for l, n, b in item.extents if b],
                                item.content)
        for private, count in refcnt.items():
            add(private, DSTREAM_ID, 0, u32(count))

        if volume.info_hook:
            info = volume.info_hook(info)
        for oid, lba, blocks, digest in info:
            word = 1 << 56 | lba
            add(oid, FILE_INFO, word,
                u16(blocks) + bytes([len(digest)]) + digest, u64(word))

        records.sort(key=lambda r: r[0])
        if volume.records_hook:
            records = volume.records_hook(self, records)

        omap_entries = []
        fext_root = 0
        if volume.sealed:
            fext.sort()
            pairs = [(u64(o) + u64(l), u64(n) + u64(b))
                     for o, l, n, b in fext]
            if volume.fext_hook:
                pairs = volume.fext_hook(pairs)
            _, fext_root, _, _ = self.btree(
                pairs, FEXT_TREE, xid, fixed=(16, 16),
                leaf_max=volume.leaf_max, index_max=volume.index_max,
                hook=volume.node_hook, tree_name="fext")

        root_oid, _, nodes, root_hash = self.btree(
            [(k, v) for _, k, v in records], FSTREE, xid,
            leaf_max=volume.leaf_max, index_max=volume.index_max,
            hashed=volume.sealed, oid_alloc=new_oid, hook=volume.node_hook,
            tree_name="fs")
        for oid, at, flags in nodes:
            omap_entries.append((oid, xid, flags, BS, at))

        integrity_oid = 0
        if volume.sealed:
            integrity_oid = new_oid()
            body = bytearray(96 + 32)
            struct.pack_into("<IIIIQ", body, 0, 2,
                             1 if volume.broken_xid else 0, volume.hash_type,
                             128, volume.broken_xid)
            body[96:128] = root_hash
            block = bytearray(make_object(bytes(body), integrity_oid, xid,
                                          INTEGRITY))
            if volume.integrity_hook:
                volume.integrity_hook(block)
                block[0:8] = fletcher64(bytes(block))
            omap_entries.append((integrity_oid, xid, 0, BS,
                                 self.store(bytes(block))))

        if volume.stale_omap:
            # An older and a newer (than the checkpoint) entry of the root
            # node that point at rubbish: neither may be used.
            junk = self.store(b"rubbish" * 500)
            omap_entries.append((root_oid, xid - 1, 0, BS, junk))
            omap_entries.append((root_oid, xid + 5, 0, BS, junk))

        if volume.omap_hook:
            omap_entries = volume.omap_hook(omap_entries)
        omap_block = self.omap(omap_entries, xid, omap_max=volume.omap_max,
                               hook=volume.node_hook, tree_name="omap")

        files = sum(1 for i in items if i.kind == "file" and not i.link)
        dirs = sum(1 for i in items if i.kind == "dir")
        symlinks = sum(1 for i in items if i.kind == "symlink")
        others = sum(1 for i in items if i.kind == "fifo")
        sb = bytearray(BS)
        sb[32:36] = b"APSB"
        struct.pack_into("<IQQQ", sb, 36, index, 0x2 if siblings else 0, 0,
                         volume.incompat)
        struct.pack_into("<IIIQQ", sb, 116, BTREE, PHYSICAL | BTREE,
                         PHYSICAL | BTREE, omap_block, root_oid)
        struct.pack_into("<QQQ", sb, 160, volume.revert_to_xid, 0,
                         number + 1)
        struct.pack_into("<QQQQQ", sb, 184, files, dirs, symlinks, others,
                         volume.snapshots)
        sb[240:256] = hashlib.sha256(volume.name.encode()).digest()[:16]
        flags = FS_ONEKEY if volume.encrypted else FS_UNENCRYPTED
        struct.pack_into("<Q", sb, 264, flags)
        name = volume.name.encode()
        sb[704:704 + len(name)] = name
        struct.pack_into("<H", sb, 964, volume.role)
        struct.pack_into("<Q", sb, 968, volume.root_to_xid)
        if volume.sealed:
            struct.pack_into("<QQI", sb, 1024, integrity_oid, fext_root,
                             PHYSICAL | BTREE)
        sb_oid = 0x400 + 4 * index
        sb[8:32] = u64(sb_oid) + u64(xid) + u32(FS) + u32(0)
        if volume.sb_hook:
            volume.sb_hook(sb)
        sb[0:8] = fletcher64(bytes(sb))
        return sb_oid, self.store(bytes(sb))

    def inode_record(self, records, oid, f):
        value = struct.pack(
            "<QQQQQQQiIIIIIHHQ", f["parent"], f["private"],
            1400000000 * SECOND,
            f["mtime"] & 0xffffffffffffffff, f["mtime"] & 0xffffffffffffffff,
            f["mtime"] & 0xffffffffffffffff, f["iflags"], f["nlink"], 0, 1,
            f["bsd"], f["uid"], f["gid"], f["mode"], 0, f["usize"])
        value += xfields(f["xf"]) if f["xf"] else b""
        records.append([(oid, INODE, 0), u64(INODE << 60 | oid), value])

    def drec_record(self, volume, records, parent, name, f, item):
        f.setdefault("name", name)
        raw = f["name"].encode("utf-8") + b"\0"
        if volume.drec_hook and item is not None:
            f["raw"] = raw
            volume.drec_hook(item, f)
            raw = f["raw"]
        value = u64(f["child"]) + u64(1400000000 * SECOND) + u16(f["flags"])
        if f["sibling"] is not None:
            value += xfields([(DREC_SIBLING_ID, 0, u64(f["sibling"]))])
        key = u64(DIR_REC << 60 | parent)
        if volume.plain_keys:
            key += u16(len(raw)) + raw
            order = raw
        else:
            h = name_hash(f["name"], not volume.case_sensitive)
            word = f.get("word", h << 10 | len(raw) & 0x3ff)
            key += u32(word) + raw
            order = (word, raw)
        records.append([(parent, DIR_REC, order), key, value])

    # --- the container
    def build(self):
        self.blocks = []
        self.node_blocks = {}               # (tree, level, index) -> block
        self.alloc()                        # block 0
        desc = self.alloc(self.ring)
        data = self.alloc(4)
        states = self.history + [self.volumes]
        superblocks = []
        for s, volumes in enumerate(states):
            xid = XID - len(states) + 1 + s
            entries = []
            oids = []
            for index, volume in enumerate(volumes):
                oid, at = self.build_volume(volume, index, xid)
                entries.append((oid, xid, 0, BS, at))
                oids.append(oid)
            if self.com_hook:
                entries = self.com_hook(entries)
            omap_block = self.omap(entries, xid, flags=1, tree_name="com")
            superblocks.append((xid, omap_block, oids))

        used = len(self.blocks)
        nxsbs = []
        for s, (xid, omap_block, oids) in enumerate(superblocks):
            map_index = (self.start + 2 * s) % self.ring
            sb_index = (map_index + 1) % self.ring
            body = bytearray(BS - 32)
            struct.pack_into("<4sIQQQQ", body, 0, b"NXSB", BS, used,
                             self.nx_features, 0, self.nx_incompat)
            body[40:56] = hashlib.sha256(b"container").digest()[:16]
            struct.pack_into("<QQ", body, 56, 0x10000, xid + 1)
            desc_blocks = self.ring | (0x80000000 if self.noncontiguous else 0)
            struct.pack_into("<IIqqIIIIII", body, 72, desc_blocks, 4, desc,
                             data, (sb_index + 1) % self.ring, 2,
                             map_index, 2, 0, 2)
            struct.pack_into("<QQQII", body, 120, 0x401, omap_block, 0x402,
                             0, 100)
            for i, oid in enumerate(oids):
                struct.pack_into("<Q", body, 152 + 8 * i, oid)
            sb = bytearray(32) + body
            sb[8:32] = u64(1) + u64(xid) + \
                u32(EPHEMERAL | NX_SUPERBLOCK) + u32(0)
            if self.nx_hook:
                self.nx_hook(s, sb)
            sb[0:8] = fletcher64(bytes(sb))
            cpm = make_object(u32(1) + u32(0), desc + map_index, xid,
                              PHYSICAL | CHECKPOINT_MAP)
            self.put(desc + map_index, cpm)
            self.put(desc + sb_index, bytes(sb))
            nxsbs.append(bytes(sb))
        self.put(0, nxsbs[self.block0])
        self.desc = desc
        image = b"".join(self.blocks)
        if self.ck_hook:
            image = self.ck_hook(image)
        return image


# --- wrapping into a disk image

def gpt_disk(container):
    """A disk with a GPT (no backup table) and the container as its one
    partition, which starts at sector 40."""
    first = 40
    sectors = len(container) // 512
    entry = bytearray(128)
    entry[0:16] = APFS_TYPE_GUID.bytes_le
    entry[16:32] = uuid.UUID(int=1).bytes_le
    struct.pack_into("<QQ", entry, 32, first, first + sectors - 1)
    name = "disk image".encode("utf-16-le")
    entry[56:56 + len(name)] = name
    table = bytes(entry) + bytes(127 * 128)
    total = first + sectors + 40
    header = bytearray(92)
    header[0:8] = b"EFI PART"
    struct.pack_into("<IIIIQQQQ", header, 8, 0x10000, 92, 0, 0, 1,
                     total - 1, 34, total - 34)
    header[56:72] = uuid.UUID(int=2).bytes_le
    struct.pack_into("<QIII", header, 72, 2, 128, 128,
                     zlib.crc32(table))
    struct.pack_into("<I", header, 16, zlib.crc32(bytes(header)))
    disk = bytearray(total * 512)
    mbr = bytearray(512)
    struct.pack_into("<BBBBBBBBII", mbr, 446, 0, 0, 2, 0, 0xee, 0xff, 0xff,
                     0xff, 1, total - 1)
    mbr[510:512] = b"\x55\xaa"
    disk[0:512] = mbr
    disk[512:604] = header
    disk[1024:1024 + len(table)] = table
    disk[first * 512:first * 512 + len(container)] = container
    return bytes(disk)


def udif_image(container):
    disk = gpt_disk(container)
    return udif_disk(disk)


def udif_disk(disk):
    sectors = len(disk) // 512
    plan = []
    at = 0
    while at < sectors:
        n = min(2048, sectors - at)
        plan.append(("zlib" if any(disk[at * 512:(at + n) * 512]) else "zero",
                     n))
        at += n
    return udif.build(disk, [("disk image (Apple_APFS : 0)", 0, 0, plan)])


# --- the descriptions of the cases

def text(seed, size):
    return common.text_bytes(seed, size)


def zeros_at(data, ranges):
    out = bytearray(data)
    for start, end in ranges:
        out[start:end] = bytes(min(end, len(out)) - start)
    return bytes(out)


def sparse_file(v, path, size, holes, **kw):
    content = zeros_at(text(path, size), holes)
    return v.add(path, content=content, holes=holes, **kw)


def tree_volume(name="Fixture", sparse=True, **kw):
    """The volume of the general cases."""
    v = Volume(name, **kw)
    v.add("docs", "dir")
    v.add("docs/readme.txt", content=b"Hello, APFS.\n")
    v.add("docs/empty")
    v.add("docs/block", content=text("block", BS))
    v.add("docs/block+1", content=text("block+1", BS + 1))
    v.add("docs/big.bin", content=text("big", 200000))
    v.add("docs/fragmented", content=text("frag", 100000), fragments=13)
    v.add("docs/mode-600", content=b"private\n", mode=0o600, uid=0, gid=0)
    v.add("docs/setuid", content=b"s\n", mode=0o4755)
    v.add("emptydir", "dir")
    v.add("names", "dir")
    for name in ["a:b:c", ":lead", "Ma\u00dfe \u00e9.txt",
                 "\u65e5\u672c\u8a9e",
                 "\U0001f600", "x" * 255, "sp ace", ".hidden", "B", "a", "C",
                 "_", "ctrl\x01", "back\\slash", "\ufb01-lig"]:
        v.add("names/" + name, content=name.encode() + b"\n")
    v.add("names/dir with spaces", "dir")
    v.add("names/dir with spaces/in", content=b"in\n")
    v.add("links", "dir")
    v.add("links/first", content=text("link", 7000), mtime=1450000000 * SECOND)
    v.add("links/second", link="links/first")
    v.add("docs/third", link="links/first")
    v.add("links/empty-a")
    v.add("links/empty-b", link="links/empty-a")
    v.add("links/sym", "symlink", target="first", mode=0o755)
    v.add("links/abs", "symlink", target="/usr/lib/libz.dylib")
    v.add("links/dangling", "symlink", target="nowhere")
    v.add("links/long", "symlink", target="t/" * 500 + "end")
    v.add("links/sym-hard", "symlink", link="links/sym")
    v.add("clones", "dir")
    v.add("clones/original", content=text("clone", 60000))
    v.add("clones/clone", content=text("clone", 60000),
          clone_of="clones/original")
    if sparse:
        v.add("sparse", "dir")
        sparse_file(v, "sparse/middle", 1000000, [(4 * BS, 200 * BS)])
        sparse_file(v, "sparse/all", 16 * BS, [(0, 16 * BS)])
        sparse_file(v, "sparse/head", 40 * BS, [(0, 30 * BS)])
        sparse_file(v, "sparse/tail", 100 * BS + 100,
                    [(3 * BS, 100 * BS + 100)])
    v.add("xattr", "dir", attrs=[("org.osxcross.dir", b"on a directory")])
    v.add("xattr/small", content=b"data\n",
          attrs=[("org.osxcross.small", b"value"),
                 ("org.osxcross.empty", b"")])
    v.add("xattr/large", content=b"data\n",
          attrs=[("org.osxcross.large", text("large", 100000)),
                 ("org.osxcross.edge", text("edge", MAX_EMBEDDED - 1)),
                 ("org.osxcross.over", text("over", MAX_EMBEDDED))])
    v.add("xattr/finderinfo",
          attrs=[("com.apple.FinderInfo", b"TEXTttxt" + bytes(24))])
    v.add("rsrc", "dir")
    v.add("rsrc/fork", content=b"data fork\n",
          attrs=[(RSRC_ATTR, text("rsrc", 70000))])
    v.add("rsrc/only", attrs=[(RSRC_ATTR, b"resource only")])
    v.add("zip", "dir")
    for name, kind, size, stream in [
            ("zlib-attr", "zlib-attr", 3000, False),
            ("zlib-attr-empty", "zlib-attr", 0, False),
            ("zlib-attr-stored", "zlib-attr-stored", 300, False),
            ("zlib-attr-stream", "zlib-attr", 3000, True),
            ("zlib-rsrc", "zlib-rsrc", 200000, False),
            ("zlib-rsrc-exact", "zlib-rsrc", 131072, False),
            ("lzvn-attr", "lzvn-attr", 3000, False),
            ("lzvn-attr-stored", "lzvn-attr-stored", 300, False),
            ("lzvn-rsrc", "lzvn-rsrc", 200000, False),
            ("lzfse-attr", "lzfse-attr", 3000, False),
            ("lzfse-rsrc", "lzfse-rsrc", 200000, False),
            ("type9", "type9", 64, False),
            ("type9-empty", "type9", 0, False),
            ("unknown-type", "unknown-type", 100, False)]:
        content = common.random_bytes(name, size) if "stored" in name \
            else text(name, size)
        v.add("zip/" + name, content=content, compress=kind,
              stream_decmpfs=stream)
    v.add("zip/link-a", content=text("zl", 9000), compress="zlib-attr")
    v.add("zip/link-b", link="zip/link-a")
    v.add("dataless", content=b"x" * 100, bsd_flags=SF_DATALESS)
    v.add("special", "dir")
    v.add("special/fifo", "fifo", mode=0o644)
    v.add("special/sticky", "dir", mode=0o1777)
    v.add("times", "dir")
    for name, ns in [("epoch", 0), ("y1999", 915148800 * SECOND + 123456789),
                     ("y2040", 2208988800 * SECOND + 1),
                     ("before-1970", -3600 * SECOND),
                     ("before-1970-fraction", -3 * SECOND // 2),
                     ("max", (1 << 63) - 1)]:
        v.add("times/" + name, content=name.encode(), mtime=ns)
    path = "deep"
    v.add(path, "dir")
    for i in range(100):
        path += "/d%d" % i
        v.add(path, "dir")
    v.add(path + "/bottom", content=b"bottom\n")
    v.add("many", "dir")
    for i in range(300):
        v.add("many/file-%04d" % i, content=b"%d\n" % i if i % 7 == 0 else b"",
              mtime=(1400000000 + i) * SECOND)
    return v


def small_volume(name="Fixture", marker="", **kw):
    """A few files, so that the cases about one structure stay small."""
    v = Volume(name, **kw)
    v.add("dir", "dir")
    v.add("dir/a", content=b"first file%s\n" % marker.encode())
    v.add("dir/b", content=text("b" + marker, 3 * BS))
    v.add("dir/sub", "dir")
    v.add("dir/sub/c", content=text("c", 100))
    v.add("sym", "symlink", target="dir/a")
    v.add("packed", content=text("packed", 70000), compress="zlib-rsrc")
    v.add("attr-packed", content=text("ap", 2000), compress="zlib-attr")
    for i in range(8):
        v.add("f%02d" % i, content=b"%d\n" % i)
    return v


def small(**kw):
    """The small volume of the hostile cases: nodes of 4 records, so that the
    trees have index nodes."""
    kw.setdefault("leaf_max", 4)
    kw.setdefault("index_max", 3)
    kw.setdefault("omap_max", 3)
    return small_volume(**kw)


def valid_cases():
    """(name, volumes of the listings, image)."""
    cases = []

    def add(name, container, volumes=None):
        image = container.build()
        volumes = volumes or container.volumes
        cases.append((name, [v.listing() for v in volumes], image, container))

    add("plain", Container([tree_volume()]))
    add("small-nodes", Container([tree_volume(leaf_max=4, index_max=3,
                                              omap_max=3)]))
    add("case-sensitive", Container([tree_volume("Sensitive",
                                                 case_sensitive=True)]))
    cs = small_volume("Sensitive", case_sensitive=True)
    cs.add("Case", content=b"upper\n")
    cs.add("case", content=b"lower\n")
    cs.add("CASE", content=b"all upper\n")
    add("case-names", Container([cs]))
    add("plain-keys", Container([tree_volume("Plain", case_sensitive=True,
                                             plain_keys=True, leaf_max=5)]))
    add("sealed", Container([tree_volume(sealed=True, sparse=False,
                                         leaf_max=6, index_max=4,
                                         omap_max=4)]))
    add("sealed-flat", Container([small_volume(sealed=True)]))
    add("sealed-system", Container([small(sealed=True, role=0x1,
                                          case_sensitive=True)]))
    add("sealed-broken", Container([small(sealed=True, broken_xid=XID - 3)]))
    add("snapshots", Container([small_volume(snapshots=2)]))
    # These flags are about the snapshots and a key that was used before, not
    # about the files of a volume that is not encrypted.
    add("dataless-snapshots",
        Container([small_volume(extra_incompat=DATALESS_SNAPS)]))
    add("enc-rolled", Container([small_volume(extra_incompat=ENC_ROLLED)]))
    add("stale-omap", Container([small(stale_omap=True)]))
    v = small_volume()
    v.add("orig", content=text("orig", 60000))
    changed = bytearray(text("orig", 60000))
    changed[20000:20700] = b"changed" * 100
    v.add("changed", content=bytes(changed), changed_from="orig")
    add("clone-written", Container([v]))
    empty = Volume("Empty")
    add("empty", Container([empty]))
    add("two-volumes", Container([small_volume("First"),
                                  small_volume("Second", marker=" 2")]))
    add("three-volumes", Container([small_volume("One"),
                                    small_volume("Two", sealed=True),
                                    small_volume("Three", case_sensitive=True,
                                                 marker=" 3")]))
    old = [[small_volume(marker=" old %d" % i)] for i in range(3)]
    # The checkpoints wrap around the ring: the newest is not the last.
    add("checkpoints", Container([small_volume(marker=" new")], history=old,
                                 ring=8, start=4))
    add("checkpoints-block0-old",
        Container([small_volume(marker=" new")], history=old, block0=0))

    # The newest checkpoint cannot be used, the one before it can.
    older = small_volume(marker=" old")
    c = Container([small_volume(marker=" new")], history=[[older]])
    image = c.build()
    newest = c.desc + (c.start + 2 + 1) % c.ring
    cases.append(("fallback-superblock", [older.listing()],
                  flip(image, newest * BS + 100), c))

    older = small_volume(marker=" old")
    c = Container([small_volume(marker=" new")], history=[[older]])
    image = c.build()
    cases.append(("fallback-omap", [older.listing()],
                  flip(image, c.node_blocks[("com", 0, 0)] * BS + 200), c))

    older = small_volume(marker=" old")
    c = Container([small_volume(marker=" new")], history=[[older]])
    image = c.build()
    at = struct.unpack_from("<Q", image, c.node_blocks[("com", 0, 0)] * BS +
                            BS - 40 - 16 + 8)[0]
    cases.append(("fallback-volume", [older.listing()],
                  flip(image, at * BS + 2000), c))

    v = small_volume()
    many = v.add("wide", "dir")
    for i in range(5000):
        v.add("wide/%05d" % i, content=b"")
    add("wide-directory", Container([v]))

    d = Volume("Deep")
    path = "d0"
    d.add(path, "dir")
    for i in range(1, 250):
        path += "/d"
        d.add(path, "dir")
    add("deep-250", Container([d]))

    # macOS makes and lists directories as deep as a path of 1024 bytes
    # allows.
    d = Volume("Deeper")
    path = "d"
    d.add(path, "dir")
    for i in range(1, 500):
        path += "/d"
        d.add(path, "dir")
    d.add(path + "/f", content=b"deep")
    add("deep-500", Container([d]))
    return cases


def flip(image, offset, mask=0x40):
    out = bytearray(image)
    out[offset] ^= mask
    return bytes(out)


def refused_cases():
    """(name, image): features that are not read."""
    out = []

    def add(name, volume=None, **kw):
        out.append((name, Container([volume or small_volume()], **kw).build()))

    enc = small_volume(encrypted=True)
    add("encrypted", enc)
    add("fusion", nx_incompat=NX_VERSION2 | NX_FUSION)
    add("nx-version1", nx_incompat=0x1)
    add("nx-unknown-incompat", nx_incompat=NX_VERSION2 | 0x10000)
    add("noncontiguous-descriptors", noncontiguous=True)
    add("incomplete-restore",
        small_volume(extra_incompat=INCOMPLETE_RESTORE))
    add("reserved-40", small_volume(extra_incompat=RESERVED_40))
    add("unknown-incompat", small_volume(extra_incompat=0x10000))
    add("revert-to-xid", small_volume(revert_to_xid=XID - 1))
    add("root-to-xid", small_volume(root_to_xid=XID - 1))
    add("sealed-sha512-256", small_volume(sealed=True, hash_type=2))
    add("sealed-unknown-hash", small_volume(sealed=True, hash_type=99))
    return out


def refused_disks():
    """A UDIF image whose GPT has sectors of 4096 bytes."""
    container = Container([small_volume()]).build()
    disk = bytearray(gpt_disk(container))
    header = disk[512:604]
    big = bytearray(len(disk) * 8)
    big[0:512] = disk[0:512]
    big[4096:4096 + 92] = header
    big[8192:8192 + 16384] = disk[1024:1024 + 16384]
    start = 40 * 4096
    big[start:start + len(container)] = container
    return [("gpt-4096", udif_disk(bytes(big[:start + len(container) + BS])))]


# --- hostile and damaged containers

ROOT_LEVEL = -1


def entry_pos(node, i):
    """Where entry i of a node is: (place in the table of contents, key
    offset, key length, value offset, value length). Nodes of variable size."""
    flags, = struct.unpack_from("<H", node, 32)
    toc_len, = struct.unpack_from("<H", node, 42)
    keys = 56 + toc_len
    end = BS - (40 if flags & NODE_ROOT else 0)
    toc = 56 + 8 * i
    k, kl, v, vl = struct.unpack_from("<HHHH", node, toc)
    return toc, keys + k, kl, end - v, vl


def node_damage(tree, level, fn, index=0):
    """A node_hook that calls fn(node) for one node; the level ROOT_LEVEL is
    the root."""
    def hook(name, lvl, n, node):
        if name != tree or n != index:
            return
        if lvl == level or level == ROOT_LEVEL and node[32] & NODE_ROOT:
            fn(node)
    return hook


def put(fmt, offset, *values):
    return lambda node: struct.pack_into(fmt, node, offset, *values)


def find(records, oid, kind):
    return [r for r in records if r[0][0] == oid and r[0][1] == kind]


def damaged_cases():
    """(name, image): containers that a reader must refuse (or, where only
    one file is damaged, fail on that file)."""
    out = []

    def add(name, volume, **kw):
        out.append((name, Container([volume], **kw).build()))

    def with_hook(name, attr, hook, **kw):
        volume = small(**kw)
        setattr(volume, attr, hook)
        add(name, volume)

    # -- the directory graph
    for name, path, target in (
            ("dir-two-parents", "f00", "dir/sub"),
            ("dir-cycle-self", "dir/sub/c", "dir/sub"),
            ("dir-cycle-ancestor", "dir/sub/c", "dir"),
            ("dir-cycle-root", "dir/sub/c", "")):
        v = small()

        def hook(item, f, path=path, target=target, v=v):
            if item.path == path:
                f["child"] = 2 if not target else v.item(target).oid
                f["flags"] = DT["dir"]
        v.drec_hook = hook
        add(name, v)

    # Two entries of one directory name the same directory.
    v = small()

    def second_name(item, f, v=v):
        if item.path == "dir/a":
            f["child"] = v.item("dir/sub").oid
            f["flags"] = DT["dir"]
    v.drec_hook = second_name
    add("dir-two-names", v)

    deep = Volume("Deep")
    path = "d"
    deep.add(path, "dir")
    for _ in range(5000):
        path += "/d"
        deep.add(path, "dir")
    add("too-deep", deep)

    # -- names
    def rename(name, raw):
        def hook(item, f):
            if item.path == "dir/a":
                f["raw"] = raw
        v = small()
        v.drec_hook = hook
        add(name, v)

    rename("name-slash", b"a/b\0")
    rename("name-slash-up", b"../../evil\0")
    rename("name-dot", b".\0")
    rename("name-dotdot", b"..\0")
    rename("name-empty", b"\0")
    rename("name-no-nul", b"abc")
    rename("name-embedded-nul", b"a\0b\0")

    def same_name(item, f):
        if item.path == "dir/b":
            f["raw"] = b"a\0"
    with_hook("name-twice", "drec_hook", same_name)

    def name_length(name, delta):
        def records(builder, recs):
            for r in recs:
                if r[0][1] == DIR_REC and r[1][12:] == b"a\0":
                    word, = struct.unpack_from("<I", r[1], 8)
                    r[1] = r[1][:8] + u32(word + delta) + r[1][12:]
            return recs
        with_hook(name, "records_hook", records)

    name_length("name-length-too-long", 5)
    name_length("name-length-too-short", -1)

    # -- the directory records and the inodes
    def drec_field(name, field, value):
        def hook(item, f):
            if item.path == "dir/a":
                f[field] = value
        with_hook(name, "drec_hook", hook)

    drec_field("missing-inode", "child", 0x123456)
    drec_field("child-reserved", "child", 5)
    drec_field("child-zero", "child", 0)
    drec_field("type-mismatch-dir", "flags", DT["dir"])
    drec_field("type-mismatch-symlink", "flags", DT["symlink"])

    def inode_field(name, field, value, path="dir/b"):
        def hook(item, f):
            if item.path == path:
                f[field] = value
        with_hook(name, "inode_hook", hook)

    inode_field("mode-without-type", "mode", 0o644)
    inode_field("xfield-dstream-short", "xf",
                [(XF_DSTREAM, 0x20, bytes(16))])
    inode_field("dstream-size-too-large", "xf",
                [(XF_DSTREAM, 0x20, struct.pack("<QQQQQ", 1 << 40, 3 * BS, 0,
                                                0, 0))])
    inode_field("uncompressed-size-wrong", "usize", 99, "attr-packed")

    def inode_value(name, patch, path="dir/b"):
        v = small()

        def records(builder, recs):
            for r in find(recs, v.item(path).oid, INODE):
                r[2] = patch(r[2])
            return recs
        v.records_hook = records
        add(name, v)

    inode_value("inode-value-short", lambda value: value[:60])
    inode_value("xfield-count-too-large",
                lambda value: value[:92] + u16(500) + value[94:])
    inode_value("xfield-size-outside",
                lambda value: value[:96 + 2] + u16(0xfff0) + value[100:])

    def drec_value_short(builder, recs):
        for r in recs:
            if r[0][1] == DIR_REC and r[1][12:] == b"a\0":
                r[2] = r[2][:6]
        return recs
    with_hook("drec-value-short", "records_hook", drec_value_short)

    # -- extents
    def extents(name, fn, path="dir/b"):
        def hook(item, ext):
            return fn(ext) if item.path == path else ext
        with_hook(name, "extents_hook", hook)

    extents("extent-outside", lambda e: [(0, e[0][1], 10 ** 6)])
    extents("extent-past-end", lambda e: [(0, e[0][1], 1 << 20)])
    extents("extent-block-overflow", lambda e: [(0, e[0][1], 1 << 62)])
    extents("extent-unaligned-length", lambda e: [(0, e[0][1] - 100,
                                                   e[0][2])])
    extents("extent-zero-length", lambda e: [(0, 0, e[0][2]), e[0]])
    extents("extent-overlap", lambda e: [e[0], (BS, BS, e[0][2])])
    extents("extent-gap", lambda e: [(0, BS, e[0][2]),
                                     (2 * BS, BS, e[0][2] + 2)])
    extents("extent-not-at-zero", lambda e: [(BS, 2 * BS, e[0][2])])
    extents("extent-sum-short", lambda e: [(0, BS, e[0][2])])
    extents("extent-length-overflow", lambda e: [(0, (1 << 56) - BS,
                                                  e[0][2])])

    # -- attributes that are data streams
    def stream_size(name, path, attr, size):
        v = small()

        def records(builder, recs):
            raw = attr.encode() + b"\0"
            for r in find(recs, v.item(path).oid, XATTR):
                if r[1][10:] == raw:
                    r[2] = r[2][:12] + u64(size) + r[2][20:]
            return recs
        v.records_hook = records
        add(name, v)

    stream_size("rsrc-stream-huge", "packed", RSRC_ATTR, 1 << 62)

    # a link and a compressed file whose attributes are data streams of
    # 1 GiB
    def attr_stream(name, path, attr, value):
        v = small()

        def records(builder, recs):
            item = v.item(path)
            raw = attr.encode() + b"\0"
            for r in find(recs, item.oid, XATTR):
                if r[1][10:] == raw:
                    xdata = u64(0x7777) + u64(value) + u64(value) + \
                        bytes(24)
                    r[2] = u16(0x1 | (0x4 if attr == SYMLINK_ATTR else 0)) + \
                        u16(len(xdata)) + xdata
            return recs
        v.records_hook = records
        add(name, v)

    attr_stream("symlink-stream-huge", "sym", SYMLINK_ATTR, 1 << 30)
    attr_stream("decmpfs-stream-huge", "attr-packed", DECMPFS_ATTR, 1 << 30)

    def attr_value(name, path, attr, fn):
        v = small()

        def records(builder, recs):
            raw = attr.encode() + b"\0"
            for r in find(recs, v.item(path).oid, XATTR):
                if r[1][10:] == raw:
                    r[2] = fn(r[2])
            return recs
        v.records_hook = records
        add(name, v)

    attr_value("xattr-length-outside", "sym", SYMLINK_ATTR,
               lambda value: value[:2] + u16(3000) + value[4:])
    attr_value("decmpfs-bad-magic", "attr-packed", DECMPFS_ATTR,
               lambda value: value[:4] + b"XXXX" + value[8:])
    attr_value("decmpfs-short", "attr-packed", DECMPFS_ATTR,
               lambda value: u16(2) + u16(8) + value[4:12])
    attr_value("decmpfs-corrupt-data", "attr-packed", DECMPFS_ATTR,
               lambda value: value[:25] + bytes([value[25] ^ 0x55]) +
               value[26:])

    # Block tables that point out of the resource fork: the offset of the
    # table, and the offset and size of the first block.
    def fork(name, fmt, offset, *values):
        v = small()

        def change(data):
            out = bytearray(data)
            struct.pack_into(fmt, out, offset, *values)
            return bytes(out)
        v.item("packed").fork_hook = change
        add(name, v)

    fork("fork-table-outside", ">I", 0, 0xfffffff0)
    fork("fork-table-at-end", ">I", 0, 0x1000000)
    fork("fork-block-outside", "<II", 0x108, 0xfffffff0, 100)
    fork("fork-block-past-end", "<II", 0x108, 12, 0x1ffff)

    attr_value("symlink-without-nul", "sym", SYMLINK_ATTR,
               lambda value: value[:2] + u16(5) + b"dir/a")
    attr_value("symlink-embedded-nul", "sym", SYMLINK_ATTR,
               lambda value: value[:7] + b"\0" + value[8:])
    attr_value("symlink-empty", "sym", SYMLINK_ATTR,
               lambda value: value[:2] + u16(1) + b"\0")
    attr_value("xattr-no-kind", "sym", SYMLINK_ATTR,
               lambda value: u16(4) + value[2:])
    attr_value("xattr-two-kinds", "sym", SYMLINK_ATTR,
               lambda value: u16(7) + value[2:])
    attr_value("xattr-short-stream", "packed", RSRC_ATTR,
               lambda value: value[:2] + u16(40) + value[4:44])

    def drop_attr(attr):
        raw = attr.encode() + b"\0"
        return lambda builder, recs: [r for r in recs if not (
            r[0][1] == XATTR and r[1][10:] == raw)]
    with_hook("symlink-without-target", "records_hook",
              drop_attr(SYMLINK_ATTR))
    with_hook("decmpfs-missing", "records_hook", drop_attr(DECMPFS_ATTR))

    def attr_twice(builder, recs):
        out = []
        for r in recs:
            out.append(r)
            if r[0][1] == XATTR and r[1][10:] == SYMLINK_ATTR.encode() + b"\0":
                out.append(r)
        return out
    with_hook("xattr-twice", "records_hook", attr_twice)

    def no_fork(builder, recs):
        return [r for r in recs if not (r[0][1] == XATTR and
                                        r[1][10:] == RSRC_ATTR.encode() +
                                        b"\0")]
    with_hook("decmpfs-without-fork", "records_hook", no_fork)

    # -- the object maps
    def omap(name, fn, **kw):
        v = small(**kw)
        v.omap_hook = fn
        add(name, v)

    def change_root(fn):
        def hook(entries):
            root = min(e[0] for e in entries)
            return [fn(e) if e[0] == root else e for e in entries]
        return hook

    omap("omap-deleted", change_root(lambda e: e[:2] + (1,) + e[3:]))
    omap("omap-encrypted", change_root(lambda e: e[:2] + (4,) + e[3:]))
    omap("omap-noheader-on-plain-node",
         change_root(lambda e: e[:2] + (8,) + e[3:]))
    omap("omap-address-outside", change_root(lambda e: e[:4] + (10 ** 7,)))
    omap("omap-bad-size", change_root(lambda e: e[:3] + (100,) + e[4:]))
    omap("omap-only-newer", change_root(lambda e: e[:1] + (XID + 1,) + e[2:]))
    omap("omap-missing", lambda es: [e for e in es
                                     if e[0] != min(x[0] for x in es)])

    def two_volumes(name, hook):
        c = Container([small_volume("First"),
                       small_volume("Second", marker=" 2")])
        c.com_hook = hook
        out.append((name, c.build()))

    two_volumes("volumes-same-block",
                lambda es: [es[0], es[1][:4] + es[0][4:]])

    v = small_volume()
    v.sb_hook = put("<I", 36, 1)
    add("volume-index-mismatch", v)

    # -- the nodes of the trees
    def node(name, tree, level, fn, index=0, **kw):
        v = small(**kw)
        v.node_hook = node_damage(tree, level, fn, index)
        add(name, v)

    for tree in ("fs", "omap"):
        node(tree + "-node-oid", tree, 0, put("<Q", 8, 0x9999))
        node(tree + "-node-xid-future", tree, 0, put("<Q", 16, XID + 1))
        node(tree + "-node-type", tree, 0, put("<I", 24, OMAP))
        node(tree + "-node-subtype", tree, 0, put("<I", 28, FEXT_TREE))
        node(tree + "-node-level", tree, 0, put("<H", 34, 1))
    node("node-nkeys-huge", "fs", 0, put("<I", 36, 0x100000))
    node("node-nkeys-zero-in-index", "fs", 1, put("<I", 36, 0))
    node("node-table-space-huge", "fs", 0, put("<HH", 40, 0, 0xfff0))
    node("node-table-offset-outside", "fs", 0, put("<HH", 40, 0xfff0, 8))

    def entry(fmt, what, value):
        def fn(n):
            toc = entry_pos(n, 0)[0]
            struct.pack_into(fmt, n, toc + what, value)
        return fn

    node("key-offset-outside", "fs", 0, entry("<H", 0, 0xfff0))
    node("key-length-outside", "fs", 0, entry("<H", 2, 0xfff0))
    node("value-offset-outside", "fs", 0, entry("<H", 4, 0xfff0))
    node("value-ghost", "fs", 0, entry("<H", 4, 0xffff))
    node("value-length-outside", "fs", 0, entry("<H", 6, 0xfff0))
    node("key-too-short", "fs", 0, entry("<H", 2, 4))

    # An index entry that names the root (a loop) or nothing.
    def child(value):
        def fn(n):
            _, _, _, vpos, _ = entry_pos(n, 0)
            struct.pack_into("<Q", n, vpos, value)
        return fn

    node("child-is-root", "fs", 1, child(0x1001))
    node("child-missing", "fs", 1, child(0xdead0))

    def node_size(n):
        struct.pack_into("<I", n, BS - 40 + 4, 6000)

    node("node-size-bad", "fs", ROOT_LEVEL, node_size)
    node("root-without-root-flag", "fs", ROOT_LEVEL, put("<H", 32, 0))
    node("fixed-flag-on-variable", "fs", 0, put("<H", 32,
                                                 NODE_LEAF | NODE_FIXED))

    # -- checksums, superblocks
    def flip_block(name, key, offset=300, **kw):
        c = Container([small(**kw)])
        image = c.build()
        out.append((name, flip(image, c.node_blocks[key] * BS + offset)))

    flip_block("fs-node-checksum", ("fs", 0, 0))
    flip_block("omap-node-checksum", ("omap", 0, 0))
    v = small_volume()
    c = Container([v])
    image = c.build()
    at = struct.unpack_from("<Q", image, c.node_blocks[("com", 0, 0)] * BS +
                            BS - 40 - 16 + 8)[0]
    out.append(("volume-checksum", flip(image, at * BS + 800)))
    out.append(("all-superblocks-bad", Container([small_volume()],
                                                 ring=4).build()))
    name, image = out[-1]
    bad = bytearray(image)
    for i in range(0, 5):
        if bad[i * BS + 32:i * BS + 36] == b"NXSB":
            bad[i * BS + 200] ^= 1
    out[-1] = (name, bytes(bad))

    def sb_patch(name, fmt, offset, value):
        v = small_volume()
        v.sb_hook = put(fmt, offset, value)
        add(name, v)

    sb_patch("volume-magic", "<I", 32, 0x12345678)
    sb_patch("volume-root-missing", "<Q", 136, 0x4444)
    sb_patch("volume-omap-outside", "<Q", 128, 10 ** 7)

    def nx_patch(name, fmt, offset, value):
        c = Container([small_volume()])
        c.nx_hook = lambda state, sb: struct.pack_into(fmt, sb, offset, value)
        out.append((name, c.build()))

    nx_patch("block-size-not-power-of-two", "<I", 36, 5000)
    nx_patch("block-size-too-small", "<I", 36, 2048)
    nx_patch("block-size-too-large", "<I", 36, 1 << 20)
    nx_patch("block-count-huge", "<Q", 40, 1 << 60)
    nx_patch("descriptor-base-outside", "<Q", 112, 10 ** 9)
    nx_patch("descriptor-blocks-huge", "<I", 104, 0x7fffffff)
    nx_patch("omap-oid-outside", "<Q", 160, 10 ** 9)
    nx_patch("volume-oid-unknown", "<Q", 184, 0x5555)

    container = Container([small_volume()]).build()
    out.append(("truncated", container[:len(container) // 2]))
    out.append(("only-block-zero", container[:BS]))

    # -- sealed volumes
    def sealed(name, attr, hook, **kw):
        v = small(sealed=True, **kw)
        setattr(v, attr, hook)
        add(name, v)

    def flip_hash(block):
        block[128] ^= 1

    sealed("sealed-root-hash", "integrity_hook", flip_hash)
    sealed("sealed-hash-offset-outside", "integrity_hook",
           put("<I", 44, 5000))

    def sealed_flip(name, key, offset):
        c = Container([small(sealed=True)])
        image = c.build()
        out.append((name, flip(image, c.node_blocks[key] * BS + offset)))

    sealed_flip("sealed-leaf-changed", ("fs", 0, 0), 500)
    sealed_flip("sealed-leaf-free-space-changed", ("fs", 0, 0), 2000)
    sealed_flip("sealed-index-changed", ("fs", 1, 0), 40)

    def sealed_child_value(n):
        _, _, _, vpos, _ = entry_pos(n, 0)
        struct.pack_into("<Q", n, vpos, (1 << 64) - 5)

    sealed("sealed-child-overflow", "node_hook",
           node_damage("fs", 1, sealed_child_value))
    sealed("sealed-child-outside", "node_hook",
           node_damage("fs", 1, lambda n: struct.pack_into(
               "<Q", n, entry_pos(n, 0)[3], 0x10000)))
    # The data of a file, plain and compressed, differs from its hashes.
    for name, path in (("sealed-data-changed", "dir/b"),
                       ("sealed-compressed-data-changed", "packed")):
        v = small(sealed=True)
        c = Container([v])
        image = c.build()
        item = v.item(path)
        if path == "packed":
            content = item.content
            digest = hashlib.sha256(content[:4 * BS]).digest()
            wrong = hashlib.sha256(b"wrong").digest()
            v = small(sealed=True)
            v.info_hook = lambda info, digest=digest, wrong=wrong: [
                (o, l, n, wrong if h == digest else h) for o, l, n, h in info]
            out.append((name, Container([v]).build()))
        else:
            out.append((name, flip(image, item.extents[0][2] * BS + 7)))

    def wrong_blocks(info):
        return [info[0][:2] + (60000,) + info[0][3:]] + info[1:]
    sealed("sealed-hashed-length-huge", "info_hook", wrong_blocks)

    # Hashes of "dir/b", which has 3 blocks and one hash.
    def b_hash(name, change):
        v = small(sealed=True)

        def info(rows):
            oid = v.item("dir/b").oid
            out = []
            for row in rows:
                out += change(row) if row[0] == oid else [row]
            return out
        v.info_hook = info
        add(name, v)

    b_hash("sealed-hash-missing", lambda r: [])
    b_hash("sealed-hash-missing-start", lambda r: [r[:1] + (BS, 2) + r[3:]])
    b_hash("sealed-hash-missing-end", lambda r: [
        r[:2] + (1, hashlib.sha256(text("b", 3 * BS)[:BS]).digest())])
    b_hash("sealed-hash-behind-end", lambda r: [r, r[:1] + (3 * BS, 1) + r[3:]])
    b_hash("sealed-hash-too-long", lambda r: [r[:2] + (4,) + r[3:]])
    b_hash("sealed-hash-overlap", lambda r: [r, r[:1] + (BS, 1) + r[3:]])
    b_hash("sealed-hash-unaligned", lambda r: [r[:1] + (100, 2) + r[3:]])
    b_hash("sealed-hash-no-blocks", lambda r: [r[:2] + (0,) + r[3:]])
    b_hash("sealed-hash-wrong-size", lambda r: [r[:3] + (r[3][:20],)])

    # The sealer of macOS refuses holes, so there is no hash for one.
    v = small(sealed=True)
    v.add("hole", content=bytes(4 * BS), holes=[(0, 4 * BS)])
    add("sealed-hole", v)

    # The resource fork of a file that is not compressed.
    v = small(sealed=True)
    v.add("fork", content=b"data\n",
          attrs=[(RSRC_ATTR, text("fork", 20000))])
    v.info_hook = lambda info, v=v: [
        (o, l, n, bytes(32) if o == v.item("fork").streams[RSRC_ATTR] else h)
        for o, l, n, h in info]
    add("sealed-fork-changed", v)

    # The data of an attribute that is a stream.
    v = small(sealed=True)
    v.add("stream", content=text("s", 2000), compress="zlib-attr",
          stream_decmpfs=True)
    v.info_hook = lambda info, v=v: [
        (o, l, n, bytes(32) if o == v.item("stream").streams[DECMPFS_ATTR]
         else h) for o, l, n, h in info]
    add("sealed-attribute-changed", v)

    def fext(name, fn):
        sealed(name, "fext_hook", fn)

    fext("fext-outside", lambda p: [(k, v[:8] + u64(10 ** 6))
                                    for k, v in p])
    fext("fext-unaligned", lambda p: [(k, u64(100) + v[8:]) for k, v in p])
    fext("fext-missing", lambda p: p[1:])
    return out


# --- the cases in files

def write_case(m, name, fmt, image, listings=None):
    assert "\t" not in name and " " not in name
    common.write_file(m.directory + "/" + name + ".in", image)
    for i, listing in enumerate(listings or []):
        suffix = ".out" if i == 0 else ".vol%d.out" % (i + 1)
        common.write_file(m.directory + "/" + name + suffix, listing)
    m.lines.append("%s\t%s\t%s" % (name, fmt, "ok" if listings else "error"))


# What 7z 26.06 does not read although the images are right. The same
# happens with images that macOS 27 made (sparse files, clones).
#  - a hole (an extent with block 0) is read as block 0
#  - a clone is extracted empty (its extents belong to the original), and a
#    clone that was written to makes 7z refuse the image
#  - LZFSE compression is not read
#  - a file without its content in the image (dataless) is a data error
#  - the transaction of an object map entry is not looked at
#  - only the superblock of block 0 is used, not the newest checkpoint, and
#    no older one
SKIP_7Z = ("clone-written", "stale-omap", "checkpoints-block0-old",
           "fallback-superblock", "fallback-omap", "fallback-volume")


def check_with_7z(name, image, listings):
    """7z reads the container and gets the same files; for a sealed volume it
    checks the hashes of the nodes and of plain files too. This does not set
    the expected result."""
    tool = shutil.which("7z")
    if not tool or name in SKIP_7Z:
        return
    with tempfile.TemporaryDirectory() as tmp:
        path = tmp + "/container.apfs"
        common.write_file(path, image)
        if subprocess.run([tool, "l", "-tapfs", path],
                          stdout=subprocess.DEVNULL,
                          stderr=subprocess.DEVNULL).returncode:
            raise RuntimeError("7z cannot list " + name)
        test = subprocess.run([tool, "x", "-tapfs", "-y", "-o" + tmp + "/x",
                               path], stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT)
        problems = []
        for line in test.stdout.decode("utf-8", "replace").split("\n"):
            if line.startswith("ERROR:") and not any(
                    s in line
                    for s in ("dataless", "clone", "lzfse", "unknown-type")):
                problems.append(line)
        # 7z puts the volumes of a container with several into "Volume1",
        # "Volume2" and so on.
        for n, listing in enumerate(listings):
            root = tmp + "/x"
            if len(listings) > 1:
                root += "/Volume%d" % (n + 1)
            for line in listing.split("\n"):
                f = line.split("\t")
                if len(f) < 10 or f[1] != "file" or f[9] == "ERROR" or \
                        any(s in f[0]
                            for s in ("sparse", "lzfse", "clones/")):
                    continue
                try:
                    with open(root + "/" + f[0], "rb") as g:
                        got = hashlib.sha1(g.read()).hexdigest()
                except OSError:
                    got = None
                if got != f[9]:
                    problems.append("%s: %s" % (f[0], "differs" if got
                                                else "missing"))
        if problems:
            raise RuntimeError("7z reads %s differently from the description:"
                               " %s" % (name, problems[:5]))


def write(directory):
    m = common.Manifest(directory)

    for name, listings, image, container in valid_cases():
        write_case(m, name, "apfs", image, listings)
        check_with_7z(name, image, listings)

    for name, volume in (("udif", small_volume()),
                         ("udif-sealed", small(sealed=True))):
        image = Container([volume]).build()
        write_case(m, name, "apfs-udif", udif_image(image),
                   [volume.listing()])

    for name, image in refused_cases():
        write_case(m, name, "apfs-refused", image)
    for name, image in refused_disks():
        write_case(m, name, "apfs-refused", image)
    for name, image in damaged_cases():
        write_case(m, name, "apfs-damaged", image)
    m.close()
