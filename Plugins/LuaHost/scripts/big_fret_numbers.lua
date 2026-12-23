-- Makes the fret numbers on the neck twice as big. The hotkey switches them back and forth.
local TIMES = 2

local numbers = game.objects("MeshGuitarNumber*")
local big = store.get("big", true)

local function show()
  if big then numbers:resize(TIMES) else numbers:restore() end
end

hotkey("toggle", "F4", "Big fret numbers: on or off", function()
  big = not big
  store.set("big", big)
  show()
end)

show()
