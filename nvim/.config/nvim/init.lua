-- Minimal Neovim defaults: keep terminal background transparent so nvim blends
-- seamlessly into foot's active desktop theme without a mismatched box/gap.

local function clear_bg()
  for _, group in ipairs({
    "Normal",
    "NormalNC",
    "EndOfBuffer",
    "SignColumn",
    "LineNr",
    "FoldColumn",
  }) do
    vim.api.nvim_set_hl(0, group, { bg = "NONE", ctermbg = "NONE" })
  end
end

clear_bg()
vim.api.nvim_create_autocmd("ColorScheme", {
  callback = clear_bg,
})
