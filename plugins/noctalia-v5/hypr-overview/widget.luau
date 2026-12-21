--!nonstrict
-- Bar widget for community/hypr-overview:
-- Left-click: toggle overview
-- Right-click: open plugin settings
-- Scroll: switch Hyprland workspace

local isOpen = false
local activeWs = ""
local isRunning = false

local function getBinary(): string
  local p = noctalia.getConfig("binary_path")
  if type(p) == "string" and p ~= "" then
    return noctalia.expandPath(p)
  end
  return "hypr-overview"
end

local function refreshUi()
  local glyph = noctalia.getConfig("glyph")
  if type(glyph) ~= "string" or glyph == "" then
    glyph = "layout-grid"
  end
  barWidget.setGlyph(glyph)

  if isOpen then
    barWidget.setGlyphColor("primary")
  else
    barWidget.setGlyphColor("on_surface")
  end

  if noctalia.getConfig("show_label") then
    local label = noctalia.getConfig("label")
    if type(label) ~= "string" or label == "" then
      label = "Overview"
    end
    if activeWs ~= "" then
      barWidget.setText(label .. " " .. activeWs)
    else
      barWidget.setText(label)
    end
  else
    barWidget.setText("")
  end

  local statusStr = isRunning
    and (isOpen and noctalia.tr("widget.status.open") or noctalia.tr("widget.status.ready"))
    or noctalia.tr("widget.status.starting")
  barWidget.setTooltip({
    { key = noctalia.tr("widget.tooltip.title"), value = statusStr },
    { key = noctalia.tr("widget.tooltip.left"), value = noctalia.tr("widget.tooltip.toggle") },
    { key = noctalia.tr("widget.tooltip.right"), value = noctalia.tr("widget.tooltip.settings") },
  })
end

noctalia.state.watch("open", function(v)
  isOpen = (v == true)
  refreshUi()
end)

noctalia.state.watch("running", function(v)
  isRunning = (v == true)
  refreshUi()
end)

noctalia.state.watch("activeWorkspace", function(v)
  activeWs = type(v) == "string" and v or ""
  refreshUi()
end)

function update()
  noctalia.setUpdateInterval(5000)
  isOpen = noctalia.state.get("open") == true
  isRunning = noctalia.state.get("running") == true
  local ws = noctalia.state.get("activeWorkspace")
  activeWs = type(ws) == "string" and ws or ""
  refreshUi()
end

function onClick()
  noctalia.runAsync({ getBinary(), "toggle" })
end

function onRightClick()
  noctalia.openSettings()
end

function onScroll(axis, steps)
  if axis ~= "vertical" or steps == 0 then return end
  local target = steps > 0 and "e+1" or "e-1"
  noctalia.runAsync({ "hyprctl", "dispatch", "workspace", target })
end

function onIpc(event)
  if event == "toggle" or event == "open" or event == "close" or
     event == "cycle" or event == "cycleBack" or event == "reload" then
    noctalia.runAsync({ getBinary(), event })
  end
end
