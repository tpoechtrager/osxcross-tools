/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "uikit/size-classes.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>

#include "uikit/buttons.h"
#include "uikit/cells.h"
#include "uikit/fonts.h"
#include "uikit/labels.h"
#include "uikit/stack-views.h"
#include "uikit/variations.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

const char *const DefaultTraitsName = "traits";

// A view that a constraint names is visited again with each visit of the
// element with the constraint, which can multiply from level to level.
const size_t MaxVisits = 1000000;

resources::Object *makeTraits(const Traits &traits, nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  // The records for the default traits of a NIB share theirs.
  if (traits.isDefault()) {
    resources::Object *&shared = builder.getNamed(DefaultTraitsName);
    if (!shared)
      shared = graph.make("UITraitCollection", "UITraitCollection");
    return shared;
  }
  resources::Object *object =
      graph.make("UITraitCollection", "UITraitCollection");
  if (traits.idiom)
    object->setInteger(
        "UITraitCollectionBuiltinTrait-_UITraitNameUserInterfaceIdiom",
        traits.idiom);
  if (traits.horizontal)
    object->setInteger(
        "UITraitCollectionBuiltinTrait-_UITraitNameHorizontalSizeClass",
        traits.horizontal);
  if (traits.vertical)
    object->setInteger(
        "UITraitCollectionBuiltinTrait-_UITraitNameVerticalSizeClass",
        traits.vertical);
  return object;
}

// One string for each key path of a NIB.
resources::Object *makeKeyPath(const std::string &path, nib::Builder &builder) {
  resources::Object *&text = builder.getNamed("keypath " + path);
  if (!text)
    text = builder.getGraph().text("NSString", path);
  return text;
}

resources::Object *makeSet(const std::vector<resources::Object *> &items,
                           const char *className, nib::Builder &builder) {
  resources::Object *set = builder.getGraph().list(className);
  for (resources::Object *item : items)
    set->append(item);
  return set;
}

// The properties of an element that a variation can set, alphabetically by
// the names of the archive.
struct Property {
  const char *attribute; // null: the <fontDescription> child
  const char *path;
};

// The storages of one object at the top, and what they are about.
class Storages {
public:
  Storages(nib::Builder &builder, const document::Node &root,
           resources::Object &top)
      : builder(builder), root(root), top(top),
        referrers(findReferrers({&top}, builder)),
        list(builder.getGraph().list("NSArray")) {}

  // The element and all below it, in the order of the NIB's storages: its
  // properties, the masks of its subviews and constraints, the constants of
  // its constraints, and then the views in it.
  void add(const document::Node &node);

  void finish(resources::Object &lists);

private:
  // A table view cell lists the views in its content view again, and Apple's
  // ibtool writes their storages a second time: those of its detail label and
  // its text label first, then those of the others.
  void addAgain(const document::Node &cell);
  void addProperties(const document::Node &node,
                     const std::vector<Variation> &variations);
  bool isDropped(const Variation &variation, const Property &property);
  void addProperty(resources::Object &object, const std::string &path,
                   const std::vector<std::pair<Traits, resources::Object *>>
                       &records);
  // The constants of the constraints of 'node'. Apple's ibtool writes the
  // storages of a view right after those of a constraint if the walk of
  // UINibObjectsKey got to the view through that constraint, each time it
  // writes the constants of that one. The view has them at its usual place too.
  void addConstants(const document::Node &node);
  void addMask(const document::Node &node);
  bool takesAlong(const document::Node &node);
  resources::Object *makeValue(const document::Node &node,
                               const document::Node &source,
                               const std::string &property);
  // The object of an item, or what UINibObjectsKey lists for it, such as the
  // guide without a view for a safe area.
  resources::Object *findListed(const document::Node &node) const {
    const nib::Note *note = builder.findNote(node);
    if (note && static_cast<const Note *>(note)->listedAs)
      return static_cast<const Note *>(note)->listedAs;
    return builder.findObject(node);
  }
  void describe(resources::Object *object) {
    if (object && object != &top && described.insert(object).second)
      descendants.push_back(object);
  }

  // The <constraint> elements about each view, made when first needed.
  std::map<const document::Node *, std::vector<const document::Node *>> about;
  bool indexed = false;

  nib::Builder &builder;
  const document::Node &root;
  resources::Object &top;
  const std::map<const resources::Object *, const resources::Object *>
      referrers;
  resources::Object *list;
  std::vector<resources::Object *> descendants;
  std::set<const resources::Object *> described;
  size_t visits = 0; // of add()
};

bool sets(const document::Node &variation, const Property &property) {
  if (!property.attribute)
    return document::findChild(variation, "fontDescription",
                               "fontDescription") != nullptr;
  // The usual spacing is written as a type of spacing.
  return document::findValue(variation, property.attribute) ||
         (std::string(property.attribute) == "spacing" &&
          document::findValue(variation, "spacingType"));
}

std::vector<Property> getProperties(const document::Node &node,
                                    const nib::Builder &builder) {
  const std::string &name = node.getName();
  if (name == "constraint")
    return {{"constant", "encodedConstant"}};
  const nib::Element *element = nib::findElement(
      builder.getPass().elements, builder.getPass().elementCount, name);
  if (!element || !(element->roles & nib::IsView) || isContentView(node) ||
      name == "tableViewCell" || name == "collectionViewCell" ||
      name == "collectionReusableView")
    return {};
  std::vector<Property> properties;
  if (name == "stackView")
    properties = {{"alignment", "alignment"},
                  {"axis", "axis"},
                  {"distribution", "distribution"}};
  if (name == "label" || name == "button")
    properties.push_back({nullptr, "font"});
  properties.push_back({"hidden", "hidden"});
  if (name == "stackView")
    properties.push_back({"spacing", "spacing"});
  return properties;
}

// The value that 'source', the element or one of its variations, gives to a
// property of 'node'.
resources::Object *Storages::makeValue(const document::Node &node,
                                       const document::Node &source,
                                       const std::string &property) {
  resources::Graph &graph = builder.getGraph();
  document::Problems &problems = builder.getPass().problems;
  document::Reader reader(source, problems);
  if (property == "encodedConstant") {
    resources::Object *value = graph.make("_NSLayoutConstraintConstant",
                                          "_NSLayoutConstraintConstant");
    value->setObject("UISymbolicConstant", nullptr);
    value->setNumber("UINumericConstant", reader.number("constant", 0));
    return value;
  }
  if (property == "font")
    return makeFont(reader, "fontDescription",
                    node.getName() == "label"
                        ? LabelFontSize
                        : getButtonFontSize(document::findValue(
                                                node, "buttonType") != nullptr),
                    builder)
        .object;
  if (property == "hidden")
    return graph.integer(reader.flag("hidden", false));
  if (property == "spacing") {
    double spacing = 0;
    // Zero is an integer for the element itself, however it is written.
    if (readSpacing(reader, spacing) && (spacing != 0 || &source != &node))
      return graph.real(spacing);
    return graph.integer(0);
  }
  return graph.integer(readStackChoice(reader, property));
}

void Storages::addProperty(
    resources::Object &object, const std::string &path,
    const std::vector<std::pair<Traits, resources::Object *>> &records) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *array = graph.list("NSMutableArray");
  for (const auto &entry : records) {
    resources::Object *record = graph.make("_UIAttributeTraitStorageRecord",
                                           "_UIAttributeTraitStorageRecord");
    record->setObject("UITraitCollection", makeTraits(entry.first, builder));
    record->setObject("UIValue", entry.second);
    array->append(record);
  }
  resources::Object *storage = graph.make("_UIAttributeTraitStorage",
                                          "_UIAttributeTraitStorage");
  storage->setObject("UIObject", &object);
  storage->setObject("UIKeyPath", makeKeyPath(path, builder));
  storage->setObject("UIRecords", array);
  list->append(storage);
  describe(&object);
}

// Before iOS 17 Apple's ibtool takes a spacing of zero in a variation for
// none.
bool Storages::isDropped(const Variation &variation,
                         const Property &property) {
  if (std::string(property.path) != "spacing" ||
      builder.getPass().target.deployment >= target::Version(17, 0))
    return false;
  document::Reader reader(*variation.node, builder.getPass().problems);
  double spacing = 0;
  return readSpacing(reader, spacing) && spacing == 0;
}

// One storage for each property that a variation of 'node' sets, with a
// record for each of these and one for the element itself.
void Storages::addProperties(const document::Node &node,
                             const std::vector<Variation> &variations) {
  document::Problems &problems = builder.getPass().problems;
  resources::Object *object = builder.findObject(node);
  const std::vector<Property> properties = getProperties(node, builder);
  for (const Property &property : properties) {
    std::vector<std::pair<Traits, const document::Node *>> sources;
    for (const Variation &variation : variations) {
      if (!sets(*variation.node, property))
        continue;
      // What a value for the default traits does was not measured.
      if (variation.traits.isDefault())
        document::Reader(*variation.node, problems)
            .refuseElement("with a property for the default traits is not "
                           "supported");
      if (!isDropped(variation, property))
        sources.emplace_back(variation.traits, variation.node);
    }
    if (sources.empty() || !object)
      continue;
    std::stable_sort(
        sources.begin(), sources.end(),
        [](const std::pair<Traits, const document::Node *> &a,
           const std::pair<Traits, const document::Node *> &b) {
          return a.first.getRank() > b.first.getRank();
        });
    sources.emplace_back(Traits(), &node);
    std::vector<std::pair<Traits, resources::Object *>> records;
    for (const auto &source : sources)
      records.emplace_back(source.first,
                           makeValue(node, *source.second, property.path));
    addProperty(*object, property.path, records);
  }
}

// The constants, and for installed constraints a second time, as Apple's
// ibtool writes them.
void Storages::addConstants(const document::Node &node) {
  const Note *note = static_cast<const Note *>(builder.findNote(node));
  if (!note)
    return;
  struct Entry {
    const document::Node *constraint;
    const Note *variations; // null without
    std::vector<const document::Node *> views;
  };
  std::vector<Entry> all;
  for (const auto &constraint : note->constraints) {
    const Note *own =
        static_cast<const Note *>(builder.findNote(*constraint.first));
    if (own && own->variations.empty())
      own = nullptr;
    // The default record of a symbolic constant was not measured in every
    // form.
    if (own && document::findValue(*constraint.first, "symbolic")) {
      document::Reader(*constraint.first, builder.getPass().problems)
          .refuseElement("with variations of a symbolic constant is not "
                         "supported");
      own = nullptr;
    }
    Entry entry = {constraint.first, own, {}};
    for (const char *item : {"firstItem", "secondItem"}) {
      const std::string *id =
          document::findValue(*constraint.first, item);
      const document::Node *view =
          id ? builder.getPass().document.find(*id) : nullptr;
      if (!view)
        continue;
      view = &getConstrainedView(*view);
      const auto referrer = referrers.find(builder.findObject(*view));
      if (referrer != referrers.end() && referrer->second == constraint.second)
        entry.views.push_back(view);
    }
    all.push_back(std::move(entry));
  }
  for (const bool again : {false, true})
    for (const Entry &entry : all) {
      if (again && isUninstalled(*entry.constraint, builder))
        continue;
      if (entry.variations)
        addProperties(*entry.constraint, entry.variations->variations);
      for (const document::Node *view : entry.views)
        add(*view);
    }
}

void index(const document::Node &node, const document::Document &document,
           std::map<const document::Node *,
                    std::vector<const document::Node *>> &about) {
  if (node.getName() == "constraint")
    for (const char *item : {"firstItem", "secondItem"})
      if (const std::string *id = document::findValue(node, item))
        if (const document::Node *view = document.find(*id))
          about[view].push_back(&node);
  for (const document::Node *child : node.getChildren())
    index(*child, document, about);
}

// What Apple's ibtool writes for constraints about a masked subview that no
// mask of constraints names was not measured in every form. Supported: the
// subview has no constraints or subviews of its own, and each constraint about
// it is one of 'node' that the mask of constraints of the same key includes or
// excludes as the mask of subviews does the view.
bool Storages::takesAlong(const document::Node &node) {
  if (!indexed) {
    indexed = true;
    index(root, builder.getPass().document, about);
  }
  const Note &note = *static_cast<const Note *>(builder.findNote(node));
  for (const auto &views : note.subviewMasks) {
    Mask listed;
    for (const auto &constraints : note.constraintMasks)
      if (constraints.first.getRank() == views.first.getRank())
        listed = constraints.second;
    for (const bool include : {true, false}) {
      const std::vector<const document::Node *> &names =
          include ? listed.included : listed.excluded;
      const std::set<const document::Node *> named(names.begin(), names.end());
      for (const document::Node *view :
           include ? views.second.included : views.second.excluded) {
        if (!getCandidates(*view, "constraints").empty() ||
            !getCandidates(*view, "subviews").empty())
          return false;
        for (const document::Node *constraint : about[view])
          if (!named.count(constraint))
            return false;
      }
    }
  }
  return true;
}

// The storages for the masks of 'node'.
void Storages::addMask(const document::Node &node) {
  document::Problems &problems = builder.getPass().problems;
  resources::Graph &graph = builder.getGraph();
  const Note *note = static_cast<const Note *>(builder.findNote(node));
  const std::vector<const document::Node *> subviews =
      getCandidates(node, "subviews");
  for (const bool views : {true, false}) {
    std::vector<std::pair<Traits, Mask>> masks =
        views ? note->subviewMasks : note->constraintMasks;
    if (masks.empty())
      continue;
    // Only the subviews of a plain view were measured.
    if (views && (node.getName() != "view" || !takesAlong(node))) {
      problems.add(node, "A mask of subviews of this kind is not supported.");
      continue;
    }
    std::stable_sort(masks.begin(), masks.end(),
                     [](const std::pair<Traits, Mask> &a,
                        const std::pair<Traits, Mask> &b) {
                       return a.first.getRank() < b.first.getRank();
                     });
    std::vector<std::pair<const document::Node *, resources::Object *>> all;
    if (views) {
      for (const document::Node *view : subviews)
        if (resources::Object *object = builder.findObject(*view))
          all.emplace_back(view, object);
    } else {
      all = note->constraints;
    }
    std::vector<resources::Object *> objects;
    for (const auto &entry : all)
      objects.push_back(entry.second);
    const auto pick = [&](const std::vector<const document::Node *> &nodes) {
      const std::set<const document::Node *> named(nodes.begin(), nodes.end());
      std::vector<resources::Object *> picked;
      for (const auto &entry : all)
        if (named.count(entry.first))
          picked.push_back(entry.second);
      return picked;
    };
    // Placeholders are not among the objects. If they are all that the mask
    // for the default traits names, and there is no other one, Apple's ibtool
    // writes no storage.
    if (masks.size() == 1 && masks[0].first.isDefault() &&
        pick(masks[0].second.included).empty() &&
        pick(masks[0].second.excluded).empty())
      continue;
    resources::Object *records = graph.list("NSMutableArray");
    for (const auto &entry : masks) {
      resources::Object *record =
          graph.make("_UIRelationshipTraitStorageRecord",
                     "_UIRelationshipTraitStorageRecord");
      record->setObject("UITraitCollection", makeTraits(entry.first, builder));
      record->setObject("UIAddedObjects",
                        makeSet(pick(entry.second.included), "NSSet", builder));
      record->setObject("UIRemovedObjects",
                        makeSet(pick(entry.second.excluded), "NSSet", builder));
      records->append(record);
    }
    resources::Object *storage = graph.make("_UIRelationshipTraitStorage",
                                            "_UIRelationshipTraitStorage");
    resources::Object *object = builder.findObject(node);
    storage->setObject("UIObject", object);
    storage->setObject("UIKeyPath",
                       makeKeyPath(views ? "traitStorageSubviews"
                                         : "traitStorageConstraints",
                                   builder));
    storage->setObject("UIRecords", records);
    storage->setObject("UIRelationshipCandidates",
                       makeSet(objects, "NSOrderedSet", builder));
    list->append(storage);

    // The subviews of a mask are not among what the storages are about.
    describe(object);
    if (!views)
      for (const auto &entry : all)
        for (const char *item : {"firstItem", "secondItem"})
          if (const std::string *id = document::findValue(*entry.first, item))
            if (const document::Node *target =
                    builder.getPass().document.find(*id))
              describe(findListed(*target));
  }
}

void Storages::add(const document::Node &node) {
  if (node.getName() == "constraint")
    return;
  if (++visits > MaxVisits) {
    builder.getPass().problems.add(
        node, "Constraints to views this deep are not supported.");
    return;
  }
  const Note *note = static_cast<const Note *>(builder.findNote(node));
  if (note && !note->variations.empty()) {
    const bool compiled = builder.findObject(node) != nullptr;
    const std::vector<Property> properties = getProperties(node, builder);
    if (compiled) {
      addProperties(node, note->variations);
      addMask(node);
    }
    // Everything that a variation says has to be used.
    for (const Variation &variation : note->variations) {
      bool used = findMask(*variation.node, "constraints") ||
                  findMask(*variation.node, "subviews");
      for (const Property &property : properties)
        used = used || sets(*variation.node, property);
      if (!used || !compiled)
        document::Reader(*variation.node, builder.getPass().problems)
            .refuseElement("without a supported value is not supported");
    }
  }
  // The constants of a table view cell and of a cell whose content view has no
  // id come after the views, as the constraints do in the walk.
  bool constantsLast = node.getName() == "tableViewCell";
  for (const document::Node *child : node.getChildren())
    constantsLast = constantsLast || (node.getName() == "collectionViewCell" &&
                                      child->getKey() == "contentView" &&
                                      child->getName() == "view");
  if (!constantsLast)
    addConstants(node);
  for (const document::Node *child : node.getChildren())
    if (child->getName() == "subviews")
      for (const document::Node *view : child->getChildren())
        add(*view);
    else if (child->getKey() == "contentView")
      add(*child);
  if (node.getName() == "tableViewCell")
    addAgain(node);
  if (constantsLast)
    addConstants(node);
}

void Storages::addAgain(const document::Node &cell) {
  std::vector<const document::Node *> views;
  for (const document::Node *content : cell.getChildren())
    if (content->getKey() == "contentView")
      for (const document::Node *list : content->getChildren())
        if (list->getName() == "subviews")
          views.insert(views.end(), list->getChildren().begin(),
                       list->getChildren().end());
  std::stable_sort(views.begin(), views.end(),
                   [&](const document::Node *a, const document::Node *b) {
                     return getLabelRank(cell, *a, builder) <
                            getLabelRank(cell, *b, builder);
                   });
  for (const document::Node *view : views)
    add(*view);
}

void Storages::finish(resources::Object &lists) {
  if (list->getItems().empty())
    return;
  resources::Object *entry = builder.getGraph().make("_UITraitStorageList",
                                                     "_UITraitStorageList");
  entry->setObject("UITopLevelObject", &top);
  entry->setObject("UITraitStorages", list);
  entry->setObject("UIDescendants", makeSet(descendants, "NSSet", builder));
  lists.append(entry);
}

} // unnamed namespace

void addSizeClasses(const std::vector<const document::Node *> &roots,
                    nib::Builder &builder, resources::Object &lists) {
  for (const document::Node *root : roots)
    if (resources::Object *top = builder.findObject(*root)) {
      Storages storages(builder, *root, *top);
      storages.add(*root);
      storages.finish(lists);
    }
}

} // namespace uikit
