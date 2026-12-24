// SPDX-License-Identifier: MIT
"use strict";
const path = require("node:path");
const fs = require("node:fs");
const os = require("node:os");
const {runTests} = require("@vscode/test-electron");
(async () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(),"kwing-editor-test-"));
  try {
    await runTests({
      version: process.env.KWI_VSCODE_VERSION || "stable",
      extensionDevelopmentPath: __dirname,
      extensionTestsPath: path.join(__dirname,"host-test.js"),
      launchArgs:["--user-data-dir",path.join(root,"user"),"--extensions-dir",path.join(root,"extensions"),
        "--disable-workspace-trust","--skip-welcome","--skip-release-notes","--disable-gpu"]
    });
  } finally {
    fs.rmSync(root,{recursive:true,force:true});
  }
})().catch(e=>{ console.error(e);process.exitCode=1; });
