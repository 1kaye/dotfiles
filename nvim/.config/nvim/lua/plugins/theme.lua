local function read_theme_colors()
  local c = {
    accent = "#81a1c1",
    foreground = "#d8dee9",
    muted = "#4c566a",
    lighter_background = "#3b4252",
    red = "#bf616a",
    green = "#a3be8c",
    yellow = "#ebcb8b",
    blue = "#81a1c1",
    magenta = "#b48ead",
    cyan = "#88c0d0",
  }
  local path = (vim.env.XDG_STATE_HOME or (vim.env.HOME .. "/.local/state"))
    .. "/desktop/current/theme/colors.toml"
  local f = io.open(path, "r")
  if not f then return c end
  for line in f:lines() do
    local k, v = line:match('^%s*([%w_]+)%s*=%s*"(#%x+)"')
    if k and v and c[k] ~= nil then c[k] = v end
  end
  f:close()
  return c
end

local function apply_transparent()
  for _, group in ipairs({
    "Normal", "NormalNC", "NormalFloat", "FloatBorder",
    "EndOfBuffer", "SignColumn", "LineNr", "CursorLineNr",
    "FoldColumn", "StatusLine", "StatusLineNC", "Pmenu",
    "TabLineFill", "MsgArea", "WinSeparator",
  }) do
    vim.api.nvim_set_hl(0, group, { bg = "NONE", ctermbg = "NONE" })
  end
end

return {
  {
    "LazyVim/LazyVim",
    opts = {
      colorscheme = function()
        vim.opt.termguicolors = true
        pcall(vim.cmd.colorscheme, "tokyonight")
        apply_transparent()
      end,
    },
  },
  {
    "nvim-lualine/lualine.nvim",
    opts = function(_, opts)
      local c = read_theme_colors()
      local dark_fg = "#191c23"
      opts.options = opts.options or {}
      opts.options.theme = {
        normal = {
          a = { bg = c.accent, fg = dark_fg, gui = "bold" },
          b = { bg = c.lighter_background, fg = c.foreground },
          c = { bg = "NONE", fg = c.foreground },
        },
        insert = {
          a = { bg = c.green, fg = dark_fg, gui = "bold" },
          b = { bg = c.lighter_background, fg = c.foreground },
          c = { bg = "NONE", fg = c.foreground },
        },
        visual = {
          a = { bg = c.magenta, fg = dark_fg, gui = "bold" },
          b = { bg = c.lighter_background, fg = c.foreground },
          c = { bg = "NONE", fg = c.foreground },
        },
        replace = {
          a = { bg = c.red, fg = dark_fg, gui = "bold" },
          b = { bg = c.lighter_background, fg = c.foreground },
          c = { bg = "NONE", fg = c.foreground },
        },
        command = {
          a = { bg = c.yellow, fg = dark_fg, gui = "bold" },
          b = { bg = c.lighter_background, fg = c.foreground },
          c = { bg = "NONE", fg = c.foreground },
        },
        inactive = {
          a = { bg = "NONE", fg = c.muted },
          b = { bg = "NONE", fg = c.muted },
          c = { bg = "NONE", fg = c.muted },
        },
      }
    end,
  },
}
