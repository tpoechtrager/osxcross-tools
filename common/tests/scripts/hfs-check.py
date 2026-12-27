#!/usr/bin/env python3
# Checks an HFS+ volume and lists what is on it. It is written from TN1150 and
# shares nothing with the writer and the readers of common/.
#
#   hfs-check.py <volume>
#
# It checks the volume headers, the allocation bitmap against the extents of
# all forks, the structure of the three B-trees (links, index keys, node maps,
# free counts), the order of the keys, the thread records, the valences, the
# file and folder counts and the hard link chains. A problem ends it with exit
# status 1 and a message.
#
# The listing on standard output has a line for the volume, then for each
# entry in the order of the paths:
#
#   D|F|L <path> mode=<octal> uid= gid= mtime= [finder=<hex>] [size= data=]
#       [rsrc=] [links= inode=] [target=]
#   A <path> <name> <size> <content> <inline|fork>
#
# <content> is hex for up to 32 bytes, else sha256:<first 16 digits>.

import hashlib
import struct
import sys

EPOCH = 2082844800


def fail(message):
    sys.exit('hfs-check: ' + message)


def check(condition, message):
    if not condition:
        fail(message)


class Fork:
    def __init__(self, data):
        self.size, self.clump, self.blocks = struct.unpack('>QII', data[:16])
        self.extents = [struct.unpack('>II', data[16 + 8 * i:24 + 8 * i])
                        for i in range(8)]
        self.extents = [e for e in self.extents if e[1]]


class Volume:
    def __init__(self, data):
        self.data = data
        check(len(data) >= 2048, 'too small')
        self.header = data[1024:1536]
        check(self.header[:2] == b'H+', 'no H+ signature')
        check(data[-1024:-512] == self.header,
              'the alternate volume header differs')
        fields = struct.unpack('>HI4sI', self.header[2:16])
        self.version, self.attributes, self.lastMounted, journal = fields
        check(self.version == 4 and journal == 0, 'version or journal')
        (self.created, self.modified, self.backup, self.checked, self.files,
         self.folders, self.blockSize, self.total, self.free, self.next,
         _, _, self.nextId, self.writeCount, self.encodings) = struct.unpack(
             '>14IQ', self.header[16:80])
        self.volumeId = self.header[104:112]
        check(self.total * self.blockSize <= len(data), 'volume beyond data')
        self.used = bytearray(self.total)
        self.used[0] = 1
        self.used[self.total - 1] = 1
        self.forks = {}
        for i, name in enumerate(['allocation', 'extents', 'catalog',
                                  'attributes', 'startup']):
            self.forks[name] = Fork(self.header[112 + 80 * i:192 + 80 * i])
            self.claim(self.forks[name], name)

    def claim(self, fork, what):
        blocks = sum(count for _, count in fork.extents)
        check(blocks == fork.blocks, what + ': extents and block count differ')
        check(fork.size <= blocks * self.blockSize, what + ': size too large')
        check(blocks == (fork.size + self.blockSize - 1) // self.blockSize,
              what + ': more blocks than needed')
        for start, count in fork.extents:
            for block in range(start, start + count):
                check(block < self.total, what + ': block outside the volume')
                check(not self.used[block], what + ': block used twice')
                self.used[block] = 1

    def read(self, fork):
        parts = [self.data[s * self.blockSize:(s + n) * self.blockSize]
                 for s, n in fork.extents]
        return b''.join(parts)[:fork.size]

    def checkBitmap(self):
        bitmap = self.read(self.forks['allocation'])
        check(len(bitmap) * 8 >= self.total, 'bitmap too small')
        for block in range(len(bitmap) * 8):
            bit = bool(bitmap[block // 8] & (0x80 >> (block % 8)))
            want = bool(block < self.total and self.used[block])
            check(bit == want, 'bitmap wrong for block %d' % block)
        check(self.free == self.total - sum(self.used), 'free block count')


def records(tree, name):
    """The leaf records of a B-tree as (key, data), after checking it."""
    check(tree[8] == 1, name + ': no header node')
    (depth, root, count, first, last, nodeSize, maxKey, total, free, _, _,
     _, _, attributes) = struct.unpack('>HIIIIHHIIHIBBI', tree[14:56])
    check(len(tree) == total * nodeSize, name + ': size')

    def node(number):
        check(number < total, name + ': node out of range')
        data = tree[number * nodeSize:(number + 1) * nodeSize]
        forward, backward, kind, height, n = struct.unpack('>IIbBH', data[:12])
        offsets = struct.unpack('>%dH' % (n + 1),
                                data[nodeSize - 2 * (n + 1):])[::-1]
        check(list(offsets) == sorted(offsets) and offsets[0] == 14,
              name + ': record offsets')
        parts = [data[offsets[i]:offsets[i + 1]] for i in range(n)]
        return forward, backward, kind, height, parts

    # The map: the record of the header node and of the chained map nodes.
    next_, _, _, _, parts = node(0)
    bitmap = bytearray(parts[2])
    used = {0}
    while next_:
        used.add(next_)
        forward, _, kind, _, more = node(next_)
        check(kind == 2, name + ': not a map node')
        bitmap += more[0]
        next_ = forward

    def split(record):
        length = struct.unpack('>H', record[:2])[0]
        check(length <= maxKey, name + ': key too long')
        at = 2 + length + (length & 1)
        return record[2:2 + length], record[at:]

    leaves = []

    def walk(number, height, key):
        used.add(number)
        forward, backward, kind, h, parts = node(number)
        check(h == height and kind == (-1 if height == 1 else 0),
              name + ': kind or height')
        if key is not None:
            check(split(parts[0])[0].rstrip(b'\0') == key.rstrip(b'\0'),
                  name + ': index key is not the first key')
        if height == 1:
            leaves.append((number, forward, backward, parts))
            return
        for part in parts:
            childKey, data = split(part)
            if not attributes & 4:
                check(len(childKey) == maxKey, name + ': index key not padded')
            walk(struct.unpack('>I', data[:4])[0], height - 1, childKey)

    if depth:
        walk(root, depth, None)
    else:
        check(root == 0 and count == 0, name + ': empty tree')
    check(leaves == [] or leaves[0][0] == first and leaves[-1][0] == last,
          name + ': first or last leaf')
    for i, (number, forward, backward, _) in enumerate(leaves):
        check(forward == (leaves[i + 1][0] if i + 1 < len(leaves) else 0),
              name + ': forward link')
        check(backward == (leaves[i - 1][0] if i else 0),
              name + ': backward link')
    for i in range(total):
        bit = bool(bitmap[i // 8] & (0x80 >> (i % 8)))
        check(bit == (i in used), name + ': node map at %d' % i)
    check(free == total - len(used), name + ': free node count')
    found = [split(part) for _, _, _, parts in leaves for part in parts]
    check(len(found) == count, name + ': record count')
    return found


def text(units):
    return units.decode('utf-16-be', 'surrogatepass')


def describe(data):
    if len(data) <= 32:
        return data.hex()
    return 'sha256:' + hashlib.sha256(data).hexdigest()[:16]


def main():
    with open(sys.argv[1], 'rb') as f:
        volume = Volume(f.read())
    catalogRecords = records(volume.read(volume.forks['catalog']), 'catalog')
    attributeRecords = records(volume.read(volume.forks['attributes']),
                               'attributes')
    check(records(volume.read(volume.forks['extents']), 'extents') == [],
          'the extents tree is not empty')

    entries = {}    # id -> the record of a folder or file
    threads = {}    # id -> (parent, name)
    children = {}   # parent id -> names
    for key, data in catalogRecords:
        parent, length = struct.unpack('>IH', key[:6])
        name = key[6:]
        check(len(name) == 2 * length, 'catalog key')
        kind = struct.unpack('>H', data[:2])[0]
        if kind in (3, 4):
            check(length == 0, 'thread with a name')
            owner, length = struct.unpack('>IH', data[4:10])
            check(parent not in threads, 'two threads')
            threads[parent] = (owner, data[10:10 + 2 * length], kind)
            continue
        check(kind in (1, 2), 'unknown record')
        (flags, valence, ident) = struct.unpack('>HII', data[2:12])
        dates = struct.unpack('>5I', data[12:32])
        uid, gid, admin, owner, mode, special = struct.unpack('>IIBBHI',
                                                              data[32:48])
        check(ident not in entries, 'ID used twice')
        check(ident < volume.nextId, 'ID not below nextCatalogID')
        entry = {'kind': kind, 'flags': flags, 'valence': valence, 'id': ident,
                 'dates': dates, 'uid': uid, 'gid': gid, 'mode': mode,
                 'owner': owner, 'special': special, 'finder': data[48:80],
                 'parent': parent, 'name': name}
        if kind == 2:
            check(len(data) == 248, 'file record size')
            entry['first'] = valence
            del entry['valence']
            entry['data'] = Fork(data[88:168])
            entry['rsrc'] = Fork(data[168:248])
            for fork in ('data', 'rsrc'):
                volume.claim(entry[fork], 'file %d %s' % (ident, fork))
        else:
            check(len(data) == 88, 'folder record size')
        entries[ident] = entry
        children.setdefault(parent, []).append(name)

    for ident, entry in entries.items():
        check(ident in threads, 'no thread')
        owner, name, kind = threads[ident]
        check(owner == entry['parent'] and name == entry['name'], 'thread')
        check(kind == 2 + entry['kind'], 'thread type')
        check(bool(entry['flags'] & 2) == (entry['kind'] == 2),
              'thread flag')
        if entry['kind'] == 1:
            check(entry['valence'] == len(children.get(ident, [])), 'valence')
    check(len(threads) == len(entries), 'stray thread')
    check(children.get(1) and len(children[1]) == 1, 'one root')
    check(2 in entries, 'no root folder')

    attributes = {}    # id -> [(name, value, form)]
    previous = None
    for key, data in attributeRecords:
        _, ident, start, length = struct.unpack('>HIIH', key[:12])
        name = key[12:]
        check(start == 0 and len(name) == 2 * length, 'attribute key')
        units = struct.unpack('>%dH' % length, name)
        check(previous is None or previous < (ident, units),
              'attribute order')
        previous = (ident, units)
        kind = struct.unpack('>I', data[:4])[0]
        if kind == 0x10:
            size = struct.unpack('>I', data[12:16])[0]
            value = data[16:16 + size]
            check(len(value) == size and size <= 3802, 'inline attribute')
            form = 'inline'
        else:
            check(kind == 0x20 and len(data) == 88, 'attribute record')
            fork = Fork(data[8:88])
            volume.claim(fork, 'attribute of %d' % ident)
            value = volume.read(fork)
            check(len(value) > 3802, 'small attribute in a fork')
            form = 'fork'
        check(ident in entries, 'attribute of no entry')
        attributes.setdefault(ident, []).append((text(name), value, form))
    for ident, entry in entries.items():
        check(bool(entry['flags'] & 4) == (ident in attributes),
              'attribute flag of %d' % ident)
    volume.checkBitmap()

    private = [i for i, e in entries.items() if e['parent'] == 2 and
               e['name'] in ('\0\0\0\0HFS+ Private Data'.encode('utf-16-be'),
                             '.HFS+ Private Directory Data\r'
                             .encode('utf-16-be'))]
    inodes = {}
    links = {}
    for entry in entries.values():
        if entry['finder'][:8] == b'hlnkhfs+':
            links.setdefault(entry['special'], []).append(entry)
        elif entry['parent'] in private and entry['kind'] == 2:
            inodes[entry['id']] = entry
    check(sorted(links) == sorted(inodes), 'hard link inodes')
    dataFolder = [entries[i] for i in private
                  if entries[i]['name'].startswith(b'\0\0')]
    for number, inode in inodes.items():
        check(text(inode['name']) == 'iNode%d' % number, 'inode name')
        chain = links[number]
        check(inode['special'] == len(chain), 'link count')
        check(inode['flags'] & 0x20, 'inode without link flag')
        byId = {e['id']: e for e in chain}
        at, before = inode['first'], 0
        for _ in chain:
            check(at in byId, 'link chain')
            link = byId[at]
            check(link['uid'] == before, 'previous link')
            check(link['flags'] & 0x20 and link['owner'] == 2 and
                  link['mode'] == 0o100444, 'link record')
            check(link['dates'][0] == dataFolder[0]['dates'][0], 'link date')
            check(link['data'].size == 0 and link['rsrc'].size == 0,
                  'link with data')
            before, at = at, link['gid']
        check(at == 0, 'link chain end')

    files = [e for e in entries.values() if e['kind'] == 2]
    folders = [e for e in entries.values() if e['kind'] == 1]
    check(volume.files == len(files), 'file count')
    check(volume.folders == len(folders) - 1, 'folder count')

    def path(entry):
        if entry['id'] == 2:
            return ''
        above = path(entries[entry['parent']])
        return (above + '/' if above else '') + text(entry['name'])

    root = entries[2]
    print('volume %s block=%d blocks=%d free=%d files=%d folders=%d' %
          (text(root['name']), volume.blockSize, volume.total, volume.free,
           volume.files, volume.folders))
    listing = []
    for entry in entries.values():
        if entry['id'] in private or entry['id'] in inodes:
            continue
        name = path(entry) or '.'
        source = entry
        extra = ''
        if entry['finder'][:8] == b'hlnkhfs+':
            source = inodes[entry['special']]
            extra = ' links=%d inode=%d' % (source['special'], source['id'])
        mode = source['mode']
        kind = 'D' if source['kind'] == 1 else \
            'L' if mode & 0o170000 == 0o120000 else 'F'
        line = '%s %s mode=%o uid=%d gid=%d mtime=%d' % (
            kind, name, mode, source['uid'], source['gid'],
            source['dates'][1] - EPOCH)
        if source['finder'] != bytes(32):
            line += ' finder=' + source['finder'].hex()
        if kind == 'F':
            data = volume.read(source['data'])
            line += ' size=%d data=%s' % (len(data), describe(data))
            rsrc = volume.read(source['rsrc'])
            if rsrc:
                line += ' rsrc=%d:%s' % (len(rsrc), describe(rsrc))
        if kind == 'L':
            line += ' target=' + volume.read(source['data']).decode('utf-8')
        listing.append((name, line + extra, source['id']))
    for name, line, ident in sorted(listing):
        print(line)
        for attribute, value, form in attributes.get(ident, []):
            print('A %s %s %d %s %s' % (name, attribute, len(value),
                                        describe(value), form))


main()
