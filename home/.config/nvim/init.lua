vim.opt.number = true
vim.opt.relativenumber = true
vim.opt.tabstop = 4
vim.opt.shiftwidth = 4
vim.opt.expandtab = true
vim.opt.smartindent = true
vim.opt.termguicolors = true
vim.opt.wrap = false
vim.opt.mouse = "a"
vim.opt.clipboard = "unnamedplus"

vim.cmd("highlight Normal guibg=#080808 guifg=#c8e6c9")
vim.cmd("highlight CursorLine guibg=#142B19")
vim.cmd("highlight LineNr guifg=#3d8a6a")
vim.cmd("highlight CursorLineNr guifg=#a3d977 gui=bold")
vim.cmd("highlight Comment guifg=#4d7a6f gui=italic")
vim.cmd("highlight Keyword guifg=#a3d977 gui=bold")
vim.cmd("highlight String guifg=#c8e6c9")
vim.cmd("highlight Function guifg=#81d4fa")
vim.cmd("highlight Statement guifg=#a3d977")
vim.cmd("highlight Visual guibg=#142B19")
vim.cmd("highlight StatusLine guibg=#142B19 guifg=#a3d977")
vim.cmd("highlight Pmenu guibg=#142B19 guifg=#c8e6c9")
vim.cmd("highlight PmenuSel guibg=#a3d977 guifg=#080808")

vim.opt.cursorline = true
vim.opt.signcolumn = "yes"
vim.opt.scrolloff = 8
