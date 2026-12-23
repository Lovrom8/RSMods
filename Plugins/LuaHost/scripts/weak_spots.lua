-- After a song, logs the string and fret combinations you missed most.
local missed = {}

function on_song_enter()
  missed = {}
end

function on_note(note)
  if note.hit or not note.counted then return end

  local where = note.chord and "chord " .. note.chord or "string " .. note.string .. ", fret " .. note.fret
  missed[where] = (missed[where] or 0) + 1
end

function on_song_exit()
  local places = {}
  for where, count in pairs(missed) do
    places[#places + 1] = { where = where, count = count }
  end
  table.sort(places, function(a, b) return a.count > b.count end)

  for i = 1, math.min(5, #places) do
    log("Missed " .. places[i].count .. " times: " .. places[i].where)
  end
end
