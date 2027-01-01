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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

// NSTextField and NSTextFieldCell.

#include "appkit/elements.h"

#include <string>

#include "appkit/button-cells.h"
#include "appkit/colors.h"
#include "appkit/controls.h"
#include "appkit/fonts.h"
#include "appkit/formatters.h"
#include "nib/localized-text.h"

namespace appkit {

// Whether a text field is one that shows text only, without a border and not
// to be edited. The cell reads the attributes.
bool isLabel(const document::Node &field) {
  const document::Node *cell =
      document::findChild(field, "textFieldCell", "cell");
  if (!cell)
    return true;
  const std::string *editable = document::findValue(*cell, "editable");
  return !(editable && *editable == "YES") &&
         !document::findValue(*cell, "borderStyle");
}

namespace {

// Bits of NSCellFlags.
const uint32_t Selectable = 0x1;
const uint32_t Scrollable = 0x100000;
const uint32_t SelectableText = 0x200000;
const uint32_t Bezeled = 0x400000;
const uint32_t Bordered = 0x800000;
const uint32_t Editable = 0x10000000;
// Bits of NSCellFlags2.
const uint32_t SingleLine = 0x40;
const uint32_t TruncatesLastLine = 0x100;
const uint32_t NoUndo = 0x1000;
const uint32_t RichText = 0x40000000; // attributes can be edited
// Bit of NSCellFlags of the buttons of a search field.
const int64_t DisabledButton = 0x20000000;
const int64_t DetachedButtonFlags2 = 0x2000000;
const uint32_t ActsOnEndEditing = 0x400000;
// The formatter does not take the title.
const uint32_t RefusedTitle = 0x80000000;

// Up to this version of Xcode, an editable text field with a background that
// says "textColor" has the color of the text of controls.
const int64_t LastControlTextVersion = 14200;
const int64_t FirstTextColorVersion = 14300;

const target::Version DetachedSearchButtons(15, 0);

const target::Version TokenBitOnlyRich(15, 0);

// Below this macOS the cell of a round text field does not say that it draws
// its background.
const target::Version RoundDrawsBackground(15, 0);

// From this macOS on, the cell of a field that is editable and not selectable
// has no bit for being selectable.
const target::Version EditableNotSelectable(15, 0);

// Null without the element, for which Apple's ibtool writes no color of the
// background and that of controls for the text.
resources::Object *readTextColor(document::Reader &reader, bool editable,
                                 nib::Builder &builder) {
  const document::Node *node = reader.child("color", "textColor");
  if (!node)
    return makeSystemColor(reader, "controlColor", builder);
  document::Reader color(*node, builder.getPass().problems);
  const document::Head &head = builder.getPass().head;
  const document::Node *background = reader.child("color", "backgroundColor");
  // Only a color of a catalog has a name; a name of another one stays unread
  // and is refused.
  if (!editable || !background || color.text("colorSpace", "") != "catalog" ||
      color.text("name", "") != "textColor" ||
      head.toolsVersion >= FirstTextColorVersion)
    return readColor(reader, "textColor", builder);
  // Measured with this background.
  document::Reader own(*background, builder.getPass().problems);
  if (!head.hasToolsVersion || head.isNewerThan(LastControlTextVersion) ||
      own.text("colorSpace", "") != "catalog" ||
      own.text("name", "") != "textBackgroundColor")
    reader.refuseElement("with this color and version of Xcode is not "
                         "supported");
  color.expect("colorSpace", "catalog");
  color.expect("catalog", "System");
  return makeSystemColor(color, "controlTextColor", builder);
}

// Whether the editor has set the character picker, which versions of Xcode
// around 9 did on their own. The field has the attribute, its cell the key.
bool hasCharacterPicker(document::Reader &field, nib::Builder &builder) {
  const bool has = field.has("allowsCharacterPickerTouchBarItem");
  if (field.flag("allowsCharacterPickerTouchBarItem", false))
    return true;
  if (has)
    field.refuseElement("that turns the character picker off is not supported");
  const document::Head &head = builder.getPass().head;
  const int64_t tools = head.toolsVersion;
  // Where the two ranges begin and end is only known to these versions.
  if (!head.hasToolsVersion || (head.isNewerThan(11700) && tools < 11761) ||
      (head.isNewerThan(12100) && tools < 12117))
    field.refuseElement("of this version of Xcode is not supported");
  return tools >= 11761 && tools <= 12100;
}

// The input sources of a secure field, which Apple's ibtool sets to the Roman
// ones whatever the document lists, and leaves out without bullets.
void fillInputLocales(document::Reader &cell, resources::Object &object,
                      nib::Builder &builder) {
  const char *const roman = "NSAllRomanInputSourcesLocaleIdentifier";
  if (const document::Node *list =
          cell.child("allowedInputSourceLocales", "")) {
    document::Problems &problems = builder.getPass().problems;
    document::Reader locales(*list, problems);
    for (const document::Node *child : list->getChildren()) {
      if (child->getName() != "string")
        continue;
      document::Reader locale(*child, problems);
      if (locale.content() != roman)
        locale.refuseElement("of this input source is not supported");
    }
  }
  // In a storyboard, also without bullets.
  if (!cell.flag("echosBullets", true) && !builder.getPass().head.storyboard)
    return;
  resources::Graph &graph = builder.getGraph();
  resources::Object *locales = graph.list("NSArray");
  locales->append(graph.text("NSString", roman));
  object.setObject("NSAllowedInputLocales", locales);
}

// The list of a combo box.
void fillComboBoxItems(document::Reader &cell, resources::Object &object,
                       int height, nib::Builder &builder) {
  const document::Node &node = cell.getNode();
  resources::Graph &graph = builder.getGraph();
  // Apple's ibtool leaves 0 out and writes another number for a negative one.
  const int64_t visible = cell.integer("numberOfVisibleItems", 0);
  if (visible < 0 || visible > 1000)
    cell.refuse("numberOfVisibleItems");
  else if (visible)
    object.setInteger("NSVisibleItemCount", visible);
  object.setBoolean("NSHasVerticalScroller", true);
  if (cell.flag("completes", true))
    object.setBoolean("NSCompletes", true);
  if (const document::Node *values = cell.child("objectValues", "")) {
    document::Problems &problems = builder.getPass().problems;
    document::Reader list(*values, problems);
    resources::Object *items = graph.list("NSMutableArray");
    size_t count = 0;
    for (const document::Node *child : values->getChildren()) {
      if (child->getName() != "string")
        continue;
      document::Reader string(*child, problems);
      const std::string text = string.content();
      if (text.empty())
        string.refuseElement("without a text is not supported");
      const std::string key =
          "ibShadowedObjectValues[" + std::to_string(count++) + "]";
      items->append(nib::makeLocalizedText(builder, node, key.c_str(), text));
    }
    if (count)
      object.setObject("NSPopUpListData", items);
  }
  if (!height)
    cell.refuseElement("of a combo box with this font is not supported");
  object.setNumber("NSComboBoxItemHeight", height);
  object.setNumber("NSComboBoxIntercellSpacingWidth", 17);
  object.setNumber("NSComboBoxIntercellSpacingHeight", 0);
  if (!cell.flag("buttonBordered", true))
    object.setBoolean("NSButtonBordered", false);
  // Such a storyboard makes the field its own delegate.
  if (builder.isOldStoryboard())
    object.setObject("NSDelegate", builder.getParent(node));
  if (cell.flag("usesDataSource", false)) {
    object.setObject("NSDataSource", nullptr);
    object.setBoolean("NSUsesDataSource", true);
  }
  object.setBoolean("NSAutomaticTextCompletionStored", true);
}

// One of the two buttons of a search field, which the document does not have.
resources::Object *makeSearchButton(const resources::Object &cell,
                                    resources::Object *field, bool cancel,
                                    bool enabled, nib::Builder &builder) {
  // From macOS 15.0 on the buttons do not know their field.
  const bool modern =
      builder.getViewTarget() >= DetachedSearchButtons;
  resources::Graph &graph = builder.getGraph();
  resources::Object *button = graph.make("NSButtonCell", "NSButtonCell");
  // In a storyboard below macOS 15.0 each of them has both.
  const bool both = builder.isOldStoryboard();
  // The cancel button has an accessibility description, the other a title.
  const int64_t disabled = enabled ? 0 : DisabledButton;
  button->setInteger("NSCellFlags",
                     cancel ? static_cast<int64_t>(INT32_MIN) | disabled
                            : disabled);
  button->setInteger("NSCellFlags2", modern ? DetachedButtonFlags2 : 0);
  if (both || !cancel)
    button->setObject("NSContents", graph.text("NSString", cancel ? "clear"
                                                                  : "search"));
  if (both || cancel) {
    resources::Object *attribute = graph.dictionary("NSMutableDictionary");
    attribute->append(graph.text("NSString", "AXDescription"),
                      graph.text("NSString", cancel ? "cancel" : "search"));
    attribute->append(
        graph.text("NSString", "NSAccessibilityEncodedAttributesValueType"),
        graph.integer(1));
    resources::Object *attributes = graph.list("NSMutableArray");
    attributes->append(attribute);
    button->setObject("NSAccessibilityOverriddenAttributes", attributes);
  }
  button->setObject("NSControlView", modern ? nullptr : field);
  button->setObject("NSAction",
                    graph.text("NSString", cancel ? "_searchFieldCancel:"
                                                  : "_searchFieldSearch:"));
  button->setObject("NSTarget", const_cast<resources::Object *>(&cell));
  ButtonLook look = ButtonLook();
  look.flags = 138428416;
  look.type = 5;
  setButtonKeys(*button, look, "", builder);
  return button;
}

// The keys that only the cell of a search field has.
void fillSearchKeys(document::Reader &cell, resources::Object &object,
                    bool enabled, nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *const field = builder.getParent(cell.getNode());
  object.setObject("NSSearchButtonCell",
                   makeSearchButton(object, field, false, enabled, builder));
  object.setObject("NSCancelButtonCell",
                   makeSearchButton(object, field, true, enabled, builder));
  // 0 recents are left out. Without the attribute there are 255; a document
  // that says 255 or more gets 254 from Apple's ibtool, and it has 255 for a
  // negative number.
  const int64_t recents = cell.integer("maximumRecents", 255);
  if (cell.has("maximumRecents") && (recents < 0 || recents > 254))
    cell.refuse("maximumRecents");
  else if (recents)
    object.setInteger("NSMaximumRecents", recents);
  if (cell.has("recentsAutosaveName"))
    object.setObject(
        "NSRecentsAutosaveName",
        graph.text("NSString", cell.text("recentsAutosaveName", "")));
  const bool immediately = cell.flag("sendsSearchStringImmediately", false);
  util::Bytes flags(4, 0);
  flags[0] = immediately ? 0x0e : 0x06;
  object.setData("NSSearchFieldFlags", flags);
  if (cell.flag("sendsWholeSearchString", false))
    object.setBoolean("NSSendsWholeSearchString", true);
  object.setBoolean("NSAutomaticTextCompletionStored", true);
}

// The keys that only the cell of a token field has.
void fillTokenKeys(document::Reader &cell, resources::Object &object,
                   nib::Builder &builder) {
  // No tokens: one empty list for all, which the object data has too.
  resources::Object *&none = builder.getNamed("emptyArray");
  if (!none)
    none = builder.getGraph().list("NSArray");
  object.setNumber("NSCompletionDelay", 0);
  // Other styles were not seen in the output.
  const document::Choice styles[] = {{"rounded", 2}, {nullptr, 0}};
  object.setInteger("NSTokenStyle", cell.choice("tokenStyle", styles, 0));
  object.setObject("NS.representedObjects", none);
}

// Secure fields, combo boxes, search fields and token fields are text fields
// with a few other keys.
enum class Field { TEXT, SECURE, COMBO_BOX, SEARCH, TOKEN };

const char *getCellElement(Field field) {
  return field == Field::SECURE      ? "secureTextFieldCell"
         : field == Field::COMBO_BOX ? "comboBoxCell"
         : field == Field::SEARCH    ? "searchFieldCell"
         : field == Field::TOKEN     ? "tokenFieldCell"
                                     : "textFieldCell";
}

void fillField(document::Reader &reader, resources::Object &object, Field field,
               nib::Builder &builder) {
  const char *const element = getCellElement(field);
  const Control control = fillControl(
      reader, object, element,
      [&](const CellLook &cell) {
        // From macOS 15.0 on, a text field with a bezel has a list of
        // subviews. Below it has one if a constraint is about its baseline.
        // A storyboard for 15.0 or later has no such list at all.
        const nib::Pass &pass = builder.getPass();
        const bool wanted =
            pass.head.storyboard
                ? builder.isOldStoryboard() &&
                      builder.isAligned(reader.getNode())
                : pass.target.deployment >= target::Version(15, 0) ||
                      builder.isAligned(reader.getNode());
        return ViewClass{0, 250, 750, cell.emptySubviews && wanted};
      },
      builder);
  if (!control.look)
    return;
  fillIdentifier(reader, control, builder);
  // Of the field, but its cell has the keys.
  const bool completes = reader.flag("textCompletion", true);
  const bool picker = hasCharacterPicker(reader, builder);
  if (!completes)
    control.cell->setBoolean("NSAutomaticTextCompletionDisabled", true);
  if (picker)
    control.cell->setBoolean("NSCharacterPickerEnabled", true);
  // Only of a document with constraints.
  const double width = reader.number("preferredMaxLayoutWidth", 0);
  if (width && builder.getPass().head.autolayout)
    object.setNumber("NSPreferredMaxLayoutWidth", width);
  object.setInteger("NSTextFieldAlignmentRectInsetsVersion", 2);
  if (field == Field::TOKEN) {
    resources::Graph &graph = builder.getGraph();
    resources::Object *types = graph.list("NSMutableSet");
    types->append(graph.text("NSString", "NSStringPboardType"));
    object.setObject("NSDragTypes", types);
    object.setInteger("NSTokenFieldVersion", 2);
  }
  // What Apple's ibtool writes for other fields than labels in the NIB of a
  // prototype view is not known.
  if (builder.isPrototype() &&
      (field != Field::TEXT || !isLabel(reader.getNode())))
    reader.refuseElement("in a prototype view is only supported as a label");
  // Below macOS 15.0, every field that is not editable has these keys there.
  const document::Node *cell =
      document::findChild(reader.getNode(), element, "cell");
  const std::string *editable =
      cell ? document::findValue(*cell, "editable") : nullptr;
  const bool old = builder.isPrototype()
                       ? builder.getViewTarget() < target::Version(15, 0)
                       : builder.isOldStoryboard();
  if (old && !(editable && *editable == "YES")) {
    object.setInteger("NSTextFieldLineBreakStrategyVersion", 2);
    object.setInteger("NSLineBreakStrategy", 65535);
  }
  object.setBoolean("NSAllowsWritingTools",
                    field == Field::TEXT || field == Field::COMBO_BOX);
  object.setBoolean("NSTextFieldAllowsWritingToolsAffordance", false);
  object.setBoolean("NS.resolvesNaturalAlignmentWithBaseWritingDirection",
                    false);
  if (control.look->dataSource)
    object.setObject("NSDataSource", nullptr);
}

void fillFieldCell(document::Reader &reader, resources::Object &object,
                   Field field, nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  Flags flags(CellAlways), flags2;
  CellLook &look = readCell(reader, builder,
                            LargeSize | LineBreakMode | SingleLineMode);
  const CellValues &values = look.values;
  setCellBits(values, flags, flags2);
  readCellFlags(reader, flags, flags2);

  const bool editable = reader.flag("editable", false);
  const bool selectable = reader.flag("selectable", false);
  const bool scrollable = reader.flag("scrollable", false);
  // Which of the truncating modes take the bit away is not known.
  if (scrollable && values.lineBreakMode >= 3)
    reader.refuseElement("that scrolls and truncates is not supported");
  flags.set(Editable, editable);
  flags.set(SelectableText, editable || selectable);
  flags.set(Selectable, selectable || (editable && builder.getViewTarget() <
                                                   EditableNotSelectable));
  flags.set(Scrollable, scrollable);
  const document::Choice borders[] = {
      {"bezel", Bezeled}, {"border", Bordered}, {nullptr, 0}};
  const int64_t border = reader.choice("borderStyle", borders, 0);
  flags.set(static_cast<uint32_t>(border));
  // A combo box has the list for its button, not for a bezel.
  look.emptySubviews = field == Field::COMBO_BOX
                           ? reader.flag("buttonBordered", true)
                           : border == Bezeled;
  const document::Node *formatter =
      field == Field::TEXT ? reader.child("numberFormatter", "formatter")
                           : nullptr;
  // The title of a token field is its tokens, which are not supported.
  const std::string title =
      field == Field::TOKEN ? "" : reader.string("title", "");
  FormattedTitle formatted = {false, false, 0};
  if (formatter) {
    // What Apple's ibtool writes for one there is not known.
    if (builder.isEmbedded())
      reader.refuseElement("with a formatter in a storyboard or prototype "
                           "view is not supported");
    formatted = readFormattedTitle(reader, *formatter, title, builder);
    flags2.set(RefusedTitle, formatted.text);
  }
  flags2.set(SingleLine, values.singleLine);
  flags2.set(NoUndo, !reader.flag("allowsUndo", true));
  flags2.set(ActsOnEndEditing,
             reader.flag("sendsActionOnEndEditing", false));
  object.setInteger("NSCellFlags", flags.value());
  if (field == Field::TEXT || field == Field::COMBO_BOX)
    flags2.set(TruncatesLastLine,
               reader.flag("truncatesLastVisibleLine", false));
  if (field == Field::TEXT)
    flags2.set(RichText, reader.flag("allowsEditingTextAttributes", false));
  // A token field has this bit below macOS 15.0, and from there on only with
  // rich text.
  if (field == Field::TOKEN)
    flags2.set(RichText,
               reader.flag("allowsEditingTextAttributes", false) ||
                   builder.getViewTarget() < TokenBitOnlyRich);
  object.setInteger("NSCellFlags2", flags2.value());
  setLargeSize(object, values);

  if (formatter) {
    builder.setParent(*formatter, &object);
    object.setObject("NSFormatter", builder.compile(*formatter));
  }
  if (formatted.number)
    object.setObject("NSContents",
                     builder.getGraph().integer(formatted.value));
  else if (field != Field::TOKEN && (!formatter || formatted.text))
    object.setObject("NSContents",
                     nib::makeLocalizedText(builder, node, "title", title));
  int lineHeight = 0;
  resources::Object *const font = readFont(reader, 0, builder, &lineHeight);
  object.setObject("NSSupport", font);
  if (reader.has("placeholderString"))
    object.setObject("NSPlaceholderString",
                     nib::makeLocalizedText(
                         builder, node, "placeholderString",
                         reader.text("placeholderString", "")));
  // The data cell of a table column draws in the table.
  resources::Object *const table = builder.getSuperview(node);
  object.setObject("NSControlView", table ? table : builder.getParent(node));
  if (table)
    object.setInteger("NSControlBorderShape", 2);
  const document::Choice bezels[] = {{"round", 1}, {nullptr, 0}};
  // A search field is round whether the document says so or not.
  const bool round =
      field == Field::SEARCH ? (reader.choice("bezelStyle", bezels, 1), true)
      : field == Field::COMBO_BOX
          ? false
          : reader.choice("bezelStyle", bezels, 0) == 1;
  const bool drawsBackground = reader.flag("drawsBackground", false);
  if (drawsBackground &&
      (!round || builder.getViewTarget() >= RoundDrawsBackground))
    object.setBoolean("NSDrawsBackground", true);
  if (round)
    object.setInteger("NSTextBezelStyle", 1);

  if (resources::Object *background =
          readColor(reader, "backgroundColor", builder))
    object.setObject("NSBackgroundColor", background);
  if (resources::Object *text = readTextColor(reader, editable, builder))
    object.setObject("NSTextColor", text);
  if (field == Field::SECURE)
    fillInputLocales(reader, object, builder);
  look.dataSource =
      field == Field::COMBO_BOX && reader.flag("usesDataSource", false);
  if (field == Field::COMBO_BOX && font)
    fillComboBoxItems(reader, object, lineHeight, builder);
  if (field == Field::SEARCH)
    fillSearchKeys(reader, object, values.enabled, builder);
  if (field == Field::TOKEN)
    fillTokenKeys(reader, object, builder);
}

} // unnamed namespace

void fillTextField(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  fillField(reader, object, Field::TEXT, builder);
}

void fillTextFieldCell(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder) {
  fillFieldCell(reader, object, Field::TEXT, builder);
}

void fillSecureTextField(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder) {
  fillField(reader, object, Field::SECURE, builder);
}

void fillSecureTextFieldCell(document::Reader &reader,
                             resources::Object &object,
                             nib::Builder &builder) {
  fillFieldCell(reader, object, Field::SECURE, builder);
}

void fillComboBox(document::Reader &reader, resources::Object &object,
                  nib::Builder &builder) {
  fillField(reader, object, Field::COMBO_BOX, builder);
}

void fillComboBoxCell(document::Reader &reader, resources::Object &object,
                      nib::Builder &builder) {
  fillFieldCell(reader, object, Field::COMBO_BOX, builder);
}

void fillSearchField(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder) {
  fillField(reader, object, Field::SEARCH, builder);
}

void fillSearchFieldCell(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder) {
  fillFieldCell(reader, object, Field::SEARCH, builder);
}

void fillTokenField(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder) {
  fillField(reader, object, Field::TOKEN, builder);
}

void fillTokenFieldCell(document::Reader &reader, resources::Object &object,
                        nib::Builder &builder) {
  fillFieldCell(reader, object, Field::TOKEN, builder);
}

} // namespace appkit
