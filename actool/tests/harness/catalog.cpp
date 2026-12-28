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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include "harness/catalog.h"

#include <algorithm>
#include <cstdio>

#include "common/formats/archive/file-source.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

const std::string Info = "\"info\":{\"author\":\"xcode\",\"version\":1}";

std::string path(const std::string &name) { return ut::tmpDir() + "/" + name; }

std::string write(const std::string &name, const std::string &content) {
  REQUIRE(ut::writeFile(path(name), content));
  return path(name);
}

std::string read(const std::string &name) {
  std::string content;
  REQUIRE(ut::readFile(path(name), content));
  return content;
}

void makeGroup(const std::string &folder) {
  write(folder + "/Contents.json", "{" + Info + "}");
}

std::string entry(const std::string &values) {
  return std::string("{\"idiom\":\"universal\"") +
         (values.empty() ? "" : ",") + values + "}";
}

void makeSet(const std::string &folder, const std::string &list,
             const std::vector<std::string> &entries) {
  std::string text = "{" + Info + ",\"" + list + "\":[";
  for (size_t i = 0; i < entries.size(); ++i)
    text += (i ? "," : "") + entries[i];
  write(folder + "/Contents.json", text + "]}");
}

std::string color(const std::string &red, const std::string &space) {
  return "\"color\":{\"color-space\":\"" + space +
         "\",\"components\":{\"red\":\"" + red +
         "\",\"green\":\"0.5\",\"blue\":\"0x80\",\"alpha\":\"1.000\"}}";
}

std::vector<std::string> arguments(const std::string &catalog,
                                   const std::string &out) {
  return {catalog,        "--compile",
          out,            "--platform",
          "macosx",       "--minimum-deployment-target",
          "11.0",         "--warnings",
          "--output-format", "human-readable-text"};
}

Result compile(const std::vector<std::string> &extra,
               const std::string &catalog, const std::string &out) {
  REQUIRE(ut::makeDirs(path(out)));
  std::vector<std::string> args = arguments(path(catalog), path(out));
  args.insert(args.end(), extra.begin(), extra.end());
  return runTool(args);
}

Result compileFor(const std::string &platform, const std::string &target,
                  const std::vector<std::string> &extra,
                  const std::string &catalog) {
  REQUIRE(ut::makeDirs(path("out")));
  std::vector<std::string> args = arguments(path(catalog), path("out"));
  args[4] = platform;
  args[6] = target;
  args.insert(args.end(), extra.begin(), extra.end());
  return runTool(args);
}

std::string dump(const std::string &name) {
  archive::FileSource source;
  std::string error, text;
  REQUIRE(source.open(path(name), error));
  image::CarReader reader(source);
  if (!reader.open(error) || !image::dumpCar(reader, text, error))
    FAIL(name + ": " + error);
  return text;
}

size_t count(const std::string &text, const std::string &part) {
  size_t found = 0;
  for (size_t at = text.find(part); at != std::string::npos;
       at = text.find(part, at + 1))
    ++found;
  return found;
}

std::string describe(const std::string &name) {
  archive::FileSource source;
  std::string error;
  REQUIRE(source.open(path("out/Assets.car"), error));
  image::CarReader reader(source);
  REQUIRE(reader.open(error));

  uint16_t identifier = 0;
  for (const image::CarFacet &facet : reader.getFacets())
    if (facet.name == name)
      identifier = facet.identifier;

  static const struct {
    uint16_t attribute;
    const char *name;
  } Attributes[] = {{image::CAR_SCALE, "scale"},
                    {image::CAR_IDIOM, "idiom"},
                    {image::CAR_SUBTYPE, "subtype"},
                    {image::CAR_DIRECTION, "direction"},
                    {image::CAR_APPEARANCE, "appearance"},
                    {image::CAR_WIDTH_CLASS, "width"},
                    {image::CAR_MEMORY, "memory"},
                    {image::CAR_GRAPHICS, "graphics"},
                    {image::CAR_GAMUT, "gamut"},
                    {image::CAR_LOCALIZATION, "locale"}};

  std::vector<std::string> lines;
  for (const image::CarRendition &rendition : reader.getRenditions()) {
    const auto found = rendition.key.find(image::CAR_IDENTIFIER);
    if (found == rendition.key.end() || found->second != identifier)
      continue;

    std::string line;
    for (const auto &attribute : Attributes) {
      const auto value = rendition.key.find(attribute.attribute);
      if (value != rendition.key.end())
        line += std::string(attribute.name) + "=" +
                std::to_string(value->second) + " ";
    }
    line += ":";
    if (rendition.color.components.empty()) {
      line += " " + rendition.name;
    } else {
      line += " " + std::to_string(rendition.color.space);
      for (double component : rendition.color.components) {
        char text[32];
        std::snprintf(text, sizeof(text), " %.9g", component);
        line += text;
      }
    }
    lines.push_back(line);
  }

  std::sort(lines.begin(), lines.end());
  std::string result;
  for (const std::string &line : lines)
    result += line + "\n";
  return result;
}

} // namespace harness
