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

// Tables, their columns and headers.

#include "changes.h"

const std::vector<Attribute> TableAttributes = {
    {"tableView", "tableStyle", "x", NoOther},
    {"tableView", "allowsExpansionToolTips", "x", Removed},
    {"tableView", "alternatingRowBackgroundColors", "x", Removed},
    {"tableView", "autosaveColumns", "x", Removed},
    {"tableView", "autosaveName", "", "Other"},
    {"tableView", "columnAutoresizingStyle", "x", "reverseSequential"},
    {"tableView", "columnReordering", "x", Removed},
    {"tableView", "columnResizing", "x", Removed},
    {"tableView", "columnSelection", "x", Removed},
    {"tableView", "customClass", nullptr, "Other"},
    {"tableView", "emptySelection", "x", Removed},
    {"tableView", "floatsGroupRows", "x", Removed},
    {"tableView", "focusRingType", "x", Removed},
    {"tableView", "headerView", "x", NoOther},
    {"tableView", "multipleSelection", "x", Removed},
    // Rows with a size have 24 in the other styles.
    {"tableView", "rowHeight", "1.5", "24"},
    {"tableView", "rowSizeStyle", "x", Removed},
    {"tableView", "selectionHighlightStyle", "x", NoOther},
    {"tableView", "typeSelect", "x", Removed},
    {"tableView", "usesAutomaticRowHeights", "x", Removed},
    // Without prototype views, it changes nothing.
    {"tableView", "viewBased", "x", NoOther},
    {"tableView", "wantsLayer", "x", Removed},
    {"outlineView", "tableStyle", "x", NoOther},
    {"outlineView", "autoresizesOutlineColumn", "x", Removed},
    {"outlineView", "headerView", "x", NoOther},
    {"outlineView", "indentationMarkerFollowsCell", "x", Removed},
    {"outlineView", "indentationPerLevel", "1.5", "1"},
    {"outlineView", "outlineTableColumn", "x", NoOther},
    // As in a table view.
    {"outlineView", "rowHeight", "1.5", "24"},
    {"outlineView", "rowSizeStyle", "x", Removed},
    {"outlineView", "selectionHighlightStyle", "x", NoOther},
    {"outlineView", "viewBased", "x", NoOther},
    // Narrower columns always fit.
    {"tableColumn", "width", "-1.5", "59"},
    {"tableColumn", "minWidth", "-1.5", "30"},
    {"tableColumn", "maxWidth", "-1.5", "500"},
    {"tableColumn", "identifier", nullptr, "other"},
    {"tableColumn", "headerToolTip", nullptr, "Other"},
    {"tableColumn", "editable", "x", Removed},
    // Of the views in prototypes; a view that gets wider needs it.
    {"textField", "fixedFrame", "x", NoOther},
    {"imageView", "fixedFrame", "x", NoOther},
    {"customView", "fixedFrame", "x", NoOther},
    {"tableCellView", "identifier", nullptr, "Other"},
    {"tableCellView", "customClass", nullptr, "Other"},
    {"tableColumnResizingMask", "key", "x", NoOther},
    {"tableColumnResizingMask", "resizeWithTable", "x", Removed},
    {"tableColumnResizingMask", "userResizable", "x", Removed},
    {"tableHeaderCell", "key", "x", NoOther},
    {"tableHeaderCell", "lineBreakMode", "x", NoOther},
    {"tableHeaderCell", "borderStyle", "x", NoOther},
    {"tableHeaderCell", "alignment", "x", "center"},
    {"tableHeaderCell", "title", nullptr, "Other"},
    {"tableHeaderView", "key", "x", NoOther},
    {"tableHeaderView", "wantsLayer", "x", Removed},
    {"tableViewGridLines", "key", "x", NoOther},
    {"tableViewGridLines", "vertical", "x", Removed},
    {"tableViewGridLines", "horizontal", "x", Removed},
    {"sortDescriptor", "key", "x", NoOther},
    {"sortDescriptor", "selector", "", "other:"},
    {"sortDescriptor", "sortKey", "", "other"},
    {"sortDescriptor", "ascending", "x", Removed},
};
