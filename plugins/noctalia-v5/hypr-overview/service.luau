--!nonstrict
-- Background service for community/hypr-overview:
-- 1. Supervises the native C++ hypr-overview Wayland daemon.
-- 2. Streams Noctalia's active theme palette to hypr-overview live.
-- 3. Mirrors Noctalia plugin settings into hypr-overview via IPC.
-- 4. Exposes Noctalia IPC commands (noctalia msg plugin community/hypr-overview:daemon all <cmd>).

local daemonRunning = false
local lastThemeJson = ""
local lastConfigJson = ""
local compositorSubId = nil

local function getBinary(): string
  local p = noctalia.getConfig("binary_path")
  if type(p) == "string" and p ~= "" then
    return noctalia.expandPath(p)
  end
  return "hypr-overview"
end

local function buildThemePayload(): string?
  local palette = {
    darkmode = noctalia.isDarkMode(),
    primary = noctalia.getColor("primary"),
    on_primary = noctalia.getColor("on_primary"),
    primary_container = noctalia.getColor("primary_container"),
    on_primary_container = noctalia.getColor("on_primary_container"),
    secondary = noctalia.getColor("secondary"),
    on_secondary = noctalia.getColor("on_secondary"),
    secondary_container = noctalia.getColor("secondary_container"),
    on_secondary_container = noctalia.getColor("on_secondary_container"),
    surface = noctalia.getColor("surface"),
    on_surface = noctalia.getColor("on_surface"),
    surface_container_low = noctalia.getColor("surface_container_low"),
    surface_container = noctalia.getColor("surface_container"),
    surface_container_high = noctalia.getColor("surface_container_high"),
    surface_container_highest = noctalia.getColor("surface_container_highest"),
    on_surface_variant = noctalia.getColor("on_surface_variant"),
    outline = noctalia.getColor("outline"),
    outline_variant = noctalia.getColor("outline_variant"),
    shadow = noctalia.getColor("shadow"),
  }
  local encoded = noctalia.json.encode(palette)
  return encoded
end

local function buildConfigPayload(): string?
  local syncTheme = noctalia.getConfig("sync_noctalia_theme")
  local cfg = {
    appearance = {
      colorSource = syncTheme and "noctalia" or "default",
    },
    overview = {
      rows = noctalia.getConfig("rows"),
      columns = noctalia.getConfig("columns"),
      scale = noctalia.getConfig("scale"),
      hideEmptyRows = noctalia.getConfig("hide_empty_rows"),
      closeOnFocusLoss = noctalia.getConfig("close_on_focus_loss"),
      previewsEnabled = noctalia.getConfig("previews_enabled"),
      previewMode = noctalia.getConfig("preview_mode"),
      showSpecialWorkspaces = noctalia.getConfig("show_special_workspaces"),
      showNamedWorkspaces = noctalia.getConfig("show_named_workspaces"),
      scrolling = {
        enable = noctalia.getConfig("scrolling_mode"),
      },
      effects = {
        glassMode = noctalia.getConfig("glass_mode"),
        enableBlur = noctalia.getConfig("enable_blur"),
        enableBackdrop = noctalia.getConfig("enable_backdrop"),
      },
    },
    position = {
      topMargin = noctalia.getConfig("top_margin"),
    },
    windowPreview = {
      showIcons = noctalia.getConfig("show_icons"),
      cropToFill = noctalia.getConfig("crop_to_fill"),
    },
  }
  local encoded = noctalia.json.encode(cfg)
  return encoded
end

local function pushConfig(force: boolean?)
  local payload = buildConfigPayload()
  if not payload then return end
  if not force and payload == lastConfigJson then return end
  noctalia.runAsync({ getBinary(), "set-config", payload }, function(res)
    if res.exitCode == 0 then
      lastConfigJson = payload
    end
  end)
end

local function pushTheme(force: boolean?)
  if not noctalia.getConfig("sync_noctalia_theme") then return end
  local payload = buildThemePayload()
  if not payload then return end
  if not force and payload == lastThemeJson then return end
  noctalia.runAsync({ getBinary(), "set-theme", payload }, function(res)
    if res.exitCode == 0 then
      lastThemeJson = payload
    end
  end)
end

local function pollStatus()
  noctalia.runAsync({ getBinary(), "status" }, function(res)
    if res.exitCode ~= 0 then
      daemonRunning = false
      noctalia.state.set("running", false)
      noctalia.state.set("open", false)
      return
    end
    daemonRunning = true
    noctalia.state.set("running", true)
    local decoded = noctalia.json.decode(res.stdout)
    if type(decoded) == "table" then
      noctalia.state.set("open", decoded.open == true)
      if decoded.activeWorkspaceId ~= nil then
        noctalia.state.set("activeWorkspace", tostring(decoded.activeWorkspaceId))
      end
    end
  end, 1500)
end

local function ensureDaemon()
  local bin = getBinary()
  noctalia.runAsync({ bin, "ping" }, function(res)
    if res.exitCode == 0 then
      if not daemonRunning then
        daemonRunning = true
        noctalia.state.set("running", true)
        pushConfig(true)
        pushTheme(true)
      else
        pushTheme(false)
      end
      pollStatus()
    else
      daemonRunning = false
      noctalia.state.set("running", false)
      if noctalia.commandExists(bin) or noctalia.fileExists(bin) then
        noctalia.runAsync({ bin, "daemon" })
      else
        noctalia.log("hypr-overview binary not found: " .. bin)
      end
    end
  end, 1500)
end

local function sendCommand(cmd: string, payload: string?)
  local argv = { getBinary(), cmd }
  if payload and payload ~= "" then
    table.insert(argv, payload)
  end
  noctalia.runAsync(argv, function(res)
    if res.exitCode == 0 then
      pollStatus()
    else
      ensureDaemon()
    end
  end, 2000)
end

function onEnable()
  ensureDaemon()
end

function onConfigChanged()
  pushConfig(true)
  pushTheme(true)
end

function onIpc(event, payload)
  if event == "toggle" or event == "open" or event == "close" or
     event == "cycle" or event == "cycleBack" or event == "reload" then
    sendCommand(event, payload)
  elseif event == "sync" then
    pushConfig(true)
    pushTheme(true)
  end
end

function update()
  noctalia.setUpdateInterval(1500)

  if compositorSubId == nil and noctalia.compositor.name() == "hyprland" then
    compositorSubId = noctalia.compositor.subscribe(nil, function(ev, data)
      if ev == "workspace" or ev == "workspacev2" then
        if type(data) == "string" then
          local wsId = string.match(data, "^([^,]+)")
          if wsId then
            noctalia.state.set("activeWorkspace", wsId)
          end
        end
      end
    end)
  end

  ensureDaemon()
end

function onExit(_signal, reason)
  if compositorSubId ~= nil then
    noctalia.compositor.unsubscribe(compositorSubId)
    compositorSubId = nil
  end
  if reason == "disable" or reason == "uninstall" or reason == "shutdown" then
    noctalia.runAsync({ getBinary(), "quit" })
  end
end
