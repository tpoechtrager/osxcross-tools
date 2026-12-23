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

#include "common/base/util/regex.h"

#include <cstring>
#include <memory>

namespace util {

namespace {

constexpr size_t MaxDepth = 512;
constexpr unsigned MaxRepeat = 255;

// The names of POSIX for "[.name.]" and "[=name=]", as macOS has them.
struct CollatingName {
  const char *name;
  uint8_t value;
};

const CollatingName CollatingNames[] = {
    {"NUL", 0},
    {"SOH", 1},
    {"STX", 2},
    {"ETX", 3},
    {"EOT", 4},
    {"ENQ", 5},
    {"ACK", 6},
    {"alert", 7},
    {"BEL", 7},
    {"backspace", 8},
    {"BS", 8},
    {"tab", 9},
    {"HT", 9},
    {"newline", 10},
    {"LF", 10},
    {"vertical-tab", 11},
    {"VT", 11},
    {"form-feed", 12},
    {"FF", 12},
    {"carriage-return", 13},
    {"CR", 13},
    {"SO", 14},
    {"SI", 15},
    {"DLE", 16},
    {"DC1", 17},
    {"DC2", 18},
    {"DC3", 19},
    {"DC4", 20},
    {"NAK", 21},
    {"SYN", 22},
    {"ETB", 23},
    {"CAN", 24},
    {"EM", 25},
    {"SUB", 26},
    {"ESC", 27},
    {"IS4", 28},
    {"FS", 28},
    {"IS3", 29},
    {"GS", 29},
    {"IS2", 30},
    {"RS", 30},
    {"IS1", 31},
    {"US", 31},
    {"space", ' '},
    {"exclamation-mark", '!'},
    {"quotation-mark", '"'},
    {"number-sign", '#'},
    {"dollar-sign", '$'},
    {"percent-sign", '%'},
    {"ampersand", '&'},
    {"apostrophe", '\''},
    {"left-parenthesis", '('},
    {"right-parenthesis", ')'},
    {"asterisk", '*'},
    {"plus-sign", '+'},
    {"comma", ','},
    {"hyphen", '-'},
    {"hyphen-minus", '-'},
    {"period", '.'},
    {"full-stop", '.'},
    {"slash", '/'},
    {"solidus", '/'},
    {"zero", '0'},
    {"one", '1'},
    {"two", '2'},
    {"three", '3'},
    {"four", '4'},
    {"five", '5'},
    {"six", '6'},
    {"seven", '7'},
    {"eight", '8'},
    {"nine", '9'},
    {"colon", ':'},
    {"semicolon", ';'},
    {"less-than-sign", '<'},
    {"equals-sign", '='},
    {"greater-than-sign", '>'},
    {"question-mark", '?'},
    {"commercial-at", '@'},
    {"left-square-bracket", '['},
    {"backslash", '\\'},
    {"reverse-solidus", '\\'},
    {"right-square-bracket", ']'},
    {"circumflex", '^'},
    {"circumflex-accent", '^'},
    {"underscore", '_'},
    {"low-line", '_'},
    {"grave-accent", '`'},
    {"left-brace", '{'},
    {"left-curly-bracket", '{'},
    {"vertical-line", '|'},
    {"right-brace", '}'},
    {"right-curly-bracket", '}'},
    {"tilde", '~'},
    {"DEL", 127},
};

bool isWordByte(unsigned char c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
         (c >= 'A' && c <= 'Z') || c == '_';
}

bool isAlpha(unsigned char c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; }
bool isDigit(unsigned char c) { return c >= '0' && c <= '9'; }
bool isAlnum(unsigned char c) { return isAlpha(c) || isDigit(c); }
bool isUpper(unsigned char c) { return c >= 'A' && c <= 'Z'; }
bool isLower(unsigned char c) { return c >= 'a' && c <= 'z'; }
bool isSpace(unsigned char c) { return c == ' ' || (c >= 9 && c <= 13); }
bool isBlank(unsigned char c) { return c == ' ' || c == '\t'; }
bool isGraph(unsigned char c) { return c > ' ' && c < 127; }
bool isPunct(unsigned char c) { return isGraph(c) && !isAlnum(c); }
bool isPrint(unsigned char c) { return c >= ' ' && c < 127; }
bool isCntrl(unsigned char c) { return c < ' ' || c == 127; }
bool isXdigit(unsigned char c) {
  return isDigit(c) || ((c | 32) >= 'a' && (c | 32) <= 'f');
}

// The classes of "[:name:]" in the C locale. False for an unknown name.
bool addClass(const std::string &name, std::bitset<256> &set) {
  struct Class {
    const char *name;
    bool (*test)(unsigned char);
  };

  static const Class Classes[] = {
      {"alpha", isAlpha},   {"digit", isDigit}, {"alnum", isAlnum},
      {"upper", isUpper},   {"lower", isLower}, {"space", isSpace},
      {"blank", isBlank},   {"punct", isPunct}, {"print", isPrint},
      {"graph", isGraph},   {"cntrl", isCntrl}, {"xdigit", isXdigit},
  };

  for (const Class &item : Classes) {
    if (name != item.name)
      continue;

    for (int c = 0; c < 128; ++c) {
      if (item.test(static_cast<unsigned char>(c)))
        set.set(static_cast<size_t>(c));
    }

    return true;
  }

  return false;
}

// The syntax tree of a pattern.
struct Node {
  enum Kind {
    EMPTY,
    CHAR,
    ANY,
    SET,
    LINE_START,
    LINE_END,
    WORD_START,
    WORD_END,
    CAT,
    ALT,
    REPEAT
  };

  explicit Node(Kind k) : kind(k), value(0), min(0), max(0) {}

  Kind kind;
  uint32_t value; // the byte or the index of the set
  unsigned min;   // of a REPEAT
  int max;        // of a REPEAT, -1 for no limit
  std::vector<std::unique_ptr<Node>> children;
};

typedef std::unique_ptr<Node> NodePtr;

bool canBeEmpty(const Node &node) {
  switch (node.kind) {
  case Node::CHAR:
  case Node::ANY:
  case Node::SET:
    return false;
  case Node::CAT:
    for (const NodePtr &child : node.children) {
      if (!canBeEmpty(*child))
        return false;
    }

    return true;
  case Node::ALT:
    for (const NodePtr &child : node.children) {
      if (canBeEmpty(*child))
        return true;
    }

    return false;
  case Node::REPEAT:
    return node.min == 0 || canBeEmpty(*node.children[0]);
  default:
    return true;
  }
}

bool hasAssertion(const Node &node) {
  switch (node.kind) {
  case Node::LINE_START:
  case Node::LINE_END:
  case Node::WORD_START:
  case Node::WORD_END:
    return true;
  case Node::CAT:
  case Node::ALT:
  case Node::REPEAT:
    for (const NodePtr &child : node.children) {
      if (hasAssertion(*child))
        return true;
    }

    return false;
  default:
    return false;
  }
}

class Parser {
public:
  Parser(const std::string &text, std::vector<std::bitset<256>> &sets)
      : pattern(text), pos(0), sets(sets) {}

  NodePtr parse() {
    NodePtr root = parseAlternatives(0);

    if (!root || pos != pattern.size())
      return nullptr;

    return root;
  }

private:
  const std::string &pattern;
  size_t pos;
  std::vector<std::bitset<256>> &sets;

  bool atEnd() const { return pos >= pattern.size(); }

  // The text up to 'depth' groups; ends at the ")" of a group.
  NodePtr parseAlternatives(size_t depth) {
    if (depth > MaxDepth)
      return nullptr;

    NodePtr alt(new Node(Node::ALT));

    for (;;) {
      NodePtr branch = parseBranch(depth);

      if (!branch)
        return nullptr;

      alt->children.push_back(std::move(branch));

      if (atEnd() || pattern[pos] != '|')
        break;

      ++pos;
    }

    // An empty alternative is an error, but "()" is a group.
    for (const NodePtr &child : alt->children) {
      if (child->kind == Node::EMPTY &&
          (alt->children.size() > 1 || depth == 0))
        return nullptr;
    }

    if (alt->children.size() == 1)
      return std::move(alt->children[0]);

    return alt;
  }

  NodePtr parseBranch(size_t depth) {
    NodePtr cat(new Node(Node::CAT));

    while (!atEnd() && pattern[pos] != '|' &&
           !(pattern[pos] == ')' && depth > 0)) {
      bool repeatable = true;
      NodePtr atom = parseAtom(depth, repeatable);

      if (!atom)
        return nullptr;

      if (!parseRepeat(atom, repeatable))
        return nullptr;

      cat->children.push_back(std::move(atom));
    }

    if (cat->children.empty())
      return NodePtr(new Node(Node::EMPTY));

    if (cat->children.size() == 1)
      return std::move(cat->children[0]);

    return cat;
  }

  NodePtr makeSet(const std::bitset<256> &set) {
    NodePtr node(new Node(Node::SET));
    node->value = static_cast<uint32_t>(sets.size());
    sets.push_back(set);
    return node;
  }

  NodePtr makeChar(unsigned char c) {
    NodePtr node(new Node(Node::CHAR));
    node->value = c;
    return node;
  }

  bool startsWith(const char *text) const {
    return pattern.compare(pos, strlen(text), text) == 0;
  }

  // "{" followed by a digit starts a repetition.
  bool atInterval() const {
    return pattern[pos] == '{' && pos + 1 < pattern.size() &&
           pattern[pos + 1] >= '0' && pattern[pos + 1] <= '9';
  }

  NodePtr parseAtom(size_t depth, bool &repeatable) {
    const char c = pattern[pos];

    if (c == '*' || c == '+' || c == '?' || atInterval())
      return nullptr;

    if (c == '(') {
      ++pos;
      NodePtr inner = parseAlternatives(depth + 1);

      if (!inner || atEnd() || pattern[pos] != ')')
        return nullptr;

      ++pos;

      // "()" is a group that matches the empty text, not an empty branch.
      if (inner->kind == Node::EMPTY)
        return NodePtr(new Node(Node::CAT));

      return inner;
    }

    if (c == '[')
      return parseBracket(repeatable);

    ++pos;

    if (c == '.')
      return NodePtr(new Node(Node::ANY));

    if (c == '^' || c == '$') {
      repeatable = false;
      return NodePtr(new Node(c == '^' ? Node::LINE_START : Node::LINE_END));
    }

    if (c == '\\') {
      if (atEnd())
        return nullptr;

      return makeChar(static_cast<unsigned char>(pattern[pos++]));
    }

    return makeChar(static_cast<unsigned char>(c));
  }

  // The number of a repetition; false if it is above 255.
  bool parseNumber(unsigned &value) {
    value = 0;
    bool valid = true;

    while (!atEnd() && pattern[pos] >= '0' && pattern[pos] <= '9') {
      value = value * 10 + static_cast<unsigned>(pattern[pos++] - '0');

      if (value > MaxRepeat) {
        valid = false;
        value = MaxRepeat + 1;
      }
    }

    return valid;
  }

  // "*", "+", "?" or "{n,m}" after an atom; at most one.
  bool parseRepeat(NodePtr &atom, bool repeatable) {
    if (atEnd())
      return true;

    unsigned min = 0;
    int max = -1;
    const char c = pattern[pos];

    if (c == '*' || c == '+' || c == '?') {
      ++pos;
      min = c == '+' ? 1 : 0;
      max = c == '?' ? 1 : -1;
    } else if (atInterval()) {
      ++pos;
      unsigned number = 0;
      bool valid = parseNumber(number);
      min = number;
      max = static_cast<int>(number);

      if (!atEnd() && pattern[pos] == ',') {
        ++pos;
        max = -1;

        if (!atEnd() && pattern[pos] >= '0' && pattern[pos] <= '9') {
          valid = parseNumber(number) && valid;
          max = static_cast<int>(number);
        }
      }

      if (atEnd() || pattern[pos] != '}' || !valid ||
          (max >= 0 && static_cast<int>(min) > max))
        return false;

      ++pos;
    } else {
      return true;
    }

    if (!repeatable)
      return false;

    // "*", "?" and "{0,}" of a group that can be empty and has an
    // assertion need one match of the group on macOS, as if they were "+".
    // "{0,2}" does not. Measured on macOS 26.
    if (min == 0 && (max < 0 || max == 1) && canBeEmpty(*atom) &&
        hasAssertion(*atom))
      min = 1;

    NodePtr repeat(new Node(Node::REPEAT));
    repeat->min = min;
    repeat->max = max;
    repeat->children.push_back(std::move(atom));
    atom = std::move(repeat);

    // A second repetition is an error.
    return atEnd() || !(pattern[pos] == '*' || pattern[pos] == '+' ||
                        pattern[pos] == '?' || atInterval());
  }

  // One character of a bracket expression, or "[.x.]" or "[=x=]" for one
  // by its name. 'isClass' is set for "[:name:]", which is added to 'set'.
  // 'noRange' is set for classes and for "[=x=]", which cannot start or end
  // a range.
  bool parseBracketElement(std::bitset<256> &set, unsigned char &value,
                           bool &isClass, bool &noRange) {
    isClass = false;
    noRange = false;
    const char c = pattern[pos];

    if (c != '[' || pos + 1 >= pattern.size() ||
        !pattern[pos + 1] || !strchr(":.=", pattern[pos + 1])) {
      value = static_cast<unsigned char>(c);
      ++pos;
      return true;
    }

    const char kind = pattern[pos + 1];
    const size_t end = pattern.find(std::string(1, kind) + "]", pos + 2);

    if (end == std::string::npos)
      return false;

    const std::string name = pattern.substr(pos + 2, end - pos - 2);
    pos = end + 2;

    if (kind == ':') {
      isClass = true;
      noRange = true;
      return addClass(name, set);
    }

    noRange = kind == '=';

    if (name.size() == 1) {
      value = static_cast<unsigned char>(name[0]);
      return true;
    }

    for (const CollatingName &item : CollatingNames) {
      if (name == item.name) {
        value = item.value;
        return true;
      }
    }

    return false;
  }

  // The bracket expression at pos, or "[[:<:]]" and "[[:>:]]".
  NodePtr parseBracket(bool &repeatable) {
    if (startsWith("[[:<:]]") || startsWith("[[:>:]]")) {
      repeatable = false;
      const bool start = pattern[pos + 3] == '<';
      pos += 7;
      return NodePtr(new Node(start ? Node::WORD_START : Node::WORD_END));
    }

    ++pos;
    std::bitset<256> set;
    bool negate = false;

    if (!atEnd() && pattern[pos] == '^') {
      negate = true;
      ++pos;
    }

    bool first = true;

    for (;; first = false) {
      if (atEnd())
        return nullptr;

      if (pattern[pos] == ']' && !first)
        break;

      unsigned char low = 0;
      bool isClass = false;
      bool noRange = false;

      if (!parseBracketElement(set, low, isClass, noRange))
        return nullptr;

      const bool range = !atEnd() && pattern[pos] == '-' &&
                         pos + 1 < pattern.size() && pattern[pos + 1] != ']';

      if (noRange && range)
        return nullptr;

      if (isClass)
        continue;

      if (!range) {
        set.set(low);
        continue;
      }

      ++pos;
      unsigned char high = 0;
      bool endIsClass = false;
      bool endNoRange = false;
      std::bitset<256> ignored;

      if (!parseBracketElement(ignored, high, endIsClass, endNoRange) ||
          endNoRange || high < low)
        return nullptr;

      for (unsigned c = low; c <= high; ++c)
        set.set(c);

      // "[a-c-e]" is an error, "[a-c-]" is not.
      if (!atEnd() && pattern[pos] == '-' && pos + 1 < pattern.size() &&
          pattern[pos + 1] != ']')
        return nullptr;
    }

    ++pos;

    if (negate)
      set.flip();

    return makeSet(set);
  }
};

// Writes the steps of a syntax tree; false if they need more than 'budget'.
class Generator {
public:
  Generator(std::vector<RegexStep> &steps, size_t &budget)
      : program(steps), budget(budget) {}

  bool generate(const Node &node) {
    // An empty group has no steps, but copies of it take time, too.
    if (!spend())
      return false;

    switch (node.kind) {
    case Node::EMPTY:
      return true;
    case Node::CHAR:
      return emit(REGEX_CHAR, node.value);
    case Node::ANY:
      return emit(REGEX_ANY);
    case Node::SET:
      return emit(REGEX_SET, node.value);
    case Node::LINE_START:
      return emit(REGEX_LINE_START);
    case Node::LINE_END:
      return emit(REGEX_LINE_END);
    case Node::WORD_START:
      return emit(REGEX_WORD_START);
    case Node::WORD_END:
      return emit(REGEX_WORD_END);
    case Node::CAT:
      for (const NodePtr &child : node.children) {
        if (!generate(*child))
          return false;
      }

      return true;
    case Node::ALT:
      return generateAlternatives(node);
    case Node::REPEAT:
      return generateRepeat(node);
    }

    return false;
  }

private:
  std::vector<RegexStep> &program;
  size_t &budget;

  bool spend() {
    if (budget == 0)
      return false;

    --budget;
    return true;
  }

  bool emit(RegexOp op, uint32_t x = 0, uint32_t y = 0) {
    if (!spend())
      return false;

    RegexStep step;
    step.op = op;
    step.x = x;
    step.y = y;
    program.push_back(step);
    return true;
  }

  uint32_t here() const { return static_cast<uint32_t>(program.size()); }

  // Each alternative but the last starts with a split.
  bool generateAlternatives(const Node &node) {
    std::vector<size_t> jumps;

    for (size_t i = 0; i < node.children.size(); ++i) {
      const bool last = i + 1 == node.children.size();
      size_t split = 0;

      if (!last) {
        split = program.size();

        if (!emit(REGEX_SPLIT, here() + 1))
          return false;
      }

      if (!generate(*node.children[i]))
        return false;

      if (!last) {
        jumps.push_back(program.size());

        if (!emit(REGEX_JUMP))
          return false;

        program[split].y = here();
      }
    }

    for (size_t jump : jumps)
      program[jump].x = here();

    return true;
  }

  bool generateRepeat(const Node &node) {
    const Node &child = *node.children[0];

    for (unsigned i = 0; i < node.min; ++i) {
      if (!generate(child))
        return false;
    }

    if (node.max < 0) {
      // L: split body, end; body; jump L
      const uint32_t loop = here();

      if (!emit(REGEX_SPLIT, loop + 1))
        return false;

      if (!generate(child) || !emit(REGEX_JUMP, loop))
        return false;

      program[loop].y = here();
      return true;
    }

    // Each optional copy starts with a split that can skip all the rest.
    std::vector<size_t> splits;

    for (int i = static_cast<int>(node.min); i < node.max; ++i) {
      splits.push_back(program.size());

      if (!emit(REGEX_SPLIT, here() + 1) || !generate(child))
        return false;
    }

    for (size_t split : splits)
      program[split].y = here();

    return true;
  }
};

} // unnamed namespace

bool Regex::compile(const std::string &pattern) {
  size_t budget = DefaultBudget;
  return compile(pattern, budget);
}

bool Regex::compile(const std::string &pattern, size_t &budget) {
  program.clear();
  sets.clear();
  Parser parser(pattern, sets);
  const NodePtr root = parser.parse();

  if (!root)
    return false;

  Generator generator(program, budget);

  if (!generator.generate(*root)) {
    program.clear();
    return false;
  }

  RegexStep match;
  match.op = REGEX_MATCH;
  match.x = 0;
  match.y = 0;
  program.push_back(match);
  return true;
}

bool Regex::search(const std::string &text) const {
  const size_t size = text.size();
  const unsigned char *bytes =
      reinterpret_cast<const unsigned char *>(text.data());
  const size_t count = program.size();
  std::vector<uint32_t> marks(count, 0);
  std::vector<uint32_t> current, next, stack;
  uint32_t generation = 0;

  // Adds the steps that can be reached from 'start' without reading a byte
  // at 'at' to 'list'. True if one of them is the end of the pattern.
  auto follow = [&](std::vector<uint32_t> &list, uint32_t start,
                    size_t at) -> bool {
    stack.push_back(start);

    while (!stack.empty()) {
      const uint32_t index = stack.back();
      stack.pop_back();

      if (marks[index] == generation)
        continue;

      marks[index] = generation;
      const RegexStep &step = program[index];

      switch (step.op) {
      case REGEX_JUMP:
        stack.push_back(step.x);
        break;
      case REGEX_SPLIT:
        stack.push_back(step.x);
        stack.push_back(step.y);
        break;
      case REGEX_LINE_START:
        if (at == 0)
          stack.push_back(index + 1);
        break;
      case REGEX_LINE_END:
        if (at == size)
          stack.push_back(index + 1);
        break;
      case REGEX_WORD_START:
        if (at < size && isWordByte(bytes[at]) &&
            (at == 0 || !isWordByte(bytes[at - 1])))
          stack.push_back(index + 1);
        break;
      case REGEX_WORD_END:
        if (at > 0 && isWordByte(bytes[at - 1]) &&
            (at == size || !isWordByte(bytes[at])))
          stack.push_back(index + 1);
        break;
      case REGEX_MATCH:
        stack.clear();
        return true;
      default:
        list.push_back(index);
      }
    }

    return false;
  };

  generation = 1;

  if (follow(current, 0, 0))
    return true;

  for (size_t at = 0; at < size; ++at) {
    ++generation;
    next.clear();

    for (uint32_t index : current) {
      const RegexStep &step = program[index];
      bool matched = false;

      switch (step.op) {
      case REGEX_CHAR:
        matched = bytes[at] == step.x;
        break;
      case REGEX_ANY:
        matched = true;
        break;
      case REGEX_SET:
        matched = sets[step.x].test(bytes[at]);
        break;
      default:
        break;
      }

      if (matched && follow(next, index + 1, at + 1))
        return true;
    }

    // A match may also start at the next byte.
    if (follow(next, 0, at + 1))
      return true;

    current.swap(next);
  }

  return false;
}

} // namespace util
