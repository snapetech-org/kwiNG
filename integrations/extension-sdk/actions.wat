;; SPDX-License-Identifier: MIT
(module
  (import "wasi_snapshot_preview1" "fd_write" (func $write (param i32 i32 i32 i32) (result i32)))
  (import "wasi_snapshot_preview1" "environ_sizes_get" (func $env (param i32 i32) (result i32)))
  (import "wasi_snapshot_preview1" "fd_prestat_get" (func $prestat (param i32 i32) (result i32)))
  (memory (export "memory") 1)
  (data (i32.const 32) "{\22version\22:2,\22message\22:\22action fixture\22,\22facts\22:[{\22label\22:\22Check\22,\22value\22:\22passed\22}],\22actions\22:[{\22id\22:\22copy\22,\22kind\22:\22copy-text\22,\22label\22:\22Copy report\22,\22value\22:\22extension report\22},{\22id\22:\22paste\22,\22kind\22:\22paste-draft\22,\22label\22:\22Paste reviewed draft\22,\22value\22:\22printf fixture\22},{\22id\22:\22docs\22,\22kind\22:\22open-https\22,\22label\22:\22Read documentation\22,\22value\22:\22https://example.org/docs\22}]}")
  (func (export "_start")
    (if (call $env (i32.const 12) (i32.const 16)) (then unreachable))
    (if (i32.load (i32.const 12)) (then unreachable))
    (if (i32.eqz (call $prestat (i32.const 3) (i32.const 20))) (then unreachable))
    (i32.store (i32.const 0) (i32.const 32))
    (i32.store (i32.const 4) (i32.const 369))
    (drop (call $write (i32.const 1) (i32.const 0) (i32.const 1) (i32.const 8)))))
