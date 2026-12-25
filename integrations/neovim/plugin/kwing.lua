-- SPDX-FileCopyrightText: 2026 SnapeTech contributors
-- SPDX-License-Identifier: CC0-1.0

local function notify(message, level)
  vim.notify(message, level or vim.log.levels.INFO, { title = "kwiNG" })
end

local function launch(directory)
  local executable = vim.g.kwing_executable or "kwing"
  if type(executable) ~= "string" or executable == "" then
    notify("Set vim.g.kwing_executable to the kwiNG executable path.", vim.log.levels.ERROR)
    return
  end
  if vim.fn.executable(executable) ~= 1 then
    notify("Cannot find kwiNG executable: " .. executable, vim.log.levels.ERROR)
    return
  end

  local absolute = vim.fn.fnamemodify(directory, ":p")
  if vim.fn.isdirectory(absolute) ~= 1 then
    notify("Not a directory: " .. absolute, vim.log.levels.ERROR)
    return
  end

  local job = vim.fn.jobstart({ executable, "--new-tab", "--workdir", absolute }, { detach = true })
  if job <= 0 then
    notify("Could not start kwiNG (job error " .. job .. ").", vim.log.levels.ERROR)
  end
end

vim.api.nvim_create_user_command("KwiNG", function(options)
  local directory = options.args ~= "" and options.args or vim.fn.getcwd()
  launch(directory)
end, { nargs = "?", complete = "dir", desc = "Open a directory in kwiNG" })

vim.api.nvim_create_user_command("KwiNGBufDir", function()
  local filename = vim.api.nvim_buf_get_name(0)
  local directory = filename == "" and vim.fn.getcwd() or vim.fn.fnamemodify(filename, ":h")
  launch(directory)
end, { desc = "Open the current buffer directory in kwiNG" })
