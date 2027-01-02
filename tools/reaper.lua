-- Run by REAPER in the tests: `reaper -nosplash tools/reaper.lua`, with these set:
--   LENTE_DIR   a folder with in.wav; results go there too
--   LENTE_MODE  make: a new project with Lente on a track, saved as song.rpp and rendered to make.wav
--               open: opens that project, checks every control, renders open.wav and shows the window
--   LENTE_FX    the name to look for, such as VST3:Lente
local dir, mode, fx = os.getenv("LENTE_DIR"), os.getenv("LENTE_MODE"), os.getenv("LENTE_FX")
local function log(s) local f = io.open(dir .. "/" .. mode .. ".txt", "a"); f:write(s .. "\n"); f:close() end
local function want(i) if i == 2 then return 1 / 3 elseif i == 13 then return 0 end return .3 + i * .04 end -- speed 7.5, tape running
local function render(name)
  reaper.GetSetProjectInfo(0, "RENDER_SETTINGS", 0, true); reaper.GetSetProjectInfo(0, "RENDER_BOUNDSFLAG", 1, true)
  reaper.GetSetProjectInfo(0, "RENDER_SRATE", 48000, true); reaper.GetSetProjectInfo(0, "RENDER_CHANNELS", 2, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FILE", dir, true); reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", name, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", "ZXZhdyAAAQ==", true) -- 32-bit float wav
  for try = 1, 5 do -- on GitHub's Macs, REAPER now and then skips a render that it is asked for
    reaper.Main_OnCommand(42230, 0); for _ = 1, 30 do coroutine.yield() end
    local f = io.open(dir .. "/" .. name .. ".wav"); if f then f:close(); return end; log("     no " .. name .. ".wav after try " .. try)
  end
  log("FAIL REAPER did not render " .. name)
end
local function main()
  log("REAPER " .. reaper.GetAppVersion()); local song = dir .. "/song.rpp"
  if mode == "make" then
    reaper.InsertTrackAtIndex(0, false); local t = reaper.GetTrack(0, 0); reaper.SetOnlyTrackSelected(t)
    local n = reaper.TrackFX_AddByName(t, fx, false, -1); if n < 0 then log("FAIL Lente was not found"); return end
    for i = 0, 13 do reaper.TrackFX_SetParamNormalized(t, n, i, want(i)) end
    reaper.SetEditCurPos(0, false, false); reaper.InsertMedia(dir .. "/in.wav", 0); reaper.Main_SaveProjectEx(0, song, 0)
  else
    reaper.Main_openProject("noprompt:" .. song)
  end
  local t = reaper.GetTrack(0, 0); if not t then log("FAIL no track"); return end
  local _, name = reaper.TrackFX_GetFXName(t, 0, ""); log((name:find("Lente") and "ok   " or "FAIL ") .. "loaded as " .. name)
  local bad = 0
  for i = 0, 13 do
    local _, p = reaper.TrackFX_GetParamName(t, 0, i, ""); local _, v = reaper.TrackFX_GetFormattedParamValue(t, 0, i, ""); local x = reaper.TrackFX_GetParamNormalized(t, 0, i)
    if math.abs(x - want(i)) > .001 then bad = bad + 1 end; log(string.format("     %-11s %.4f  %s", p, x, v))
  end
  log((bad == 0 and "ok   " or "FAIL ") .. "all 14 controls have the saved values")
  render(mode); render(mode .. "2") -- twice: with the random controls up, does this app start them the same way each time?
  for _, i in ipairs({3, 5, 6, 9, 10}) do reaper.TrackFX_SetParamNormalized(t, 0, i, 0) end; render(mode .. "-steady") -- and once with nothing random
  reaper.TrackFX_Show(t, 0, 3); reaper.OnPlayButton(); log("done")
end
local work = coroutine.create(main)
local function go() -- a step at a time, so that REAPER gets on with its own work in between; and afterwards the window stays open for its picture
  if coroutine.status(work) ~= "dead" then local ok, e = coroutine.resume(work); if not ok then log("FAIL " .. tostring(e)) end end
  reaper.defer(go)
end
go()
