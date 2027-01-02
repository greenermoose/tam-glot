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

-- Classic xref table files (0.1.5): the streamed-xref cases above cover
-- /XRef streams and object streams; these cover a plain xref table, a
-- hybrid file, an incremental save, a rotated page, an OCR layer, and
-- ToUnicode ranges.

local function write_file(path, data)
    local file = assert(io.open(path, "wb"))
    assert(file:write(data))
    assert(file:close())
end

local function text_stream(text)
    return stream(("BT /F1 12 Tf 1 0 0 1 20 60 Tm (%s) Tj ET"):format(text))
end

local function classic_file(bodies, trailer_keys)
    local pdf = "%PDF-1.7\n%\238\238\238\238\n"
    local offsets = {}
    for i, body in ipairs(bodies) do
        offsets[i] = #pdf
        pdf = pdf .. ("%d 0 obj\n%s\nendobj\n"):format(i, body)
    end
    local xref_offset = #pdf
    pdf = pdf .. ("xref\n0 %d\n0000000000 65535 f \n"):format(#bodies + 1)
    for i = 1, #bodies do
        pdf = pdf .. ("%010d 00000 n \n"):format(offsets[i])
    end
    pdf = pdf .. ("trailer\n<< /Size %d /Root 1 0 R %s >>\n" ..
        "startxref\n%d\n%%%%EOF\n"):format(#bodies + 1, trailer_keys or "",
        xref_offset)
    return pdf, xref_offset, offsets
end

local function one_page(page_extra, content, font_extra, resources)
    return {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 200 100] >>",
        "<< /Type /Page /Parent 2 0 R /Resources << " ..
            (resources or "/Font << /F1 5 0 R >>") ..
            " >> /Contents 4 0 R " .. (page_extra or "") .. " >>",
        content,
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica " ..
            (font_extra or "") .. " >>",
    }
end

local function hybrid_file(bodies)
    -- Object 4 (the content stream) is listed only in the /XRefStm stream.
    local pdf = "%PDF-1.7\n%\238\238\238\238\n"
    local offsets = {}
    for i, body in ipairs(bodies) do
        offsets[i] = #pdf
        pdf = pdf .. ("%d 0 obj\n%s\nendobj\n"):format(i, body)
    end
    local stream_offset = #pdf
    local entry = be(1, 1) .. be(offsets[4], 4) .. be(0, 2)
    pdf = pdf .. "6 0 obj\n" .. stream(entry,
        "/Type /XRef /Size 7 /Index [4 1] /W [1 4 2]") .. "\nendobj\n"
    local xref_offset = #pdf
    pdf = pdf .. "xref\n0 4\n0000000000 65535 f \n"
    for i = 1, 3 do
        pdf = pdf .. ("%010d 00000 n \n"):format(offsets[i])
    end
    pdf = pdf .. ("5 2\n%010d 00000 n \n%010d 00000 n \n"):format(
        offsets[5], stream_offset)
    pdf = pdf .. ("trailer\n<< /Size 7 /Root 1 0 R /XRefStm %d >>\n" ..
        "startxref\n%d\n%%%%EOF\n"):format(stream_offset, xref_offset)
    return pdf
end

local function incremental_file(path)
    local bodies = one_page("", text_stream("Old text"))
    local pdf, xref_offset = classic_file(bodies)
    local replaced_at = #pdf
    pdf = pdf .. "4 0 obj\n" .. text_stream("New text") .. "\nendobj\n"
    local new_xref = #pdf
    pdf = pdf .. ("xref\n4 1\n%010d 00000 n \n"):format(replaced_at)
    pdf = pdf .. ("trailer\n<< /Size 6 /Root 1 0 R /Prev %d >>\n" ..
        "startxref\n%d\n%%%%EOF\n"):format(xref_offset, new_xref)
    write_file(path, pdf)
end

local directory = assert(arg[1], "expected output directory")
write_pdf(directory .. "/xref.pdf", false)
write_pdf(directory .. "/scan.pdf", true)

write_file(directory .. "/classic.pdf",
    (classic_file(one_page("", text_stream("Classic line")))))
write_file(directory .. "/hybrid.pdf",
    hybrid_file(one_page("", text_stream("Hybrid line"))))
incremental_file(directory .. "/incremental.pdf")
write_file(directory .. "/rotated.pdf",
    (classic_file(one_page("/Rotate 90", text_stream("Rotated line")))))

local ocr_bodies = one_page("/Rotate 0",
    stream("q 144 0 0 144 20 20 cm /I1 Do Q " ..
        "BT /F1 12 Tf 3 Tr 1 0 0 1 20 100 Tm (Hidden OCR line) Tj ET"),
    "", "/Font << /F1 5 0 R >> /XObject << /I1 6 0 R >>")
ocr_bodies[6] = stream(string.char(255, 0, 32, 128),
    "/Type /XObject /Subtype /Image /ColorSpace /DeviceGray " ..
    "/BitsPerComponent 8 /Width 2 /Height 2")
write_file(directory .. "/ocr.pdf", (classic_file(ocr_bodies)))

local cmap_text = "/CIDInit /ProcSet findresource begin\n" ..
    "12 dict begin\nbegincmap\n" ..
    "1 begincodespacerange\n<00> <FF>\nendcodespacerange\n" ..
    "1 beginbfrange\n<41> <43> <0061>\nendbfrange\n" ..
    "1 beginbfrange\n<44> <45> [<00C9> <00E8>]\nendbfrange\n" ..
    "endcmap\nend\nend\n"
local unicode_bodies = one_page("", text_stream("ABCDE"), "/ToUnicode 6 0 R")
unicode_bodies[6] = stream(cmap_text)
write_file(directory .. "/tounicode.pdf", (classic_file(unicode_bodies)))
