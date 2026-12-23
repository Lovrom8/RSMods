-- Turns the venue's lights red for a moment when you miss a note, and green on a long streak.
local STREAK = 10
local FLASH_SECONDS = 0.6

local lights = { game.objects("GRVenuePointLight"), game.objects("GRLoftSpotLight") }
local streak = 0
local red_until = nil

local function paint(red, green, blue)
  for _, light in ipairs(lights) do light:color(red, green, blue) end
end

local function calm()
  if streak >= STREAK then
    paint(0, 3, 0)
  else
    for _, light in ipairs(lights) do light:restore() end
  end
end

function on_note(note)
  if note.player ~= 1 or not note.counted then return end

  if note.hit then
    streak = streak + 1
    if streak == STREAK and not red_until then calm() end
  else
    streak = 0
    red_until = (game.time() or 0) + FLASH_SECONDS
    paint(4, 0, 0)
  end
end

function on_song_tick()
  local now = game.time()
  -- After a jump back the time is far below the end of the flash.
  local over = red_until and now and (now >= red_until or now < red_until - FLASH_SECONDS)
  if over then
    red_until = nil
    calm()
  end
end

function on_song_enter()
  streak, red_until = 0, nil
  calm()
end
