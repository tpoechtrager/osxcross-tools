# Test data for image/hfsplus: HFS+ and HFSX volumes that a small writer
# makes from a model of the files, so that the expected result is known
# without the code that is tested. The volumes have small B-tree nodes (512
# bytes), so that the trees have several levels. They hold plain files, files
# with many extents (the extents overflow file), symbolic links, hard links
# (the private directory of the inodes), HFS compression (decmpfs types 3 and
# 4, 7 to 12, and a type the reader does not support), names with other
# characters than ASCII, and an HFS wrapper around a volume. If 7z is
# installed, the writer checks that it lists the same paths and sizes (so that
# the volumes are valid), but the expected data is the model.
#
# The case files are the volume (<name>.in) and the expected listing
# (<name>.out) in the format of xc-unpack "ls -s" for HFS+: path, type, mode
# (octal), uid, gid, mtime, size, inode of a hard link, storage and the SHA-1
# of the content (or the target of a symbolic link), separated by tabs.
# Content that cannot be read (an unsupported compression type) has "ERROR"
# as its last column.
#
# The layout of the resource fork of type 4 was taken from the volumes of
# Xcode 4.3.3 to 7.3.1 (the files that Apple compressed), where 7z and the
# reader agree with it on every file.

import copy
import hashlib
import shutil
import struct
import subprocess
import tempfile
import zlib

from . import common, lzbitmap, lzfse, lzvn

BS = 4096              # allocation block
NODE = 512             # node size of all trees
EPOCH = 2082844800     # seconds from 1904 to 1970
HFS_FOLDER, HFS_FILE, HFS_FOLDER_THREAD, HFS_FILE_THREAD = 1, 2, 3, 4
UF_COMPRESSED = 0x20


def u16(n):
    return struct.pack(">H", n)


def u32(n):
    return struct.pack(">I", n)


def u64(n):
    return struct.pack(">Q", n)


def fold(name):
    return tuple(ord(c) + 32 if "A" <= c <= "Z" else ord(c) for c in name)


def units(name):
    data = name.encode("utf-16-be")
    return u16(len(data) // 2) + data


def ondisk(name):
    """The name as the volume has it: the ':' of a POSIX name is a '/'."""
    return name.replace(":", "/")


class Item:
    """A file system object of the model."""

    def __init__(self, path, kind, **kw):
        self.path = path
        # dir, file, symlink, or dirlink: a hard link of the directory
        # "dir_<inode>" of the private directory of directories.
        self.kind = kind
        self.content = kw.get("content", b"")
        self.target = kw.get("target", "")
        self.mode = kw.get("mode", 0o644 if kind == "file" else 0o755)
        self.uid = kw.get("uid", 501)
        self.gid = kw.get("gid", 20)
        self.mtime = kw.get("mtime", 1400000000)
        self.fragments = kw.get("fragments", 1)
        # None, one of ATTR_KINDS (the data in the attribute) or RSRC_KINDS
        # (in the resource fork): zlib is "attr" and "rsrc", LZVN "lzvn-...",
        # LZFSE "lzfse-...", stored data is "type9" and "type10", LZBITMAP
        # "type13..." and "type14"; "type5" is a type that is not read.
        self.compress = kw.get("compress")
        self.inode = kw.get("inode", 0)        # link to an inode of this number
        self.is_inode = kw.get("is_inode", 0)  # this file is the inode N
        self.nomode = kw.get("nomode", False)  # a volume without permissions
        self.extra_attrs = kw.get("attrs", [])
        self.cnid = 0
        self.extents = []
        self.rsrc = b""
        self.rsrc_extents = []


def pack_blocks(data):
    return [data[i:i + 65536] for i in range(0, len(data), 65536)]


def resource_fork(data, stored_block=None):
    """The resource fork of a type 4 file: a header of 0x100 bytes, the length
    of the data section, the table of the blocks (count and offset and size
    of each, little endian, offsets from the count) and the blocks, which are
    zlib streams or, with a leading 0xff, stored. The data section is
    followed by the resource map that Apple's files have."""
    blocks = []
    for i, part in enumerate(pack_blocks(data)):
        if stored_block is not None and i == stored_block:
            blocks.append(b"\xff" + part)
        else:
            blocks.append(zlib.compress(part))
    table = struct.pack("<I", len(blocks))
    offset = 4 + 8 * len(blocks)
    body = b""
    for b in blocks:
        table += struct.pack("<II", offset + len(body), len(b))
        body += b
    section = table + body
    head = (u32(0x100) + u32(0x100 + 4 + len(section)) +
            u32(4 + len(section)) + u32(50)).ljust(0x100, b"\0")
    # The 50 bytes after the data are a resource map that names 'cmpf'; this
    # is the one that Apple's files have.
    footer = (bytes(24) + bytes.fromhex("001c00320000") + b"cmpf" +
              bytes.fromhex("0000000a0001ffff") + bytes(8))
    assert len(footer) == 50
    return head + u32(len(section)) + section + footer


def chunk_fork(data, encode, stored_first=False, marker=b"\x06"):
    """The resource fork of a type 8 or 12 file: the offsets of the chunks
    (little endian, one more than there are chunks) and the chunks, each of
    64 KiB of data but the last. A chunk is stored (after 'marker') if
    'stored_first' is set and it is the first."""
    chunks = []
    for i, part in enumerate(pack_blocks(data)):
        if stored_first and i == 0:
            chunks.append(marker + part)
        else:
            chunks.append(encode(part))
    offset = 4 * (len(chunks) + 1)
    table = b""
    for chunk in chunks:
        table += struct.pack("<I", offset)
        offset += len(chunk)
    table += struct.pack("<I", offset)
    return table + b"".join(chunks)


ATTR_KINDS = ("attr", "attr-stored", "lzvn-attr", "lzvn-attr-stored",
              "lzfse-attr", "lzfse-attr-stored", "type9", "type13",
              "type13-stored", "type5")
RSRC_KINDS = ("rsrc", "rsrc-stored-first", "rsrc-stored-last", "lzvn-rsrc",
              "lzvn-rsrc-stored-first", "lzfse-rsrc",
              "lzfse-rsrc-stored-first", "type10", "type14")


def decmpfs(kind, size, payload):
    return b"fpmc" + struct.pack("<IQ", kind, size) + payload


class Builder:
    def __init__(self, hfsx=False):
        self.hfsx = hfsx
        self.items = [Item("", "dir", mode=0o755)]
        self.volume_name = "Fixture"
        self.blocks_data = {}

    def add(self, *args, **kw):
        item = Item(*args, **kw)
        self.items.append(item)
        return item

    # --- layout of the volume
    # block 0: header; 1: allocation file; 2-5: extents overflow;
    # 6-37: catalog; 38-45: attributes; 48 on: data.
    def build(self, wrapper=False):
        self.next_cnid = 16
        self.next_block = 48
        by_path = {i.path: i for i in self.items}
        children = {}
        for item in self.items:
            if item.path == "":
                item.cnid = 2
                continue
            item.cnid = self.next_cnid
            self.next_cnid += 1
            parent = item.path.rpartition("/")[0]
            children.setdefault(parent, []).append(item)
        self.children = children
        self.by_path = by_path
        self.private_cnid = self.next_cnid
        self.next_cnid += 1

        # An item with is_inode holds the data of a hard link: the volume
        # keeps it as the file "iNode<N>" of the private directory, and the
        # item itself becomes a link to it.
        self.inodes = {}
        stored = []
        for item in self.items:
            if item.is_inode:
                inode = copy.copy(item)
                inode.cnid = self.next_cnid
                self.next_cnid += 1
                self.inodes[item.is_inode] = inode
                item.inode = item.is_inode
                item.is_inode = 0
                stored.append(inode)
            else:
                stored.append(item)

        self.stored = stored
        # The data of the files.
        overflow = []                      # (fileID, fork, extents)
        for item in stored:
            if item.kind in ("dir", "dirlink"):
                continue
            if item.inode:
                continue
            data = item.content if item.kind == "file" else \
                item.target.encode()
            if item.compress:
                item.rsrc = b""
                data_fork = b""
            else:
                data_fork = data
            item.extents = self.allocate(data_fork, item.fragments)
            if item.compress in RSRC_KINDS:
                stored = {"rsrc-stored-first": 0,
                          "rsrc-stored-last": len(pack_blocks(
                              item.content)) - 1}.get(item.compress)
                if item.compress == "type10":
                    item.rsrc = chunk_fork(item.content,
                                           lambda part: b"\xcc" + part)
                elif item.compress == "type14":
                    # A block without a vector is stored.
                    item.rsrc = chunk_fork(item.content,
                                           lzbitmap.block_of)
                elif item.compress.startswith("lzvn-rsrc"):
                    item.rsrc = chunk_fork(item.content, lzvn.compress,
                                           item.compress.endswith("first"))
                elif item.compress.startswith("lzfse-rsrc"):
                    item.rsrc = chunk_fork(item.content, lzfse.encode,
                                           item.compress.endswith("first"),
                                           b"\xff")
                else:
                    item.rsrc = resource_fork(item.content, stored)
                item.rsrc_extents = self.allocate(item.rsrc, 1)
            for fork, extents in ((0, item.extents), (0xff, item.rsrc_extents)):
                if len(extents) > 8:
                    overflow.append((item.cnid, fork, extents))
        data_blocks = self.next_block
        self.catalog = self.catalog_tree()
        self.attributes = self.attribute_tree()
        self.extents_tree = self.extents_overflow(overflow)
        return self.image(wrapper)

    def allocate(self, data, fragments):
        """Extents for the bytes: 'fragments' extents, each separated from
        the next by a block that belongs to nobody."""
        blocks = (len(data) + BS - 1) // BS
        extents = []
        if blocks == 0:
            return extents
        per = max(1, blocks // fragments)
        done = 0
        while done < blocks:
            n = min(per, blocks - done) if len(extents) < fragments - 1 \
                else blocks - done
            extents.append((self.next_block, n))
            for b in range(n):
                chunk = data[(done + b) * BS:(done + b + 1) * BS]
                self.blocks_data[self.next_block + b] = chunk
            self.next_block += n + (1 if fragments > 1 else 0)
            done += n
        return extents

    # --- the trees
    def fork_data(self, size, extents):
        """The fork: the first 8 of the extents, and the number of blocks of
        all of them."""
        blocks = sum(n for _, n in extents)
        out = u64(size) + u32(0) + u32(blocks)
        extents = extents[:8]
        for i in range(8):
            if i < len(extents):
                out += u32(extents[i][0]) + u32(extents[i][1])
            else:
                out += bytes(8)
        return out

    def bsd(self, item, special=0, flags=0):
        mode = 0 if item.nomode else item.mode | \
            {"dir": 0o040000, "file": 0o100000, "symlink": 0o120000}[item.kind]
        return (u32(item.uid) + u32(item.gid) + bytes([0, flags]) + u16(mode)
                + u32(special))

    def catalog_key(self, parent, name):
        return u32(parent) + units(ondisk(name))

    def folder_record(self, item, valence):
        date = item.mtime + EPOCH
        return (u16(HFS_FOLDER) + u16(0x0002) + u32(valence) + u32(item.cnid)
                + u32(date) * 5 + self.bsd(item) + bytes(16) + bytes(16)
                + u32(0) + u32(0))

    def file_record(self, item, source=None):
        """A file record. 'source' is the item with the data (the inode of a
        hard link)."""
        src = source or item
        date = src.mtime + EPOCH
        if item.kind == "dirlink":
            # An alias with the flag of a link chain; the Finder's alias
            # files do not have the flag.
            return (u16(HFS_FILE) + u16(0x0022 if item.inode else 0x0002) +
                    u32(0) + u32(item.cnid) + u32(date) * 5 +
                    u32(item.uid) + u32(item.gid) + bytes(2) +
                    u16(0o100644) + u32(item.inode) + b"fdrpMACS" +
                    b"\x80\x00" + bytes(6) + bytes(16) + u32(0) + u32(0) +
                    self.fork_data(0, []) + self.fork_data(0, []))
        flags = 0
        ftype, creator, special = b"\0\0\0\0", b"\0\0\0\0", 0
        data_size = len(src.content) if src.kind == "file" else \
            len(src.target.encode())
        extents = src.extents
        rsrc = (0, [])
        owner_flags = 0
        if src.compress:
            owner_flags = UF_COMPRESSED
            flags |= 0x0004
            data_size = 0
            extents = []
            if src.rsrc:
                rsrc = (len(src.rsrc), src.rsrc_extents)
        if item.inode:
            ftype, creator = b"hlnk", b"hfs+"
            special = item.inode
            date = item.mtime + EPOCH
            data_size, extents, rsrc = 0, [], (0, [])
            owner_flags = 0
        if src.is_inode:
            special = src.is_inode
        bsd = self.bsd(src if not item.inode else item, special, owner_flags)
        return (u16(HFS_FILE) + u16(0x0002 | flags) + u32(0) + u32(item.cnid)
                + u32(date) * 5 + bsd + ftype + creator + bytes(8)
                + bytes(16) + u32(0) + u32(0)
                + self.fork_data(data_size, extents)
                + self.fork_data(rsrc[0], rsrc[1]))

    def thread_record(self, kind, parent, name):
        return u16(kind) + u16(0) + u32(parent) + units(ondisk(name))

    def catalog_tree(self):
        records = []
        root = self.items[0]
        kids = {p: sorted(v, key=lambda i: self.sort_name(i.path))
                for p, v in self.children.items()}
        private_name = "\0\0\0\0HFS+ Private Data"

        def key_of(parent, name):
            return self.catalog_key(parent, name)

        # The root folder is a child of the parent 1.
        records.append((1, self.volume_name,
                        self.folder_record(root, len(kids.get("", [])) + 1)))
        records.append((2, "", self.thread_record(HFS_FOLDER_THREAD, 1,
                                                  self.volume_name)))
        # The private directory of the inodes.
        private = Item("private", "dir", mode=0o555)
        private.cnid = self.private_cnid
        records.append((2, private_name, self.folder_record(private, len(
            self.inodes))))
        records.append((private.cnid, "", self.thread_record(
            HFS_FOLDER_THREAD, 2, private_name)))
        for number, inode in self.inodes.items():
            fake = Item("", "file")
            fake.cnid = inode.cnid
            records.append((private.cnid, "iNode%d" % number,
                            self.file_record(inode)))
        for parent_path, items in kids.items():
            parent_cnid = self.by_path[parent_path].cnid
            for item in items:
                name = item.path.rpartition("/")[2]
                if item.kind == "dir":
                    rec = self.folder_record(item, len(kids.get(item.path,
                                                                [])))
                    thread = HFS_FOLDER_THREAD
                else:
                    source = self.inodes[item.inode] \
                        if item.inode and item.kind != "dirlink" else None
                    rec = self.file_record(item, source)
                    thread = HFS_FILE_THREAD
                records.append((parent_cnid, name, rec))
                records.append((item.cnid, "", self.thread_record(
                    thread, parent_cnid, name)))
        records.sort(key=lambda r: (r[0], self.sort_name(r[1])))
        return self.btree([(self.catalog_key(p, n), d) for p, n, d in records],
                          0xBC if self.hfsx else 0xCF, 516)

    def sort_name(self, path):
        name = ondisk(path.rpartition("/")[2])
        if self.hfsx:
            return tuple(name.encode("utf-16-be"))
        return fold(name)

    def attribute_tree(self):
        records = []
        for item in self.stored:
            if item.kind in ("dir", "dirlink") or item.inode:
                continue
            if not item.compress and not item.extra_attrs:
                continue
            attrs = list(item.extra_attrs)
            if item.compress:
                size = len(item.content)
                if item.compress == "attr":
                    payload = zlib.compress(item.content)
                    value = decmpfs(3, size, payload)
                elif item.compress == "attr-stored":
                    value = decmpfs(3, size, b"\xff" + item.content)
                elif item.compress in ("rsrc", "rsrc-stored-first",
                                       "rsrc-stored-last"):
                    value = decmpfs(4, size, b"")
                elif item.compress == "lzvn-attr":
                    value = decmpfs(7, size, lzvn.compress(item.content))
                elif item.compress == "lzvn-attr-stored":
                    value = decmpfs(7, size, b"\x06" + item.content)
                elif item.compress.startswith("lzvn-rsrc"):
                    value = decmpfs(8, size, b"")
                elif item.compress == "lzfse-attr":
                    value = decmpfs(11, size, lzfse.encode(item.content))
                elif item.compress == "lzfse-attr-stored":
                    value = decmpfs(11, size, b"\xff" + item.content)
                elif item.compress.startswith("lzfse-rsrc"):
                    value = decmpfs(12, size, b"")
                elif item.compress == "type9":
                    value = decmpfs(9, size, b"\xcc" + item.content)
                elif item.compress == "type10":
                    value = decmpfs(10, size, b"")
                elif item.compress == "type13":
                    value = decmpfs(13, size, lzbitmap.block_of(item.content))
                elif item.compress == "type13-stored":
                    value = decmpfs(13, size, b"\xff" + item.content)
                elif item.compress == "type14":
                    value = decmpfs(14, size, b"")
                else:
                    value = decmpfs(5, size, b"")
                attrs.append(("com.apple.decmpfs", value))
            for name, value in attrs:
                key = (u16(0) + u32(item.cnid) + u32(0) + units(name))
                data = u32(0x10) + u32(0) + u32(0) + u32(len(value)) + value
                records.append((item.cnid, name.lower(), key, data))
        records.sort(key=lambda r: (r[0], r[1]))
        return self.btree([(r[2], r[3]) for r in records], 0xCF, 266, 4096)

    def extents_overflow(self, overflow):
        records = []
        for cnid, fork, extents in overflow:
            start = sum(n for _, n in extents[:8])
            rest = extents[8:]
            while rest:
                part, rest = rest[:8], rest[8:]
                key = bytes([fork, 0]) + u32(cnid) + u32(start)
                data = b"".join(u32(a) + u32(n) for a, n in part)
                data += bytes(64 - len(data))
                records.append((cnid, fork, start, key, data))
                start += sum(n for _, n in part)
        records.sort(key=lambda r: r[:3])
        return self.btree([(r[3], r[4]) for r in records], 0, 10)

    def btree(self, records, compare_type, max_key, size=NODE):
        """A B-tree with nodes of size bytes. records: (key, data) in the
        order of the tree; the key without its length field. Returns the
        bytes of the nodes and their number."""
        def encoded(key, data):
            rec = u16(len(key)) + key
            if len(rec) % 2:
                rec += b"\0"
            return rec + data

        def pack(recs):
            nodes, current, used = [], [], 14 + 2
            for rec in recs:
                if current and used + len(rec) + 2 > size:
                    nodes.append(current)
                    current, used = [], 14 + 2
                current.append(rec)
                used += len(rec) + 2
            nodes.append(current)
            return nodes

        def node_bytes(recs, kind, height, flink, blink):
            body = bytearray(14)
            offsets = [14]
            for rec in recs:
                body += rec
                offsets.append(len(body))
            assert len(body) + 2 * len(offsets) <= size, "node is full"
            body += bytes(size - len(body) - 2 * len(offsets))
            for off in reversed(offsets):
                body += u16(off)
            body[0:4] = u32(flink)
            body[4:8] = u32(blink)
            body[8] = kind & 0xff
            body[9] = height
            body[10:12] = u16(len(recs))
            return bytes(body)

        levels = []
        if records:
            leaves = pack([encoded(k, d) for k, d in records])
            firsts, index = [], 0
            for group in leaves:
                firsts.append(records[index][0])
                index += len(group)
            levels.append(leaves)
            # The upper levels: each record names the first key of a node of
            # the level below and its number (the header node is 0, the
            # levels follow from the leaves up).
            while len(levels[-1]) > 1:
                base = 1 + sum(len(l) for l in levels[:-1])
                recs = [encoded(firsts[i], u32(base + i))
                        for i in range(len(levels[-1]))]
                nodes = pack(recs)
                upper, index = [], 0
                for group in nodes:
                    upper.append(firsts[index])
                    index += len(group)
                firsts = upper
                levels.append(nodes)

        numbers, n = [], 1
        for level in levels:
            numbers.append(list(range(n, n + len(level))))
            n += len(level)
        total = n
        nodes = [b""] * total
        for li, level in enumerate(levels):
            for ni, recs in enumerate(level):
                flink = numbers[li][ni + 1] if ni + 1 < len(level) else 0
                blink = numbers[li][ni - 1] if ni > 0 else 0
                nodes[numbers[li][ni]] = node_bytes(
                    recs, -1 if li == 0 else 0, li + 1, flink, blink)
        root = numbers[-1][0] if levels else 0
        first_leaf = numbers[0][0] if levels else 0
        last_leaf = numbers[0][-1] if levels else 0
        header = (u16(len(levels)) + u32(root) + u32(len(records)) +
                  u32(first_leaf) + u32(last_leaf) + u16(size) +
                  u16(max_key) + u32(total) + u32(0) + u16(0) + u32(0) +
                  bytes([0, compare_type]) + u32(6) + bytes(64))
        assert len(header) == 106
        bitmap = bytearray(size - 14 - 106 - 128 - 8)
        for i in range(total):
            bitmap[i // 8] |= 0x80 >> (i % 8)
        head = bytearray(14) + header + bytes(128) + bytes(bitmap)
        offsets = [14, 14 + 106, 14 + 106 + 128, len(head)]
        head += bytes(size - len(head) - 2 * len(offsets))
        for off in reversed(offsets):
            head += u16(off)
        head[8] = 1
        head[9] = 0
        head[10:12] = u16(3)
        nodes[0] = bytes(head)
        return b"".join(nodes), total

    def sector_image(self, wrapper):
        meta_blocks = 48
        total_blocks = self.next_block + 8
        disk = bytearray(total_blocks * BS)
        cat, cat_nodes = self.catalog
        att, att_nodes = self.attributes
        ext, ext_nodes = self.extents_tree
        assert len(cat) <= 32 * BS and len(att) <= 8 * BS
        assert len(ext) <= 4 * BS
        disk[6 * BS:6 * BS + len(cat)] = cat
        disk[38 * BS:38 * BS + len(att)] = att
        disk[2 * BS:2 * BS + len(ext)] = ext
        for block, chunk in self.blocks_data.items():
            disk[block * BS:block * BS + len(chunk)] = chunk
        used = bytearray((total_blocks + 7) // 8)
        for b in range(self.next_block):
            used[b // 8] |= 0x80 >> (b % 8)
        disk[1 * BS:1 * BS + len(used)] = used
        # The volume header at 1024.
        files = sum(1 for i in self.items if i.kind != "dir")
        folders = sum(1 for i in self.items if i.kind == "dir")
        sig = b"HX" if self.hfsx else b"H+"
        vh = (sig + u16(5 if self.hfsx else 4) + u32(0x100) + u32(0x31302E30)
              + u32(0) + u32(EPOCH + 1400000000) * 4 + u32(files)
              + u32(folders) + u32(BS) + u32(total_blocks) + u32(0)
              + u32(self.next_block) + u32(0) + u32(0) + u32(self.next_cnid)
              + u32(1) + u64(0) + bytes(32))
        alloc = self.fork_data(len(used), [(1, 1)])
        extf = self.fork_data(ext_nodes * NODE, [(2, 4)])
        catf = self.fork_data(cat_nodes * NODE, [(6, 32)])
        attf = self.fork_data(att_nodes * 4096, [(38, 8)])
        vh += alloc + extf + catf + attf + self.fork_data(0, [])
        disk[1024:1024 + len(vh)] = vh
        return bytes(disk)

    def image(self, wrapper):
        volume = self.sector_image(wrapper)
        if not wrapper:
            return volume
        # An HFS wrapper: an MDB whose allocation blocks of 512 bytes hold
        # the HFS+ volume, which starts at block 4 of the allocation area.
        start_sector = 8
        embed_start = 4
        offset = start_sector * 512 + embed_start * 512
        mdb = bytearray(512)
        mdb[0:2] = b"BD"
        mdb[20:24] = u32(512)
        mdb[28:30] = u16(start_sector)
        mdb[124:126] = b"H+"
        mdb[126:128] = u16(embed_start)
        mdb[128:130] = u16((len(volume) + 511) // 512)
        disk = bytearray(offset) + volume
        disk[1024:1024 + 512] = mdb
        return bytes(disk)

    # --- the expected listing
    def listing(self):
        rows = []

        def walk(path, shown):
            for item in sorted(self.children.get(path, []),
                               key=lambda i: self.sort_name(i.path)):
                if item.path == DIRECTORY_INODES and item.kind == "dir":
                    continue
                name = shown + item.path.rpartition("/")[2]
                if item.kind == "dirlink" and item.inode:
                    target = self.by_path[
                        "%s/dir_%d" % (DIRECTORY_INODES, item.inode)]
                    rows.append("%s\tdir\t%o\t%d\t%d\t%d\t0\t%d\tplain\t\n" %
                                (name, 0o040000 | target.mode, target.uid,
                                 target.gid, target.mtime, item.inode))
                    walk(target.path, name + "/")
                    continue
                if item.kind == "dirlink":
                    # A file of the Finder's alias kind without the flag.
                    rows.append("%s\tfile\t100644\t%d\t%d\t%d\t0\t0\t"
                                "plain\t%s\n" %
                                (name, item.uid, item.gid, item.mtime,
                                 hashlib.sha1(b"").hexdigest()))
                    continue
                rows.append(self.row(item, name))
                if item.kind == "dir":
                    walk(item.path, name + "/")

        walk("", "")
        return "".join(rows)

    def row(self, item, path):
        src = self.inodes[item.inode] if item.inode else item
        # The model has the POSIX name, with ':' where the volume has '/',
        # which the reader shows as ':' again.
        typ = {"dir": "dir", "file": "file", "symlink": "symlink"}[item.kind]
        if item.nomode:
            mode = {"dir": 0o40755, "file": 0o100644,
                    "symlink": 0o100644}[item.kind]
            typ = "dir" if item.kind == "dir" else "file"
        else:
            mode = src.mode | {"dir": 0o040000, "file": 0o100000,
                               "symlink": 0o120000}[src.kind]
        if src.kind == "dir":
            size = 0
            extra = ""
            storage = "plain"
        elif src.kind == "symlink":
            size = len(src.target.encode())
            extra = src.target
            storage = "plain"
        else:
            size = len(src.content)
            storage = "plain"
            extra = hashlib.sha1(src.content).hexdigest()
            if src.compress == "type5":
                storage = "unsupported"
                extra = "ERROR"
            elif src.compress in ATTR_KINDS:
                storage = "decmpfs-attr"
            elif src.compress in RSRC_KINDS:
                storage = "decmpfs-rsrc"
        link = item.inode
        return "%s\t%s\t%o\t%d\t%d\t%d\t%d\t%d\t%s\t%s\n" % (
            path, typ, mode, src.uid, src.gid,
            src.mtime, size, link, storage, extra)


# The directory of the hard-linked directories, directly below the root.
DIRECTORY_INODES = ".HFS+ Private Directory Data\r"


def directory_link_model(extra=(), cr_names=True):
    """Hard links of directories: two to one directory, one of them nested in
    the directory of another, an alias file without the flag, and folders
    that only look like the private ones. 'extra' are more items. Without
    'cr_names' there is no listed name with a CR."""
    b = Builder()
    private = DIRECTORY_INODES
    b.add(private, "dir", mode=0o555)
    b.add(private + "/dir_21", "dir", mode=0o750, mtime=1450000000)
    b.add(private + "/dir_21/inside.txt", "file", content=b"in 21\n")
    b.add(private + "/dir_21/sub", "dir")
    b.add(private + "/dir_21/sub/deep", "file", content=b"deep\n")
    b.add(private + "/dir_21/nested", "dirlink", inode=22)
    b.add(private + "/dir_22", "dir", mtime=1460000000)
    b.add(private + "/dir_22/leaf", "file", content=b"leaf\n")
    b.add("first", "dirlink", inode=21)
    b.add("second", "dir")
    b.add("second/again", "dirlink", inode=21)
    b.add("second/alias", "dirlink")
    # Only the exact names directly below the root are private.
    if cr_names:
        b.add("second/" + private, "dir")
        b.add("second/" + private + "/kept", "file", content=b"kept\n")
    b.add(".HFS+ Private Directory Data", "dir")
    b.add(".HFS+ Private Directory Data/kept", "file", content=b"kept\n")
    for args, kw in extra:
        b.add(*args, **kw)
    return b


def sample(seed, size):
    return common.text_bytes(seed, size)


def model(hfsx=False):
    b = Builder(hfsx)
    b.add("docs", "dir")
    b.add("docs/readme.txt", "file", content=b"Hello, HFS+.\n")
    b.add("docs/empty", "file", content=b"")
    b.add("docs/Maße é.txt".replace("é", "é"), "file",
          content=b"unicode name\n")
    b.add("docs/日本語", "file", content=b"cjk\n", mtime=1500000000)
    b.add("docs/a:b:c.xml", "file", content=b"colon in the posix name\n")
    b.add("docs/big.bin", "file", content=sample("big", 200000))
    b.add("docs/mode-600", "file", content=b"private\n", mode=0o600, uid=0,
          gid=0)
    b.add("bin", "dir")
    b.add("bin/tool", "file", content=sample("tool", 9000), mode=0o755)
    b.add("bin/link", "symlink", target="tool", mode=0o755)
    b.add("bin/abs-link", "symlink", target="/usr/lib/libz.dylib")
    # Many extents: the first 8 are in the catalog record, the rest in the
    # extents overflow file.
    b.add("frag", "dir")
    b.add("frag/fragmented.bin", "file", content=sample("frag", 100000),
          fragments=13)
    # Hard links to one inode, in different directories.
    b.add("links", "dir")
    b.add("links/original", "file", content=sample("inode", 7000),
          is_inode=77, mode=0o644, mtime=1450000000)
    b.add("links/hardlink-1", "file", inode=77, mtime=1450000001)
    b.add("links/hardlink-2", "file", inode=77, mtime=1450000002)
    # HFS compression.
    b.add("zip", "dir")
    b.add("zip/attr", "file", content=sample("attr", 3000),
          compress="attr")
    b.add("zip/attr-empty", "file", content=b"", compress="attr")
    b.add("zip/attr-stored", "file", content=common.random_bytes("r", 300),
          compress="attr-stored")
    b.add("zip/rsrc-one-block", "file", content=sample("rsrc1", 20000),
          compress="rsrc")
    b.add("zip/rsrc-blocks", "file", content=sample("rsrc3", 200000),
          compress="rsrc")
    b.add("zip/rsrc-exact-blocks", "file", content=sample("rsrc4", 131072),
          compress="rsrc")
    b.add("zip/rsrc-stored-first", "file",
          content=common.random_bytes("s", 100000),
          compress="rsrc-stored-first")
    # 7z does not read a stored last block (it has a short one).
    b.add("zip/rsrc-stored-last", "file",
          content=common.random_bytes("t", 100000),
          compress="rsrc-stored-last")
    # LZVN (types 7 and 8) and LZFSE (types 11 and 12). The files with
    # "lzfse" in the name need the LZFSE library to be read.
    b.add("zip/lzvn-attr", "file", content=sample("l7", 3000),
          compress="lzvn-attr")
    b.add("zip/lzvn-attr-stored", "file",
          content=common.random_bytes("l7s", 300),
          compress="lzvn-attr-stored")
    b.add("zip/lzvn-rsrc", "file", content=sample("l8", 200000),
          compress="lzvn-rsrc")
    b.add("zip/lzvn-rsrc-exact", "file", content=sample("l8e", 131072),
          compress="lzvn-rsrc")
    b.add("zip/lzvn-rsrc-stored-first", "file",
          content=common.random_bytes("l8s", 100000),
          compress="lzvn-rsrc-stored-first")
    b.add("zip/lzfse-attr", "file", content=sample("l11", 3000),
          compress="lzfse-attr")
    b.add("zip/lzfse-rsrc", "file", content=sample("l12", 200000),
          compress="lzfse-rsrc")
    # Stored LZFSE blocks need no LZFSE library. macOS 26 marks them with 0xff.
    b.add("zip/stored-ff-attr", "file",
          content=common.random_bytes("ffa", 300),
          compress="lzfse-attr-stored")
    b.add("zip/stored-ff-rsrc", "file",
          content=common.random_bytes("ffr", 40000),
          compress="lzfse-rsrc-stored-first")
    # Stored data (types 9 and 10), as macOS writes it.
    b.add("zip/type9", "file", content=sample("t9", 100), compress="type9")
    b.add("zip/type10", "file", content=common.random_bytes("t10", 200000),
          compress="type10")
    b.add("zip/type10-exact", "file", content=sample("t10e", 131072),
          compress="type10")
    # LZBITMAP (types 13 and 14) with Apple's streams (see lzbitmap.py). The
    # third block of the type 14 file is stored.
    vectors = lzbitmap.inputs()
    b.add("zip/type13", "file", content=vectors["mixed3000"],
          compress="type13")
    b.add("zip/type13-stored", "file", content=sample("t13s", 100),
          compress="type13-stored")
    b.add("zip/type14", "file",
          content=vectors["records65536"] + vectors["zeros65536"] +
          common.random_bytes("t14", 18928), compress="type14")
    # A type that is not read.
    b.add("zip/type5", "file", content=sample("t5", 100), compress="type5")
    b.add("zip/with-attrs", "file", content=sample("xa", 500),
          compress="attr",
          attrs=[("com.apple.FinderInfo", bytes(32)),
                 ("com.apple.quarantine", b"0001;x")])
    b.add("attrs-only", "file", content=b"x" * 10,
          attrs=[("com.apple.FinderInfo", bytes(32))])
    # Enough entries for a tree of several levels.
    b.add("many", "dir")
    for i in range(150):
        b.add("many/file-%03d" % i, "file", content=b"%d\n" % i, mtime=1400000000 + i)
    return b


def hfsx_model():
    """A case-sensitive volume with names that differ only in their case."""
    x = Builder(hfsx=True)
    x.add("Case", "file", content=b"upper\n")
    x.add("case", "file", content=b"lower\n")
    x.add("CASE", "file", content=b"all upper\n")
    x.add("sub", "dir")
    x.add("sub/same", "file", content=b"1\n")
    x.add("Sub", "dir")
    x.add("Sub/same", "file", content=b"2\n")
    return x


def write(directory):
    m = common.Manifest(directory)
    cases = []

    b = model()
    cases.append(("hfsplus", b.build(), b.listing()))
    b = model()
    cases.append(("hfsplus-wrapper", b.build(wrapper=True), b.listing()))

    x = hfsx_model()
    cases.append(("hfsx", x.build(), x.listing()))

    n = Builder()
    n.add("nomode", "file", content=b"no permissions\n", nomode=True)
    n.add("nomode-dir", "dir", nomode=True)
    cases.append(("no-permissions", n.build(), n.listing()))

    d = directory_link_model()
    cases.append(("directory-links", d.build(), d.listing()))

    for name, image, listing in cases:
        m.add(name, "hfsplus", image, listing.encode("utf-8"))

    # Directory links that cannot be listed: the directory is missing, or
    # it contains itself.
    private = DIRECTORY_INODES
    for name, extra in (
            ("directory-link-missing",
             [(("zz", "dirlink"), dict(inode=99))]),
            ("directory-link-cycle",
             [((private + "/dir_23", "dir"), {}),
              ((private + "/dir_23/self", "dirlink"), dict(inode=23)),
              (("zz", "dirlink"), dict(inode=23))])):
        m.add(name, "hfsplus-links", directory_link_model(extra).build(),
              None)

    for name, image, listing in cases[:1] + cases[2:3]:
        check_with_7z(name, image, listing)
    m.close()


def check_with_7z(name, image, listing):
    """7z reads the volume that the writer made and gets the same files: the
    volume is valid and the layout of the compressed files is the real one.
    This does not set the expected result, which is the model. 7z does not
    resolve hard links and does not read the LZFSE files of the fixtures (it
    wants the LZFSE blocks of the library, not LZVN blocks in an LZFSE
    stream), stored LZFSE blocks after 0xff, type 10 and LZBITMAP. The layout
    of types 9, 10, 13 and 14 was read back by the kernel of macOS 27."""
    tool = shutil.which("7z")
    if not tool:
        return
    with tempfile.TemporaryDirectory() as tmp:
        path = tmp + "/volume.hfs"
        with open(path, "wb") as f:
            f.write(image)
        subprocess.run([tool, "x", "-thfs", "-y", "-o" + tmp + "/out", path],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        root = tmp + "/out/Fixture"
        problems = []
        for line in listing.split("\n"):
            f = line.split("\t")
            if len(f) < 10 or f[1] != "file" or f[7] != "0" or \
                    f[9] == "ERROR" or f[0].endswith("rsrc-stored-last") or \
                    "lzfse" in f[0] or "stored-ff" in f[0] or "type10" in f[0] or \
                    "type13" in f[0] or "type14" in f[0]:
                continue
            # 7z writes ':' of a name as '_'.
            file = root + "/" + f[0].replace(":", "_")
            try:
                with open(file, "rb") as g:
                    got = hashlib.sha1(g.read()).hexdigest()
            except OSError:
                problems.append(f[0] + " is missing")
                continue
            if got != f[9]:
                problems.append(f[0] + " differs")
        if problems:
            raise RuntimeError("7z reads the volume %s differently from the "
                               "model: %s" % (name, problems[:5]))
