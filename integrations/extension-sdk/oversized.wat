;; SPDX-License-Identifier: MIT
(module
  (import "wasi_snapshot_preview1" "fd_write" (func $write (param i32 i32 i32 i32) (result i32)))
  (memory (export "memory") 1)
  (data (i32.const 32) "{\22version\22:1,\22draft\22:\22output limit bypass\22}")
  (func (export "_start")
    ;; Valid JSON preceded by excessive JSON whitespace. A host must not
    ;; accept it because of the byte bound, not because of invalid JSON.
    (memory.fill (i32.const 1024) (i32.const 32) (i32.const 40000))
    (i32.store (i32.const 0) (i32.const 1024))
    (i32.store (i32.const 4) (i32.const 40000))
    (drop (call $write (i32.const 1) (i32.const 0) (i32.const 1) (i32.const 8)))
    (i32.store (i32.const 0) (i32.const 32))
    (i32.store (i32.const 4) (i32.const 43))
    (drop (call $write (i32.const 1) (i32.const 0) (i32.const 1) (i32.const 8)))))
