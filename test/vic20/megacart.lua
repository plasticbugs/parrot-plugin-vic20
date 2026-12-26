-- license:BSD-3-Clause
-- copyright-holders:Curt Coder
--
-- test/vic20/megacart.lua: a Mega-Cart for MAME 0.288, whose own
-- vic20_megacart device has only the battery RAM. The banks, the RAM and
-- the soft reset are as in MAME's later megacart.cpp (Curt Coder), done
-- here with taps on the 6502's and the VIC's buses.
-- For tools/mame-compare/mame-dump.sh -lua (test/vic20/megacmp.sh has the
-- command). MEGA_ROM is the ROM's path. MEGA_RESET=frame,frame presses the
-- reset button at those frames.
local f = assert(io.open(os.getenv("MEGA_ROM"), "rb"))
local rom = f:read("a")
f:close()
assert(#rom == 0x200000, "MEGA_ROM isn't 2 MB")

local machine = manager.machine
local ram, nv = {}, {}
for i = 0, 0x7fff do ram[i] = 0 end
for i = 0, 0x1fff do nv[i] = 0 end
local lo, hi, oe, nven, soft = 0, 0, false, true, false

-- MAME's 6560 goes back to its first line on a reset, in the middle of a
-- picture. The real one has no reset, and its raster runs on: so here.
local raster = emu.item(machine.devices[":ub7"].items["0/m_rasterline"])
local at_line
local function reset(is_soft)
  soft, at_line = is_soft, raster:read(0)
  machine:soft_reset()
end

local function blk5(a) return a >> 13 == 5 end
local function read(a)
  local blk = a >> 13
  if a < 0x1000 or blk == 4 then return nven and nv[a & 0x1fff] or nil end
  local l, h = oe and lo or 0x7f, oe and hi or 0x7f
  if blk == 5 then
    if h & 0x80 == 0 then return rom:byte((0x100000 | (h << 13) | (a & 0x1fff)) + 1) end
    if l & 0x80 == 0 then return rom:byte(((l << 13) | (a & 0x1fff)) + 1) end
    return ram[a & 0x1fff]
  end
  if l & 0x80 == 0 then return rom:byte(((l << 13) | (a & 0x1fff)) + 1) end
  if h & 0x80 ~= 0 then return ram[a & 0x7fff] end
end

local function write(a, v)
  if a < 0x1000 or a >> 13 == 4 then
    if nven then nv[a & 0x1fff] = v end
    if a >= 0x9c00 and a < 0xa000 then
      local w = a & 0x180
      if w == 0x080 then hi = v
      elseif w == 0x100 then lo = v
      elseif w == 0x180 then nven, hi, lo = v & 1 == 0, v, v end
      if a & 0x200 ~= 0 then
        reset(true)
      end
    end
  elseif oe and lo & 0x80 ~= 0 and hi & 0xc0 == 0xc0 then
    ram[blk5(a) and a & 0x1fff or a & 0x7fff] = v
  end
end

local cpu = machine.devices[":ue10"].spaces["program"]
local keep = {}
_G.mega_keep = keep
for i, r in ipairs({ { 0x0400, 0x0fff }, { 0x2000, 0x7fff }, { 0x9800, 0x9fff }, { 0xa000, 0xbfff } }) do
  keep[#keep + 1] = cpu:install_read_tap(r[1], r[2], "megar" .. i, function(a, d) return read(a) end)
  keep[#keep + 1] = cpu:install_write_tap(r[1], r[2], "megaw" .. i, function(a, d) write(a, d) end)
end
-- the VIC sees $0400-$0FFF at its $2400
for _, s in pairs(machine.devices[":ub7"].spaces) do
  if s.address_mask == 0x3fff then
    keep[#keep + 1] = s:install_read_tap(0x2400, 0x2fff, "megav", function(a, d) return nven and nv[a & 0xfff] or nil end)
  end
end
keep[#keep + 1] = emu.add_machine_reset_notifier(function()
  oe = soft and not oe
  soft = false
  if at_line then raster:write(0, at_line) end
  at_line = nil
end)

local press = {}
for n in (os.getenv("MEGA_RESET") or ""):gmatch("%d+") do press[tonumber(n)] = true end
return { frame = function(n) if press[n] then reset(false) end end }
