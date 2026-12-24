;; SPDX-License-Identifier: MIT
(module
  ;; Initial memory exceeds 32 MiB. A conforming host must refuse it.
  (memory (export "memory") 513)
  (func (export "_start")))
