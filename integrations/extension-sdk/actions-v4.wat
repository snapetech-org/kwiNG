;; SPDX-License-Identifier: MIT
(module
  (import "wasi_snapshot_preview1" "fd_write" (func $write (param i32 i32 i32 i32) (result i32)))
  (import "wasi_snapshot_preview1" "fd_read" (func $read (param i32 i32 i32 i32) (result i32)))
  (memory (export "memory") 1)
  (data (i32.const 32) "{\22version\22:4,\22message\22:\22pane fixture\22,\22actions\22:[{\22id\22:\22host\22,\22kind\22:\22save-host\22,\22label\22:\22SDK v4 host fixture\22,\22value\22:\22example.invalid\22},{\22id\22:\22watch\22,\22kind\22:\22save-composed-watch\22,\22label\22:\22SDK v4 watch fixture\22,\22value\22:\22{\5c\22terms\5c\22:[\5c\22READY\5c\22,\5c\22DONE\5c\22],\5c\22mode\5c\22:\5c\22ordered\5c\22,\5c\22repeat\5c\22:false}\22},{\22id\22:\22serial\22,\22kind\22:\22save-serial-profile\22,\22label\22:\22SDK v4 serial fixture\22,\22value\22:\22{\5c\22baud\5c\22:115200,\5c\22dataBits\5c\22:8,\5c\22stopBits\5c\22:1,\5c\22parity\5c\22:\5c\22n\5c\22,\5c\22flow\5c\22:\5c\22n\5c\22}\22},{\22id\22:\22shell\22,\22kind\22:\22open-local-shell\22,\22label\22:\22Local shell\22,\22value\22:\22/tmp\22},{\22id\22:\22ssh\22,\22kind\22:\22connect-ssh\22,\22label\22:\22SSH session\22,\22value\22:\22example.invalid\22}]}")
  (data (i32.const 2048) "\22scope\22:\22reviewed-pane\22")
  (data (i32.const 2071) "\22metadata\22:{")
  (data (i32.const 2083) "\22sshMetadataAvailable\22:")
  (data (i32.const 2106) "\22columns\22:")
  (data (i32.const 2116) "\22rows\22:")
  (data (i32.const 2123) "\22alternateScreen\22:")
  ;; Exact byte substrings of the reviewed request; no guest access to a pane ID.
  (func $contains (param $len i32) (param $needle i32) (param $n i32) (result i32)
    (local $i i32) (local $j i32)
    (block $missing
      (loop $scan
        (br_if $missing (i32.gt_u (i32.add (local.get $i) (local.get $n)) (local.get $len)))
        (local.set $j (i32.const 0))
        (block $next
          (loop $check
            (if (i32.eq (local.get $j) (local.get $n)) (then (return (i32.const 1))))
            (br_if $next (i32.ne
                (i32.load8_u (i32.add (i32.const 8192) (i32.add (local.get $i) (local.get $j))))
                (i32.load8_u (i32.add (local.get $needle) (local.get $j)))))
            (local.set $j (i32.add (local.get $j) (i32.const 1)))
            (br $check)))
        (local.set $i (i32.add (local.get $i) (i32.const 1)))
        (br $scan)))
    (i32.const 0))
  (func (export "_start")
    (i32.store (i32.const 0) (i32.const 8192))
    (i32.store (i32.const 4) (i32.const 4096))
    (if (call $read (i32.const 0) (i32.const 0) (i32.const 1) (i32.const 8)) (then unreachable))
    (if (i32.lt_u (i32.load (i32.const 8)) (i32.const 50)) (then unreachable))
    (if (i32.eqz (call $contains (i32.load (i32.const 8)) (i32.const 2048) (i32.const 23))) (then unreachable))
    (if (i32.eqz (call $contains (i32.load (i32.const 8)) (i32.const 2071) (i32.const 12))) (then unreachable))
    (if (i32.eqz (call $contains (i32.load (i32.const 8)) (i32.const 2083) (i32.const 23))) (then unreachable))
    (if (i32.eqz (call $contains (i32.load (i32.const 8)) (i32.const 2106) (i32.const 10))) (then unreachable))
    (if (i32.eqz (call $contains (i32.load (i32.const 8)) (i32.const 2116) (i32.const 7))) (then unreachable))
    (if (i32.eqz (call $contains (i32.load (i32.const 8)) (i32.const 2123) (i32.const 18))) (then unreachable))
    (i32.store (i32.const 0) (i32.const 32))
    (i32.store (i32.const 4) (i32.const 622))
    (if (call $write (i32.const 1) (i32.const 0) (i32.const 1) (i32.const 8)) (then unreachable))))
