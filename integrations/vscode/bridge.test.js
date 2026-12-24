// SPDX-License-Identifier: MIT
const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const {targetDirectory, launchArguments} = require("./bridge");
test("local file, directory and argument boundary", () => {
  const dir=fs.mkdtempSync(path.join(os.tmpdir(),"kwing bridge & "));
  try {
    const file=path.join(dir,"file.txt"); fs.writeFileSync(file,"");
    assert.equal(targetDirectory(file),fs.realpathSync(dir));
    assert.deepEqual(launchArguments(targetDirectory(dir),true),["--new-tab","--workdir",fs.realpathSync(dir)]);
    assert.deepEqual(launchArguments(targetDirectory(dir),false),["--workdir",fs.realpathSync(dir)]);
    assert.throws(()=>targetDirectory("relative"));
  } finally { fs.rmSync(dir,{recursive:true,force:true}); }
});
