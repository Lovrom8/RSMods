-- Mark a spot in a song and jump back to it, in Learn a Song. Each song keeps its mark between games.
local LEAD_IN = 2      -- seconds of music before the mark, to get ready

local GRAY, RED = 0xC0C0C0, 0xFF6060

local function saved_under()
  local state = game.state()
  return state and state.song_key ~= "" and "mark " .. state.song_key or nil
end

local function current_mark()
  local key = saved_under()
  return key and store.get(key)
end

local function show(text, color)
  hud.set("mark", text, { order = 45, color = color or GRAY })
end

local function show_mark()
  local mark = current_mark()
  if mark then
    show(string.format("Mark at %d:%02d", mark // 60, math.floor(mark % 60)))
  else
    hud.clear("mark")
  end
end

hotkey("set", "F7", "Bookmark: mark this spot", function()
  local time, key = game.time(), saved_under()
  if not (time and key) then return end

  store.set(key, time)
  show_mark()
end)

hotkey("jump", "F8", "Bookmark: jump back to the mark", function()
  local mark = current_mark()
  if not (mark and game.time()) then return end

  if game.seek(mark - LEAD_IN) then
    show_mark()
  else
    show("Can't jump to the mark from here", RED)
  end
end)

function on_song_enter()
  show_mark()
end

function on_song_exit()
  hud.clear("mark")
end
