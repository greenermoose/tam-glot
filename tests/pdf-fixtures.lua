-- Build compact PDF cases directly from ISO 32000-1 structures.
local ffi = require("ffi")
ffi.cdef[[
unsigned long compressBound(unsigned long sourceLen);
int compress(unsigned char *dest, unsigned long *destLen,
             const unsigned char *source, unsigned long sourceLen);
]]
local zlib = ffi.load("z")

local function stream(data, extra)
    local length = ffi.new("unsigned long[1]", zlib.compressBound(#data))
    local compressed = ffi.new("unsigned char[?]", tonumber(length[0]))
    assert(zlib.compress(compressed, length, data, #data) == 0)
    return ("<< /Length %d /Filter /FlateDecode %s >>\nstream\n"):format(
        tonumber(length[0]), extra or "") ..
        ffi.string(compressed, tonumber(length[0])) .. "\nendstream"
end

local function be(value, width)
    local bytes = {}
    for i = width, 1, -1 do
        bytes[i] = string.char(value % 256)
        value = math.floor(value / 256)
    end
    return table.concat(bytes)
end

local function write_pdf(path, scan)
    local pdf = "%PDF-1.7\n%\238\238\238\238\n"
    local index = { { 0, 0, 65535 }, { 2, 6, 0 }, { 2, 6, 1 }, { 2, 6, 2 } }

    local function object(number, body)
        assert(number == #index)
        index[#index + 1] = { 1, #pdf, 0 }
        pdf = pdf .. ("%d 0 obj\n%s\nendobj\n"):format(number, body)
    end

    local resources
    if scan then
        resources = "/XObject << /I1 5 0 R >>"
        object(4, stream("q 144 0 0 144 20 20 cm /I1 Do Q"))
        object(5, stream(string.char(255, 0, 32, 128),
            "/Type /XObject /Subtype /Image /ColorSpace /DeviceGray " ..
            "/BitsPerComponent 8 /Width 2 /Height 2"))
    else
        -- The second baseline is painted first.
        resources = "/Font << /F1 5 0 R >>"
        object(4, stream("BT /F1 12 Tf 1 0 0 1 20 60 Tm (Second line) Tj " ..
            "1 0 0 1 20 100 Tm (First line) Tj ET"))
        object(5, "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>")
    end

    local bodies = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 180 180] >>",
        "<< /Type /Page /Parent 2 0 R /Resources << " .. resources ..
            " >> /Contents 4 0 R >>",
    }
    local offsets, object_data = "", ""
    for i, body in ipairs(bodies) do
        offsets = offsets .. ("%d %d "):format(i, #object_data)
        object_data = object_data .. body .. " "
    end
    object(6, stream(offsets .. object_data,
        ("/Type /ObjStm /N 3 /First %d"):format(#offsets)))

    local offset = #pdf
    index[#index + 1] = { 1, offset, 0 }
    local entries = {}
    for i, entry in ipairs(index) do
        entries[i] = be(entry[1], 1) .. be(entry[2], 4) .. be(entry[3], 2)
    end
    local file = assert(io.open(path, "wb"))
    assert(file:write(pdf, "7 0 obj\n", stream(table.concat(entries),
        "/Type /XRef /Size 8 /Root 1 0 R /W [1 4 2]"),
        ("\nendobj\nstartxref\n%d\n%%%%EOF\n"):format(offset)))
    assert(file:close())
end

local directory = assert(arg[1], "expected output directory")
write_pdf(directory .. "/xref.pdf", false)
write_pdf(directory .. "/scan.pdf", true)
