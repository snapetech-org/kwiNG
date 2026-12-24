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
function remoteTarget(uri) {
  if (!uri || uri.scheme !== "vscode-remote" || typeof uri.authority !== "string")
    throw Error("Select a Remote SSH workspace.");
  const match = /^ssh-remote\+([A-Za-z0-9_][A-Za-z0-9_.-]{0,254})$/.exec(uri.authority);
  if (!match || /^(?:7b|5b)[a-f0-9]{6,}$/i.test(match[1]))
    throw Error("This remote authority is not a literal SSH alias. Open a reviewed SSH connection in kwiNG instead.");
  const directory = uri.path;
  if (typeof directory !== "string" || directory.length > 4096 || !directory.startsWith("/") ||
      /^\/[A-Za-z]:/.test(directory) || /[\u0000-\u001f\u007f-\u009f\u061c\u200e\u200f\u202a-\u202e\u2066-\u2069]/u.test(directory) ||
      directory.split("/").includes(".."))
    throw Error("Select an absolute POSIX remote directory without control characters or traversal.");
  return {alias:match[1], directory};
}
function remoteArguments(target, newTab=true) {
  const reviewed = remoteTarget({scheme:"vscode-remote", authority:"ssh-remote+"+target.alias,path:target.directory});
  return [...(newTab ? ["--new-tab"] : []), "--ssh-project", reviewed.alias, "--remote-workdir", reviewed.directory];
}
module.exports = {targetDirectory, launchArguments, remoteTarget, remoteArguments};
