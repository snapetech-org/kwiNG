;; SPDX-FileCopyrightText: 2026 SnapeTech contributors
;; SPDX-License-Identifier: CC0-1.0

;;; kwing.el --- Open local Emacs projects in kwiNG -*- lexical-binding: t; -*-

(require 'project)

(defgroup kwing nil
  "Open local directories in kwiNG."
  :group 'tools)

(defcustom kwing-executable "kwing"
  "Executable used to launch kwiNG."
  :type 'string
  :group 'kwing)

(defun kwing--local-directory (directory)
  "Return canonical DIRECTORY, rejecting remote or missing directories."
  (when (file-remote-p directory)
    (user-error "kwiNG editor integration accepts local directories only"))
  (let ((canonical (file-truename (expand-file-name directory))))
    (unless (file-directory-p canonical)
      (user-error "Not a directory: %s" canonical))
    canonical))

(defun kwing-open-directory (directory)
  "Open DIRECTORY in a new kwiNG tab."
  (interactive (list (read-directory-name "Open directory in kwiNG: " nil nil t)))
  (let ((program (or (executable-find kwing-executable)
                     (user-error "Cannot find kwiNG executable: %s" kwing-executable)))
        (target (kwing--local-directory directory)))
    (let ((process (make-process
                    :name "kwing-open-directory"
                    :buffer nil
                    :command (list program "--new-tab" "--workdir" target)
                    :connection-type 'pipe
                    :noquery t)))
      (set-process-query-on-exit-flag process nil)
      process)))

(defun kwing-open-project ()
  "Open the current Emacs project root, or `default-directory', in kwiNG."
  (interactive)
  (let ((project (project-current nil)))
    (kwing-open-directory (if project (project-root project) default-directory))))

(defun kwing-open-buffer-directory ()
  "Open the current buffer's local directory in kwiNG."
  (interactive)
  (kwing-open-directory
   (if buffer-file-name (file-name-directory buffer-file-name) default-directory)))

(provide 'kwing)

;;; kwing.el ends here
