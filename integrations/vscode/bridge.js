// SPDX-License-Identifier: MIT
"use strict";
const fs = require("node:fs");
const path = require("node:path");
function targetDirectory(file) {
  if (typeof file !== "string" || !path.isAbsolute(file)) throw Error("A local absolute path is required.");
  const resolved = fs.realpathSync(file);
  return fs.statSync(resolved).isDirectory() ? resolved : path.dirname(resolved);
}
function launchArguments(directory, newTab) {
  return [...(newTab ? ["--new-tab"] : []), "--workdir", directory];
}
module.exports = {targetDirectory, launchArguments};
