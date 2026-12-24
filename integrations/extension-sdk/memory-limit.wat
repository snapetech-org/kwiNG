;; SPDX-License-Identifier: MIT
(module
  (import "wasi_snapshot_preview1" "fd_write" (func $write (param i32 i32 i32 i32) (result i32)))
  ;; Initial memory exceeds 32 MiB. If admitted, it emits an otherwise
  ;; valid v1 draft, so rejection tests the memory gate rather than JSON.
  (memory (export "memory") 513)
  (data (i32.const 32) "{\22version\22:1,\22draft\22:\22memory limit bypass\22}")
  (func (export "_start")
    (i32.store (i32.const 0) (i32.const 32))
    (i32.store (i32.const 4) (i32.const 43))
    (drop (call $write (i32.const 1) (i32.const 0) (i32.const 1) (i32.const 8)))))
