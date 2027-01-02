-- Build slide-selection and picture-placement cases for P01 0.1.6.
-- Usage: lua slide-fixtures.lua FIXTURE_DIR OUT_DIR
-- PPTX cases are stored ZIPs derived from fixtures/deck.pptx. PPT cases
-- are CFB repacks (512- and 4096-byte sectors, mini-stream) and a
-- stream-edited revision of the LibreOffice-exported binary decks,
-- built by the small CFB reader/writer below. Pure Lua 5.5 + zlib ffi.

local ffi = require("ffi")
ffi.cdef[[
typedef struct z_stream_s { const unsigned char *next_in; unsigned avail_in;
  unsigned long total_in; unsigned char *next_out; unsigned avail_out;
  unsigned long total_out; char *msg; void *state; void *zalloc; void *zfree;
  void *opaque; int data_type; unsigned long adler; unsigned long reserved; } z_stream;
int inflateInit2_(z_stream *s, int w, const char *v, int sz);
int inflate(z_stream *s, int fl); int inflateEnd(z_stream *s);
const char *zlibVersion(void);]]
local zlib = ffi.load("z")

local function read_file(p) local f = assert(io.open(p, "rb")); local s = f:read("a"); f:close(); return s end
local function write_file(p, s) local f = assert(io.open(p, "wb")); assert(f:write(s)); assert(f:close()) end
local function u16(s, o) return s:byte(o) + 256 * s:byte(o + 1) end
local function u32(s, o) return u16(s, o) + 65536 * u16(s, o + 2) end
local function p16(v) return string.pack("<I2", v) end
local function p32(v) return string.pack("<I4", v) end

local function inflate_raw(data, usize)
  local s = ffi.new("z_stream")
  assert(zlib.inflateInit2_(s, -15, zlib.zlibVersion(), ffi.sizeof("z_stream")) == 0)
  s.next_in = ffi.cast("const unsigned char*", data); s.avail_in = #data
  local out = ffi.new("unsigned char[?]", usize)
  s.next_out = out; s.avail_out = usize
  local rc = zlib.inflate(s, 4); zlib.inflateEnd(s)
  assert(rc == 0 or rc == 1, "inflate failed")
  return ffi.string(out, usize)
end

local function zip_entries(path)
  local s = read_file(path)
  local e = assert(s:find("PK\005\006", 1, true), "no end of central directory")
  local pos = u32(s, e + 16) + 1
  local out = {}
  for _ = 1, u16(s, e + 10) do
    assert(s:sub(pos, pos + 3) == "PK\001\002")
    local method, csize, usize = u16(s, pos + 10), u32(s, pos + 20), u32(s, pos + 24)
    local nl, el, cl, off = u16(s, pos + 28), u16(s, pos + 30), u16(s, pos + 32), u32(s, pos + 42)
    local name = s:sub(pos + 46, pos + 45 + nl)
    local lo = off + 1
    local data = s:sub(lo + 30 + u16(s, lo + 26) + u16(s, lo + 28),
                      lo + 29 + u16(s, lo + 26) + u16(s, lo + 28) + csize)
    if method == 8 then data = inflate_raw(data, usize) end
    out[#out + 1] = { name, data }
    pos = pos + 46 + nl + el + cl
  end
  return out
end

local function crc32(s)
  local c = 0xffffffff
  for i = 1, #s do
    c = c ~ s:byte(i)
    for _ = 1, 8 do if c & 1 ~= 0 then c = (c >> 1) ~ 0xedb88320 else c = c >> 1 end end
  end
  return c ~ 0xffffffff
end

local function adler32(s)
  local a, b = 1, 0
  for i = 1, #s do a = (a + s:byte(i)) % 65521; b = (b + a) % 65521 end
  return b * 65536 + a
end

local function write_zip(path, files)
  local body, cd, offset = {}, {}, 0
  for _, e in ipairs(files) do
    local name, data = e[1], e[2]
    local crc = crc32(data)
    local lfh = string.pack("<I4I2I2I2I2I2I4I4I4I2I2",
      0x04034b50, 20, 0, 0, 0, 0, crc, #data, #data, #name, 0)
    body[#body + 1] = lfh .. name .. data
    cd[#cd + 1] = string.pack("<I4I2I2I2I2I2I2I4I4I4I2I2I2I2I2I4I4",
      0x02014b50, 20, 20, 0, 0, 0, 0, crc, #data, #data, #name, 0, 0, 0, 0, 0, offset) .. name
    offset = offset + #lfh + #name + #data
  end
  local cdb = table.concat(cd)
  local eo = string.pack("<I4I2I2I2I2I4I4I2", 0x06054b50, 0, 0, #files, #files, #cdb, offset, 0)
  write_file(path, table.concat(body) .. cdb .. eo)
end

local function make_png()
  local function chunk(kind, data)
    return string.pack(">I4", #data) .. kind .. data .. string.pack(">I4", crc32(kind .. data))
  end
  local ihdr = string.pack(">I4I4BBBBB", 1, 1, 8, 2, 0, 0, 0)
  local raw = "\0\255\0\0"
  local idat = "\x78\x01\x01" .. string.pack("<I2I2", #raw, (~#raw) & 0xffff) .. raw
    .. string.pack(">I4", adler32(raw))
  return "\x89PNG\r\n\x1a\n" .. chunk("IHDR", ihdr) .. chunk("IDAT", idat) .. chunk("IEND", "")
end

-- Compound-file streams. cfb_read returns the stream entries in
-- directory order; cfb_write repacks them at a given sector size,
-- keeping streams under the 4096-byte cutoff in the mini-stream.
local CFB_END, CFB_FREE, CFB_FATSEC, CFB_DIFSEC = 0xfffffffe, 0xffffffff, 0xfffffffd, 0xfffffffc

local function cfb_read(bytes)
  local sector = 1 << u16(bytes, 31)
  local first_dir, cutoff = u32(bytes, 49), u32(bytes, 57)
  local first_minifat, nminifat = u32(bytes, 61), u32(bytes, 65)
  local nfat = u32(bytes, 45)
  local function sec(i) return bytes:sub((i + 1) * sector + 1, (i + 2) * sector) end
  local fat = {}
  local function add_fat(b) for j = 1, #b, 4 do fat[#fat + 1] = u32(b, j) end end
  for i = 0, 108 do
    local id = u32(bytes, 77 + i * 4)
    if id < 0xfffffffa then add_fat(sec(id)) end
  end
  local dif = u32(bytes, 69)
  for _ = 1, u32(bytes, 73) do
    local b = sec(dif)
    for j = 0, sector // 4 - 2 do
      local id = u32(b, j * 4 + 1)
      if id < 0xfffffffa then add_fat(sec(id)) end
    end
    dif = u32(b, sector - 3)
  end
  assert(#fat >= nfat * (sector // 4), "short FAT")
  local function chain(start, size)
    local out, i = {}, start
    while i ~= CFB_END and i ~= CFB_FREE do
      out[#out + 1] = sec(i); i = fat[i + 1]
      assert(i, "FAT chain without end")
      if #out > 1000000 then error("FAT chain loop") end
    end
    local s = table.concat(out)
    return size and s:sub(1, size) or s
  end
  local dir = chain(first_dir)
  local entries = {}
  for off = 1, #dir - 127, 128 do
    local e = dir:sub(off, off + 127)
    local nlen = u16(e, 65)
    local chars = {}
    for j = 1, nlen - 2, 2 do chars[#chars + 1] = string.char(e:byte(j)) end
    entries[#entries + 1] = { name = table.concat(chars), type = e:byte(67),
      start = u32(e, 117), size = u32(e, 121) }
  end
  local root = entries[1]
  local ministream = root.size > 0 and root.start ~= CFB_END and chain(root.start, root.size) or ""
  local minifat = {}
  if first_minifat ~= CFB_END and nminifat > 0 then
    local mf = chain(first_minifat, nminifat * sector)
    for j = 1, #mf, 4 do minifat[#minifat + 1] = u32(mf, j) end
  end
  local function mini_chain(start, size)
    local out, i = {}, start
    while i ~= CFB_END and i ~= CFB_FREE do
      out[#out + 1] = ministream:sub(i * 64 + 1, i * 64 + 64); i = minifat[i + 1]
      assert(i, "miniFAT chain without end")
    end
    return table.concat(out):sub(1, size)
  end
  local streams = {}
  for _, e in ipairs(entries) do
    if e.type == 2 then
      streams[#streams + 1] = { name = e.name, type = 2,
        data = e.size >= cutoff and chain(e.start, e.size) or mini_chain(e.start, e.size) }
    elseif e.type == 1 then
      streams[#streams + 1] = { name = e.name, type = 1 }
    end
  end
  return streams
end

local function pad_to(s, n) local r = #s % n; return r == 0 and s or s .. string.rep("\0", n - r) end
local function utf16le(s)
  local t = {}
  for i = 1, #s do t[#t + 1] = string.char(s:byte(i), 0) end
  return table.concat(t)
end
local function name_less(a, b)
  if #a ~= #b then return #a < #b end
  return a:upper() < b:upper()
end

local function cfb_write(streams, sector)
  local cutoff = 4096
  local ministream_parts, minifat, info = {}, {}, {}
  local mini_count = 0
  for i, st in ipairs(streams) do
    if st.type == 2 and #st.data == 0 then
      info[i] = { first = CFB_END, regular = false }
    elseif st.type == 2 and #st.data < cutoff then
      local first = mini_count
      local n = math.max(1, math.ceil(#st.data / 64))
      for k = 0, n - 1 do
        local chunk = st.data:sub(k * 64 + 1, k * 64 + 64)
        ministream_parts[#ministream_parts + 1] = chunk .. string.rep("\0", 64 - #chunk)
        minifat[mini_count + 1] = (k == n - 1) and CFB_END or (mini_count + 1)
        mini_count = mini_count + 1
      end
      info[i] = { first = first, regular = false }
    else
      info[i] = { regular = true }
    end
  end
  local ministream = table.concat(ministream_parts)
  -- Balanced directory tree under the root entry.
  local order = {}
  for i = 1, #streams do order[#order + 1] = i end
  table.sort(order, function(a, b) return name_less(streams[a].name, streams[b].name) end)
  local lefts, rights = {}, {}
  local function build(lo, hi)
    if lo > hi then return CFB_FREE end
    local mid = (lo + hi) // 2
    local idx = order[mid] + 1
    lefts[idx] = build(lo, mid - 1)
    rights[idx] = build(mid + 1, hi)
    return idx
  end
  local tree_root = build(1, #order)
  local function dir_entry(name, typ, left, right, child, start, size)
    return utf16le(name) .. "\0\0" .. string.rep("\0", 64 - 2 * (#name + 1))
      .. p16(2 * (#name + 1)) .. string.char(typ, 1)
      .. p32(left) .. p32(right) .. p32(child)
      .. string.rep("\0", 16) .. string.rep("\0", 4)
      .. string.rep("\0", 8) .. string.rep("\0", 8)
      .. p32(start) .. p32(size) .. p32(0)
  end
  local function sectors_for(n) return math.max(0, math.ceil(n / sector)) end
  local mini_sectors = sectors_for(#ministream)
  local minifat_sectors = #minifat > 0 and sectors_for(#minifat * 4) or 0
  local dir_sectors = sectors_for((1 + #streams) * 128)
  local regular_sectors, regular_total = {}, 0
  for i, st in ipairs(streams) do
    regular_sectors[i] = (info[i].regular and st.type == 2) and sectors_for(#st.data) or 0
    regular_total = regular_total + regular_sectors[i]
  end
  local per_fat, per_difat = sector // 4, sector // 4 - 1
  local other = regular_total + mini_sectors + minifat_sectors + dir_sectors
  local nfat, ndifat = 1, 0
  while true do
    local want_fat = math.max(1, math.ceil((other + nfat + ndifat) / per_fat))
    local want_difat = want_fat > 109 and math.ceil((want_fat - 109) / per_difat) or 0
    if want_fat == nfat and want_difat == ndifat then break end
    nfat, ndifat = want_fat, want_difat
  end
  local total = other + nfat + ndifat
  local fat, next_id = {}, 0
  local function alloc_chain(n)
    local first = next_id
    for k = 0, n - 1 do
      fat[next_id + 1] = (k == n - 1) and CFB_END or (next_id + 1)
      next_id = next_id + 1
    end
    return first
  end
  for i, st in ipairs(streams) do
    if info[i].regular and st.type == 2 then
      info[i].first = regular_sectors[i] > 0 and alloc_chain(regular_sectors[i]) or CFB_END
    end
  end
  local ministream_first = mini_sectors > 0 and alloc_chain(mini_sectors) or CFB_END
  local minifat_first = minifat_sectors > 0 and alloc_chain(minifat_sectors) or CFB_END
  local dir_first = alloc_chain(dir_sectors)
  local fat_firsts, difat_firsts = {}, {}
  for _ = 1, nfat do fat_firsts[#fat_firsts + 1] = alloc_chain(1) end
  for _ = 1, ndifat do difat_firsts[#difat_firsts + 1] = alloc_chain(1) end
  for _, id in ipairs(fat_firsts) do fat[id + 1] = CFB_FATSEC end
  for _, id in ipairs(difat_firsts) do fat[id + 1] = CFB_DIFSEC end
  while #fat < total do fat[#fat + 1] = CFB_FREE end
  local dir = { dir_entry("Root Entry", 5, CFB_FREE, CFB_FREE, tree_root, ministream_first, #ministream) }
  for i, st in ipairs(streams) do
    local start, size = 0, 0
    if st.type == 2 then start, size = info[i].first, #st.data end
    dir[#dir + 1] = dir_entry(st.name, st.type, lefts[i + 1] or CFB_FREE,
      rights[i + 1] or CFB_FREE, CFB_FREE, start, size)
  end
  local dirbytes = pad_to(table.concat(dir), dir_sectors * sector)
  local fat_parts = {}
  for s = 1, nfat do
    local part = {}
    for j = 1, per_fat do part[#part + 1] = p32(fat[(s - 1) * per_fat + j] or CFB_FREE) end
    fat_parts[#fat_parts + 1] = table.concat(part)
  end
  local minifat_bytes = ""
  if minifat_sectors > 0 then
    local part = {}
    for j = 1, minifat_sectors * per_fat do part[#part + 1] = p32(minifat[j] or CFB_FREE) end
    minifat_bytes = table.concat(part)
  end
  local difat_parts, extra_fat = {}, {}
  for i = 110, nfat do extra_fat[#extra_fat + 1] = fat_firsts[i] end
  for d = 1, ndifat do
    local part = {}
    for j = 1, per_difat do part[#part + 1] = p32(extra_fat[(d - 1) * per_difat + j] or CFB_FREE) end
    part[#part + 1] = p32(difat_firsts[d + 1] or CFB_END)
    difat_parts[#difat_parts + 1] = table.concat(part)
  end
  local h = { "\208\207\017\224\161\177\026\225" .. string.rep("\0", 16),
    p16(0x003e) .. p16(sector == 512 and 3 or 4) .. p16(0xfffe)
      .. p16(sector == 512 and 9 or 12) .. p16(6),
    string.rep("\0", 6),
    p32(sector == 512 and 0 or dir_sectors) .. p32(nfat),
    p32(dir_first) .. p32(0) .. p32(cutoff),
    p32(minifat_first) .. p32(minifat_sectors),
    p32(difat_firsts[1] or CFB_END) .. p32(ndifat) }
  for i = 1, 109 do h[#h + 1] = p32(fat_firsts[i] or CFB_FREE) end
  local sector_bytes = {}
  local function put_chain(data, first, nsec)
    local d = pad_to(data, sector)
    for k = 0, nsec - 1 do sector_bytes[first + k + 1] = d:sub(k * sector + 1, (k + 1) * sector) end
  end
  for i, st in ipairs(streams) do
    if info[i].regular and st.type == 2 and regular_sectors[i] > 0 then
      put_chain(st.data, info[i].first, regular_sectors[i])
    end
  end
  if mini_sectors > 0 then put_chain(ministream, ministream_first, mini_sectors) end
  if minifat_sectors > 0 then put_chain(minifat_bytes, minifat_first, minifat_sectors) end
  put_chain(dirbytes, dir_first, dir_sectors)
  for s = 1, nfat do sector_bytes[fat_firsts[s] + 1] = fat_parts[s] end
  for d = 1, ndifat do sector_bytes[difat_firsts[d] + 1] = difat_parts[d] end
  local out = { pad_to(table.concat(h), sector) }
  for id = 0, total - 1 do
    out[#out + 1] = sector_bytes[id + 1] or string.rep("\0", sector)
  end
  return table.concat(out)
end

-- Binary PPT record helpers (0-based offsets). persist_map follows
-- the UserEditAtom chain newest-first, like ppt.c persists().
local function rec_at(s, off)
  assert(off and off + 8 <= #s, "record out of range")
  local len = u32(s, off + 5)
  return { off = off, vi = u16(s, off + 1), kind = u16(s, off + 3),
    body = s:sub(off + 9, off + 8 + len), nextoff = off + 8 + len }
end
local function persist_map(doc, edit)
  local map, doc_id
  for step = 0, 4095 do
    local r = rec_at(doc, edit)
    assert(r.kind == 4085 and #r.body >= 28, "bad UserEditAtom")
    local d = rec_at(doc, u32(r.body, 13))
    assert(d.kind == 6001 or d.kind == 6002, "bad persist directory")
    if step == 0 then doc_id = u32(r.body, 17) end
    map = map or {}
    local pos = 0
    while #d.body - pos >= 4 do
      local idx = u32(d.body, pos + 1)
      local first, count = idx & 0xfffff, idx >> 20
      pos = pos + 4
      for i = 0, count - 1 do
        if not map[first + i] then map[first + i] = u32(d.body, pos + 1) end
        pos = pos + 4
      end
    end
    local prev = u32(r.body, 9)
    if prev == 0 then return map, doc_id end
    edit = prev
  end
  error("persist chain loop")
end

local function utf16le_text(s) return (s:gsub(".", function(c) return c .. "\0" end)) end

-- Append a revised copy of the first slide record (same-length text
-- edit), a persist directory remapping it, and a new UserEditAtom.
local function revised_streams(streams)
  local doc, user, idx = nil, nil, {}
  for i, s in ipairs(streams) do
    idx[s.name] = i
    if s.name == "PowerPoint Document" then doc = s.data end
    if s.name == "Current User" then user = s.data end
  end
  assert(doc and user)
  local edit0 = u32(user, 17)
  local map, doc_id = persist_map(doc, edit0)
  local root = rec_at(doc, map[doc_id])
  assert(root.kind == 1000)
  local slides
  local p = root.off + 8
  while p < root.nextoff do
    local r = rec_at(doc, p)
    if r.kind == 4080 and (r.vi >> 4) == 0 then slides = r break end
    p = r.nextoff
  end
  assert(slides)
  local first = rec_at(slides.body, 0)
  assert(first.kind == 1011)
  local slide_id = u32(first.body, 1)
  local slide = rec_at(doc, map[slide_id])
  assert(slide.kind == 1006)
  local orig = doc:sub(slide.off + 1, slide.nextoff)
  local patched, n = orig:gsub(utf16le_text("First slide content"), utf16le_text("Revised slide texts"))
  assert(n >= 1, "slide text not found in first slide record")
  local doc2 = doc .. patched
  local dirbody = p32((1 << 20) | slide_id) .. p32(#doc)
  local dirrec = p16(u16(doc, u32(rec_at(doc, edit0).body, 13) + 1)) .. p16(6002)
    .. p32(#dirbody) .. dirbody
  local dir_off = #doc2
  doc2 = doc2 .. dirrec
  local origedit = rec_at(doc, edit0)
  local ebody = origedit.body:sub(1, 8) .. p32(edit0) .. p32(dir_off) .. origedit.body:sub(17)
  local editrec = p16(origedit.vi) .. p16(4085) .. p32(#ebody) .. ebody
  local new_edit_off = #doc2
  doc2 = doc2 .. editrec
  local out = {}
  for i, s in ipairs(streams) do out[i] = s end
  out[idx["PowerPoint Document"]] = { name = "PowerPoint Document", type = 2, data = doc2 }
  out[idx["Current User"]] = { name = "Current User", type = 2,
    data = user:sub(1, 16) .. p32(new_edit_off) .. user:sub(21) }
  return out
end

local fixture_dir, out_dir = arg[1], arg[2]
assert(fixture_dir and out_dir, "usage: slide-fixtures.lua FIXTURE_DIR OUT_DIR")
local function out_path(name) return out_dir .. "/" .. name end

-- PPTX variants derived from deck.pptx.
do
  local by = {}
  for _, e in ipairs(zip_entries(fixture_dir .. "/deck.pptx")) do by[e[1]] = e[2] end
  local function clone()
    local m = {}
    for k, v in pairs(by) do m[k] = v end
    return m
  end
  local function emit(m, path)
    local list = {}
    for k, v in pairs(m) do list[#list + 1] = { k, v } end
    table.sort(list, function(a, b) return a[1] < b[1] end)
    write_zip(path, list)
  end
  -- Reordered parts: alpha.xml holds the second slide's content and
  -- is still first in the presentation relationship list.
  do
    local m = clone()
    m["ppt/slides/alpha.xml"] = m["ppt/slides/slide2.xml"]
    m["ppt/slides/zeta.xml"] = m["ppt/slides/slide1.xml"]
    m["ppt/slides/slide1.xml"], m["ppt/slides/slide2.xml"] = nil, nil
    m["ppt/slides/_rels/alpha.xml.rels"] = m["ppt/slides/_rels/slide2.xml.rels"]
    m["ppt/slides/_rels/zeta.xml.rels"] = m["ppt/slides/_rels/slide1.xml.rels"]
    m["ppt/slides/_rels/slide1.xml.rels"], m["ppt/slides/_rels/slide2.xml.rels"] = nil, nil
    m["ppt/_rels/presentation.xml.rels"] = m["ppt/_rels/presentation.xml.rels"]
      :gsub('Target="slides/slide1.xml"', 'Target="slides/alpha.xml"')
      :gsub('Target="slides/slide2.xml"', 'Target="slides/zeta.xml"')
    m["[Content_Types].xml"] = m["[Content_Types].xml"]
      :gsub("slides/slide1.xml", "slides/zeta.xml"):gsub("slides/slide2.xml", "slides/alpha.xml")
    emit(m, out_path("reorder.pptx"))
  end
  -- Known-anchor picture: off 144x72pt, ext 288x144pt on the
  -- 793.75x446.5pt canvas of deck.pptx (EMU / 12700).
  local pic = '<p:pic><p:nvPicPr><p:cNvPr id="20" name="pic"/><p:cNvPicPr/></p:nvPicPr>'
    .. '<p:blipFill><a:blip r:embed="rId9"/><a:stretch><a:fillRect/></a:stretch></p:blipFill>'
    .. '<p:spPr><a:xfrm><a:off x="1828800" y="914400"/><a:ext cx="3657600" cy="1828800"/></a:xfrm>'
    .. '<a:prstGeom prst="rect"><a:avLst/></a:prstGeom></p:spPr></p:pic>'
  do
    local m = clone()
    local s1 = assert(m["ppt/slides/slide1.xml"]:gsub("</p:spTree>", pic .. "</p:spTree>"))
    m["ppt/slides/slide1.xml"] = s1
    m["ppt/media/image1.png"] = make_png()
    m["ppt/slides/_rels/slide1.xml.rels"] = m["ppt/slides/_rels/slide1.xml.rels"]:gsub("</Relationships>",
      '<Relationship Id="rId9" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/image" Target="../media/image1.png"/></Relationships>')
    emit(m, out_path("picture.pptx"))
  end
  -- Broken picture reference on the second slide (no such rel).
  do
    local m = clone()
    m["ppt/slides/slide2.xml"] = m["ppt/slides/slide2.xml"]:gsub("</p:spTree>",
      pic:gsub('rId9', 'rId99') .. "</p:spTree>")
    emit(m, out_path("broken.pptx"))
  end
end

-- Binary PPT variants.
do
  local deck = cfb_read(read_file(fixture_dir .. "/deck.ppt"))
  write_file(out_path("repack512.ppt"), cfb_write(deck, 512))
  write_file(out_path("repack4096.ppt"), cfb_write(deck, 4096))
  local deckpic = cfb_read(read_file(fixture_dir .. "/deckpic.ppt"))
  write_file(out_path("revised.ppt"), cfb_write(revised_streams(deckpic), 512))
  local nopictures = {}
  for _, s in ipairs(deckpic) do
    if s.name ~= "Pictures" then nopictures[#nopictures + 1] = s end
  end
  write_file(out_path("nopictures.ppt"), cfb_write(nopictures, 512))
end
print("slide fixtures written to " .. out_dir)
