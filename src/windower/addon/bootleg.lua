-- bootleg for Windower 4: frame-accurate cutscene capture. The work is done by bootleg_native.dll, next to this file.
_addon.name = 'bootleg'
_addon.author = 'Akaden'
_addon.version = '0.1.0'
_addon.commands = {'bootleg'}

package.cpath = windower.addon_path .. '?.dll;' .. package.cpath
local native = require('bootleg_native')

local ok, err = native.start(windower.addon_path .. 'data')
if not ok then
    windower.add_to_chat(167, '[bootleg] could not start: ' .. err)
end

windower.register_event('addon command', function(...)
    native.command(table.concat({...}, ' '))
end)

windower.register_event('incoming chunk', function(id, original)
    native.packet(true, id, original)
end)

windower.register_event('outgoing chunk', function(id, original)
    native.packet(false, id, original)
end)

windower.register_event('prerender', function()
    for _, line in ipairs(native.messages()) do
        windower.add_to_chat(207, '[bootleg] ' .. line)
    end
end)

windower.register_event('unload', function()
    native.stop()
end)
