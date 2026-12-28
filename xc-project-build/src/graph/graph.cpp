/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


#include "graph/graph.h"

#include <map>
#include <algorithm>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"

namespace graph {
namespace {

typedef std::pair<const project::Project *, const project::Target *> Key;

// The project whose path is that of the file reference of another
// project (containerPortal of a proxy).
const project::Project *
findProjectByReference(const std::vector<project::Project> &projects,
                       const project::Project &from,
                       const std::string &referenceID) {
  if (referenceID == from.id)
    return &from;

  project::Location location;

  if (!project::locate(from, referenceID, location))
    return nullptr;

  const std::string path = platform::getAbsolutePath(
      location.base.empty()
          ? location.path
          : util::joinPath(from.sourceRoot(), location.path));
  const std::string real = util::getRealPath(path);

  for (const project::Project &project : projects) {
    if (util::getRealPath(project.path) == real)
      return &project;
  }

  return nullptr;
}

struct Builder {
  const std::vector<project::Project> &projects;
  bool implicitDependencies;
  Graph &graph;
  const DependencyFilter &filter;
  std::map<Key, size_t> indexes;

  Builder(const std::vector<project::Project> &all, bool implicit,
          Graph &result, const DependencyFilter &applies)
      : projects(all), implicitDependencies(implicit), graph(result),
        filter(applies) {}

  Key findByProxy(const project::Project &from,
                  const std::string &proxyID) const {
    const Root found = resolveProxy(projects, from, proxyID);
    return Key(found.project, found.target);
  }

  Key findInProject(const std::string &path,
                    const std::string &targetID) const {
    for (const project::Project &project : projects) {
      auto target = project.targetObjects.find(targetID);

      if (project.path == path && target != project.targetObjects.end())
        return Key(&project, &target->second);
    }

    return Key(nullptr, nullptr);
  }

  // The target whose product a file reference is, else the first target of
  // the projects with a product of that file name.
  Key findProductOwner(const project::Project &from,
                       const std::string &referenceID,
                       const std::string &fileName) {
    for (const project::Target *target : from.getTargets()) {
      if (target->productReference == referenceID)
        return Key(&from, target);
    }

    for (const project::Project &project : projects) {
      for (const project::Target *target : project.getTargets()) {
        auto ref = project.fileReferences.find(target->productReference);

        if (ref != project.fileReferences.end() &&
            util::getBaseName(ref->second.path) == fileName)
          return Key(&project, target);
      }
    }

    return Key(nullptr, nullptr);
  }

  std::vector<Key> getExplicitDependencies(const Key &key) {
    std::vector<Key> keys;
    const project::Project &project = *key.first;

    for (const std::string &id : key.second->dependencies) {
      auto dependency = project.targetDependencies.find(id);

      if (dependency == project.targetDependencies.end())
        continue;

      if (!dependency->second.platformFilters.empty() && filter &&
          !filter(project, *key.second, dependency->second))
        continue;

      Key found(nullptr, nullptr);
      auto target = project.targetObjects.find(dependency->second.target);

      if (!dependency->second.packageProject.empty())
        found = findInProject(dependency->second.packageProject,
                              dependency->second.target);
      else if (target != project.targetObjects.end())
        found = Key(&project, &target->second);
      else if (!dependency->second.targetProxy.empty())
        found = findByProxy(project, dependency->second.targetProxy);

      if (found.second)
        keys.push_back(found);
      else
        graph.warnings.push_back("target '" + key.second->name +
                                 "': cannot find the dependency " + id);
    }

    return keys;
  }

  std::vector<Key> getImplicitDependencies(const Key &key) {
    std::vector<Key> keys;
    const project::Project &project = *key.first;

    for (const project::BuildPhase *phase :
         getPhases(project, *key.second)) {
      if (phase->type != project::FRAMEWORKS)
        continue;

      for (const std::string &fileID : phase->files) {
        auto file = project.buildFiles.find(fileID);

        if (file == project.buildFiles.end())
          continue;

        auto ref = project.fileReferences.find(file->second.fileRef);

        if (ref == project.fileReferences.end())
          continue;

        Key found(nullptr, nullptr);

        if (ref->second.isa == "PBXReferenceProxy")
          found = findByProxy(project, ref->second.remoteRef);
        else if (ref->second.sourceTree == "BUILT_PRODUCTS_DIR")
          found = findProductOwner(project, ref->first,
                                   util::getBaseName(ref->second.path));

        if (found.second && found != key)
          keys.push_back(found);
      }
    }

    return keys;
  }

  size_t addNode(const Key &key, bool requested) {
    auto it = indexes.find(key);

    if (it != indexes.end()) {
      graph.nodes[it->second].requested |= requested;
      return it->second;
    }

    const size_t index = graph.nodes.size();
    indexes[key] = index;
    Node node;
    node.project = key.first;
    node.target = key.second;
    node.requested = requested;
    graph.nodes.push_back(node);

    std::vector<Key> dependencies = getExplicitDependencies(key);

    if (implicitDependencies) {
      for (const Key &implicit : getImplicitDependencies(key)) {
        bool known = false;

        for (const Key &explicitKey : dependencies)
          known |= explicitKey == implicit;

        if (!known)
          dependencies.push_back(implicit);
      }
    }

    for (const Key &dependency : dependencies) {
      const size_t dependencyIndex = addNode(dependency, false);
      graph.nodes[index].dependencies.push_back(dependencyIndex);
    }

    return index;
  }

  // Depth first: dependencies before the node. state: 0 new, 1 on the
  // stack, 2 done. A cycle sets error and leaves out its last edge.
  void visit(size_t index, std::vector<int> &state, std::string &error) {
    if (state[index] == 2)
      return;

    if (state[index] == 1) {
      if (error.empty())
        error = "The target '" + graph.nodes[index].target->name +
                "' depends on itself through its dependencies.";

      return;
    }

    state[index] = 1;

    for (size_t dependency : graph.nodes[index].dependencies)
      visit(dependency, state, error);

    state[index] = 2;
    graph.order.push_back(index);
  }
};

} // unnamed namespace

bool buildGraph(const std::vector<Root> &roots,
                const std::vector<project::Project> &projects,
                bool implicitDependencies, Graph &graph, std::string &error,
                const DependencyFilter &filter) {
  graph = Graph();
  Builder builder(projects, implicitDependencies, graph, filter);
  std::vector<size_t> rootIndexes;

  for (const Root &root : roots)
    rootIndexes.push_back(
        builder.addNode(Key(root.project, root.target), /*requested=*/true));

  // Apple's xcodebuild 26.6 builds independent targets in descending
  // order of their names, not in the order of the project (measured with
  // -alltargets -jobs 1 and three projects of three or four targets).
  std::stable_sort(rootIndexes.begin(), rootIndexes.end(),
                   [&graph](size_t a, size_t b) {
                     return graph.nodes[a].target->name >
                            graph.nodes[b].target->name;
                   });

  std::vector<int> state(graph.nodes.size(), 0);
  error.clear();

  for (size_t index : rootIndexes)
    builder.visit(index, state, error);

  return error.empty();
}

std::vector<const project::BuildPhase *>
getPhases(const project::Project &project, const project::Target &target) {
  std::vector<const project::BuildPhase *> phases;

  for (const std::string &id : target.buildPhases) {
    auto it = project.buildPhases.find(id);

    if (it != project.buildPhases.end())
      phases.push_back(&it->second);
  }

  return phases;
}

Root resolveProxy(const std::vector<project::Project> &projects,
                  const project::Project &from, const std::string &proxyID) {
  auto proxy = from.itemProxies.find(proxyID);

  if (proxy == from.itemProxies.end())
    return Root{nullptr, nullptr};

  const project::Project *project =
      findProjectByReference(projects, from, proxy->second.containerPortal);

  if (!project)
    return Root{nullptr, nullptr};

  auto target = project->targetObjects.find(
      proxy->second.remoteGlobalIDString);

  if (target != project->targetObjects.end())
    return Root{project, &target->second};

  // The proxy of a PBXReferenceProxy names the product, and remoteInfo can
  // be an earlier name of the target.
  for (const project::Target *product : project->getTargets()) {
    if (product->productReference == proxy->second.remoteGlobalIDString)
      return Root{project, product};
  }

  return Root{project, project->findTarget(proxy->second.remoteInfo)};
}

} // namespace graph
