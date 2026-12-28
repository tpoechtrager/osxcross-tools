#!/usr/bin/env python3
"""Checks a compiled asset catalog (Assets.car) independent of the code of the
tools, and prints what it holds.

    car-check.py [--bom] [--quiet] [--own] <file>...

--own also checks what our files keep but some files of actool do not: the
identifiers are the hashes of the names, the slices lie inside of their images
and fill them, no entry of the block table is left over, and APPEARANCEKEYS has
the appearance 0.

--bom checks only the container: its blocks, variables and trees. Every tree is
walked from the root, and each key is then looked up from the root through the
branches.

The rules are facts about the files of actool of Xcode 27.3, not about what
macOS or iOS accept. Of the 269 files that they were compared with, two break
one: the bitmap of a converted .icon has a slice larger than the image. Slices
that do not fit their image, for center sizes that are too large, and numbers of
colliding names that are not hashes are accepted without --own. Payloads
that Python cannot decode (LZFSE, deepmap, RLE) are only checked as far as their
headers go; "undecoded" counts them, and "stored" is the hash of the payload
itself.
"""

import bisect
import collections
import hashlib
import math
import struct
import sys
import unicodedata
import zlib

ALIGNMENT = 16

# Limits, so that a small file does not need much memory.
MAX_KEY = 4096
MAX_PAGE = 65536
MAX_SIDE = 32768
MAX_PIXELS = 64000000
MAX_BITMAP = 256 << 20

APPEARANCE, ELEMENT, PART, SIZE, DIRECTION = 7, 1, 2, 3, 4
DIM1, DIM2, LAYER, SCALE, LOCALIZATION = 8, 9, 11, 12, 13
IDIOM, SUBTYPE, IDENTIFIER = 15, 16, 17
CLASS_H, CLASS_V, GAMUT, TARGET = 20, 21, 24, 25
MEMORY, GRAPHICS = 22, 23

# The entry of a block that actool deleted.
DELETED = (0xffffffff, 0xffffffff)

own = False

NAMES = {APPEARANCE: "appearance", ELEMENT: "element", PART: "part",
         SIZE: "size", DIRECTION: "direction", DIM1: "dim1", DIM2: "dim2",
         LAYER: "layer", SCALE: "scale", LOCALIZATION: "localization",
         IDIOM: "idiom", SUBTYPE: "subtype", IDENTIFIER: "identifier",
         CLASS_H: "class-h", CLASS_V: "class-v", GAMUT: "gamut",
         TARGET: "target", MEMORY: "memory", GRAPHICS: "graphics"}

# The order of the attributes, and those that are always there.
MAC_ORDER = [7, 13, 1, 2, 3, 4, 17, 8, 9, 11, 12, 24, 25, 26, 27]
MAC_ALWAYS = {7, 13, 1, 2, 3, 17, 11, 12}
IOS_ORDER = [7, 13, 12, 15, 16, 26, 27, 9, 8, 25, 24, 4, 20, 21, 23, 22, 17,
             1, 2]
IOS_ALWAYS = {7, 13, 12, 15, 16, 17, 1, 2}

# platform: schema, key semantics
PLATFORMS = {"macosx": (2, 1), "ios": (2, 2), "macosx-ios": (2, 2),
             "atv": (2, 2), "watch": (2, 2), "vision": (1, 4)}

MAC_APPEARANCES = {"NSAppearanceNameSystem": 0, "NSAppearanceNameDarkAqua": 1,
                   "NSAppearanceNameAccessibilitySystem": 3,
                   "NSAppearanceNameAccessibilityDarkAqua": 6,
                   "NSAppearanceNameAqua": 8,
                   "NSAppearanceNameAccessibilityAqua": 9,
                   "ISAppearanceTintable": 10}
IOS_APPEARANCES = {"UIAppearanceAny": 0, "UIAppearanceDark": 1,
                   "UIAppearanceHighContrastAny": 2,
                   "UIAppearanceHighContrastDark": 3, "UIAppearanceLight": 4,
                   "UIAppearanceHighContrastLight": 5,
                   "ISAppearanceTintable": 10}

# Bytes of a pixel and color space.
PIXELS = {"ARGB": (4, 1), "GA8 ": (2, 2), "RGBW": (8, 4), "GA16": (4, 6)}
OPAQUE = {"ARGB": b"\xff", "GA8 ": b"\xff", "RGBW": b"\x00\x3c",
          "GA16": b"\x00\x3c"}
BITMAP_LAYOUTS = {12, 20, 21, 23, 24, 30, 31, 1004}
NO_IMAGE = "\0\0\0\0"

# layout: the pixel formats and parts it comes with
LAYOUTS = {9: ({"PDF ", "SVG "}, {181, 42}),
           1000: ({"DATA"}, {181}),
           1003: (set(PIXELS), {181, 220}),
           1004: (set(PIXELS), {181}),
           1009: ({NO_IMAGE}, {217}),
           1010: ({NO_IMAGE}, {218}),
           1017: ({"SVG "}, {59}),
           1019: ({"DATA"}, {245}),
           1020: ({"DATA"}, {246}),
           1021: ({NO_IMAGE}, {247})}
for layout in BITMAP_LAYOUTS - {1004}:
    LAYOUTS[layout] = (set(PIXELS) | {"JPEG", "HEIF"}, {181, 220})


class Invalid(Exception):
    pass


def require(condition, message, *args):
    if not condition:
        raise Invalid(message % args if args else message)


def is_zero(data):
    return data.count(0) == len(data)


def text(data, what):
    """The string of a field with a fixed size."""
    end = data.find(b"\0")
    require(end >= 0 and is_zero(data[end:]), "%s is not padded with zeros",
            what)
    return data[:end].decode("utf-8")


def is_ascii(data):
    return all(0 < byte < 128 for byte in data)


class Bom:
    def __init__(self, data):
        self.data = data
        require(len(data) >= 512 and data[:8] == b"BOMStore", "not a BOMStore")
        version, self.used, table, table_size, variables, variables_size = \
            struct.unpack(">6I", data[8:32])
        require(version == 1, "version of the container")
        require(is_zero(data[32:512]), "data after the header")

        self.ranges = [(0, 512, "header")]
        self.add_range(table, table_size, "block table")
        self.add_range(variables, variables_size, "variables")
        slots, = struct.unpack(">I", data[table:table + 4])
        require(table_size == 4 + 8 * slots + 20, "size of the block table")
        require(slots == max(256, (self.used + 1 + 7) // 8 * 8),
                "number of entries in the block table")
        require(is_zero(data[table + 4 + 8 * slots:table + table_size]),
                "list of free blocks")
        self.blocks = [struct.unpack(">2I", data[at:at + 8])
                       for at in range(table + 4, table + 4 + 8 * slots, 8)]
        for number, (offset, size) in enumerate(self.blocks):
            if (not own and 0 < number <= self.used and
                    (offset, size) == DELETED):
                continue
            if 0 < number <= self.used:
                require(size > 0, "block %d is empty", number)
                self.add_range(offset, size, "block %d" % number)
            else:
                require(offset == size == 0, "unused entry %d", number)

        self.ranges.sort()
        end = 0
        for start, stop, what in self.ranges:
            require(start >= end, "%s overlaps", what)
            require(is_zero(data[end:start]), "data before the %s", what)
            end = stop
        require(end == len(data), "data after the end")

        self.variables = collections.OrderedDict()
        at = variables + 4
        for _ in range(struct.unpack(">I", data[variables:at])[0]):
            require(at + 5 <= variables + variables_size, "cut off variables")
            block, size = struct.unpack(">IB", data[at:at + 5])
            at += 5 + size
            require(at <= variables + variables_size, "cut off variables")
            name = data[at - size:at].decode("ascii")
            require(0 < block <= self.used, "block of the variable %s", name)
            require(name and name not in self.variables, "variable %s twice",
                    name)
            self.variables[name] = block
        require(at == variables + variables_size, "size of the variables")

        # What each block is used for. A block has one use.
        self.uses = {}
        for name, block in self.variables.items():
            self.use(block, "variable " + name)

    def add_range(self, offset, size, what):
        require(offset % ALIGNMENT == 0, "%s is not aligned", what)
        require(offset >= 512 and offset + size <= len(self.data),
                "%s is outside of the file", what)
        self.ranges.append((offset, offset + size, what))

    def use(self, number, what):
        require(0 < number <= self.used, "%s: there is no block %d", what,
                number)
        require(number not in self.uses, "%s: block %d is the %s", what,
                number, self.uses.get(number))
        self.uses[number] = what

    def size(self, number):
        require(0 < number <= self.used, "there is no block %d", number)
        return self.blocks[number][1]

    def block(self, number):
        require(0 < number <= self.used, "there is no block %d", number)
        offset, size = self.blocks[number]
        return self.data[offset:offset + size]


class Tree:
    """The entries are pairs of a key (bytes, or a number for inline keys) and
    the bytes of a value."""

    def __init__(self, bom, name):
        self.bom, self.name = bom, name
        head = bom.block(bom.variables[name])
        require(len(head) == 29 and head[:4] == b"tree", "%s: head", name)
        version, self.root, self.page, count = struct.unpack(">4I", head[4:20])
        inline, self.key_size, zero = struct.unpack(">BiI", head[20:29])
        require(version == 1 and inline <= 1 and zero == 0, "%s: head", name)
        self.inline = inline == 1
        require(64 <= self.page <= MAX_PAGE, "%s: page size", name)
        require(self.key_size == 0 if self.inline else
                self.key_size == -1 or 0 < self.key_size <= MAX_KEY,
                "%s: key length",
                name)

        self.entries = []
        self.leaves = []
        self.depth = None
        self.nodes = {}
        self.walk(self.root, 1, None, None)
        require(len(self.entries) == count, "%s: %d entries instead of %d",
                name, len(self.entries), count)
        for i, number in enumerate(self.leaves):
            _, _, after, before, _, _ = self.nodes[number]
            require(before == (self.leaves[i - 1] if i else 0) and
                    after == (self.leaves[i + 1]
                              if i + 1 < len(self.leaves) else 0),
                    "%s: links of the leaf %d", name, number)
        sizes = set() if self.inline else {len(key) for key, _ in self.entries}
        require(self.inline or
                self.key_size == (sizes.pop() if len(sizes) == 1 else -1),
                "%s: key length", name)
        for key, value in self.entries:
            require(self.find(key) == value, "%s: lookup of %r", name, key)

    def key(self, number):
        if self.inline:
            return number
        require(self.bom.size(number) <= MAX_KEY, "%s: length of a key",
                self.name)
        return self.bom.block(number)

    def node(self, number):
        data = self.bom.block(number)
        require(len(data) >= self.page, "%s: size of the node %d", self.name,
                number)
        leaf, count, after, before = struct.unpack(">2H2I", data[:12])
        require(leaf <= 1, "%s: kind of the node %d", self.name, number)
        end = 12 + 8 * count + (0 if leaf else 4)
        require(end <= self.page, "%s: entries of the node %d", self.name,
                number)
        pairs = [struct.unpack(">2I", data[at:at + 8])
                 for at in range(12, 12 + 8 * count, 8)]
        copies = None
        size = self.page
        if self.key_size > 0:
            if leaf:
                require(is_zero(data[end:end + 4]), "%s: gap of the leaf %d",
                        self.name, number)
                end += 4
            size += count * self.key_size
            copies = [data[at:at + self.key_size]
                      for at in range(end, end + count * self.key_size,
                                      self.key_size)]
            end += count * self.key_size
        require(len(data) == size, "%s: size of the node %d", self.name,
                number)
        require(is_zero(data[end:]), "%s: data after the node %d", self.name,
                number)
        for i, (_, key) in enumerate(pairs):
            require(copies is None or copies[i] == self.key(key),
                    "%s: repeated key %d of the node %d", self.name, i, number)
        last = None if leaf else struct.unpack(
            ">I", data[12 + 8 * count:16 + 8 * count])[0]
        return leaf, pairs, after, before, last

    def walk(self, number, depth, low, high):
        """'low' and 'high' are the last keys before and in the node, as far as
        the branches above say."""
        require(depth < 20, "%s: depth", self.name)
        self.bom.use(number, "%s node" % self.name)
        leaf, pairs, after, before, last = self.node(number)
        # The keys are checked one by one: many entries can have the same block.
        keys = []
        for _, key in pairs:
            data = self.key(key)
            previous = keys[-1] if keys else low
            require(previous is None or previous < data,
                    "%s: order of the keys in the node %d", self.name, number)
            keys.append(data)
        self.nodes[number] = leaf, pairs, after, before, last, keys
        if leaf:
            require(self.depth in (None, depth), "%s: depth of the leaf %d",
                    self.name, number)
            self.depth = depth
            self.leaves.append(number)
            require(pairs or number == self.root, "%s: empty leaf", self.name)
            require(high is None or keys[-1] == high,
                    "%s: separator after the leaf %d", self.name, number)
            for (value, key), data in zip(pairs, keys):
                if not self.inline:
                    self.bom.use(key, "%s key" % self.name)
                self.bom.use(value, "%s value" % self.name)
                self.entries.append((data, self.bom.block(value)))
            return
        require(after == before == 0, "%s: links of the branch %d", self.name,
                number)
        require(pairs, "%s: branch %d without a key", self.name, number)
        for (child, _), data in zip(pairs, keys):
            self.walk(child, depth + 1, low, data)
            low = data
        self.walk(last, depth + 1, low, high)

    def find(self, key):
        """Looks a key up as a reader does. The copies of the keys in the nodes
        are known to be the same."""
        number = self.root
        while True:
            leaf, pairs, _, _, last, keys = self.nodes[number]
            i = bisect.bisect_left(keys, key)
            if leaf:
                if i < len(keys) and keys[i] == key:
                    return self.bom.block(pairs[i][0])
                return None
            number = pairs[i][0] if i < len(keys) else last


def natural_hash(name):
    """The identifier of a name, if no other name has it."""
    units = unicodedata.normalize("NFC", name).encode("utf-16-le")
    value = 0x189D7
    for unit, in struct.iter_unpack("<H", units):
        value = (value * 33 + unit) & 0xffffffffffffffff
    folded = 0
    for shift in (0, 16, 32, 48):
        folded = folded * 33 + ((value >> shift) & 0xffff)
    return (folded & 0xffff) or 1


def expected_mask(attribute, values):
    """The mask of an attribute, or None if its rule is not known."""
    if attribute in (APPEARANCE, ELEMENT, PART, IDENTIFIER):
        return 0xffffffff
    if attribute == SUBTYPE:
        bits = {568: 1, 569: 2, 570: 3, 2732: 4, 2436: 11, 2688: 12, 1792: 16,
                32401: 17}
        values = {bits.get(value, value) for value in values}
    if attribute == LOCALIZATION:  # whether there is one, not which one
        values = {1 if value else 0 for value in values}
    if any(value >= 32 for value in values):
        return None
    return sum(1 << value for value in values)


class Car:
    def __init__(self, bom):
        self.bom = bom
        self.undecoded = 0
        self.trees = {}
        for name, block in bom.variables.items():
            if bom.block(block)[:4] == b"tree":
                self.trees[name] = Tree(bom, name)
        for number in range(1, bom.used + 1):
            require(number in bom.uses or bom.blocks[number] == DELETED,
                    "block %d is not used", number)
        for name in ("CARHEADER", "KEYFORMAT", "EXTENDED_METADATA"):
            require(name in bom.variables, "no %s", name)
        for name in ("RENDITIONS", "FACETKEYS", "BITMAPKEYS"):
            require(name in self.trees, "no tree %s", name)

        self.read_metadata()
        self.read_header()
        self.read_renditions()
        self.read_key_format()
        self.read_appearances()
        self.read_localizations()
        self.read_facets()
        self.read_masks()
        self.check_icons()

    def variable(self, name):
        return self.bom.block(self.bom.variables[name])

    def read_metadata(self):
        data = self.variable("EXTENDED_METADATA")
        require(len(data) == 1028 and data[:4] == b"META", "extended metadata")
        self.arguments, self.deployment, self.platform, self.tool = (
            text(data[at:at + 256], "extended metadata")
            for at in range(4, 1028, 256))
        require(self.platform in PLATFORMS, "platform %r", self.platform)

    def read_header(self):
        data = self.variable("CARHEADER")
        require(len(data) == 436 and data[:4] == b"RATC", "header")
        core_ui, storage, time, self.count = struct.unpack("<4I", data[4:20])
        self.main = text(data[20:148], "main string")
        self.version = text(data[148:404], "version string")
        require(is_zero(data[404:420]), "UUID of the header")
        checksum, schema, space, semantics = struct.unpack("<4I",
                                                           data[420:436])
        require(core_ui == 1011 and storage == 17 and time == 0 and
                checksum == 0 and space == 1, "fields of the header")
        require((schema, semantics) == PLATFORMS[self.platform],
                "schema %d and key semantics %d", schema, semantics)

    def read_renditions(self):
        data = self.variable("KEYFORMAT")
        require(len(data) >= 12 and data[:8] == b"tmfk\0\0\0\0", "key format")
        count, = struct.unpack("<I", data[8:12])
        require(len(data) == 12 + 4 * count, "size of the key format")
        self.format = struct.unpack("<%dI" % count, data[12:])
        require(len(set(self.format)) == count, "attribute twice")

        self.renditions = []
        for key, value in self.trees["RENDITIONS"].entries:
            require(len(key) == 2 * count, "size of a rendition key")
            values = struct.unpack("<%dH" % count, key)
            key = dict(zip(self.format, values))
            self.renditions.append((key, self.rendition(key, value)))
        require(len(self.renditions) == self.count,
                "the header has %d renditions, the tree %d", self.count,
                len(self.renditions))

    def used(self, attribute):
        return {key.get(attribute, 0) for key, _ in self.renditions}

    def read_key_format(self):
        mac = self.platform == "macosx"
        order = MAC_ORDER if mac else IOS_ORDER
        always = MAC_ALWAYS if mac else IOS_ALWAYS
        expected = [attribute for attribute in order
                    if attribute in always or self.used(attribute) != {0}]
        require(list(self.format) == expected, "key format %s instead of %s",
                self.format, expected)
        require(self.used(ELEMENT) <= {85, 9}, "element")

    def read_appearances(self):
        mac = self.platform == "macosx"
        names = MAC_APPEARANCES if mac else IOS_APPEARANCES
        used = self.used(APPEARANCE) | {0}
        self.appearances = {}
        if "APPEARANCEKEYS" not in self.trees:
            require(mac and used == {0}, "no tree APPEARANCEKEYS")
            return
        for key, value in self.trees["APPEARANCEKEYS"].entries:
            name = key.decode("ascii")
            require(len(value) == 2, "size of an appearance")
            self.appearances[name] = value[0] | value[1] << 8
            require(names.get(name) == self.appearances[name],
                    "appearance %s with the number %d", name,
                    self.appearances[name])
        by_images = {key.get(APPEARANCE, 0) for key, rendition
                     in self.renditions if rendition["layout"] != 1010}
        require(set(self.appearances.values()) == used or
                not own and set(self.appearances.values()) == by_images,
                "appearances %s, but the renditions have %s",
                sorted(self.appearances.values()), sorted(used))

    def read_localizations(self):
        self.localizations = {}
        tree = self.trees.get("LOCALIZATIONKEYS")
        for key, value in tree.entries if tree else ():
            require(len(value) == 2, "size of a localization")
            self.localizations[key.decode("utf-8")] = value[0] | value[1] << 8
        require(set(self.localizations.values()) == self.used(LOCALIZATION) - {0},
                "localizations %s, but the renditions have %s",
                sorted(self.localizations.values()),
                sorted(self.used(LOCALIZATION)))

    def read_facets(self):
        self.facets = []
        parts = collections.defaultdict(set)
        for key, rendition in self.renditions:
            require(key[IDENTIFIER] != 0 or
                    (key[ELEMENT], key[PART]) == (9, 181),
                    "rendition %r has the identifier 0", rendition["name"])
            parts[key[IDENTIFIER]].add(key[PART])
        for key, value in self.trees["FACETKEYS"].entries:
            name = key.decode("utf-8")
            require(name == unicodedata.normalize("NFD", name),
                    "facet %r is not decomposed", name)
            require(len(value) >= 6 and is_zero(value[:4]), "facet %r", name)
            count, = struct.unpack("<H", value[4:6])
            require(len(value) == 6 + 4 * count, "size of the facet %r", name)
            attributes = collections.OrderedDict(
                struct.iter_unpack("<2H", value[6:]))
            require(list(attributes)[:3] == [ELEMENT, PART, IDENTIFIER] and
                    set(attributes) - {TARGET} == {ELEMENT, PART, IDENTIFIER}
                    and attributes[ELEMENT] == 85, "attributes of the facet %r",
                    name)
            identifier = attributes[IDENTIFIER]
            require(identifier != 0, "facet %r has the identifier 0", name)
            require(attributes[PART] in parts[identifier],
                    "facet %r has no rendition", name)
            self.facets.append((name, identifier, attributes[PART]))

        identifiers = {identifier for _, identifier, _ in self.facets}
        require(len(identifiers) == len(self.facets),
                "two facets have the same identifier")
        for identifier in parts:
            require(identifier == 0 or identifier in identifiers,
                    "renditions of %d have no facet", identifier)
        # Of the names with the same hash, the first one has it as its
        # identifier. The rule for the others is not known.
        natural = collections.defaultdict(list)
        for name, identifier, _ in self.facets:
            composed = unicodedata.normalize("NFC", name)
            natural[natural_hash(name)].append((composed.encode(), name,
                                                identifier))
        for expected, group in natural.items() if own else ():
            _, name, identifier = min(group)
            require(identifier == expected,
                    "facet %r has the identifier %d instead of %d", name,
                    identifier, expected)

    def read_masks(self):
        tree = self.trees["BITMAPKEYS"]
        require(tree.inline, "BITMAPKEYS: keys in blocks")
        require({key for key, _ in tree.entries} ==
                {identifier for _, identifier, _ in self.facets},
                "BITMAPKEYS: other identifiers than the facets")
        keys = collections.defaultdict(list)
        for key, _ in self.renditions:
            keys[key[IDENTIFIER]].append(key)
        self.masks = {}
        for identifier, value in tree.entries:
            count = len(self.format)
            require(len(value) == 16 + 4 * count and
                    struct.unpack("<4I", value[:16]) ==
                    (1, 0, 4 * (count + 1), count), "BITMAPKEYS: %d",
                    identifier)
            masks = struct.unpack("<%dI" % count, value[16:])
            self.masks[identifier] = masks
            for attribute, mask in zip(self.format, masks):
                values = {key[attribute] for key in keys[identifier]}
                expected = expected_mask(attribute, values)
                require(mask == expected or expected is None and
                        bin(mask).count("1") == len(values),
                        "BITMAPKEYS: mask %#x of the attribute %d of %d", mask,
                        attribute, identifier)

    def rendition(self, key, data):
        require(len(data) >= 184 and data[:4] == b"ISTC", "rendition header")
        version, flags, width, height, scale, pixels, space, time, layout, \
            zero = struct.unpack("<5I4s2I2H", data[4:40])
        pixels = pixels[::-1].decode("latin-1")
        name = text(data[40:168], "name of a rendition")
        tlv_size, one, zero2, size = struct.unpack("<4I", data[168:184])
        where = "rendition %r (layout %d): " % (name, layout)
        require(version == one == 1 and time == zero == zero2 == 0,
                where + "fixed fields")
        require(len(data) == 184 + tlv_size + size, where + "lengths")
        tlvs = collections.OrderedDict()
        at = 184
        while at < 184 + tlv_size:
            require(at + 8 <= 184 + tlv_size, where + "cut off TLV")
            tag, length = struct.unpack("<2I", data[at:at + 8])
            at += 8 + length
            require(at <= 184 + tlv_size, where + "length of the TLV %d", tag)
            require(tag not in tlvs, where + "TLV %d twice", tag)
            tlvs[tag] = data[at - length:at]

        require(layout in LAYOUTS, where + "layout")
        formats, parts = LAYOUTS[layout]
        require(pixels in formats, where + "pixel format %r", pixels)
        require(key[PART] in parts, where + "part %d", key[PART])
        # 0x40 and 0x100 are only known from files.
        require(flags & ~0x15c == 0, where + "flags %#x", flags)
        require(key[ELEMENT] == (9 if layout == 1004 else 85),
                where + "element %d", key[ELEMENT])
        # A vector image that is no image of its own scale has 0.
        require(1 <= key[SCALE] <= 3 or
                key[SCALE] == 0 and layout in (9, 1019, 1020, 1021),
                where + "scale of the key")

        result = {"name": name, "layout": layout, "pixels": pixels,
                  "space": space, "width": width, "height": height,
                  "scale": scale, "flags": flags, "tlvs": tlvs}
        self.check_tlvs(result, where)
        payload = data[184 + tlv_size:]
        if layout in (1009, 1010):
            require(width == height == scale == space == flags == 0 and
                    key[SCALE] == 1, where + "fields that must be 0")
            require(list(tlvs) == [1004, 1006], where + "TLVs")
            if layout == 1009:
                self.color(payload, where)
            else:
                result["sizes"] = self.sizes(payload, where)
            content = payload
        elif layout == 1000:
            require(width == height == space == flags == 0 and scale == 100 and
                    key[SCALE] == 1, where + "fields of a data set")
            require(list(tlvs) == [1004, 1005, 1006], where + "TLVs")
            kind = tlvs[1005]
            length, zero = struct.unpack("<2I", kind[:8])
            require(length == len(kind) - 8 and zero == 0 and
                    kind[-1:] == b"\0" and kind.count(b"\0", 8) == 1,
                    where + "type of a data set")
            require(is_ascii(kind[8:-1]), where + "type of a data set")
            result["type"] = kind[8:-1].decode("ascii")
            content = self.raw_data(payload, where)
        elif layout in BITMAP_LAYOUTS and pixels in PIXELS:
            require(scale == 100 * key[SCALE], where + "scale")
            content = self.bitmap(result, payload, where)
        elif payload[:4] == b"DWAR":
            content = self.raw_data(payload, where)
        else:
            content = None
        # Only the hash is kept: all pixels together can be large.
        result["decoded"] = content is not None
        if content is None:
            self.undecoded += 1
            content = payload
        result["digest"] = hashlib.sha256(content).hexdigest()[:16]
        return result

    @staticmethod
    def check_tlvs(rendition, where):
        """The values that are the same in all files."""
        tlvs = rendition["tlvs"]
        pixels = rendition["pixels"]
        opacity = 0 if pixels == NO_IMAGE else 1
        size = (rendition["width"], rendition["height"])
        if 1001 in tlvs:
            require(len(tlvs[1001]) >= 4 and len(tlvs[1001]) ==
                    4 + 16 * struct.unpack("<I", tlvs[1001][:4])[0],
                    where + "TLV of the slices")
        if 1003 in tlvs:
            # JPEG and HEIF images have their size only here and in the slice.
            require(len(tlvs[1003]) == 28 and
                    tlvs[1003][:20] == struct.pack("<5I", 1, 0, 0, 0, 0) and
                    (pixels in ("JPEG", "HEIF") or
                     tlvs[1003][20:] == struct.pack("<2I", *size)),
                    where + "TLV of the metrics")
        require(tlvs.get(1004, struct.pack("<If", 0, opacity)) ==
                struct.pack("<If", 0, opacity), where + "TLV of the opacity")
        require(tlvs.get(1006, b"\1\0\0\0") == b"\1\0\0\0" or
                pixels == "JPEG" and len(tlvs[1006]) == 4 and
                1 <= struct.unpack("<I", tlvs[1006])[0] <= 8,
                where + "TLV of the orientation")
        require(len(tlvs.get(1007, bytes(4))) == 4,
                where + "TLV of the bytes of a row")

    @staticmethod
    def raw_data(data, where):
        require(len(data) >= 12 and data[:4] == b"DWAR", where + "data")
        flags, size = struct.unpack("<2I", data[4:12])
        require(flags <= 1 and size == len(data) - 12, where + "size of data")
        return data[12:]

    @staticmethod
    def color(data, where):
        require(len(data) >= 16 and data[:4] == b"RLOC", where + "color")
        version, space, count = struct.unpack("<3I", data[4:16])
        end = 16 + 8 * count
        require(version == 1 and space & ~0x100 in range(1, 7) and
                count == (2 if space & 0xff in (2, 6) else 4) and
                len(data) >= end, where + "color")
        values = struct.unpack("<%dd" % count, data[16:end])
        require(all(math.isfinite(value) for value in values) and
                (not own or 0 <= values[-1] <= 1), where + "components of the color")
        if space & 0x100:
            require(data[end:end + 8] == b"RLOC\1\0\0\0",
                    where + "name of a system color")
            size, = struct.unpack("<I", data[end + 8:end + 12])
            require(size > 0 and len(data) == end + 12 + size,
                    where + "name of a system color")
            require(is_ascii(data[end + 12:]), where + "name of a system color")
        else:
            require(len(data) == end, where + "size of the color")

    @staticmethod
    def sizes(data, where):
        require(len(data) >= 12 and data[:4] == b"SISM", where + "sizes")
        version, count = struct.unpack("<2I", data[4:12])
        require(version == 1 and count > 0 and len(data) == 12 + 12 * count,
                where + "sizes")
        return list(struct.iter_unpack("<3I", data[12:]))

    def check_icons(self):
        """The icons of all appearances share the sizes. Each size has an icon,
        which may be only one of an appearance, and each icon has a size."""
        def group(key, index):
            return (key[IDENTIFIER], key.get(IDIOM, 0), key.get(SUBTYPE, 0),
                    index)

        images = collections.defaultdict(list)
        for key, image in self.renditions:
            if key[PART] == 220:
                images[group(key, key.get(DIM2, 0))].append((key, image))
        sizes = set()
        for key, rendition in self.renditions:
            if rendition["layout"] != 1010:
                continue
            where = "sizes %r: " % rendition["name"]
            require(key[APPEARANCE] == 0, where + "appearance")
            for width, height, index in rendition["sizes"]:
                require(group(key, index) not in sizes,
                        where + "index %d twice", index)
                sizes.add(group(key, index))
                found = images[group(key, index)]
                require(found, where + "there is no image %d", index)
                for other, image in found:
                    # 83.5 points are written as 83.
                    require((image["width"] // other[SCALE],
                             image["height"] // other[SCALE]) ==
                            (width, height),
                            where + "image %d has %dx%d pixels", index,
                            image["width"], image["height"])
        for key, found in images.items():
            require(key in sizes, "icon %r: there is no size %d",
                    found[0][1]["name"], key[3])

    def bitmap(self, rendition, data, where):
        width, height = rendition["width"], rendition["height"]
        size, space = PIXELS[rendition["pixels"]]
        tlvs = rendition["tlvs"]
        # ARGB pixels are sRGB or Display P3.
        require(rendition["space"] == space or
                rendition["pixels"] == "ARGB" and rendition["space"] == 3,
                where + "color space")
        require(width > 0 and height > 0, where + "size")
        require(width <= MAX_SIDE and height <= MAX_SIDE and
                width * height <= MAX_PIXELS and
                width * height * size <= MAX_BITMAP, where + "too large")
        atlas = rendition["layout"] == 1004
        require(list(tlvs) == ([1001, 1004, 1006, 1007] if atlas else
                               [1001, 1003, 1004, 1006, 1007]),
                where + "TLVs")

        slices = tlvs[1001]
        count, = struct.unpack("<I", slices[:4])
        require(count == {30: 9, 31: 9, 20: 3, 21: 3, 23: 3, 24: 3}.get(
            rendition["layout"], 1) and len(slices) == 4 + 16 * count,
                where + "number of slices")
        area = 0
        if atlas:
            require(is_zero(slices[4:]), where + "slice of an atlas")
        for x, y, w, h in struct.iter_unpack("<4I", slices[4:]):
            require(not own or x + w <= width and y + h <= height,
                    where + "a slice is outside of the image")
            area += w * h
        # The one slice of a rendered SVG can be a pixel smaller.
        require(not own or area == width * height or
                count == 1 and (area > 0 or atlas),
                where + "slices do not fill the image")

        stride, = struct.unpack("<I", tlvs[1007])
        require(len(data) >= 16 and data[:4] == b"MLEC", where + "envelope")
        flags, method, length = struct.unpack("<3I", data[4:16])
        require(flags <= 3, where + "flags of the envelope")
        if flags & 1:
            self.chunks(data[16:], length, height, where)
        else:
            require(length == len(data) - 16, where + "size of the envelope")
        if flags & 1 or method not in (0, 2):
            return None

        # deepmap2 has smaller numbers for a few gray images.
        require(stride >= width * size, where + "bytes of a row")
        require(stride * height <= MAX_BITMAP, where + "too large")
        pixels = data[16:]
        if method == 2:
            require(pixels[:10] == bytes.fromhex("1f8b0800000000000003"),
                    where + "gzip header")
            stream = zlib.decompressobj(31)
            try:
                pixels = stream.decompress(pixels, stride * height + 1)
            except zlib.error as error:
                raise Invalid(where + "gzip: %s" % error)
            require(len(pixels) <= stride * height,
                    where + "gzip: more than the pixels")
            require(stream.eof, where + "gzip: cut off")
            require(not stream.unused_data,
                    where + "gzip: data after the stream")
        require(len(pixels) == stride * height, where + "size of the pixels")
        rows = [pixels[y * stride:y * stride + width * size]
                for y in range(height)]
        if flags & 2:
            alpha = OPAQUE[rendition["pixels"]]
            step = len(alpha)
            for row in rows:
                for i in range(step):
                    values = row[size - step + i::size]
                    require(values.count(alpha[i]) == len(values),
                            where + "marked as opaque with alpha")
        return b"".join(rows)

    @staticmethod
    def chunks(data, count, height, where):
        rows = at = 0
        for _ in range(count):
            require(data[at:at + 4] == b"KCBC" and at + 20 <= len(data),
                    where + "chunk")
            zero, zero2, part, size = struct.unpack("<4I",
                                                    data[at + 4:at + 20])
            require(zero == zero2 == 0 and part > 0, where + "chunk")
            rows += part
            at += 20 + size
        require(at == len(data) and rows == height, where + "chunks")

    def show(self):
        print("platform=%s deployment=%s renditions=%d undecoded=%d" %
              (self.platform, self.deployment, self.count, self.undecoded))
        print("format " + " ".join(NAMES.get(attribute, str(attribute))
                                   for attribute in self.format))
        for name, number in sorted(self.appearances.items(),
                                   key=lambda item: item[1]):
            print("appearance %d %s" % (number, name))
        for name, number in sorted(self.localizations.items()):
            print("localization %d %s" % (number, ascii(name)))
        for name, identifier, part in self.facets:
            print("facet %d part=%d masks=%s %s" % (
                identifier, part,
                ",".join("%x" % mask for mask in self.masks[identifier]),
                ascii(name)))
        for key, rendition in self.renditions:
            print("rendition %s layout=%d flags=%#x %dx%d@%d %s space=%d "
                  "%s=%s name=%s%s" % (
                      " ".join("%s=%d" % (NAMES.get(attribute, attribute),
                                          key[attribute])
                               for attribute in self.format if key[attribute]),
                      rendition["layout"], rendition["flags"],
                      rendition["width"], rendition["height"],
                      rendition["scale"],
                      rendition["pixels"].strip().replace("\0", "") or "-",
                      rendition["space"],
                      "data" if rendition["decoded"] else "stored",
                      rendition["digest"],
                      ascii(rendition["name"]),
                      " " + rendition["type"] if "type" in rendition else ""))


def main(arguments):
    global own
    own = "--own" in arguments
    only_bom = "--bom" in arguments
    quiet = "--quiet" in arguments
    failed = False
    for path in arguments:
        if path.startswith("--"):
            continue
        with open(path, "rb") as stream:
            data = stream.read()
        try:
            bom = Bom(data)
            if only_bom:
                for name, block in bom.variables.items():
                    if bom.block(block)[:4] == b"tree":
                        Tree(bom, name)
            else:
                car = Car(bom)
                if not quiet:
                    car.show()
        except (Invalid, UnicodeDecodeError, struct.error) as error:
            print("%scar-check: %s" % (path + ": " if quiet else "", error),
                  file=sys.stderr)
            failed = True
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
