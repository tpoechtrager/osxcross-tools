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


#ifndef OSXCROSS_XC_PROJECT_BUILD_GRAPH_GRAPH_H
#define OSXCROSS_XC_PROJECT_BUILD_GRAPH_GRAPH_H

// The targets to build and the order to build them in. A target depends
// on
//
//   - the targets of its PBXTargetDependency objects, also in other
//     projects of the workspace (through a PBXContainerItemProxy), and
//   - with implicit dependencies (a scheme's buildImplicitDependencies),
//     the targets whose products its Frameworks phase links, found by the
//     file name of the product or through a PBXReferenceProxy.

#include <functional>
#include <string>
#include <vector>

#include "project/project.h"

namespace graph {

struct Node {
  const project::Project *project;
  const project::Target *target;
  std::vector<size_t> dependencies; // indexes into Graph::nodes
  bool requested;                   // selected, not only a dependency
};

struct Graph {
  std::vector<Node> nodes;
  // The nodes in build order: every target after its dependencies, the
  // requested targets in descending order of their names otherwise.
  std::vector<size_t> order;
  // Dependencies that cannot be resolved.
  std::vector<std::string> warnings;
};

struct Root {
  const project::Project *project;
  const project::Target *target;
};

// Whether a target dependency with platform filters applies to the platform
// that the target is built for.
using DependencyFilter = std::function<bool(const project::Project &,
                                            const project::Target &,
                                            const project::TargetDependency &)>;

// Builds the graph of the roots and everything they depend on. projects
// are all projects that dependencies may point into. Without filter, all
// dependencies apply. False with a message if the dependencies form a
// cycle; the graph then has every node in its order.
bool buildGraph(const std::vector<Root> &roots,
                const std::vector<project::Project> &projects,
                bool implicitDependencies, Graph &graph, std::string &error,
                const DependencyFilter &filter = DependencyFilter());

// The target that a PBXContainerItemProxy of a project points to, by its id
// or by that of its product; null pointers if it cannot be found.
Root resolveProxy(const std::vector<project::Project> &projects,
                  const project::Project &from, const std::string &proxyID);

// The build phases of a target in their order.
std::vector<const project::BuildPhase *>
getPhases(const project::Project &project, const project::Target &target);

} // namespace graph

#endif // OSXCROSS_XC_PROJECT_BUILD_GRAPH_GRAPH_H
