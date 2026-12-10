-- bootleg for Windower 4: frame-accurate cutscene capture. The work is done by bootleg_native.dll, next to this file.
_addon.name = 'bootleg'
_addon.author = 'Akaden'
_addon.commands = { 'bootleg' }

package.cpath = windower.addon_path .. '?.dll;' .. package.cpath
local native = require('bootleg_native')
-- The version is built into the native module from the repository's VERSION file, so the two never disagree.
_addon.version = native.version()

-- The game's Direct3D device exists once the game draws, so starting is retried each frame until it works.
local started, last_error = false, nil
local function start()
    local ok, err = native.start(windower.addon_path .. 'data')
    if ok then
        started = true
    elseif err ~= last_error then
        windower.add_to_chat(167, '[bootleg] not started yet: ' .. err)
        last_error = err
    end
end

windower.register_event('addon command', function(...)
    native.command(table.concat({ ... }, ' '))
end)

windower.register_event('incoming chunk', function(id, original)
    native.packet(true, id, original)
end)

windower.register_event('outgoing chunk', function(id, original)
    native.packet(false, id, original)
end)

windower.register_event('prerender', function()
    if not started then
        start()
    end
    for _, line in ipairs(native.messages()) do
        windower.add_to_chat(207, '[bootleg] ' .. line)
    end
end)

windower.register_event('unload', function()
    native.stop()
end)
