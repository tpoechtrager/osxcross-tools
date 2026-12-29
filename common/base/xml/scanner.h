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


#ifndef OSXCROSS_COMMON_BASE_XML_SCANNER_H
#define OSXCROSS_COMMON_BASE_XML_SCANNER_H

// A scanner for XML text: it cuts a document into tokens (tags, text,
// references, comments, ...) and decodes the entities and numeric character
// references. It is the lexical layer of the tree reader in xml/element.h and
// of the property list reader in plist/plist.h, which builds its values
// directly from the tokens.
//
// The scanner reads UTF-8 text as bytes: it does not check the encoding, takes
// every byte from 0x80 on as a name character and passes control characters
// and NUL through. A UTF-8 byte order mark at the start is skipped. It does
// not check that the tags match: that is up to the reader of the tokens (see
// parse() in xml/element.h). After the root element it refuses any further
// tag (Error::DATA_AFTER_ROOT) and it enforces Settings::maxDepth and
// maxElements.

#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace xml {

// The rules that differ between the readers. The defaults are those of XML
// 1.0 as far as the scanner checks it, with no limit on the size.
struct Settings {
  // What to do with an internal subset ("<!DOCTYPE a [ ... ]>"). The
  // declarations in it are never read; an entity declared in it stays unknown.
  enum InternalSubset {
    SKIP,  // skip it
    REFUSE // an error (Error::INTERNAL_SUBSET)
  };

  // Where parse() accepts a DOCTYPE.
  enum Doctype {
    PROLOG,  // once, before the root element
    ANYWHERE // before and after the root element and inside elements
  };

  Settings()
      : opaqueAttributes(false), internalSubset(SKIP), maxReferenceDigits(0),
        maxDepth(64), maxElements(0), doctype(PROLOG), acceptNul(false) {}

  // The attributes of a start tag are not read: the scanner skips quoted
  // strings up to the '>' and only reports whether there was anything besides
  // a final '/' (Token::hasAttributes). Their syntax and the entities in them
  // are not checked, and Token::attributes stays empty.
  bool opaqueAttributes;
  InternalSubset internalSubset;
  // The most digits of a numeric character reference, leading zeros
  // included; 0 for no limit besides the range of the characters.
  size_t maxReferenceDigits;
  // The deepest nesting of elements and the most elements in a document, each
  // checked at the '<' of a start tag before its name is read; 0 for no
  // limit.
  size_t maxDepth;
  size_t maxElements;
  // Where parse() (xml/element.h) accepts a DOCTYPE.
  Doctype doctype;
  // Accept "&#0;", which XML forbids, as CoreFoundation does.
  bool acceptNul;
  // Further entities and the text that each stands for, for a reader that
  // has read the declarations itself. The scanner does not expand the
  // references within that text.
  std::map<std::string, std::string> entities;
};

// What went wrong and where. The scanner and parse() report no text: each
// caller words the codes as its own diagnostics do.
struct Error {
  enum Code {
    NONE,
    NAME_EXPECTED,           // a name starts with a letter, '_', ':' or >= 0x80
    UNTERMINATED_START_TAG,  // the input ends inside a start tag
    SLASH_NOT_GT,            // a '/' in a start tag not followed by '>'
    SPACE_EXPECTED,          // no white space between attributes
    EQUALS_EXPECTED,         // detail: the attribute name
    QUOTE_EXPECTED,          // the value of an attribute is not quoted
    UNTERMINATED_ATTRIBUTE,  // the input ends inside a quoted value
    LT_IN_ATTRIBUTE,         // '<' in an attribute value
    DUPLICATE_ATTRIBUTE,     // detail: the attribute name
    END_TAG_NOT_CLOSED,      // "</name" is not followed by '>'
    UNTERMINATED_COMMENT,    // start: the "<!--"
    UNTERMINATED_PI,         // start: the "<?"
    UNTERMINATED_CDATA,      // start: the "<![CDATA["
    UNTERMINATED_DOCTYPE,    // start: the "<!DOCTYPE"
    INTERNAL_SUBSET,         // see Settings::REFUSE
    UNTERMINATED_REFERENCE,  // no ';' within 12 characters of the '&', or
                             // 64 with Settings::entities
    UNKNOWN_ENTITY,          // detail: the name between '&' and ';'
    INVALID_CHAR_REFERENCE,  // detail: the same
    TOO_DEEP,                // Settings::maxDepth
    TOO_MANY_ELEMENTS,       // Settings::maxElements
    MISMATCHED_END_TAG,      // element: the open element, detail: the end tag
    UNTERMINATED_ELEMENT,    // element: the innermost open element
    NO_ROOT_ELEMENT,         // nothing but white space, comments, ...
    EXPECTED_ELEMENT,        // text where the root element should start
    DATA_AFTER_ROOT          // anything but white space etc. after the root
  };

  Error() : code(NONE), offset(0), start(0) {}

  Code code;
  // The byte offset where the problem was found. For a reference it is the
  // '&'.
  size_t offset;
  // The byte offset where the item with the problem starts. It differs from
  // offset only for the four UNTERMINATED_ items (offset is the end of the
  // input there).
  size_t start;
  std::string element;
  std::string detail;
};

// Where something stands in the input: from 'begin' up to 'end'.
struct Span {
  size_t begin;
  size_t end;
};

struct Token {
  enum Kind {
    START_TAG, // data: the name; empty: "<name/>"; attributes
    END_TAG,   // data: the name
    TEXT,      // data: the raw bytes up to the next '<' (or '&' inside an
               // element); entities are not resolved in it
    REFERENCE, // decoded: what "&amp;", "&#65;", ... stand for, in UTF-8
    CDATA,     // data: the content of the section
    COMMENT,   // data: the text between "<!--" and "-->"
    PI,        // data: the text between "<?" and "?>"
    DOCTYPE,   // data: the declaration, the internal subset included
    END        // the end of the input
  };

  Token() : kind(END), offset(0), end(0), data(nullptr), size(0),
            empty(false), hasAttributes(false) {}

  Kind kind;
  size_t offset; // of the first byte of the token
  size_t end;    // the byte after the token
  const char *data;
  size_t size;
  bool empty;         // START_TAG: ends in "/>"
  bool hasAttributes; // START_TAG: with Settings::opaqueAttributes only
  std::string decoded;
  // START_TAG: name and value of each attribute, in order, entities resolved
  // and each tab, CR and LF in a value replaced by a space.
  std::vector<std::pair<std::string, std::string>> attributes;
  // START_TAG: of each attribute, the value between its quotes as written.
  std::vector<Span> valueSpans;
};

class Scanner {
public:
  // The input must outlive the scanner and the tokens it returns.
  Scanner(const char *data, size_t size, const Settings &settings);

  // Reads the next token. After the last one every call returns an END
  // token. False if the input is not well-formed at this point: error() says
  // how, and every further call fails too.
  bool next(Token &token);

  const Error &error() const { return failure; }

private:
  bool fail(Error::Code code, size_t offset);
  bool failItem(Error::Code code, size_t start);
  bool at(const char *text) const;
  void skipSpace();
  bool find(const char *text, size_t from, size_t &found) const;
  bool readItem(Token &token, Token::Kind kind, size_t opener,
                const char *closer, Error::Code unterminated);
  bool readName(const char *&name, size_t &length);
  bool readReference(std::string &out);
  bool readDoctype(Token &token);
  bool readStartTag(Token &token);
  bool readOpaqueTag(Token &token);
  bool readAttribute(Token &token);
  bool readEndTag(Token &token);
  bool readMarkup(Token &token);
  bool readToken(Token &token);

  const char *data;
  size_t size;
  size_t pos;
  size_t depth;
  size_t elements;
  bool rootClosed;
  std::set<std::string> attributeNames; // of a tag with many attributes
  Settings settings;
  Error failure;
};

} // namespace xml

#endif // OSXCROSS_COMMON_BASE_XML_SCANNER_H
