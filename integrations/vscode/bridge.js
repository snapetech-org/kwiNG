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
  return {alias:match[1], directory:posixDirectory(uri.path)};
}
function posixDirectory(directory) {
  if (typeof directory !== "string" || directory.length > 4096 || !directory.startsWith("/") ||
      /^\/[A-Za-z]:/.test(directory) || /[\u0000-\u001f\u007f-\u009f\u061c\u200e\u200f\u202a-\u202e\u2066-\u2069]/u.test(directory) ||
      directory.split("/").includes(".."))
    throw Error("Select an absolute POSIX remote directory without control characters or traversal.");
  return directory;
}
function remoteArguments(target, newTab=true) {
  const reviewed = remoteTarget({scheme:"vscode-remote", authority:"ssh-remote+"+target.alias,path:target.directory});
  return [...(newTab ? ["--new-tab"] : []), "--ssh-project", reviewed.alias, "--remote-workdir", reviewed.directory];
}
function wslTarget(uri) {
  if (!uri || uri.scheme!=="vscode-remote" || typeof uri.authority!=="string")
    throw Error("Select a WSL workspace.");
  const match=/^wsl\+([A-Za-z0-9][A-Za-z0-9._-]{0,79})$/.exec(uri.authority);
  if(!match) throw Error("Select a literal WSL distribution name.");
  return {distro:match[1],directory:posixDirectory(uri.path)};
}
function wslArguments(target,newTab=true) {
  const reviewed=wslTarget({scheme:"vscode-remote",authority:"wsl+"+target.distro,path:target.directory});
  return [...(newTab?["--new-tab"]:[]),"--wsl-project",reviewed.distro,"--remote-workdir",reviewed.directory];
}
function containerDirectory(uri) {
  if(!uri || uri.scheme!=="vscode-remote" || typeof uri.authority!=="string" ||
      !/^(?:dev-container|attached-container)\+[^\s]+$/.test(uri.authority))
    throw Error("Select a Dev Container workspace.");
  return posixDirectory(uri.path);
}
function containerArguments(target,newTab=true) {
  const {runtime,context,container,directory}=target;
  if(!["docker","podman"].includes(runtime) || typeof context!=="string" ||
      !/^[A-Za-z0-9][A-Za-z0-9_.-]{0,79}$/.test(context) || typeof container!=="string" || !/^[a-f0-9]{12,64}$/.test(container))
    throw Error("Supply the exact runtime, context/connection and hexadecimal container ID.");
  return [...(newTab?["--new-tab"]:[]),"--container-project",container,"--container-runtime",runtime,
    "--container-context",context,"--remote-workdir",posixDirectory(directory)];
}
module.exports = {targetDirectory, launchArguments, remoteTarget, remoteArguments,wslTarget,wslArguments,containerDirectory,containerArguments};
