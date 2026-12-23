-- How early or late each note was hit, with a running average.
local hits, misses, sum = 0, 0, 0

local GREEN, YELLOW, RED = 0x60E060, 0xFFD040, 0xFF6060

local function show_totals()
  local average = hits > 0 and sum / hits or 0
  hud.set("total", string.format("%d hit, %d missed, average %.0f ms", hits, misses, average), { order = 51 })
end

function on_song_enter()
  hits, misses, sum = 0, 0, 0
  hud.set("last", "Lua: waiting for a note", { order = 50 })
end

function on_note(note)
  if note.player ~= 1 or not note.counted then return end

  if note.hit then
    local ms = (note.hit_time - note.note_time) * 1000
    hits, sum = hits + 1, sum + ms
    local on_time = math.abs(ms) <= 30
    local text = on_time and "On time" or ms < 0 and "Early" or "Late"
    hud.set("last", string.format("%s (%.0f ms)", text, ms), { order = 50, color = on_time and GREEN or YELLOW })
  else
    misses = misses + 1
    hud.set("last", "Missed", { order = 50, color = RED })
  end
  show_totals()
end

function on_song_exit()
  log(string.format("%d hit, %d missed", hits, misses))
  hud.clear("last")
  hud.clear("total")
end
