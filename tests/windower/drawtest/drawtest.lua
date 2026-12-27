-- drawtest: a Windower 4 test addon that hooks the game's Present and BeginScene as bootleg does, to test the two
-- together (docs/verification.md). While its hooks are called, a green bar grows and shrinks at the top left.
--   //drawtest    prints how many frames and scenes its hooks have seen
_addon.name = 'drawtest'
_addon.author = 'Akaden'
_addon.version = '1.0'
_addon.commands = { 'drawtest' }

package.cpath = windower.addon_path .. '?.dll;' .. package.cpath
local native = require('drawtest_native')

local started = false
windower.register_event('prerender', function()
    if not started then
        started = native.start()
    end
end)

windower.register_event('addon command', function()
    windower.add_to_chat(207, '[drawtest] ' .. native.status())
end)

windower.register_event('unload', function()
    native.stop()
end)
