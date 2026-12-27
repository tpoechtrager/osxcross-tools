#!/usr/bin/env python3
# Checks the space management of an APFS container. It is written from the
# Apple File System Reference and from measurements with newfs_apfs of macOS 27
# and shares nothing with the writer and the readers of common/.
#
#   apfs-check.py [--space] [--blocks] <container>
#
#   --space    do not follow the object map of the container: there are no
#              volumes yet, and used blocks behind the internal pool are only
#              counted
#   --blocks   the file has only some blocks, each as its number (8 bytes,
#              little-endian) and its 4096 bytes; the others are zero
#
# It checks the checksums, the newest checkpoint with its ephemeral objects,
# the sizes and places that follow from the number of blocks, among them the
# node limits of the free queues, the chunk infos, both bitmaps against every
# block that something refers to, the free counts, the free queues and the
# next object identifier. A problem ends it with exit status 1 and a message.
#
# fsck_apfs does not check the node limits, but the kernel refuses to mount a
# container with others than it expects.

import struct
import sys

SIZE = 4096
CHUNK = 32768
PHYSICAL, EPHEMERAL = 0x40000000, 0x80000000
SUPERBLOCK, BTREE, NODE, SPACEMAN, CAB, CIB = 1, 2, 3, 5, 6, 7
QUEUE, OMAP, MAP, VOLUME, FSTREE = 9, 11, 12, 13, 14
EXTENTREF, SNAPMETA, REAPER = 15, 16, 17


def fail(message):
    sys.exit('apfs-check: ' + message)


def check(condition, message):
    if not condition:
        fail(message)


def same(what, value, expected):
    check(value == expected, '%s is %s, expected %s' % (what, value, expected))


def u16(data, at):
    return struct.unpack_from('<H', data, at)[0]


def u32(data, at):
    return struct.unpack_from('<I', data, at)[0]


def u64(data, at):
    return struct.unpack_from('<Q', data, at)[0]


def up(value, unit):
    return -(-value // unit)


def checksum(data):
    # The checksum makes both sums of the whole object 0.
    low = high = 0
    for word in struct.unpack('<%dI' % (len(data) // 4 - 2), data[8:]):
        low += word
        high += low
    for word in struct.unpack('<2I', data[:8]):
        low += word
        high += low
    return low % 0xffffffff == 0 and high % 0xffffffff == 0


class Runs:
    """Block ranges with what they are used for."""

    def __init__(self):
        self.list = []

    def add(self, start, count, what):
        if count:
            self.list.append((start, start + count, what))

    def count(self):
        return sum(end - start for start, end, _ in self.list)

    def merged(self):
        result = []
        last = None
        for start, end, what in sorted(self.list):
            if last is not None and start < last[1]:
                fail('block %d belongs to the %s and the %s'
                     % (start, last[2], what))
            if result and result[-1][1] == start:
                result[-1][1] = end
            else:
                result.append([start, end])
            last = (start, end, what)
        return result


def bitmap_runs(bitmap, base, runs):
    """Appends the ranges of set bits, joined with the last one of 'runs'."""

    def add(start, end):
        if runs and runs[-1][1] == start:
            runs[-1][1] = end
        else:
            runs.append([start, end])

    for at in range(0, len(bitmap), 64):
        part = bitmap[at:at + 64]
        if not any(part):
            continue
        if part == b'\xff' * 64:
            add(base + 8 * at, base + 8 * at + 512)
            continue
        for bit in range(512):
            if part[bit >> 3] >> (bit & 7) & 1:
                add(base + 8 * at + bit, base + 8 * at + bit + 1)


def total(runs):
    return sum(end - start for start, end in runs)


def text(runs):
    return ','.join('%d-%d' % (start, end - 1) for start, end in runs[:20])


def difference(ours, theirs):
    """The first block that only one of two lists of ranges has."""
    for a, b in zip(ours + [[1 << 60, 0]], theirs + [[1 << 60, 0]]):
        if a != b:
            return min(a[0], b[0]) if a[0] != b[0] else min(a[1], b[1])
    return None


def key_order(subtype):
    """How the keys of a tree are ordered."""

    def object_map(key):
        return struct.unpack('<2Q', key)

    def physical(key):
        head = u64(key, 0)
        return head & (1 << 60) - 1, head >> 60

    def file_system(key):
        identifier, kind = physical(key)
        rest = ()
        if kind == 9:  # a directory entry, by hash and length, then name
            rest = u32(key, 8), key[12:]
        elif kind == 4:  # an extended attribute, by name
            rest = key[10:],
        elif kind in (5, 8):  # a sibling or the offset of an extent
            rest = u64(key, 8),
        return (identifier, kind) + rest

    return {OMAP: object_map, FSTREE: file_system,
            QUEUE: object_map}.get(subtype, physical)


class Expected:
    """What newfs_apfs chooses for a number of blocks."""

    def __init__(self, blocks):
        gib = 1 << 18
        self.chunks = up(blocks, CHUNK)
        self.cibs = up(self.chunks, 126)
        self.volumes = min(up(blocks, gib // 2), 100)
        # The rules of the node limits were fitted to newfs_apfs. There is no
        # tree of two nodes: a root that is no leaf has two children.
        if blocks < gib:
            self.main = up(blocks, 4544)
        elif blocks < 4 * gib:
            self.main = up(blocks, 2272)
        else:
            self.main = 512
        self.ip = up(3 * self.chunks, 1127)
        self.main = 3 if self.main == 2 else self.main
        self.ip = 3 if self.ip == 2 else self.ip
        least = min(self.main, 8)
        objects = 3 + self.ip + self.main + 8 * self.volumes * least
        self.data = 4 * objects
        self.descriptors = 4 * (up(objects, (SIZE - 40) // 40) + 1)
        self.pool = 3 * (self.chunks + self.cibs)
        self.bitmaps = up(self.pool, CHUNK)
        self.info = least << 32 | 4 << 16 | 1


class Container:
    def __init__(self, read, blocks_in_file):
        self.read_block = read
        self.used = Runs()
        self.pool = Runs()
        first = read(0)
        check(checksum(first) and first[32:36] == b'NXSB',
              'no container superblock in block 0')
        same('the block size', u32(first, 36), SIZE)
        self.blocks = u64(first, 40)
        check(blocks_in_file is None or blocks_in_file >= self.blocks,
              'the file is shorter than the container')
        self.expected = Expected(self.blocks)
        check(self.expected.cibs <= 131, 'containers above 2 TiB are not '
              'supported')
        self.used.add(0, 1, 'superblock')
        self.checkpoint(first)
        self.highest = max(self.objects)
        self.space_manager()

    def object(self, block, what, kind, identifier=None, subtype=0):
        check(0 < block < self.blocks,
              'the %s is outside the container, at block %d' % (what, block))
        data = self.read_block(block)
        check(checksum(data), 'wrong checksum of the %s at block %d'
              % (what, block))
        name = '%s at block %d: ' % (what, block)
        same(name + 'type', u32(data, 24), kind)
        same(name + 'subtype', u32(data, 28), subtype)
        same(name + 'identifier', u64(data, 8),
             block if identifier is None else identifier)
        check(0 < u64(data, 16) < 1 << 60, name + 'transaction')
        if hasattr(self, 'transaction'):
            check(u64(data, 16) <= self.transaction, name + 'too new')
        return data

    def checkpoint(self, first):
        start, blocks = u64(first, 112), u32(first, 104)
        same('the descriptor area', (start, blocks),
             (1, self.expected.descriptors))
        newest = None
        for block in range(start, start + blocks):
            data = self.read_block(block)
            if not any(data):
                continue
            check(checksum(data), 'wrong checksum in the descriptor area, '
                  'block %d' % block)
            if u32(data, 24) == SUPERBLOCK | EPHEMERAL and (
                    newest is None or u64(data, 16) > u64(newest, 16)):
                newest = data
        check(newest is not None, 'no superblock in the descriptor area')
        # The counters, one of which counts the checksums, go on between the
        # two copies.
        check(u64(newest, 16) != u64(first, 16) or
              newest[8:984] + newest[1240:] == first[8:984] + first[1240:],
              'block 0 differs from the superblock of the same transaction')
        self.sb = newest
        self.transaction = u64(newest, 16)
        same('the magic of the superblock', newest[32:36], b'NXSB')
        same('the identifier of the superblock', u64(newest, 8), 1)
        same('the number of blocks', u64(newest, 40), self.blocks)
        same('the incompatible features', u64(newest, 64), 2)
        same('the next transaction', u64(newest, 96), self.transaction + 1)
        same('the maximum of volumes', u32(newest, 180),
             self.expected.volumes)
        same('nx_ephemeral_info', u64(newest, 1312), self.expected.info)
        data_start, data_blocks = u64(newest, 120), u32(newest, 108)
        same('the data area', (data_start, data_blocks),
             (start + blocks, self.expected.data))
        self.used.add(start, blocks, 'descriptor area')
        self.used.add(data_start, data_blocks, 'data area')
        self.next = data_start + data_blocks

        next_, next_data, index, length, data_index, data_length = \
            struct.unpack_from('<6I', newest, 128)
        for what, first_index, used_length, size in (
                ('descriptor', index, length, blocks),
                ('data', data_index, data_length, data_blocks)):
            check(first_index < size and used_length <= size,
                  'the index or length in the %s area is outside it' % what)
        same('the next descriptor block', next_, (index + length) % blocks)
        same('the next data block', next_data,
             (data_index + data_length) % data_blocks)
        self.objects = {}
        places = []
        for i in range(length):
            block = start + (index + i) % blocks
            if i == length - 1:
                same('the last block of the checkpoint',
                     self.read_block(block) == newest, True)
                break
            data = self.object(block, 'checkpoint map', MAP | PHYSICAL)
            same('the transaction of the checkpoint map', u64(data, 16),
                 self.transaction)
            same('the flags of the checkpoint map', u32(data, 32),
                 int(i == length - 2))
            for j in range(u32(data, 36)):
                kind, subtype, size, _, _, oid, place = struct.unpack_from(
                    '<4I3Q', data, 40 + 40 * j)
                same('the size of an ephemeral object', size, SIZE)
                item = self.object(place, 'ephemeral object', kind, oid,
                                   subtype)
                same('the transaction of an ephemeral object', u64(item, 16),
                     self.transaction)
                check(kind & 0xc0000000 == EPHEMERAL, 'no ephemeral type')
                check(oid not in self.objects, 'ephemeral object twice')
                self.objects[oid] = item
                places.append(place)
        same('the places of the ephemeral objects', sorted(places),
             sorted(data_start + (data_index + i) % data_blocks
                    for i in range(data_length)))
        self.reaper()

    def ephemeral(self, oid, what, kind, subtype=0):
        check(oid in self.objects, 'no %s in the checkpoint' % what)
        data = self.objects[oid]
        same('the type of the ' + what, (u32(data, 24), u32(data, 28)),
             (kind | EPHEMERAL, subtype))
        return data

    def reaper(self):
        data = self.ephemeral(u64(self.sb, 168), 'reaper', REAPER)
        check(u64(data, 32) > u64(data, 40), 'the identifiers of the reaper')
        same('the flags of the reaper', u32(data, 64), 1)
        same('the state buffer of the reaper', u32(data, 108), SIZE - 112)

    def nodes(self, data, what, fixed, child):
        """The records of the leaves below a root, and the number of nodes."""
        info = data[SIZE - 40:]
        same('the node size of the ' + what, u32(info, 4), SIZE)
        same('the key and value size of the ' + what,
             (u32(info, 8), u32(info, 12)), fixed or (0, 0))
        records = []
        count = 0
        stack = [(data, None, None)]
        while stack:
            node, level, separator = stack.pop()
            count += 1
            flags, height, keys, table, table_size = struct.unpack_from(
                '<HHIHH', node, 32)
            root = level is None
            check(root or height == level, 'a level of the ' + what)
            same('the flags of a node of the ' + what, flags & 7,
                 int(root) | (0 if height else 2) | (4 if fixed else 0))
            check(root or keys, 'an empty node in the ' + what)
            base = 56 + table + table_size
            end = SIZE - (40 if root else 0)
            check(table + keys * (4 if fixed else 8) <= table_size and
                  base <= end, 'the table of contents of the ' + what)
            entries = []
            for i in range(keys):
                if fixed:
                    key, value = struct.unpack_from('<2H', node,
                                                    56 + table + 4 * i)
                    key_size, value_size = fixed
                else:
                    key, key_size, value, value_size = struct.unpack_from(
                        '<4H', node, 56 + table + 8 * i)
                if height:
                    value_size = 8
                if value == 0xffff:
                    value = value_size = 0
                check(base + key + key_size <= end - value and
                      value_size <= value, 'an entry of the ' + what)
                entries.append((node[base + key:base + key + key_size],
                                node[end - value:end - value + value_size]))
            check(root or entries[0][0] == separator,
                  'an index key of the %s is not the first key of its node'
                  % what)
            if height:
                stack.extend((child(u64(value, 0)), height - 1, key)
                             for key, value in reversed(entries))
            else:
                records += entries
        order = key_order(u32(data, 28))
        keys = [order(key) for key, _ in records]
        check(all(a < b for a, b in zip(keys, keys[1:])),
              'the records of the %s are not in order' % what)
        same('the record count of the ' + what, u64(info, 24), len(records))
        same('the node count of the ' + what, u64(info, 32), count)
        return records, count

    def space_manager(self):
        sm = self.ephemeral(u64(self.sb, 152), 'space manager', SPACEMAN)
        want = self.expected
        same('the block and chunk sizes', struct.unpack_from('<4I', sm, 32),
             (SIZE, CHUNK, 126, 507))
        blocks, chunks, cibs, cabs, free, addresses, _, _ = \
            struct.unpack_from('<2Q2IQ2IQ', sm, 48)
        same('the blocks of the space manager', blocks, self.blocks)
        same('the number of chunks', chunks, want.chunks)
        same('the number of chunk info blocks', (cibs, cabs), (want.cibs, 0))
        same('the second device', struct.unpack_from('<2Q2IQ', sm, 96),
             (0, 0, 0, 0, 0))
        same('the addresses of the second device', u32(sm, 128),
             addresses + 8 * cibs)
        same('the flags of the space manager', u32(sm, 144), 1)
        same('the versions in the ip bitmap ring', u32(sm, 148), 16)
        pool, bitmaps, ring, ring_start, pool_start = struct.unpack_from(
            '<Q2I2Q', sm, 152)
        same('the internal pool', (ring_start, ring, bitmaps, pool_start,
                                   pool),
             (self.next, 16 * want.bitmaps, want.bitmaps,
              self.next + 16 * want.bitmaps, want.pool))
        self.used.add(ring_start, ring, 'ip bitmap ring')
        self.used.add(pool_start, pool, 'internal pool')
        self.pool_start = pool_start
        self.next = pool_start + pool
        self.main_queue = []
        self.free_queue(sm, 0, 'ip free queue', want.ip)
        self.free_queue(sm, 1, 'main free queue', want.main)
        same('the third free queue', any(sm[280:320]), False)

        head, tail, transactions, current, unused, version, size = \
            struct.unpack_from('<2H5I', sm, 320)
        same('the version and size of the space manager', (version, size),
             (1, 2520))
        same('the arrays of the space manager',
             (transactions, current, unused, addresses),
             (size, size + 8 * bitmaps, size + 8 * bitmaps +
              8 * up(bitmaps, 4), size + 8 * bitmaps + 8 * up(bitmaps, 4) +
              8 * up(ring, 4)))
        indexes = [u16(sm, current + 2 * i) for i in range(bitmaps)]
        for i in range(bitmaps):
            check(0 < u64(sm, transactions + 8 * i) <= self.transaction,
                  'the transaction of an ip bitmap')
        chain = []
        while head != 0xffff:
            check(head < ring and len(chain) < ring, 'the list of the unused '
                  'ip bitmap blocks')
            chain.append(head)
            head = u16(sm, unused + 2 * head)
        same('the end of the list of the unused ip bitmap blocks', tail,
             chain[-1] if chain else 0xffff)
        same('the blocks of the ip bitmap ring', sorted(indexes + chain),
             list(range(ring)))

        self.marked = []
        zeros = 0
        for i in range(cibs):
            zeros += self.chunk_info(u64(sm, addresses + 8 * i), i)
        same('the free blocks', free, zeros)
        self.free = free
        pool_marked = []
        for i, index in enumerate(indexes):
            bitmap_runs(self.read_block(ring_start + index),
                        pool_start + i * CHUNK, pool_marked)
        self.compare('ip bitmap', pool_marked, self.pool.merged())

    def compare(self, what, marked, referenced):
        block = difference(marked, referenced)
        if block is not None:
            fail('the %s has the used blocks %s, but %s are in use, first '
                 'difference at block %d'
                 % (what, text(marked), text(referenced), block))

    def free_queue(self, sm, index, what, limit):
        count, tree, oldest, nodes = struct.unpack_from('<3QH', sm,
                                                        200 + 40 * index)
        same('the node limit of the ' + what, nodes, limit)
        root = self.ephemeral(tree, 'root of the ' + what, BTREE, QUEUE)
        records, used = self.nodes(
            root, what, (16, 8),
            lambda oid: self.ephemeral(oid, 'node of the ' + what, NODE,
                                       QUEUE))
        check(used <= limit, 'too many nodes in the ' + what)
        same('the flags of the ' + what, u32(root, SIZE - 40), 0xe)
        same('the order of the ' + what, records,
             sorted(records, key=lambda r: struct.unpack('<2Q', r[0])))
        blocks = 0
        for key, value in records:
            length = u64(value, 0) if value else 1
            # Blocks of the pool are in one queue, all others in the second.
            runs = self.used if index else self.pool
            runs.add(u64(key, 8), length, what)
            blocks += length
        same('the blocks of the ' + what, count, blocks)
        same('the oldest transaction of the ' + what, oldest,
             u64(records[0][0], 0) if records else 0)

    def chunk_info(self, place, index):
        self.pool.add(place, 1, 'chunk info block')
        cib = self.object(place, 'chunk info block', CIB | PHYSICAL)
        first = index * 126
        same('the index and count of a chunk info block',
             struct.unpack_from('<2I', cib, 32),
             (index, min(126, self.expected.chunks - first)))
        zeros = 0
        for i in range(u32(cib, 36)):
            transaction, start, size, free, place = struct.unpack_from(
                '<2Q2IQ', cib, 40 + 32 * i)
            name = 'chunk %d: ' % (first + i)
            check(transaction <= self.transaction, name + 'transaction')
            same(name + 'range', (start, size),
                 ((first + i) * CHUNK,
                  min(CHUNK, self.blocks - (first + i) * CHUNK)))
            if place:
                self.pool.add(place, 1, 'chunk bitmap')
                runs = []
                bitmap_runs(self.read_block(place), start, runs)
                same(name + 'free blocks', free, size - total(runs))
                check(not runs or runs[-1][1] <= start + size,
                      name + 'used blocks behind the end')
                for run in runs:
                    if self.marked and self.marked[-1][1] == run[0]:
                        self.marked[-1][1] = run[1]
                    else:
                        self.marked.append(run)
            else:
                same(name + 'free blocks', free, size)
            zeros += free
        return zeros

    def object_map(self, block, what, flags):
        data = self.object(block, what, OMAP | PHYSICAL)
        self.used.add(block, 1, what)
        same('the flags of the ' + what, u32(data, 32), flags)
        records = self.physical_tree(u64(data, 48), 'tree of the ' + what,
                                     OMAP, (16, 16))
        result = {}
        for key, value in records:
            oid, transaction = struct.unpack('<2Q', key)
            check(transaction <= self.transaction, 'the %s has a newer object'
                  % what)
            same('the flags and size of an entry of the ' + what,
                 struct.unpack_from('<2I', value, 0), (0, SIZE))
            result[oid] = u64(value, 8)
        self.highest = max([self.highest] + list(result))
        return result

    def physical_tree(self, block, what, subtype, fixed=None):
        def node(kind):
            def read(place):
                self.used.add(place, 1, what)
                return self.object(place, what, kind | PHYSICAL, None,
                                   subtype)
            return read
        return self.nodes(node(BTREE)(block), what, fixed, node(NODE))[0]

    def volume(self, oid, objects):
        check(oid in objects, 'volume %d is not in the object map' % oid)
        self.used.add(objects[oid], 1, 'volume superblock')
        sb = self.object(objects[oid], 'volume superblock', VOLUME, oid)
        same('the magic of the volume superblock', sb[32:36], b'APSB')
        # Case-insensitive or insensitive to the normalization of names only.
        check(u64(sb, 56) in (1, 8),
              'the incompatible features of the volume are %#x' % u64(sb, 56))
        before = self.used.count()
        own = self.object_map(u64(sb, 128), 'volume object map', 0)

        def node(kind):
            def read(identifier):
                check(identifier in own, 'node %d of the file-system tree is '
                      'not in the object map' % identifier)
                place = own[identifier]
                self.used.add(place, 1, 'file-system tree')
                return self.object(place, 'file-system tree', kind,
                                   identifier, FSTREE)
            return read
        root = u64(sb, 136)
        records, nodes = self.nodes(node(BTREE)(root), 'file-system tree',
                                    None, node(NODE))
        same('the objects of the volume object map', len(own), nodes)
        self.physical_tree(u64(sb, 152), 'snapshot tree', SNAPMETA)
        physical = {}
        for key, value in self.physical_tree(
                u64(sb, 144), 'extent reference tree', EXTENTREF):
            start = u64(key, 0) & (1 << 60) - 1
            length = u64(value, 0) & (1 << 60) - 1
            physical[start] = length, u64(value, 8), u32(value, 16)
            self.used.add(start, length, 'file data')
        # There are no clones: each extent has one owner, its data stream.
        mapped = {}
        for key, value in records:
            identifier = u64(key, 0) & (1 << 60) - 1
            if u64(key, 0) >> 60 == 8 and u64(value, 8):
                start = u64(value, 8)
                check(start not in mapped, 'two file extents at block %d'
                      % start)
                mapped[start] = (u64(value, 0) & (1 << 56) - 1) // SIZE, \
                    identifier, 1
        for start in sorted(set(physical) | set(mapped)):
            same('the length, owner and reference count of the extent at block '
                 '%d in the extent reference tree' % start,
                 physical.get(start), mapped.get(start))
        # The root (2) and private-dir (3) are not counted.
        modes = [u16(value, 80) & 0o170000 for key, value in records
                 if u64(key, 0) >> 60 == 3 and
                 u64(key, 0) & (1 << 60) - 1 > 3]
        same('the number of files, folders and symbolic links',
             struct.unpack_from('<3Q', sb, 184),
             tuple(modes.count(kind)
                   for kind in (0o100000, 0o040000, 0o120000)))
        same('the allocated blocks of the volume', u64(sb, 88),
             self.used.count() - before)

    def finish(self, volumes):
        if volumes:
            objects = self.object_map(u64(self.sb, 160),
                                      'container object map', 1)
            for i in range(100):
                oid = u64(self.sb, 184 + 8 * i)
                if oid:
                    self.volume(oid, objects)
            self.compare('main bitmap', self.marked, self.used.merged())
        else:
            areas = [run for run in self.used.merged() if run[0] < self.next]
            check(self.marked and self.marked[0][0] == 0 and
                  self.marked[0][1] >= areas[0][1] == self.next,
                  'the areas of the container are not marked as used')
        check(u64(self.sb, 88) > self.highest,
              'the next object identifier %d is in use' % u64(self.sb, 88))
        print('blocks=%d used=%s free=%d pool=%d ip-limit=%d main-limit=%d '
              'next-id=%d' % (self.blocks, text(self.marked), self.free,
                              total(self.pool.merged()), self.expected.ip,
                              self.expected.main, u64(self.sb, 88)))


def main():
    options = [a for a in sys.argv[1:] if a.startswith('--')]
    names = [a for a in sys.argv[1:] if not a.startswith('--')]
    check(len(names) == 1 and set(options) <= {'--space', '--blocks'},
          'usage: apfs-check.py [--space] [--blocks] <container>')
    with open(names[0], 'rb') as file:
        if '--blocks' in options:
            stored = {}
            while True:
                record = file.read(8 + SIZE)
                if not record:
                    break
                check(len(record) == 8 + SIZE, 'a short block')
                number = u64(record, 0)
                check(number not in stored, 'block %d twice' % number)
                stored[number] = record[8:]
            container = Container(lambda n: stored.get(n, bytes(SIZE)), None)
            check(max(stored) < container.blocks, 'a block behind the end')
        else:
            def read(number):
                file.seek(number * SIZE)
                return file.read(SIZE)
            container = Container(read, file.seek(0, 2) // SIZE)
        container.finish('--space' not in options)


if __name__ == '__main__':
    main()
