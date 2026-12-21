--!nonstrict
-- Control-center quick toggle tile for community/hypr-overview

local function getBinary(): string
  local p = noctalia.getConfig("binary_path")
  if type(p) == "string" and p ~= "" then
    return noctalia.expandPath(p)
  end
  return "hypr-overview"
end

local function refreshTile()
  shortcut.setLabel(noctalia.tr("shortcut.label"))
  shortcut.setIcon("layout-grid", "layout-grid")
  shortcut.setActive(noctalia.state.get("open") == true)
  shortcut.setEnabled(true)
end

noctalia.state.watch("open", function()
  refreshTile()
end)

function update()
  noctalia.setUpdateInterval(5000)
  refreshTile()
end

function onClick()
  noctalia.runAsync({ getBinary(), "toggle" })
end

function onRightClick()
  noctalia.openSettings()
end
