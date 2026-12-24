// SPDX-License-Identifier: MIT
"use strict";
// Executed by a real VS Code extension host, with an isolated user profile.
// The stand-in executable records argv and cwd; it never runs a shell command.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const vscode = require("vscode");
async function run() {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), "kwing-host & "));
  const record = path.join(root, "record.json");
  const fixture = path.join(root, "kwing-fixture");
  const project = path.join(root, "project & local");
  const source = path.join(project, "document.txt");
  fs.mkdirSync(project);
  fs.writeFileSync(source, "fixture");
  fs.writeFileSync(fixture, "#!/usr/bin/env node\nrequire('node:fs').writeFileSync(" + JSON.stringify(record) +
    ", JSON.stringify({argv:process.argv.slice(2),cwd:process.cwd()}));\n", {mode:0o700});
  const config = vscode.workspace.getConfiguration("kwing");
  const previous = config.inspect("executable")?.globalValue;
  const extension = vscode.extensions.getExtension("snapetech.kwing-terminal");
  assert(extension, "extension must be registered in actual host");
  await extension.activate();
  try {
    await config.update("executable", fixture, vscode.ConfigurationTarget.Global);
    const canonical = fs.realpathSync(project);
    for (const [command, args] of [
      ["kwing.openTab", ["--new-tab","--workdir",canonical]],
      ["kwing.openWindow", ["--workdir",canonical]],
    ]) {
      if (fs.existsSync(record)) fs.unlinkSync(record);
      await vscode.commands.executeCommand(command, vscode.Uri.file(source));
      const deadline = Date.now()+10000;
      while (!fs.existsSync(record) && Date.now()<deadline) await new Promise(r=>setTimeout(r,50));
      assert(fs.existsSync(record), command+" did not launch the fixture");
      assert.deepEqual(JSON.parse(fs.readFileSync(record,"utf8")), {argv:args,cwd:canonical});
    }
    console.log("Real VS Code extension host: both project-launch commands passed");
  } finally {
    await config.update("executable", previous, vscode.ConfigurationTarget.Global);
    fs.rmSync(root,{recursive:true,force:true});
  }
}
module.exports = {run};
