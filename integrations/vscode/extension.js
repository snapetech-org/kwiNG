// SPDX-License-Identifier: MIT
"use strict";
const vscode = require("vscode");
const {spawn} = require("node:child_process");
const path = require("node:path");
const os = require("node:os");
const {targetDirectory, launchArguments, remoteTarget, remoteArguments} = require("./bridge.js");

function executable() {
  const config = vscode.workspace.getConfiguration("kwing").inspect("executable");
  const command = config?.globalValue || config?.defaultValue || "kwing";
  if (!path.isAbsolute(command) && command !== "kwing" && command !== "kwing.exe")
    throw Error("Configure an absolute executable path in user settings.");
  return command;
}
function launch(args,cwd) {
  const child=spawn(executable(),args,{shell:false,detached:true,stdio:"ignore",cwd,windowsHide:true});
  child.once("error", e => vscode.window.showErrorMessage("Could not start kwiNG: "+e.message));
  child.unref();
}
async function chooseWorkspace(uri, remote) {
  const candidate = uri || vscode.window.activeTextEditor?.document.uri;
  const folder = candidate && vscode.workspace.getWorkspaceFolder(candidate);
  const eligible = f => remote ? f.uri.scheme==="vscode-remote" && f.uri.authority.startsWith("ssh-remote+") : f.uri.scheme==="file";
  if(folder && eligible(folder)) return folder.uri;
  const choices=(vscode.workspace.workspaceFolders||[]).filter(eligible);
  if(choices.length===1)return choices[0].uri;
  if(choices.length>1)return (await vscode.window.showQuickPick(choices.map(f=>({label:f.name,description:remote?f.uri.authority+" "+f.uri.path:f.uri.fsPath,uri:f.uri})),{placeHolder:remote?"Select an SSH workspace":"Select a local workspace"}))?.uri;
}
async function openRemote(uri) {
  try {
    const directory=await chooseWorkspace(uri,true);
    if(!directory)return vscode.window.showWarningMessage("Select a Remote SSH workspace. Container and WSL authorities are not automatically mapped.");
    const target=remoteTarget(directory);
    const answer=await vscode.window.showWarningMessage("Open a new SSH connection from your local kwiNG?",
      {modal:true,detail:"SSH alias: "+target.alias+"\nRemote directory: "+target.directory+"\nYou will authenticate through your installed OpenSSH client. Verify the alias against your local SSH configuration. No editor credentials are forwarded."},
      "Open SSH terminal");
    if(answer!=="Open SSH terminal")return;
    launch(remoteArguments(target,true),os.homedir());
  } catch(error) { vscode.window.showErrorMessage("Could not open remote terminal: "+error.message); }
}
async function openWorkspace(uri){
  const folder=await chooseWorkspace(uri,false);
  if(!folder)return vscode.window.showWarningMessage("Select a local workspace folder.");
  return open(folder,true);
}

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
    launch(launchArguments(directory,newTab),directory);
  } catch (error) {
    vscode.window.showErrorMessage("Could not open local terminal: "+error.message);
  }
}
function activate(context) {
  context.subscriptions.push(
    vscode.commands.registerCommand("kwing.openTab", uri => open(uri,true)),
    vscode.commands.registerCommand("kwing.openWindow", uri => open(uri,false)),
    vscode.commands.registerCommand("kwing.openWorkspace", uri=>openWorkspace(uri)),
    vscode.commands.registerCommand("kwing.openRemoteSsh", uri=>openRemote(uri)));
}
module.exports = {activate};
