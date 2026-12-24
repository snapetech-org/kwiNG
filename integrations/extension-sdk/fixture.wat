;; SPDX-License-Identifier: MIT
(module
  (import "wasi_snapshot_preview1" "fd_write" (func $write (param i32 i32 i32 i32) (result i32)))
  (import "wasi_snapshot_preview1" "environ_sizes_get" (func $environ (param i32 i32) (result i32)))
  (import "wasi_snapshot_preview1" "fd_prestat_get" (func $prestat (param i32 i32) (result i32)))
  (memory (export "memory") 1)
  (data (i32.const 32) "{\22version\22:1,\22message\22:\22fixture\22,\22draft\22:\22git status\22}")
  (func (export "_start")
    ;; A reviewed module must not receive the host environment or a preopened folder.
    (if (call $environ (i32.const 12) (i32.const 16)) (then unreachable))
    (if (i32.load (i32.const 12)) (then unreachable))
    (if (i32.eqz (call $prestat (i32.const 3) (i32.const 20))) (then unreachable))
    (i32.store (i32.const 0) (i32.const 32))
    (i32.store (i32.const 4) (i32.const 54))
    (drop (call $write (i32.const 1) (i32.const 0) (i32.const 1) (i32.const 8)))))
