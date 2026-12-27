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

#include "common/formats/package/distribution-edit.h"

#include <algorithm>
#include <set>

#include "common/base/util/text.h"
#include "common/base/xml/writer.h"

namespace package {

namespace {

const size_t MaxDocumentSize = 16 << 20;
const size_t MaxEntityValue = 1024;
const size_t MaxEntities = 64;
// All text of the document after its entities are expanded.
const size_t MaxTextSize = 16 << 20;

const char *const ResourceElements[] = {"welcome",    "license",
                                        "readme",     "conclusion",
                                        "background", "background-darkAqua"};

bool isSpace(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

bool isResourceElement(const std::string &name) {
  return std::find(std::begin(ResourceElements), std::end(ResourceElements),
                   name) != std::end(ResourceElements);
}

// Characters that XML does not allow, in the bytes of the document.
bool hasControlCharacters(const std::string &text) {
  return std::any_of(text.begin(), text.end(), [](char c) {
    return static_cast<unsigned char>(c) < 0x20 && !isSpace(c);
  });
}

// The encoding that the XML declaration names, in lower case, or empty.
std::string declaredEncoding(const std::string &text) {
  size_t start = text.compare(0, 3, "\xef\xbb\xbf") == 0 ? 3 : 0;

  if (text.compare(start, 5, "<?xml") != 0)
    return std::string();

  const size_t end = text.find("?>", start);
  const size_t name = text.find("encoding", start);

  if (end == std::string::npos || name == std::string::npos || name > end)
    return std::string();

  const size_t quote = text.find_first_of("\"'", name);

  if (quote == std::string::npos || quote > end)
    return std::string();

  const size_t close = text.find(text[quote], quote + 1);

  if (close == std::string::npos || close > end)
    return std::string();

  std::string encoding = text.substr(quote + 1, close - quote - 1);

  for (char &c : encoding) {
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c - 'A' + 'a');
  }

  return encoding;
}

// The next code point of valid UTF-8.
unsigned decodeUTF8(const std::string &text, size_t &position) {
  const unsigned char first = static_cast<unsigned char>(text[position++]);
  unsigned extra = first >= 0xf0 ? 3 : first >= 0xe0 ? 2 : first >= 0xc0 ? 1
                                                                         : 0;
  unsigned code = extra ? first & (0x3f >> extra) : first;

  while (extra-- > 0 && position < text.size())
    code = (code << 6) | (static_cast<unsigned char>(text[position++]) & 0x3f);

  return code;
}

// Reads the name at 'position', and skips the white space after it.
std::string readWord(const std::string &text, size_t &position) {
  const size_t start = position;

  while (position < text.size() && !isSpace(text[position]) &&
         text[position] != '[' && text[position] != '>' &&
         text[position] != '"' && text[position] != '\'')
    ++position;

  const std::string word = text.substr(start, position - start);

  while (position < text.size() && isSpace(text[position]))
    ++position;

  return word;
}

std::string convertFromLatin1(const std::string &text) {
  std::string converted;

  for (char c : text)
    util::appendUTF8(converted, static_cast<unsigned char>(c));

  return converted;
}

// Characters that ISO-8859-1 does not have are written as references; only
// what the edits add can have any.
std::string convertToLatin1(const std::string &text) {
  std::string converted;

  for (size_t i = 0; i < text.size();) {
    const unsigned code = decodeUTF8(text, i);
    converted += code <= 0xff ? std::string(1, static_cast<char>(code))
                              : "&#" + std::to_string(code) + ";";
  }

  return converted;
}

} // unnamed namespace

const std::string *
SuppliedDistribution::Node::find(const std::string &attribute) const {
  for (const auto &entry : attributes) {
    if (entry.first == attribute)
      return &entry.second;
  }

  return nullptr;
}

std::string SuppliedDistribution::encode(const std::string &text,
                                         char quote) const {
  std::string encoded;

  for (size_t i = 0; i < text.size();) {
    const size_t start = i;
    const unsigned code = decodeUTF8(text, i);

    if (code == '&')
      encoded += "&amp;";
    else if (code == '<')
      encoded += "&lt;";
    else if (code == '>')
      encoded += "&gt;";
    else if (quote && code == static_cast<unsigned char>(quote))
      encoded += quote == '"' ? "&quot;" : "&apos;";
    else if (code == '\r' || (quote && (code == '\t' || code == '\n')))
      encoded += "&#" + std::to_string(code) + ";";
    else
      encoded += text.substr(start, i - start);
  }

  return encoded;
}

// The declarations of the internal subset of a DOCTYPE, 'declaration' being
// what follows "<!DOCTYPE".
bool SuppliedDistribution::readEntities(
    const std::string &declaration,
    std::map<std::string, std::string> &entities, std::string &error) const {
  const size_t open = declaration.find('[');
  const std::string head = declaration.substr(0, open);

  if (head.find("SYSTEM") != std::string::npos ||
      head.find("PUBLIC") != std::string::npos) {
    error = "it refers to an external DTD";
    return false;
  }

  if (open == std::string::npos)
    return true;

  const size_t close = declaration.rfind(']');

  for (size_t i = open + 1; i < close;) {
    if (declaration.compare(i, 4, "<!--") == 0) {
      i = declaration.find("-->", i + 4);
      i = i == std::string::npos ? close : i + 3;
      continue;
    }

    if (declaration[i] == '%') {
      error = "it uses parameter entities";
      return false;
    }

    if (declaration[i] != '<') {
      ++i;
      continue;
    }

    const bool entity = declaration.compare(i, 8, "<!ENTITY") == 0;
    size_t end = i + 1;
    std::string value;
    bool hasValue = false;

    // A '>' in a quoted string does not end a declaration.
    while (end < close && declaration[end] != '>') {
      const char c = declaration[end++];

      if (c == '"' || c == '\'') {
        const size_t quote = declaration.find(c, end);

        if (quote == std::string::npos || quote >= close) {
          error = "a declaration of its DTD is not closed";
          return false;
        }

        value = declaration.substr(end, quote - end);
        hasValue = true;
        end = quote + 1;
      }
    }

    if (entity) {
      size_t position = i + 8;

      while (position < end && isSpace(declaration[position]))
        ++position;

      const std::string name = readWord(declaration, position);

      // Only <!ENTITY name "text">.
      if (name == "%" || name.empty() || !hasValue || position >= end ||
          (declaration[position] != '"' && declaration[position] != '\'')) {
        error = "it declares an external or a parameter entity";
        return false;
      }

      if (value.find_first_of("&<%") != std::string::npos ||
          value.size() > MaxEntityValue || entities.size() >= MaxEntities) {
        error = "the entity '" + name + "' is not a short piece of text";
        return false;
      }

      entities.insert(std::make_pair(name, value));
    }

    i = end + 1;
  }

  return true;
}

bool SuppliedDistribution::readTree(const xml::Settings &settings,
                                    std::string &error) {
  xml::Scanner scanner(document.data(), document.size(), settings);
  xml::Token token;
  std::vector<Node *> open;
  bool hasRoot = false;
  size_t textSize = 0;

  while (true) {
    if (!scanner.next(token)) {
      error = "it is not well-formed XML (at byte " +
              std::to_string(scanner.error().offset) + ")";
      return false;
    }

    std::string text;

    switch (token.kind) {
    case xml::Token::START_TAG: {
      Node node;
      node.name.assign(token.data, token.size);
      node.start = {token.offset, token.end};
      node.empty = token.empty;
      node.values = token.valueSpans;

      for (const auto &attribute : token.attributes)
        node.attributes.push_back(
            {attribute.first, attribute.second});

      Node *added = &root;

      if (!open.empty()) {
        // The parent gets no other child while this one is open.
        open.back()->children.push_back(std::move(node));
        added = &open.back()->children.back();
      } else if (!hasRoot) {
        root = std::move(node);
        hasRoot = true;
      } else {
        error = "it has two root elements";
        return false;
      }

      if (!token.empty)
        open.push_back(added);

      continue;
    }
    case xml::Token::END_TAG:
      if (open.empty() ||
          open.back()->name != std::string(token.data, token.size)) {
        error = "its tags do not match";
        return false;
      }

      open.back()->endTag = {token.offset, token.end};
      open.back()->content = util::trimSpace(open.back()->content);
      open.back()->hasText = !open.back()->content.empty();
      open.pop_back();
      continue;
    case xml::Token::TEXT:
    case xml::Token::CDATA:
      text.assign(token.data, token.size);
      break;
    case xml::Token::REFERENCE:
      text = token.decoded;
      break;
    case xml::Token::END:
      if (!open.empty() || !hasRoot) {
        error = "it ends too early";
        return false;
      }

      return true;
    default:
      continue;
    }

    textSize += text.size();

    if (textSize > MaxTextSize) {
      error = "it has too much text";
      return false;
    }

    if (!open.empty()) {
      open.back()->content += text;
    } else if (!util::trimSpace(text).empty()) {
      error = "it has text outside of the root element";
      return false;
    }
  }
}

bool SuppliedDistribution::read(const std::string &text, std::string &error) {
  document = text;
  edits.clear();
  root = Node();

  if (document.size() > MaxDocumentSize) {
    error = "it is too large";
    return false;
  }

  const std::string encoding = declaredEncoding(document);
  latin1 = encoding == "iso-8859-1" || encoding == "latin1";

  if (!latin1 && !encoding.empty() && encoding != "utf-8") {
    error = "its encoding " + encoding + " is not supported";
    return false;
  }

  if ((!latin1 && !util::isUTF8(document)) || hasControlCharacters(document)) {
    error = "it has bytes that are no text";
    return false;
  }

  // Everything below, the edits too, is UTF-8; write() converts back.
  if (latin1)
    document = convertFromLatin1(document);

  // The declarations first: the scanner needs the entities from the start.
  xml::Settings settings;
  xml::Scanner prolog(document.data(), document.size(), settings);
  xml::Token token;

  while (prolog.next(token) && token.kind != xml::Token::START_TAG &&
         token.kind != xml::Token::END) {
    if (token.kind == xml::Token::DOCTYPE &&
        !readEntities(std::string(token.data, token.size), settings.entities,
                      error))
      return false;
  }

  // The scanner expands the entities of a value at once, so the sum of all
  // of them is bounded before that.
  size_t expanded = 0;

  for (const auto &entity : settings.entities) {
    const std::string reference = "&" + entity.first + ";";

    for (size_t at = document.find(reference); at != std::string::npos;
         at = document.find(reference, at + reference.size())) {
      expanded += entity.second.size();

      if (expanded > MaxTextSize) {
        error = "it has too much text";
        return false;
      }
    }
  }

  if (!readTree(settings, error))
    return false;

  if (root.name != "installer-gui-script" && root.name != "installer-script") {
    error = "it is not a distribution";
    return false;
  }

  return true;
}

std::vector<const SuppliedDistribution::Node *>
SuppliedDistribution::getChoices(const std::string &id) const {
  std::vector<const Node *> choices;

  for (const Node &node : root.children) {
    const std::string *value = node.find("id");

    if (node.name == "choice" && value && *value == id)
      choices.push_back(&node);
  }

  return choices;
}

std::vector<std::string>
SuppliedDistribution::getPackageIds(const std::string &ui) const {
  std::vector<std::string> ids;
  std::set<std::string> seen;
  std::vector<const Node *> lines;

  for (const Node &outline : root.children) {
    const std::string *value = outline.find("ui");

    if (outline.name == "choices-outline" &&
        (ui.empty() ? value == nullptr : value && *value == ui))
      lines.push_back(&outline);
  }

  // Depth first, in the order of the document.
  std::vector<const Node *> pending(lines.rbegin(), lines.rend());

  while (!pending.empty()) {
    const Node &node = *pending.back();
    pending.pop_back();

    for (size_t i = node.children.size(); i-- > 0;) {
      if (node.children[i].name == "line")
        pending.push_back(&node.children[i]);
    }

    const std::string *choice = node.find("choice");

    if (node.name != "line" || !choice)
      continue;

    for (const Node *definition : getChoices(*choice)) {
      for (const Node &child : definition->children) {
        const std::string *id = child.find("id");

        if (child.name == "pkg-ref" && id && seen.insert(*id).second)
          ids.push_back(*id);
      }
    }
  }

  return ids;
}

std::vector<const SuppliedDistribution::Node *>
SuppliedDistribution::getReferences(const std::string &id,
                                    bool inChoices) const {
  std::vector<const Node *> references;
  const auto matches = [&id](const Node &node) {
    const std::string *value = node.find("id");
    return node.name == "pkg-ref" && value && *value == id;
  };

  for (const Node &node : root.children) {
    if (matches(node))
      references.push_back(&node);

    if (!inChoices || node.name != "choice")
      continue;

    for (const Node &child : node.children) {
      if (matches(child))
        references.push_back(&child);
    }
  }

  return references;
}

bool SuppliedDistribution::getUrl(const std::string &id,
                                  std::string &url) const {
  const std::vector<const Node *> references = getReferences(id, true);

  for (size_t i = references.size(); i-- > 0;) {
    if (references[i]->hasText) {
      url = references[i]->content;
      return true;
    }
  }

  return false;
}

std::vector<std::string> SuppliedDistribution::getResourceFiles() const {
  std::vector<std::string> files;

  for (const Node &node : root.children) {
    const std::string *file = node.find("file");

    if (isResourceElement(node.name) && file)
      files.push_back(*file);
  }

  return files;
}

void SuppliedDistribution::setResourceFile(size_t index,
                                           const std::string &file) {
  for (const Node &node : root.children) {
    const std::string *value = node.find("file");

    if (!isResourceElement(node.name) || !value || index-- > 0)
      continue;

    if (*value != file)
      setAttribute(node, "file", file);

    return;
  }
}

void SuppliedDistribution::replace(size_t begin, size_t end,
                                   const std::string &text) {
  edits.push_back({begin, end, text});
}

void SuppliedDistribution::setAttribute(const Node &node,
                                        const std::string &name,
                                        const std::string &value) {
  for (size_t i = 0; i < node.attributes.size(); ++i) {
    if (node.attributes[i].first != name)
      continue;

    const xml::Span &span = node.values[i];
    replace(span.begin, span.end, encode(value, document[span.begin - 1]));
    return;
  }

  // Behind the last attribute, or the name.
  const size_t position = node.values.empty()
                              ? node.start.begin + 1 + node.name.size()
                              : node.values.back().end + 1;
  replace(position, position, " " + name + "=\"" + encode(value, '"') + "\"");
}

std::string SuppliedDistribution::indentOf(size_t offset) const {
  size_t start = offset;

  while (start > 0 && (document[start - 1] == ' ' ||
                       document[start - 1] == '\t'))
    --start;

  return start == 0 || document[start - 1] == '\n'
             ? document.substr(start, offset - start)
             : std::string();
}

std::string SuppliedDistribution::serialize(const xml::Element &element,
                                            const std::string &indent) const {
  xml::WriteSettings layout;
  layout.indent = "    ";
  layout.declaration = false;
  std::string written, error;

  // The values are checked UTF-8 and the names are fixed.
  if (!xml::write(element, layout, written, error))
    return std::string();

  written.pop_back();
  std::string result;

  for (size_t start = 0; start <= written.size();) {
    size_t end = written.find('\n', start);

    if (end == std::string::npos)
      end = written.size();

    result += (result.empty() ? "" : "\n" + indent) +
              written.substr(start, end - start);
    start = end + 1;
  }

  return result;
}

void SuppliedDistribution::appendChild(const Node &parent,
                                       const xml::Element &element) {
  const std::string outer = indentOf(parent.start.begin);
  const std::string inner = parent.children.empty()
                                ? outer + "    "
                                : indentOf(parent.children.back().start.begin);
  const std::string child = inner + serialize(element, inner);

  if (parent.empty) {
    // "<name .../>" gets an end tag.
    replace(parent.start.end - 2, parent.start.end,
            ">\n" + child + "\n" + outer + "</" + parent.name + ">");
    return;
  }

  // Before the line of the end tag, if it has one of its own.
  const size_t position = parent.endTag.begin - indentOf(parent.endTag.begin)
                                                    .size();
  const bool ownLine = position > 0 && document[position - 1] == '\n';
  replace(position, position, (ownLine ? "" : "\n") + child + "\n");
}

bool SuppliedDistribution::setPackage(const std::string &id,
                                      const DistributionPackage &package,
                                      std::string &error) {
  std::string url;

  if (!getUrl(id, url)) {
    error = "no URL for pkg-ref \"" + id + "\"";
    return false;
  }

  const std::vector<const Node *> outside = getReferences(id, false);
  const Node *located = nullptr;

  for (const Node *reference : getReferences(id, true)) {
    const std::string *named = reference->find("packageIdentifier");

    if (named && *named != package.identifier) {
      error = "package " + package.file + " has identifier \"" +
              package.identifier +
              "\" but distribution pkg-ref has packageIdentifier=\"" + *named +
              "\"";
      return false;
    }
  }

  for (const Node *reference : outside) {
    if (reference->hasText)
      located = reference;
  }

  std::vector<std::pair<std::string, std::string> > values;

  if (package.version != "0")
    values.push_back({"version", package.version});

  if (package.identifier != id)
    values.push_back({"packageIdentifier", package.identifier});

  values.push_back({"installKBytes", std::to_string(package.installKBytes)});
  values.push_back({"updateKBytes", "0"});

  const std::string member = "#" + encodeReference(package.file);
  const xml::Element bundles = makeBundleVersion(package.bundles);

  if (!located) {
    // The URL stays in its choice; two elements say the rest.
    xml::Element description;
    description.name = "pkg-ref";
    description.attributes.push_back({"id", id});
    description.attributes.insert(description.attributes.end(),
                                  values.begin(), values.end());
    description.children.push_back(bundles);
    appendChild(root, description);
    xml::Element reference;
    reference.name = "pkg-ref";
    reference.attributes.push_back({"id", id});
    reference.text = member;
    appendChild(root, reference);
    return true;
  }

  replace(located->start.end, located->endTag.begin, encode(member, '\0'));

  // The values go on the last pkg-ref, the bundles into the last one without
  // text.
  const Node &last = *outside.back();
  const Node *described = nullptr;

  for (const Node *reference : outside) {
    if (!reference->hasText)
      described = reference;
  }

  for (const auto &value : values)
    setAttribute(last, value.first, value.second);

  if (!described) {
    xml::Element reference;
    reference.name = "pkg-ref";
    reference.attributes.push_back({"id", id});
    reference.children.push_back(bundles);
    appendChild(root, reference);
    return true;
  }

  for (const Node &child : described->children) {
    if (child.name != "bundle-version")
      continue;

    replace(child.start.begin, child.empty ? child.start.end : child.endTag.end,
            serialize(bundles, indentOf(child.start.begin)));
    return true;
  }

  appendChild(*described, bundles);
  return true;
}

void SuppliedDistribution::addProduct(const std::string &id,
                                      const std::string &version) {
  xml::Element product;
  product.name = "product";

  if (!id.empty())
    product.attributes.push_back({"id", id});

  if (!version.empty())
    product.attributes.push_back({"version", version});

  appendChild(root, product);
}

bool SuppliedDistribution::write(std::string &text,
                                 std::string &error) const {
  std::vector<Edit> ordered = edits;

  if (!root.find("minSpecVersion")) {
    const size_t position = root.values.empty()
                                ? root.start.begin + 1 + root.name.size()
                                : root.values.back().end + 1;
    ordered.push_back({position, position, " minSpecVersion=\"1\""});
  }

  // Insertions at one place keep their order and come before a replacement
  // that starts there.
  std::stable_sort(ordered.begin(), ordered.end(),
                   [](const Edit &a, const Edit &b) {
                     return a.begin != b.begin ? a.begin < b.begin
                                               : a.end < b.end;
                   });

  std::string result;
  size_t position = 0;

  for (const Edit &edit : ordered) {
    if (edit.begin < position) {
      error = "two changes of the distribution overlap";
      return false;
    }

    result.append(document, position, edit.begin - position);
    result += edit.text;
    position = edit.end;
  }

  result.append(document, position, std::string::npos);

  if (latin1)
    result = convertToLatin1(result);

  SuppliedDistribution check;

  if (!check.read(result, error))
    return false;

  text = std::move(result);
  return true;
}

} // namespace package
