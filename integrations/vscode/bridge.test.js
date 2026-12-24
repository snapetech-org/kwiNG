// SPDX-License-Identifier: MIT
const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const {targetDirectory, launchArguments, remoteTarget, remoteArguments,wslTarget,wslArguments,containerDirectory,containerArguments} = require("./bridge");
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

test("reviewed Remote SSH project is not interpreted as a local filesystem path or command", () => {
  const target=remoteTarget({scheme:"vscode-remote",authority:"ssh-remote+example-host",path:"/srv/project & 'quoted'"});
  assert.deepEqual(target,{alias:"example-host",directory:"/srv/project & 'quoted'"});
  assert.deepEqual(remoteArguments(target),["--new-tab","--ssh-project","example-host","--remote-workdir","/srv/project & 'quoted'"]);
  for (const [authority,path] of [["ssh-remote+-oProxyCommand=bad","/work"],["wsl+ubuntu","/work"],["ssh-remote+7b22686f7374227d","/work"],["ssh-remote+host","relative"],["ssh-remote+host","/work/../private"],["ssh-remote+host","/C:/work"],["ssh-remote+host","/work\ncommand"]])
    assert.throws(()=>remoteTarget({scheme:"vscode-remote",authority,path}));
});

test("WSL and containers are reviewed as isolated remote targets",()=>{
  const target=wslTarget({scheme:"vscode-remote",authority:"wsl+Ubuntu-24.04",path:"/home/user/project & 'quoted'"});
  assert.deepEqual(wslArguments(target),["--new-tab","--wsl-project","Ubuntu-24.04","--remote-workdir","/home/user/project & 'quoted'"]);
  assert.throws(()=>wslTarget({scheme:"vscode-remote",authority:"wsl+--help",path:"/work"}));
  assert.throws(()=>wslTarget({scheme:"vscode-remote",authority:"wsl+Ubuntu",path:"/C:/work"}));
  const directory=containerDirectory({scheme:"vscode-remote",authority:"dev-container+opaque",path:"/work/project & 'quoted'"});
  const reviewed={runtime:"docker",context:"desktop-linux",container:"0123456789ab",directory};
  assert.deepEqual(containerArguments(reviewed),["--new-tab","--container-project","0123456789ab","--container-runtime","docker",
    "--container-context","desktop-linux","--remote-workdir",directory]);
  for(const invalid of [{runtime:"sh"},{context:"--host"},{container:"name"},{directory:"/work/../secret"},{directory:"/work\ncommand"}])
    assert.throws(()=>containerArguments({...reviewed,...invalid}));
  assert.throws(()=>containerDirectory({scheme:"vscode-remote",authority:"ssh-remote+host",path:"/work"}));
});
