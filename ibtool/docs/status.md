# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design · ❔ still to be checked

`ibtool` is work in progress. It compiles a document completely or refuses it. "Works partly" means  
that documents with other attributes or combinations than the supported ones are refused, with a  
message that names the object and the attribute.

## Documents

| Document | | Notes |
|---|---|---|
| XIBs for macOS | ⚠️ | With the elements below, from macOS 10.13. |
| Storyboards for macOS | ⚠️ | The scene of the application, view controllers, and window controllers with a view controller as their content, from macOS 10.13. With the views below and custom classes, but without table, outline and text views, matrices, runtime attributes, and pop-up buttons that select no item. No segues of buttons and menu items and no container views. No views in the window of a window controller, no other connections of a window controller than "window" and the content segue, and every window controller must be reachable. |
| Storyboards for iOS | ⚠️ | Scenes with a view, table view or collection view controller, its view and gesture recognizers, or with a navigation or tab bar controller and its relationship segues, page, hosting and player controllers, split view controllers, toolbars of navigation controllers, navigation items, bar button items, toolbar items and tab bar items, from iOS 12.0, with outlets, outlet collections and actions in a scene, and show, show detail, presentation and unwind segues from the view controller, buttons, and tap and swipe recognizers, popover presentation segues from bar button items, embed segues of container views, and references to view controllers of other storyboards. Apple's tool writes the outlets to the storyboard of nested containers in an order that varies between its runs. Of the appearances of bars only an empty one of a tab bar, from iOS 13.0. Images of the system symbols on items from iOS 14.0. No system item "close", hidden back button, title text attributes, image or title offsets, and no runtime attributes or accessibility on items. No container in a XIB, and no embedded view controller that containers of several sizes or another segue lead to, unless it has a size of its own. A scene that nothing can reach is left out. In a document without safe areas, constraints to the edges of the top and bottom layout guides. Split view controllers only with one master and one detail, without attributes, alone or in a tab bar. No items in the toolbar of a navigation controller itself. No page controllers with double-sided pages or the mid spine location, and of player controllers only the video gravity and the playback controls. Transition and presentation styles of view controllers, but not the custom and blur styles. Refused if the size of the screen would move or resize a view in it, or with accessibility on more than one view. |
| XIBs for iOS | ⚠️ | With the elements below, from iOS 12.0. |
| Mac Catalyst, tvOS, watchOS | ❌ | |

## Elements for macOS

| Element | | Notes |
|---|---|---|
| Menus and menu items | ⚠️ | |
| Windows and panels | ⚠️ | |
| Views, custom views, boxes, visual effect views | ⚠️ | |
| Stack views | ⚠️ | With a distribution, views without a size of their own, such as custom views, need width and height constraints. The frames of the views have to be up to date: `ibtool` does not lay them out. |
| Buttons, check boxes, radio buttons, pop-up buttons | ⚠️ | |
| Text fields, secure text fields, search fields, combo boxes | ⚠️ | Without formatters. |
| Token fields | ⚠️ | Without tokens. |
| Sliders, steppers, segmented controls | ⚠️ | No circular sliders. |
| Matrices | ⚠️ | Of radio buttons. |
| Image views, progress indicators | ⚠️ | |
| Scroll views and text views | ⚠️ | Only scroll views with one text view, without text in it, with one table or outline view, or with one plain view and no scrollers. |
| Table and outline views | ⚠️ | In a scroll view, with columns that fit or that Apple's tool only narrows. Text field, combo box and image cells. View based with prototypes of labels, push buttons and image views, without constraints. |
| Split views | ⚠️ | The views in it have to fill it. |
| Tab views | ⚠️ | The first and the selected tab have to be empty. |
| Auto Layout constraints | ⚠️ | Refused if the order in which Apple's tool writes them is not known. A button must not be tied to both sides of its window or top-level view, also not inside another view. Before macOS 15.0, no placeholder constraints that the frames do not meet. |
| Outlets and actions | ⚠️ | |
| User defined runtime attributes, accessibility | ⚠️ | Boolean and string attributes. No accessibility title. Not in macOS storyboards or prototype views. |
| Colors | ⚠️ | Colors of sRGB only black and white. |
| Bindings | ⚠️ | Also to user defaults controllers. |
| Grid views, collection views | ❌ | |
| Toolbars, popovers | ❌ | |
| Array, tree and object controllers | ❌ | |
| Number and date formatters | ❌ | |

## Elements for iOS XIBs

| Element | | Notes |
|---|---|---|
| Views, image views, labels | ⚠️ | System fonts and a few named ones, plain text only. Symbols of the system from iOS 14.0. |
| Stack views | ⚠️ | |
| Buttons | ⚠️ | System and custom ones without a configuration. |
| Scroll views | ⚠️ | |
| Activity indicators, switches, progress views, sliders | ⚠️ | No progress views with the bar style. |
| Auto Layout constraints | ⚠️ | Refused if the order in which Apple's tool writes them is not known. Not to directional margins, to margins of a view with a readable content width that is wider than 680 points, or, in storyboards, to margins of cells and reusable views. |
| Outlets, actions, user defined runtime attributes, accessibility | ⚠️ | Storyboards: runtime attributes and accessibility on views, accessibility on one view only, neither on the view controller. No connections of the controller to itself or to the First Responder, and none of an object to itself. In storyboards also none of a recognizer beside the controller to the First Responder but actions, and refused where the order of the objects outside of the view is not known, mostly with several outlet collections or with connections that differ only in such an object. |
| Gesture recognizers | ⚠️ | No hover recognizers. Beside a view controller of a storyboard without custom class, runtime attributes and accessibility. |
| Table view cells | ⚠️ | The default, Value1, Value2 and Subtitle styles with their built-in labels. No built-in image view. |
| Collection view cells and reusable views | ⚠️ | |
| Table and collection views | ⚠️ | In a storyboard, as the view of a table or collection view controller or in that of a view controller: prototype cells and header and footer views of collection views, with their connections and segues. Static cells of a table view controller, in sections with header and footer titles, with connections and segues to outside of the view. Refused there are outlet collections and equal connections that name the controller and a recognizer. No prototypes and no static cells in a XIB. Collection views with a flow layout or a layout of a custom class. |
| Colors | ⚠️ | System colors and custom ones. Device RGB only in XIBs. |
| Text fields, text views | ⚠️ | Plain text only, in the fonts that labels take. No secure text views. |
| Visual effect views | ⚠️ | Blur and vibrancy effects. |
| Size classes | ⚠️ | Installed constraints and subviews, constants of constraints, spacing, axis, alignment and distribution of stack views, fonts of labels and buttons, hidden views. Not in storyboards. |

## Output

| Feature | | Notes |
|---|---|---|
| Same NIB as Apple's `ibtool` 27.3 | ⚠️ | Same classes, keys, values and object numbers. Connections can have another order where Apple's tool changes it from run to run. Apple's tool repeats some entries for size classes, `ibtool` writes them once. |
| Frames of views with constraints | ⚠️ | Apple's tool lays out some views again, `ibtool` writes the frames of the document. In rare cases a view has another size after loading. |
| Strings of other languages (`--companion-strings-file`) | ✅ | |
| Linking storyboards (`--link`) | ✅ | |
| Messages (`--output-format`) | ✅ | As XML, binary property list or text. The wording differs from Apple's. |
| Loading the NIBs on macOS | ⚠️ | Only checked on macOS 27. |
| Loading the NIBs on iOS | ⚠️ | Only checked with test documents in the iOS 26.5 simulator. |

The [README](../README.md#options) lists the supported options. Any other option is an error.

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ❔ | |
| OpenBSD | ❔ | |
| Windows | ✅ | |
