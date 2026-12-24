// SPDX-License-Identifier: MIT
"use strict";
const vscode = require("vscode");
const {spawn} = require("node:child_process");
const path = require("node:path");
const {targetDirectory, launchArguments} = require("./bridge.js");

async function open(uri, newTab) {
  if (!uri || uri.scheme !== "file") {
    const active = vscode.window.activeTextEditor?.document.uri;
    if (active?.scheme === "file") uri = active;
    else {
      const local = (vscode.workspace.workspaceFolders || []).filter(f => f.uri.scheme === "file");
      if (local.length === 1) uri = local[0].uri;
      else if (local.length > 1) uri = (await vscode.window.showQuickPick(local.map(f => ({label:f.name, description:f.uri.fsPath, uri:f.uri})), {placeHolder:"Select a local project"}))?.uri;
    }
  }
  if (!uri || uri.scheme !== "file") return vscode.window.showWarningMessage("Select a local file or project; remote workspaces are not mapped to local paths.");
  try {
    const directory = targetDirectory(uri.fsPath);
    const config = vscode.workspace.getConfiguration("kwing").inspect("executable");
    const executable = config?.globalValue || config?.defaultValue || "kwing";
    if (!path.isAbsolute(executable) && executable !== "kwing" && executable !== "kwing.exe")
      throw Error("Configure an absolute executable path in user settings.");
    const child = spawn(executable, launchArguments(directory,newTab), {
      shell:false, detached:true, stdio:"ignore", cwd:directory, windowsHide:true
    });
    child.once("error", e => vscode.window.showErrorMessage("Could not start kwiNG: "+e.message));
    child.unref();
  } catch (error) {
    vscode.window.showErrorMessage("Could not open local terminal: "+error.message);
  }
}
function activate(context) {
  context.subscriptions.push(
    vscode.commands.registerCommand("kwing.openTab", uri => open(uri,true)),
    vscode.commands.registerCommand("kwing.openWindow", uri => open(uri,false)));
}
module.exports = {activate};
