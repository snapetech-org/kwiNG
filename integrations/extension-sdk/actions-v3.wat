;; SPDX-License-Identifier: MIT
(module
  (import "wasi_snapshot_preview1" "fd_write" (func $write (param i32 i32 i32 i32) (result i32)))
  (import "wasi_snapshot_preview1" "fd_read" (func $read (param i32 i32 i32 i32) (result i32)))
  (memory (export "memory") 1)
  (data (i32.const 32) "{\22version\22:3,\22message\22:\22workflow fixture\22,\22actions\22:[{\22id\22:\22snippet\22,\22kind\22:\22save-snippet\22,\22label\22:\22SDK v3 snippet fixture\22,\22value\22:\22printf 'fixture\5c\5cn'\22},{\22id\22:\22runbook\22,\22kind\22:\22save-runbook\22,\22label\22:\22SDK v3 runbook fixture\22,\22value\22:\22{\5c\22steps\5c\22:[{\5c\22label\5c\22:\5c\22Review\5c\22,\5c\22kind\5c\22:\5c\22note\5c\22,\5c\22text\5c\22:\5c\22fixture only\5c\22},{\5c\22label\5c\22:\5c\22Command\5c\22,\5c\22kind\5c\22:\5c\22command\5c\22,\5c\22text\5c\22:\5c\22printf 'must-not-run\5c\5c\5c\5cn'\5c\22}]}\22},{\22id\22:\22watch\22,\22kind\22:\22save-watch\22,\22label\22:\22SDK v3 watch fixture\22,\22value\22:\22SDK_V3_WATCH\22}]}")
  (func (export "_start")
    (i32.store (i32.const 0) (i32.const 8192))
    (i32.store (i32.const 4) (i32.const 4096))
    (if (call $read (i32.const 0) (i32.const 0) (i32.const 1) (i32.const 8)) (then unreachable))
    (if (i32.lt_u (i32.load (i32.const 8)) (i32.const 30)) (then unreachable))
    (i32.store (i32.const 0) (i32.const 32))
    (i32.store (i32.const 4) (i32.const 493))
    (if (call $write (i32.const 1) (i32.const 0) (i32.const 1) (i32.const 8)) (then unreachable))))
