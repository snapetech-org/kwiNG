// SPDX-License-Identifier: MIT
"use strict";
const vscode = require("vscode");
const {spawn} = require("node:child_process");
const path = require("node:path");
const os = require("node:os");
const {targetDirectory, launchArguments, remoteTarget, remoteArguments,wslTarget,wslArguments,containerDirectory,containerArguments} = require("./bridge.js");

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
async function chooseWorkspace(uri, transport) {
  const candidate = uri || vscode.window.activeTextEditor?.document.uri;
  const folder = candidate && vscode.workspace.getWorkspaceFolder(candidate);
  const eligible = f => transport ? f.uri.scheme==="vscode-remote" &&
    (transport==="ssh"?f.uri.authority.startsWith("ssh-remote+"):transport==="wsl"?f.uri.authority.startsWith("wsl+"):
      /^(?:dev-container|attached-container)\+/.test(f.uri.authority)) : f.uri.scheme==="file";
  if(folder && eligible(folder)) return folder.uri;
  const choices=(vscode.workspace.workspaceFolders||[]).filter(eligible);
  if(choices.length===1)return choices[0].uri;
  if(choices.length>1)return (await vscode.window.showQuickPick(choices.map(f=>({label:f.name,description:transport?f.uri.path:f.uri.fsPath,uri:f.uri})),{placeHolder:transport?"Select a remote workspace":"Select a local workspace"}))?.uri;
}
async function openRemote(uri) {
  try {
    const directory=await chooseWorkspace(uri,"ssh");
    if(!directory)return vscode.window.showWarningMessage("Select a Remote SSH workspace. Use the dedicated WSL or Dev Container command for other transports.");
    const target=remoteTarget(directory);
    const answer=await vscode.window.showWarningMessage("Open a new SSH connection from your local kwiNG?",
      {modal:true,detail:"SSH alias: "+target.alias+"\nRemote directory: "+target.directory+"\nYou will authenticate through your installed OpenSSH client. Verify the alias against your local SSH configuration. No editor credentials are forwarded."},
      "Open SSH terminal");
    if(answer!=="Open SSH terminal")return;
    launch(remoteArguments(target,true),os.homedir());
  } catch(error) { vscode.window.showErrorMessage("Could not open remote terminal: "+error.message); }
}
async function openWsl(uri) {
  try {
    if(process.platform!=="win32")return vscode.window.showWarningMessage("WSL project launch requires the local Windows editor and kwiNG.");
    const selected=await chooseWorkspace(uri,"wsl");
    if(!selected)return vscode.window.showWarningMessage("Select a WSL workspace.");
    const target=wslTarget(selected);
    const approval=await vscode.window.showWarningMessage("Open a new WSL terminal?",{modal:true,detail:"Distribution: "+target.distro+"\nDirectory: "+target.directory+"\nRuns through your local WSL installation."},"Open WSL terminal");
    if(approval==="Open WSL terminal")launch(wslArguments(target),os.homedir());
  }catch(error){vscode.window.showErrorMessage("Could not open WSL project: "+error.message);}
}
async function openContainer(uri) {
  try {
    const selected=await chooseWorkspace(uri,"container");
    if(!selected)return vscode.window.showWarningMessage("Select a Dev Container workspace.");
    const directory=containerDirectory(selected);
    const runtime=await vscode.window.showQuickPick(["docker","podman"],{placeHolder:"Choose the installed container runtime on your desktop"});
    if(!runtime)return;
    const context=await vscode.window.showInputBox({title:runtime==="docker"?"Docker context":"Podman connection",prompt:"Enter the exact context/connection you trust. For local Podman on Linux, enter local.",
      validateInput:value=>/^[A-Za-z0-9][A-Za-z0-9_.-]{0,79}$/.test(value)?undefined:"Enter a literal context or connection name."});
    if(!context)return;
    const container=await vscode.window.showInputBox({title:"Running container ID",prompt:"Find the exact container ID in the selected runtime. Opaque editor authority is not used.",
      validateInput:value=>/^[a-f0-9]{12,64}$/.test(value)?undefined:"Enter 12–64 lowercase hexadecimal characters."});
    if(!container)return;
    const args=containerArguments({runtime,context,container,directory});
    if(runtime==="podman"&&context==="local"&&process.platform!=="linux")throw Error("Use an explicit Podman machine connection on Windows or macOS.");
    const approval=await vscode.window.showWarningMessage("Open a new terminal in this container?",{modal:true,
      detail:"Runtime: "+runtime+"\nContext/connection: "+context+"\nContainer ID: "+container+"\nDirectory: "+directory+"\nThe editor does not authenticate or resolve this target."},"Open container terminal");
    if(approval==="Open container terminal")launch(args,os.homedir());
  }catch(error){vscode.window.showErrorMessage("Could not open container project: "+error.message);}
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
    vscode.commands.registerCommand("kwing.openRemoteSsh", uri=>openRemote(uri)),
    vscode.commands.registerCommand("kwing.openWsl",uri=>openWsl(uri)),
    vscode.commands.registerCommand("kwing.openContainer",uri=>openContainer(uri)));
}
module.exports = {activate};
