-- Game Boy cheat engine. Run with:  obentou rom.gb --script scripts/gb_cheats.lua
-- (or Lua > Load Script). GameShark codes "01VVAAAA" (VV = value, AAAA = address,
-- low byte first) are re-applied every frame through the Game Boy bus.
-- F6 / "Run on_script1" toggles the cheats, F7 / "Run on_script2" prints some state.
local codes = {
    "01FF00C0", -- example: [0xC000] = 0xFF
}

local cheats, enabled = {}, true
for _, c in ipairs(codes) do
    local v, lo, hi = c:match("^01(%x%x)(%x%x)(%x%x)$")
    if v then cheats[#cheats + 1] = { addr = tonumber(hi .. lo, 16), value = tonumber(v, 16) } end
end

function on_frame()
    if not enabled then return end
    for _, c in ipairs(cheats) do GBC.gb_writeByte(emu, c.addr, c.value) end
end

function on_script1()
    enabled = not enabled
    print("cheats " .. (enabled and "ON" or "OFF"))
end

function on_script2()
    print(string.format("PC=%04X LY=%d [C000]=%02X", emu.cpu.PC, emu.ppu.LY_REG, GBC.gb_readByte(emu, 0xC000)))
end
