# Status

`ibtool` is work in progress. It compiles a document completely or refuses it, with a message that  
names the object and the attribute.

This page lists the most important points, not every attribute.

- [Documents](#documents)
- [macOS](#macos)
- [iOS](#ios)
- [Output](#output)
- [Hosts](#hosts)

✅ works · ⚠️ works partly · ❌ does not work · ❔ still to be checked

## Documents

| Document | | Deployment target |
|---|---|---|
| XIBs for macOS | ⚠️ | macOS 10.13 or later |
| Storyboards for macOS | ⚠️ | macOS 10.13 or later |
| XIBs for iOS | ⚠️ | iOS 12.0 or later |
| Storyboards for iOS | ⚠️ | iOS 12.0 or later |
| Mac Catalyst, tvOS, watchOS | ❌ | |

## macOS

### XIBs

Supported:

- **Windows and menus:** windows, panels, menus
- **Containers:** views, boxes, visual effect views, stack views, scroll views, split views, tab views
- **Controls:** buttons, check boxes, radio buttons, pop-up buttons, sliders, steppers, segmented  
  controls, image views, progress indicators
- **Text:** text fields, search fields, secure text fields, combo boxes, token fields, text views  
  (also with simple attributed text)
- **Tables:** table and outline views, cell based (text, combo box, image and check box cells)  
  or with simple views as cells
- **Connections:** outlets, actions, bindings
- **Other:** Auto Layout constraints, runtime attributes, accessibility, number formatters (decimal,  
  simple cases)

Not supported:

- Toolbars and popovers
- Grid views and collection views
- Array, tree and object controllers
- Date formatters and most styles of number formatters
- Constraints in the cells of a table
- Content in the first or the selected tab of a tab view
- Most attributed text in a text view, tokens in a token field
- Colors in sRGB, except black and white
- Some combinations of constraints

### Storyboards

Supported:

- The application scene with its menu
- View controllers
- Window controllers with a view controller as their content
- Most views of the list above

Not supported:

- Segues from buttons and menu items
- Container views
- Table, outline and text views
- Runtime attributes and accessibility

## iOS

### XIBs

Supported:

- **Views:** views, container views, image views, stack views, scroll views, visual effect views,  
  table and collection views without cells
- **Controls:** buttons (with a configuration from iOS 15.0), switches, sliders, progress views,  
  activity indicators
- **Text:** labels, text fields, text views, and simple attributed text in labels and button titles
- **Cells:** table view cells, collection view cells, reusable views
- **Connections:** outlets, outlet collections, actions, gesture recognizers
- **Other:** Auto Layout constraints, size classes, system symbols (from iOS 14.0), runtime attributes,  
  accessibility

Not supported:

- Attributed text in text fields and text views, most paragraph settings, other fonts than the  
  system font in it
- Most custom fonts
- Documents without the Cocoa Touch plug-in or with an old one, and some elements in documents  
  from before Xcode 8
- The image view that a table view cell brings along
- Some combinations of constraints

### Storyboards

Supported, in addition to the views above:

- **Controllers:** view, table view, collection view, navigation, tab bar, split view, page, hosting and  
  player controllers
- **Bars:** navigation items, bar button items, toolbars, tab bar items
- **Cells:** prototype cells, static cells, headers and footers
- **Segues:** show, show detail, present, popover, embed and unwind
- References to other storyboards

Not supported:

- Size classes
- Custom appearances of navigation bars, tab bars and toolbars
- Constraints to the margins of cells
- Runtime attributes and accessibility of controllers and bar items
- Accessibility on more than one view
- Views whose size depends on the screen size

## Output

The NIBs have the same classes, keys, values and object numbers as those of Apple's `ibtool` 27.3.  
Known differences:

- Some connections can have another order. Apple's tool changes it from run to run.
- Entries that Apple's tool repeats for size classes are written once.
- Views keep the frames of the document, while Apple's tool lays out some of them again.  
  In rare cases, a view has another size after loading.
- The wording of messages differs.

| Feature | | Notes |
|---|---|---|
| Strings of other languages (`--companion-strings-file`) | ✅ | |
| Linking storyboards (`--link`) | ✅ | |
| Messages (`--output-format`) | ✅ | XML, binary property list or text |
| Loading the NIBs on macOS | ⚠️ | Checked on macOS 27 only |
| Loading the NIBs on iOS | ⚠️ | Checked with test documents in the iOS 26.5 simulator only |

The [README](../README.md#options) lists the supported options. Any other option is an error.

## Hosts

| Host | |
|---|---|
| Linux | ✅ |
| macOS | ✅ |
| Windows | ✅ |
| FreeBSD | ❔ |
| OpenBSD | ❔ |
