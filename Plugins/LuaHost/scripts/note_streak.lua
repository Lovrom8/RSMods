-- How many notes in a row you've hit, your best run this song, and your record for the song and path.
-- A chord counts as one note. Records are kept between games.
local streak, best = 0, 0
local record_key          -- what this song's record is saved under, once the song is known
local old_record = 0      -- the record before this play, 0 for none
local shown = store.get("shown", true)
local playing = false

local WHITE, GREEN, GOLD = 0xFFFFFF, 0x60E060, 0xFFD040

local function show()
  if not (shown and playing) then return end

  local new_record = old_record > 0 and best > old_record
  local text = string.format("Streak: %d (best %d", streak, best)
  if new_record then
    text = text .. ", new record!)"
  elseif old_record > 0 then
    text = text .. ", record " .. old_record .. ")"
  else
    text = text .. ")"
  end

  local color = (new_record or streak >= 50) and GOLD or streak >= 10 and GREEN or WHITE
  hud.set("streak", text, { order = 40, color = color })
end

-- The song can't be read in its first moments, so this is tried until it can.
local function find_record()
  local song = not record_key and game.song()
  if not song then return end

  record_key = "record " .. song.song_key .. " " .. song.path
  old_record = store.get(record_key, 0)
end

hotkey("toggle", "F6", "Note streak: show or hide", function()
  shown = not shown
  store.set("shown", shown)
  if shown then show() else hud.clear("streak") end
end)

hotkey("forget_record", "", "Note streak: forget this song's record", function()
  if not (playing and record_key) then return end

  store.set(record_key, nil)
  streak, best, old_record = 0, 0, 0
  show()
end)

function on_song_enter()
  playing = true
  streak, best, old_record, record_key = 0, 0, 0, nil
  find_record()
  show()
end

function on_note(note)
  if note.player ~= 1 or not note.counted then return end

  find_record()
  streak = note.hit and streak + 1 or 0
  best = math.max(best, streak)
  if record_key and best > store.get(record_key, 0) then
    store.set(record_key, best)
  end
  show()
end

function on_song_exit()
  playing = false
  log("Best streak: " .. best)
  hud.clear("streak")
end
