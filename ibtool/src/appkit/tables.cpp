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

// NSTableView, its header and corner view.

#include "appkit/tables.h"
#include "appkit/prototypes.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "appkit/colors.h"
#include "appkit/controls.h"
#include "appkit/elements.h"
#include "appkit/flags.h"
#include "appkit/views.h"

namespace appkit {

namespace {

// Bits of NSTvFlags.
const uint32_t UniformColumns = 0x8000;
const uint32_t ColumnFitShift = 21;
const uint32_t AlternatingRows = 0x800000;
const uint32_t AutosavesColumns = 0x1000000;
const uint32_t TableAlways = 0x2000000;
const uint32_t ColumnSelection = 0x4000000;
const uint32_t MultipleSelection = 0x8000000;
const uint32_t EmptySelection = 0x10000000;
const uint32_t GridLines = 0x20000000;
const uint32_t ColumnResizing = 0x40000000;
const uint32_t ColumnReordering = 0x80000000;

// NSGridStyleMask.
const int64_t VerticalGrid = 1;
const int64_t HorizontalGrid = 2;
const int64_t DashedGrid = 8;

// NSColumnAutoresizingStyle.
const int64_t UniformStyle = 1;
const int64_t SequentialStyle = 2;
const int64_t LastColumnOnly = 4;
const int64_t FirstColumnOnly = 5;

// NSTableViewSelectionHighlightStyle.
const int64_t RegularHighlight = 0;
const int64_t SourceListHighlight = 1;

// Below this macOS, Apple's ibtool writes a second NIB for every style but the
// plain one.
const target::Version OneNibForStyles(11, 0);

// Larger numbers were not measured.
const double LargestSize = 10000;

// The whole number of an attribute or size; others were not measured.
double readWhole(document::Reader &reader, const char *attribute,
                 double missing) {
  const double value = reader.number(attribute, missing);
  if (!(value >= 0 && value <= LargestSize) || value != std::floor(value))
    reader.refuse(attribute);
  return value;
}

// Takes 'amount' off the columns that follow their table, down to their
// smallest widths: "uniform" shares it, "sequential" starts with the last one,
// "none" and "reverseSequential" with the first one, and the two "ColumnOnly"
// styles take one column. False where that was not measured, such as a column
// with a fraction that reaches its smallest width.
bool narrowColumns(std::vector<ColumnNote> &columns, int64_t columnStyle,
                   double amount) {
  std::vector<ColumnNote *> following;
  for (ColumnNote &column : columns)
    if (column.resizing & FollowsTable)
      following.push_back(&column);
  if (following.empty())
    return true;
  if (columnStyle == LastColumnOnly || columnStyle == SequentialStyle)
    std::reverse(following.begin(), following.end());
  if (columnStyle == LastColumnOnly || columnStyle == FirstColumnOnly)
    following.resize(1);
  bool measured = true;
  const auto take = [&measured](ColumnNote &column, double wanted) {
    const double room = column.width - column.narrower - column.least;
    const double written = column.written - column.narrower - column.least;
    // Apple's ibtool then ends at other widths than the rounded or the
    // written ones give.
    if ((column.written != std::floor(column.written) ||
         column.least != std::floor(column.least)) &&
        wanted > std::min(room, written))
      measured = false;
    const double taken = std::max(0.0, std::min(wanted, room));
    column.narrower += taken;
    return taken;
  };
  if (columnStyle != UniformStyle) {
    for (ColumnNote *column : following)
      amount -= take(*column, amount);
    return measured;
  }
  while (amount > 0 && !following.empty()) {
    // The first columns take one more of what does not divide.
    const double count = static_cast<double>(following.size());
    const double share = std::floor(amount / count);
    double rest = amount - share * count;
    std::vector<ColumnNote *> open;
    for (ColumnNote *column : following) {
      const double wanted = share + (rest > 0 ? 1 : 0);
      rest -= 1;
      const double taken = take(*column, wanted);
      amount -= taken;
      if (taken == wanted)
        open.push_back(column);
      else if (columns.size() > 2)
        return false;
    }
    following.swap(open);
  }
  return true;
}

// The bits 21 and 22 of NSTvFlags say whether the columns fit into a table of
// 'width': 1 narrower, 2 exactly. Narrower columns keep their widths, except
// with "uniform" in a table with "columnResizing" off, which stretches them.
// Columns that fit with the plain style and not with another one get narrower
// by the difference. That was measured where the document gives the table the
// width of the content view; 'placed' says that it does not. For columns that
// stay too wide, Apple's ibtool makes the table wider and shows the horizontal
// scroller, which is refused.
uint32_t readColumnFit(document::Reader &reader,
                       std::vector<ColumnNote> &columns, double width,
                       double spacing, int64_t style, int64_t highlight,
                       int64_t columnStyle, bool resizing, bool placed) {
  if (columns.empty()) {
    reader.refuseElement("without a column is not supported");
    return 0;
  }
  const auto refuse = [&reader]() {
    reader.refuseElement("whose columns Apple's ibtool would resize is not "
                         "supported");
    return 0u;
  };
  const auto sum = [&columns, spacing]() {
    double total = 0;
    for (const ColumnNote &column : columns)
      total += column.width - column.narrower;
    return total + (columns.size() - 1) * spacing;
  };
  // The room that the style takes.
  const double room = style == PlainStyle       ? spacing
                      : style == FullWidthStyle ? StyleRoom
                                                : StyleRoom + 2 * StyleInset;
  // Without a style in the document and without the highlight of a source
  // list, Apple's ibtool takes the room of an inset style first, and then
  // that of the full width.
  const bool automatic =
      style == AutomaticStyle && highlight != SourceListHighlight;
  const double excess = sum() + room - width;
  if (excess < 0) {
    if (!resizing && columnStyle == UniformStyle)
      return refuse();
    return 1;
  }
  if (excess == 0)
    return automatic ? refuse() : 2;
  // The columns need the plain style to fit and another style not to.
  if (placed || (!resizing && columnStyle == UniformStyle) ||
      sum() + spacing > width ||
      !narrowColumns(columns, columnStyle, room - spacing))
    return refuse();
  const double needed = sum() + room;
  if (needed > width || (automatic && needed == width))
    return refuse();
  return needed == width ? 2 : 1;
}

int64_t readGrid(document::Reader &reader, nib::Builder &builder) {
  const document::Node *node =
      reader.child("tableViewGridLines", "gridStyleMask");
  if (!node)
    return 0;
  document::Reader grid(*node, builder.getPass().problems);
  int64_t mask = 0;
  if (grid.yes("vertical"))
    mask |= VerticalGrid;
  if (grid.yes("horizontal"))
    mask |= HorizontalGrid;
  // Measured with horizontal lines.
  if (grid.yes("dashed")) {
    if (mask != HorizontalGrid)
      grid.refuse("dashed");
    mask |= DashedGrid;
  }
  return mask;
}

// The keys of a view that no element stands for.
void fillPlainView(resources::Object &view, resources::Object *superview,
                   resources::Object *size, const char *sizeKey) {
  view.setObject("NSNextResponder", superview);
  view.setObject("NSNibTouchBar", nullptr);
  view.setInteger("NSvFlags", 256);
  view.setObject(sizeKey, size);
  if (superview)
    view.setObject("NSSuperview", superview);
  view.setBoolean("NSViewWantsBestResolutionOpenGLSurface", true);
  view.setObject("IBNSSafeAreaLayoutGuide", nullptr);
  view.setObject("IBNSLayoutMarginsGuide", nullptr);
  view.setInteger("IBNSClipsToBounds", 0);
}

// The keys that an outline view has beside those of a table view.
void fillOutline(document::Reader &reader, resources::Object &object,
                 int64_t style, nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  object.setBoolean("NSOutineViewStronglyReferencesItems", true);
  if (!reader.flag("autoresizesOutlineColumn", false))
    object.setBoolean("NSOutlineViewAutoresizesOutlineColumnKey", false);
  if (!reader.flag("indentationMarkerFollowsCell", true))
    object.setBoolean("NSOutlineViewIndentationMarkerFollowsCellKey", false);

  // The key is left out for the first column. Without the attribute, Apple's
  // ibtool writes it in some runs and not in others.
  size_t index = 0;
  if (!reader.has("outlineTableColumn")) {
    reader.refuseElement("without an outline column is not supported");
  } else {
    const document::Node *column = reader.reference("outlineTableColumn");
    const document::Node *list = column ? column->getParent() : nullptr;
    if (list && list->getName() == "tableColumns" &&
        list->getParent() == &node) {
      const auto &columns = list->getChildren();
      index =
          std::find(columns.begin(), columns.end(), column) - columns.begin();
      if (index)
        if (resources::Object *outline = builder.getObject(*column))
          object.setObject("NSOutlineViewOutlineTableColumnKey", outline);
    } else {
      reader.refuse("outlineTableColumn");
    }
  }
  // The default of AppKit is left out: 16 for the plain style, 13 for the
  // others. Apple's ibtool raises the width of the outline column to the
  // indentation, and below macOS 15.0 its minimum width too, which is refused.
  const double indentation = readWhole(reader, "indentationPerLevel", 0) + 0.0;
  double width = 0, least = 0;
  const document::Node *list = document::findChild(node, "tableColumns", "");
  if (list && index < list->getChildren().size())
    if (const auto *note = static_cast<const ColumnNote *>(
            builder.findNote(*list->getChildren()[index]))) {
      width = note->width;
      least = note->least;
    }
  if (indentation > width || indentation > least)
    reader.refuse("indentationPerLevel");
  if (indentation != (style == PlainStyle ? 16 : 13))
    object.setNumber("NSOutlineViewIndentationPerLevelKey", indentation);
}

// The view in the corner above the vertical scroller.
resources::Object *makeCornerView(nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *view = graph.make("_NSCornerView", "_NSCornerView");
  fillPlainView(*view, nullptr,
                graph.text("NSString", formatSize(17, 28)), "NSFrameSize");
  return view;
}

// The height that most prototype views have, the larger one of two that are
// as frequent: Apple's ibtool gives it to the rows of automatic size.
double getCommonHeight(const std::vector<ReusableView> &prototypes) {
  std::map<double, size_t> counts;
  for (const ReusableView &prototype : prototypes)
    ++counts[prototype.frames.back().second.height];
  std::pair<double, size_t> common(0, 0);
  for (const auto &height : counts)
    if (height.second >= common.second)
      common = height;
  return common.first;
}

// Apple's ibtool can make a table higher than its scroll view for the prototype
// views of a column. Refused: a column with more rows than fit, and one after
// the first whose views with their spacing are higher than the table. The views
// of the first column alone made no table grow.
void checkPrototypeRows(document::Reader &reader,
                        const std::vector<ReusableView> &prototypes,
                        double rowHeight, double spacing, double height) {
  std::map<const document::Node *, std::pair<double, double>> columns;
  for (const ReusableView &prototype : prototypes) {
    std::pair<double, double> &rows = columns[prototype.holder];
    rows.first += rowHeight + spacing;
    rows.second += prototype.frames.back().second.height + spacing;
    const bool later =
        prototype.holder != prototype.holder->getParent()->getChildren()[0];
    if (rows.first > height || (later && rows.second > height))
      reader.refuseElement("with this many prototype views is not supported");
  }
}

} // unnamed namespace

bool isTable(const document::Node &node) {
  return node.getName() == "tableView" || node.getName() == "outlineView";
}

const document::Node *findTable(const document::Node &clipView) {
  const document::Node *list =
      document::findChild(clipView, "subviews", "");
  if (list && list->getChildren().size() == 1 &&
      isTable(*list->getChildren()[0]))
    return list->getChildren()[0];
  return nullptr;
}

void placeTable(const document::Node &table, const document::Node *header,
                const nib::Rect &content, nib::Builder &builder) {
  double height = 0;
  if (header) {
    document::Problems &problems = builder.getPass().problems;
    const nib::Rect *frame = builder.findFrame(*header);
    height = frame ? frame->height : 0;
    if (!(height > 0 && height < content.height) ||
        height != std::floor(height))
      document::Reader(*header, problems)
          .refuseElement("of this height is not supported");
    builder.setFrame(*header, nib::Rect{0, 0, content.width, height});
  }
  if (!(content.width <= LargestSize && content.height <= LargestSize) ||
      content.width != std::floor(content.width) ||
      content.height != std::floor(content.height))
    document::Reader(table, builder.getPass().problems)
        .refuseElement("in a scroll view of a fractional or very large size "
                       "is not supported");
  builder.setFrame(table,
                   nib::Rect{0, 0, content.width, content.height - height});
}

resources::Object *makeHeaderClip(const nib::Rect &frame,
                                  resources::Object &scrollView,
                                  nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *view = graph.make("NSClipView", "NSClipView");
  const bool origin = frame.x == 0 && frame.y == 0;
  fillPlainView(*view, &scrollView,
                graph.text("NSString",
                           origin ? formatSize(frame.width, frame.height)
                                  : formatRect(frame)),
                origin ? "NSFrameSize" : "NSFrame");
  view->setBoolean("NSAutomaticallyAdjustsContentInsets", true);
  return view;
}

void fillTableHeaderView(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder) {
  const ViewClass view = {readFocusRing(reader), 250, 250, false};
  bool given = false;
  if (readAutoresizingMask(reader, builder, given) || !given)
    reader.refuseElement("with an autoresizing mask is not supported");
  fillViewKeys(reader, object, view, builder);
}

void fillTableView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  const nib::Pass &pass = builder.getPass();
  resources::Graph &graph = builder.getGraph();

  // The keys of a control without a cell.
  CellLook control;
  control.values = CellValues();
  control.values.enabled = true;
  control.idleMask = 0;
  control.writingDirection = 0;
  if (reader.integer("tag", 0))
    reader.refuse("tag");
  const ViewClass view = {readFocusRing(reader), 250, 750, false};
  fillControlKeys(reader, object, control, view, builder);
  // Only measured in the content view of a scroll view.
  const document::Node *list = node.getParent();
  const document::Node *clipView = list ? list->getParent() : nullptr;
  if (!clipView || clipView->getName() != "clipView")
    reader.refuseElement("outside of a scroll view is not supported");

  const document::Node *header = nullptr;
  if (reader.has("headerView")) {
    header = reader.reference("headerView");
    const document::Node *owner =
        header && clipView ? clipView->getParent() : nullptr;
    resources::Object *headerView =
        owner && header->getParent() == owner &&
                header->getName() == "tableHeaderView"
            ? builder.getObject(*header)
            : nullptr;
    if (headerView)
      object.setObject("NSHeaderView", headerView);
    else
      reader.refuse("headerView");
  }
  object.setObject("NSCornerView", makeCornerView(builder));

  double spacingWidth = 0, spacingHeight = 0;
  if (const document::Node *size = reader.child("size", "intercellSpacing")) {
    document::Reader spacing(*size, pass.problems);
    spacingWidth = readWhole(spacing, "width", 0);
    spacingHeight = readWhole(spacing, "height", 0);
  }
  const document::Choice styles[] = {
      {"automatic", AutomaticStyle}, {"fullWidth", FullWidthStyle},
      {"inset", InsetStyle},         {"sourceList", SourceListStyle},
      {"plain", PlainStyle},         {nullptr, 0}};
  int64_t style = reader.choice("tableStyle", styles, 0);
  const document::Choice highlights[] = {{"regular", RegularHighlight},
                                         {"sourceList", SourceListHighlight},
                                         {"none", -1},
                                         {nullptr, 0}};
  const int64_t highlight =
      reader.choice("selectionHighlightStyle", highlights, 0);
  // The highlight of a source list gives another style.
  if (highlight == SourceListHighlight && style != AutomaticStyle &&
      style != SourceListStyle)
    reader.refuse("selectionHighlightStyle");
  if (style != PlainStyle && pass.target.deployment < OneNibForStyles)
    reader.refuseElement("of a style other than plain is not supported below "
                         "macOS 11.0");

  const document::Choice autoresizing[] = {
      {"none", 0},
      {"uniform", UniformStyle},
      {"sequential", SequentialStyle},
      {"reverseSequential", 3},
      {"lastColumnOnly", LastColumnOnly},
      {"firstColumnOnly", FirstColumnOnly},
      {nullptr, 0}};
  const int64_t columnStyle =
      reader.choice("columnAutoresizingStyle", autoresizing, UniformStyle);
  const bool resizing = reader.flag("columnResizing", true);
  std::vector<ColumnNote> sizes;
  const document::Node *given = reader.child("tableColumns", "");
  if (given)
    for (size_t i = 0; i < given->getChildren().size(); ++i)
      sizes.push_back(readColumn(*given->getChildren()[i], i, builder));
  const nib::Rect *frame = builder.findFrame(node);
  const document::Node *rect = document::findChild(node, "rect", "frame");
  const std::string *drawn =
      rect ? document::findValue(*rect, "width") : nullptr;
  const bool placed =
      frame && drawn && std::atof(drawn->c_str()) != frame->width;
  const uint32_t fit =
      readColumnFit(reader, sizes, frame ? frame->width : 0, spacingWidth,
                    style, highlight, columnStyle, resizing, placed);
  // As the columns will be, for the views in them.
  ColumnLayout layout{sizes, spacingWidth, spacingHeight, style};
  // The prototype views of a source list are further in, whatever says so.
  if (highlight == SourceListHighlight)
    layout.style = SourceListStyle;
  const std::vector<ReusableView> prototypes =
      placePrototypes(node, layout, builder);
  resources::Object *columns = graph.list("NSMutableArray");
  object.setObject("NSTableColumns", columns);
  if (given) {
    document::Reader all(*given, pass.problems);
    for (size_t i = 0; i < sizes.size(); ++i) {
      const document::Node &column = *given->getChildren()[i];
      builder.setParent(column, &object);
      builder.setNote(column,
                      std::unique_ptr<nib::Note>(new ColumnNote(sizes[i])));
      if (resources::Object *entry = builder.compile(column))
        columns->append(entry);
    }
  }

  object.setNumber("NSIntercellSpacingWidth", spacingWidth);
  object.setNumber("NSIntercellSpacingHeight", spacingHeight);
  if (resources::Object *color =
          readColor(reader, "backgroundColor", builder))
    object.setObject("NSBackgroundColor", color);
  if (resources::Object *color = readColor(reader, "gridColor", builder))
    object.setObject("NSGridColor", color);
  double rowHeight = readWhole(reader, "rowHeight", 17);
  // Apple's ibtool writes 24 for rows without a height.
  if (rowHeight == 0)
    reader.refuse("rowHeight");

  const int64_t grid = readGrid(reader, builder);
  Flags flags(TableAlways);
  flags.set(fit << ColumnFitShift);
  flags.set(UniformColumns, columnStyle == UniformStyle);
  flags.set(AlternatingRows,
            reader.flag("alternatingRowBackgroundColors", false));
  flags.set(AutosavesColumns, reader.flag("autosaveColumns", true));
  flags.set(ColumnSelection, reader.flag("columnSelection", false));
  flags.set(MultipleSelection, reader.flag("multipleSelection", true));
  flags.set(EmptySelection, reader.flag("emptySelection", true));
  flags.set(GridLines, grid != 0);
  flags.set(ColumnResizing, resizing);
  flags.set(ColumnReordering, reader.flag("columnReordering", true));
  object.setInteger("NSTvFlags", flags.value());
  object.setObject("NSDelegate", nullptr);
  object.setObject("NSDataSource", nullptr);
  object.setInteger("NSColumnAutoresizingStyle", columnStyle);
  object.setInteger("NSDraggingSourceMaskForLocal", -1);
  object.setInteger("NSDraggingSourceMaskForNonLocal", 0);
  object.setBoolean("NSAllowsTypeSelect", reader.flag("typeSelect", true));
  if (grid)
    object.setInteger("NSGridStyleMask", grid);
  if (reader.has("autosaveName")) {
    const std::string name = reader.text("autosaveName", "");
    if (name.empty())
      reader.refuse("autosaveName");
    object.setObject("NSAutosaveName", graph.text("NSString", name));
  }
  // Automatic row sizes follow the prototype views; without them, they are an
  // error of Apple's ibtool for some tables.
  const int64_t automaticRows = 99;
  const document::Choice rows[] = {{"automatic", automaticRows},
                                   {"systemDefault", -1},
                                   {"small", 1},
                                   {"medium", 2},
                                   {"large", 3},
                                   {nullptr, 0}};
  const int64_t size = reader.choice("rowSizeStyle", rows, 0);
  if (size == automaticRows) {
    if (prototypes.empty())
      reader.refuse("rowSizeStyle");
    else
      rowHeight = getCommonHeight(prototypes);
  } else if (size) {
    object.setInteger("NSTableViewRowSizeStyle", size);
    // Apple's ibtool gives such rows the height that the style has for the
    // size, whatever the document says.
    rowHeight = style == PlainStyle ? 17 : 24;
    if (highlight == SourceListHighlight || style == SourceListStyle) {
      rowHeight = size == 1 ? 24 : size == 3 ? 40 : 32;
      // Apple's ibtool also drops the spacing of rows of the default size.
      if (size == -1 && spacingHeight != 0)
        reader.refuse("rowSizeStyle");
    }
  }
  checkPrototypeRows(reader, prototypes, rowHeight, spacingHeight,
                     frame ? frame->height : 0);
  object.setNumber("NSRowHeight", rowHeight);
  builder.setNote(
      node, std::unique_ptr<nib::Note>(new RowNote(rowHeight + spacingHeight)));
  if (highlight != RegularHighlight)
    object.setInteger("NSTableViewSelectionHighlightStyle", highlight);
  if (highlight == SourceListHighlight && style != AutomaticStyle)
    style = SourceListStyle;
  if (style != AutomaticStyle)
    object.setInteger("NSTableViewStyle", style);
  object.setInteger("NSTableViewDraggingDestinationStyle",
                    highlight == SourceListHighlight ||
                        style == SourceListStyle);
  object.setInteger("NSTableViewGroupRowStyle", 1);
  if (!reader.flag("floatsGroupRows", true))
    object.setBoolean("NSTableViewShouldFloatGroupRows", false);
  if (reader.flag("usesAutomaticRowHeights", false))
    object.setBoolean("NSTableViewUseARH", true);
  if (node.getName() == "outlineView")
    fillOutline(reader, object, style, builder);
  // Without prototype views, it changes nothing.
  if (!reader.flag("viewBased", false) && !prototypes.empty())
    reader.refuseElement("with prototype views needs to be view based");
  if (!prototypes.empty()) {
    object.setObject("NSSubviews", graph.list("NSMutableArray"));
    object.setObject("NSTableViewArchivedReusableViewsKey",
                     makeReusableViewNibs(prototypes, builder));
  }
}

} // namespace appkit
