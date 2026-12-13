-- bootleg for Windower 4: frame-accurate cutscene capture. The work is done by bootleg_native.dll, next to this file.
_addon.name = 'bootleg'
_addon.author = 'Akaden'
_addon.commands = { 'bootleg' }

local config = require('config')

package.cpath = windower.addon_path .. '?.dll;' .. package.cpath
local native = require('bootleg_native')
-- The version is built into the native module from the repository's VERSION file, so the two never disagree.
_addon.version = native.version()

-- Settings travel between Lua and the native module as "key = value" lines. Numbers become Lua numbers so that
-- the config library keeps their type in data/settings.xml.
local function parse(text)
    local t = {}
    for key, value in text:gmatch('([%w_]+) = ([^\n]*)') do
        t[key] = tonumber(value) or value
    end
    return t
end

local defaults = parse(native.defaults())
local settings = config.load(defaults)

local function settings_text()
    local lines = {}
    for key in pairs(defaults) do
        lines[#lines + 1] = key .. ' = ' .. tostring(settings[key])
    end
    return table.concat(lines, '\n')
end

-- The game's Direct3D device exists once the game draws, so starting is retried each frame until it works.
local started, last_error = false, nil
local function start()
    local ok, err = native.start(windower.addon_path .. 'data', settings_text())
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

-- Returning true keeps a packet from the client: a held weather keeps the server's weather packets out.
windower.register_event('incoming chunk', function(id, original, _, injected)
    if native.packet(true, id, original, injected) then
        return true
    end
end)

windower.register_event('outgoing chunk', function(id, original, _, injected)
    native.packet(false, id, original, injected)
end)

-- Packets bootleg hands the client (the held weather, and the server's put back).
local function inject(packets)
    for _, p in ipairs(packets) do
        windower.packets.inject_incoming(p:byte(1) + (p:byte(2) % 2) * 256, p)
    end
end

windower.register_event('prerender', function()
    if not started then
        start()
    end
    inject(native.injections())
    for _, line in ipairs(native.messages()) do
        windower.add_to_chat(207, '[bootleg] ' .. line)
    end
    local saved = native.saved_settings()
    if saved then
        for key, value in pairs(parse(saved)) do
            settings[key] = value
        end
        -- 'all': one set of settings for every character, so no character name is written to the file.
        config.save(settings, 'all')
    end
end)

windower.register_event('unload', function()
    inject(native.stop())
end)
