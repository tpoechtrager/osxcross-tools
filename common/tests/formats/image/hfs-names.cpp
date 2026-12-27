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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/formats/image/hfs-names.h"

#include <vector>

#include "test-framework/test.h"

namespace {

// A file name and the units that macOS 27 stored for it.
struct Measured {
  // The units may hold a NUL.
  template <size_t size>
  Measured(const char *name, const char16_t (&literal)[size])
      : name(name), units(literal, size - 1) {}

  const char *name;
  std::u16string units;
};

std::u16string encode(const std::string &name) {
  std::u16string units;
  std::string error;
  REQUIRE(image::encodeHfsName(name, units, error));
  return units;
}

std::string refusal(const std::string &name) {
  std::u16string units;
  std::string error;
  CHECK(!image::encodeHfsName(name, units, error));
  return error;
}

std::u16string key(const std::string &name) {
  return image::foldHfsName(encode(name));
}

// One empty file per name in a folder, which hdiutil of macOS 27 put into an
// HFS+ image: the names in the order of the catalog.
const Measured MacOrder[] = {
    {" n000", u" n000"},
    {"#n001", u"#n001"},
    {"&n002", u"&n002"},
    {")n003", u")n003"},
    {",n004", u",n004"},
    {".dotz09", u".dotz09"},
    {":colonz08", u"/colonz08"},
    {"2n005", u"2n005"},
    {"5n006", u"5n006"},
    {"8n007", u"8n007"},
    {";n008", u";n008"},
    {">n009", u">n009"},
    {"[brz14", u"[brz14"},
    {"\134n015", u"\x5c" u"n015"},
    {"_n016", u"_n016"},
    {"_uz13", u"_uz13"},
    {"A-z10", u"A-z10"},
    {"a_z11", u"a_z11"},
    {"aaz16", u"aaz16"},
    {"An00a", u"An00a"},
    {"az17", u"az17"},
    {"\303\200n021", u"A\x300" u"n021"},
    {"\304\200n028", u"A\x304" u"n028"},
    {"A\314\210bz15", u"A\x308" u"bz15"},
    {"\341\270\200n09c", u"A\x325" u"n09c"},
    {"\341\270\201n09d", u"a\x325" u"n09d"},
    {"Bn00b", u"Bn00b"},
    {"bn017", u"bn017"},
    {"\342\200\214bz00", u"\x200c" u"bz00"},
    {"b\342\200\215z01", u"b\x200d" u"z01"},
    {"\357\273\277cz02", u"\xfeff" u"cz02"},
    {"d\342\200\252ez03", u"d\x202a" u"ez03"},
    {"Dn00c", u"Dn00c"},
    {"en018", u"en018"},
    {"\303\251n026", u"e\x301" u"n026"},
    {"e\314\201\314\243z05", u"e\x323" u"\x301" u"z05"},
    {"e\314\243\342\203\222z06", u"e\x20d2" u"\x323" u"z06"},
    {"Gn00d", u"Gn00d"},
    {"hn019", u"hn019"},
    {"\304\260n02b", u"I\x307" u"n02b"},
    {"Jn00e", u"Jn00e"},
    {"kn01a", u"kn01a"},
    {"Mn00f", u"Mn00f"},
    {"nn01b", u"nn01b"},
    {"\306\240n04b", u"O\x31b" u"n04b"},
    {"\306\241n04c", u"o\x31b" u"n04c"},
    {"Pn010", u"Pn010"},
    {"qn01c", u"qn01c"},
    {"q\326\260\327\202\327\201z07", u"q\x5b0" u"\x5c1" u"\x5c2" u"z07"},
    {"Sn011", u"Sn011"},
    {"tn01d", u"tn01d"},
    {"Vn012", u"Vn012"},
    {"wn01e", u"wn01e"},
    {"x\342\201\257z04", u"x\x206f" u"z04"},
    {"Yn013", u"Yn013"},
    {"\303\277n027", u"y\x308" u"n027"},
    {"Zn014", u"Zn014"},
    {"zn01f", u"zn01f"},
    {"Zzz12", u"Zzz12"},
    {"}n020", u"}n020"},
    {"\303\206n022", u"\xc6" u"n022"},
    {"\303\220n023", u"\xd0" u"n023"},
    {"\303\230n024", u"\xd8" u"n024"},
    {"\303\236n025", u"\xde" u"n025"},
    {"\304\220n029", u"\x110" u"n029"},
    {"\304\246n02a", u"\x126" u"n02a"},
    {"\304\261n02c", u"\x131" u"n02c"},
    {"\304\262n02d", u"\x132" u"n02d"},
    {"\304\277n02e", u"\x13f" u"n02e"},
    {"\305\200n02f", u"\x140" u"n02f"},
    {"\305\201n030", u"\x141" u"n030"},
    {"\305\212n031", u"\x14a" u"n031"},
    {"\305\222n032", u"\x152" u"n032"},
    {"\305\246n033", u"\x166" u"n033"},
    {"\305\277n034", u"\x17f" u"n034"},
    {"\306\200n035", u"\x180" u"n035"},
    {"\306\202n037", u"\x182" u"n037"},
    {"\306\203n038", u"\x183" u"n038"},
    {"\306\204n039", u"\x184" u"n039"},
    {"\306\207n03b", u"\x187" u"n03b"},
    {"\306\213n03e", u"\x18b" u"n03e"},
    {"\306\221n042", u"\x191" u"n042"},
    {"\306\230n047", u"\x198" u"n047"},
    {"\306\242n04d", u"\x1a2" u"n04d"},
    {"\306\243n04e", u"\x1a3" u"n04e"},
    {"\306\244n04f", u"\x1a4" u"n04f"},
    {"\306\247n050", u"\x1a7" u"n050"},
    {"\306\254n052", u"\x1ac" u"n052"},
    {"\306\263n056", u"\x1b3" u"n056"},
    {"\306\264n057", u"\x1b4" u"n057"},
    {"\306\265n058", u"\x1b5" u"n058"},
    {"\306\270n05a", u"\x1b8" u"n05a"},
    {"\306\274n05b", u"\x1bc" u"n05b"},
    {"\307\204n05c", u"\x1c4" u"n05c"},
    {"\307\207n05d", u"\x1c7" u"n05d"},
    {"\307\212n05e", u"\x1ca" u"n05e"},
    {"\306\216n03f", u"\x18e" u"n03f"},
    {"\307\244n05f", u"\x1e4" u"n05f"},
    {"\307\261n060", u"\x1f1" u"n060"},
    {"\306\201n036", u"\x181" u"n036"},
    {"\306\206n03a", u"\x186" u"n03a"},
    {"\306\211n03c", u"\x189" u"n03c"},
    {"\306\212n03d", u"\x18a" u"n03d"},
    {"\306\217n040", u"\x18f" u"n040"},
    {"\306\220n041", u"\x190" u"n041"},
    {"\306\223n043", u"\x193" u"n043"},
    {"\306\224n044", u"\x194" u"n044"},
    {"\306\227n046", u"\x197" u"n046"},
    {"\306\226n045", u"\x196" u"n045"},
    {"\306\234n048", u"\x19c" u"n048"},
    {"\306\235n049", u"\x19d" u"n049"},
    {"\306\237n04a", u"\x19f" u"n04a"},
    {"\306\251n051", u"\x1a9" u"n051"},
    {"\306\256n053", u"\x1ae" u"n053"},
    {"\306\261n054", u"\x1b1" u"n054"},
    {"\306\262n055", u"\x1b2" u"n055"},
    {"\306\267n059", u"\x1b7" u"n059"},
    {"\316\221n062", u"\x391" u"n062"},
    {"\316\254n068", u"\x3b1" u"\x301" u"n068"},
    {"\341\274\210n09e", u"\x391" u"\x313" u"n09e"},
    {"\316\222n063", u"\x392" u"n063"},
    {"\316\220n061", u"\x3b9" u"\x308" u"\x301" u"n061"},
    {"\316\241n064", u"\x3a1" u"n064"},
    {"\316\243n065", u"\x3a3" u"n065"},
    {"\316\244n066", u"\x3a4" u"n066"},
    {"\316\251n067", u"\x3a9" u"n067"},
    {"\317\242n069", u"\x3e2" u"n069"},
    {"\317\243n06a", u"\x3e3" u"n06a"},
    {"\317\256n06b", u"\x3ee" u"n06b"},
    {"\320\220n077", u"\x410" u"n077"},
    {"\323\220n08d", u"\x410" u"\x306" u"n08d"},
    {"\320\221n078", u"\x411" u"n078"},
    {"\320\203n06e", u"\x413" u"\x301" u"n06e"},
    {"\320\200n06c", u"\x415" u"\x300" u"n06c"},
    {"\321\220n07e", u"\x435" u"\x300" u"n07e"},
    {"\321\221n07f", u"\x435" u"\x308" u"n07f"},
    {"\323\201n089", u"\x416" u"\x306" u"n089"},
    {"\320\230n079", u"\x418" u"n079"},
    {"\320\215n075", u"\x418" u"\x300" u"n075"},
    {"\320\231n07a", u"\x418" u"\x306" u"n07a"},
    {"\320\232n07b", u"\x41a" u"n07b"},
    {"\320\233n07c", u"\x41b" u"n07c"},
    {"\320\257n07d", u"\x42f" u"n07d"},
    {"\320\202n06d", u"\x402" u"n06d"},
    {"\320\204n06f", u"\x404" u"n06f"},
    {"\320\205n070", u"\x405" u"n070"},
    {"\320\206n071", u"\x406" u"n071"},
    {"\320\210n072", u"\x408" u"n072"},
    {"\320\211n073", u"\x409" u"n073"},
    {"\320\213n074", u"\x40b" u"n074"},
    {"\320\217n076", u"\x40f" u"n076"},
    {"\321\240n080", u"\x460" u"n080"},
    {"\321\241n081", u"\x461" u"n081"},
    {"\321\264n082", u"\x474" u"n082"},
    {"\321\270n083", u"\x478" u"n083"},
    {"\321\271n084", u"\x479" u"n084"},
    {"\322\200n085", u"\x480" u"n085"},
    {"\322\220n086", u"\x490" u"n086"},
    {"\322\221n087", u"\x491" u"n087"},
    {"\322\276n088", u"\x4be" u"n088"},
    {"\323\203n08a", u"\x4c3" u"n08a"},
    {"\323\207n08b", u"\x4c7" u"n08b"},
    {"\323\213n08c", u"\x4cb" u"n08c"},
    {"\324\261n08e", u"\x531" u"n08e"},
    {"\324\262n08f", u"\x532" u"n08f"},
    {"\325\226n090", u"\x556" u"n090"},
    {"\326\207n091", u"\x587" u"n091"},
    {"\327\220n092", u"\x5d0" u"n092"},
    {"\357\254\235n0b3", u"\x5d9" u"\x5b4" u"n0b3"},
    {"\357\254\237n0b4", u"\x5f2" u"\x5b7" u"n0b4"},
    {"\330\247n093", u"\x627" u"n093"},
    {"\340\245\230n094", u"\x915" u"\x93c" u"n094"},
    {"\340\270\201n095", u"\xe01" u"n095"},
    {"\341\202\240n096", u"\x10a0" u"n096"},
    {"\341\203\220n099", u"\x10d0" u"n099"},
    {"\341\202\241n097", u"\x10a1" u"n097"},
    {"\341\203\205n098", u"\x10c5" u"n098"},
    {"\341\203\265n09a", u"\x10f5" u"n09a"},
    {"\341\204\200n09b", u"\x1100" u"n09b"},
    {"\352\260\200n0af", u"\x1100" u"\x1161" u"n0af"},
    {"\355\236\243n0b0", u"\x1112" u"\x1175" u"\x11c2" u"n0b0"},
    {"\342\204\246n09f", u"\x2126" u"n09f"},
    {"\342\204\252n0a0", u"\x212a" u"n0a0"},
    {"\342\204\253n0a1", u"\x212b" u"n0a1"},
    {"\342\205\240n0a2", u"\x2160" u"n0a2"},
    {"\342\205\260n0a5", u"\x2170" u"n0a5"},
    {"\342\205\241n0a3", u"\x2161" u"n0a3"},
    {"\342\205\257n0a4", u"\x216f" u"n0a4"},
    {"\342\214\251n0a6", u"\x2329" u"n0a6"},
    {"\342\222\266n0a8", u"\x24b6" u"n0a8"},
    {"\342\223\220n0a9", u"\x24d0" u"n0a9"},
    {"\342\253\234n0aa", u"\x2adc" u"n0aa"},
    {"\343\201\201n0ab", u"\x3041" u"n0ab"},
    {"\343\202\254n0ac", u"\x30ab" u"\x3099" u"n0ac"},
    {"\344\270\200n0ad", u"\x4e00" u"n0ad"},
    {"\351\276\245n0ae", u"\x9fa5" u"n0ae"},
    {"\360\220\200\200n0bb", u"\xd800" u"\xdc00" u"n0bb"},
    {"\360\220\220\200n0bc", u"\xd801" u"\xdc00" u"n0bc"},
    {"\360\220\220\250n0bd", u"\xd801" u"\xdc28" u"n0bd"},
    {"\360\235\205\236n0be", u"\xd834" u"\xdd5e" u"n0be"},
    {"\360\235\206\273n0bf", u"\xd834" u"\xddbb" u"n0bf"},
    {"\360\237\230\200n0c0", u"\xd83d" u"\xde00" u"n0c0"},
    {"\360\240\200\200n0c1", u"\xd840" u"\xdc00" u"n0c1"},
    {"\360\257\240\200n0c2", u"\xd87e" u"\xdc00" u"n0c2"},
    {"\357\244\200n0b1", u"\xf900" u"n0b1"},
    {"\357\250\220n0b2", u"\xfa10" u"n0b2"},
    {"\357\270\260n0b5", u"\xfe30" u"n0b5"},
    {"\357\274\240n0b6", u"\xff20" u"n0b6"},
    {"\357\274\241n0b7", u"\xff21" u"n0b7"},
    {"\357\275\201n0ba", u"\xff41" u"n0ba"},
    {"\357\274\242n0b8", u"\xff22" u"n0b8"},
    {"\357\274\272n0b9", u"\xff3a" u"n0b9"},
    {"\342\220\200n0a7", u"\x0" u"n0a7"},
};

} // unnamed namespace

TEST("hfs names are stored as macOS stored them") {
  for (const Measured &entry : MacOrder) {
    ut::Context context(entry.name);
    CHECK(encode(entry.name) == entry.units);
  }
}

TEST("hfs names are ordered as macOS ordered them") {
  for (size_t i = 1; i < sizeof(MacOrder) / sizeof(MacOrder[0]); ++i) {
    ut::Context context(MacOrder[i].name);
    CHECK(key(MacOrder[i - 1].name) < key(MacOrder[i].name));
  }
}

// TN1150, "Unicode Subtleties" and "Case-Insensitive String Comparison".
TEST("hfs names are decomposed and compared without case") {
  CHECK(encode("\303\251") == u"e\x301");
  CHECK(encode("\352\260\201") == u"\x1100\x1161\x11a8");
  CHECK(key("Readme") == key("README"));
  CHECK(key("\303\251") == key("e\314\201"));
  CHECK(key("a\342\200\214b") == key("ab"));
  CHECK(key("a") < key("B"));
  CHECK(key("a") != key("\303\241"));
}

TEST("hfs names change ':' to '/' and U+2400 to NUL") {
  CHECK(encode("a/b:c") == u"a/b/c");
  CHECK(encode("x\342\220\200") == std::u16string(u"x\0", 2));
}

// Attribute names are stored as they are, also precomposed ones.
TEST("hfs attribute names are stored unchanged") {
  std::u16string units;
  std::string error;
  REQUIRE(image::encodeHfsAttributeName("com.apple.\303\251", units, error));
  CHECK(units == u"com.apple.\xe9");
  REQUIRE(image::encodeHfsAttributeName(std::string(127, 'a'), units, error));
  CHECK(!image::encodeHfsAttributeName(std::string(128, 'a'), units, error));
  CHECK_EQ(error,
           "the name of an attribute is longer than 127 UTF-16 units");
  // 63 pairs of surrogates and one unit are 127 units, 64 pairs are 128.
  std::string pairs;

  for (int i = 0; i < 63; ++i)
    pairs += "\360\237\230\200";

  CHECK(image::encodeHfsAttributeName(pairs + "a", units, error));
  CHECK(!image::encodeHfsAttributeName(pairs + "\360\237\230\200", units,
                                       error));
  CHECK(!image::encodeHfsAttributeName("\377", units, error));
}

TEST("hfs names that cannot be stored are refused") {
  CHECK_EQ(refusal("\377"), "the name is not valid UTF-8");
  CHECK_EQ(refusal("a\357\277\277"), "the name contains U+FFFE or U+FFFF");
  CHECK_EQ(refusal("a\357\277\276"), "the name contains U+FFFE or U+FFFF");
  CHECK_EQ(refusal(""),
           "the name is empty or has only characters that HFS+ ignores");
  CHECK_EQ(refusal("\342\200\214\357\273\277"),
           "the name is empty or has only characters that HFS+ ignores");
  CHECK(encode(std::string(255, 'a')).size() == 255);
  CHECK_EQ(refusal(std::string(256, 'a')),
           "the name is longer than 255 UTF-16 units");
  // 127 decomposed letters are 254 units, 128 are 256.
  std::string name;

  for (int i = 0; i < 127; ++i)
    name += "\303\251";

  CHECK(encode(name + "a").size() == 255);
  CHECK_EQ(refusal(name + "\303\251"),
           "the name is longer than 255 UTF-16 units");
}
