-- Bounded-parsing fixtures for 0.1.7: malformed or over-limit inputs that
-- must fail promptly, with nothing on stdout and no named output.
-- Pure Lua 5.5; usage: bounded-fixtures.lua FIXTURE_DIR OUT_DIR

local fixture_dir, out_dir = assert(arg[1]), assert(arg[2])
assert(fixture_dir and out_dir)

local function crc32(s)
    local crc = 0xffffffff
    for i = 1, #s do
        crc = crc ~ s:byte(i)
        for _ = 1, 8 do
            if (crc & 1) ~= 0 then
                crc = (crc >> 1) ~ 0xedb88320
            else
                crc = crc >> 1
            end
        end
    end
    return crc ~ 0xffffffff
end

local function write_all(path, data)
    local f = assert(io.open(path, "wb"))
    assert(f:write(data))
    assert(f:close())
end

-- Stored ZIP entries; opts.claim[name] overrides the uncompressed size in
-- both headers and opts.method[name] overrides the compression method.
local function write_zip(path, files, opts)
    opts = opts or {}
    local body, cd, offset = {}, {}, 0
    for _, entry in ipairs(files) do
        local name, data = entry[1], entry[2]
        local crc = crc32(data)
        local unc = (opts.claim and opts.claim[name]) or #data
        local method = (opts.method and opts.method[name]) or 0
        local lfh = string.pack("<I4I2I2I2I2I2I4I4I4I2I2",
            0x04034b50, 20, 0, method, 0, 0, crc, #data, unc, #name, 0)
        body[#body + 1] = lfh .. name .. data
        cd[#cd + 1] = string.pack("<I4I2I2I2I2I2I2I4I4I4I2I2I2I2I2I4I4",
            0x02014b50, 20, 20, 0, method, 0, 0, crc, #data, unc,
            #name, 0, 0, 0, 0, 0, offset) .. name
        offset = offset + #lfh + #name + #data
    end
    local cd_bytes = table.concat(cd)
    local eocd = string.pack("<I4I2I2I2I2I4I4I2",
        0x06054b50, 0, 0, #files, #files, #cd_bytes, offset, 0)
    write_all(path, table.concat(body) .. cd_bytes .. eocd)
end

local NS_REL = "http://schemas.openxmlformats.org/package/2006/relationships"
local NS_REL_OFFICE = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"

local function rels_xml(target)
    return '<Relationships xmlns="' .. NS_REL .. '">' ..
        '<Relationship Id="rId1" Type="' .. NS_REL_OFFICE ..
        '/officeDocument" Target="' .. target .. '"/></Relationships>'
end

local function document_xml(text)
    return '<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">' ..
        '<w:body><w:p><w:r><w:t>' .. text .. '</w:t></w:r></w:p></w:body></w:document>'
end

local OVER = 300 * 1024 * 1024 -- over the 256 MiB per-part input limit
do
    -- Valid ZIP, XML truncated mid-close: malformed, not partial content.
    local full = document_xml("Hello bounded world, this text must not survive truncation.")
    write_zip(out_dir .. "/trunc-xml.docx", {
        { "_rels/.rels", rels_xml("word/document.xml") },
        { "word/document.xml", full:sub(1, #full - 40) },
    })
    -- A deflated part claiming 300 MiB uncompressed: the reader must name
    -- the limit instead of decompressing or failing on the tiny payload.
    write_zip(out_dir .. "/oversized-part.docx", {
        { "_rels/.rels", rels_xml("word/document.xml") },
        { "word/document.xml", "\x63\x00\x00\x00\x00\x00" },
    }, { claim = { ["word/document.xml"] = OVER },
         method = { ["word/document.xml"] = 8 } })
end

local NS_PML = "http://schemas.openxmlformats.org/presentationml/2006/main"
local function presentation_xml()
    return '<p:presentation xmlns:p="' .. NS_PML .. '" xmlns:r="' .. NS_REL_OFFICE .. '">' ..
        '<p:sldIdLst><p:sldId id="256" r:id="rId2"/></p:sldIdLst></p:presentation>'
end
local function slide_rels_xml()
    return '<Relationships xmlns="' .. NS_REL .. '">' ..
        '<Relationship Id="rId2" Type="' .. NS_REL_OFFICE ..
        '/slide" Target="slides/slide1.xml"/></Relationships>'
end
local function slide_xml(text)
    return '<p:sld xmlns:p="' .. NS_PML .. '"><p:cSld><p:spTree/></p:cSld></p:sld>' .. text
end
do
    local cut = slide_xml(""):sub(1, -25)
    write_zip(out_dir .. "/trunc-slide.pptx", {
        { "_rels/.rels", rels_xml("ppt/presentation.xml") },
        { "ppt/presentation.xml", presentation_xml() },
        { "ppt/_rels/presentation.xml.rels", slide_rels_xml() },
        { "ppt/slides/slide1.xml", cut },
    })
    write_zip(out_dir .. "/oversized-slide.pptx", {
        { "_rels/.rels", rels_xml("ppt/presentation.xml") },
        { "ppt/presentation.xml", presentation_xml() },
        { "ppt/_rels/presentation.xml.rels", slide_rels_xml() },
        { "ppt/slides/slide1.xml", "\x63\x00\x00\x00\x00\x00" },
    }, { claim = { ["ppt/slides/slide1.xml"] = OVER },
         method = { ["ppt/slides/slide1.xml"] = 8 } })
end

-- CFB mutations of deck.ppt: point the directory stream's FAT entry at
-- itself (cycle) and out of range. Entries live in the FAT sector named
-- by DIFAT[floor(index / entries_per_sector)] in the header at offset 76.
do
    local f = assert(io.open(fixture_dir .. "/deck.ppt", "rb"))
    local d = f:read("a")
    assert(f:close())
    local function u32(pos) return (string.unpack("<I4", d, pos)) end
    local function patch(pos, v)
        return d:sub(1, pos - 1) .. string.pack("<I4", v) .. d:sub(pos + 4)
    end
    local sector = 1 << (d:byte(31) + d:byte(32) * 256)
    local per = sector / 4
    local dirstart = u32(49)
    local fat_index = math.floor(dirstart / per)
    local fatsec = u32(77 + fat_index * 4)
    local pos = (fatsec + 1) * sector + (dirstart % per) * 4 + 1
    write_all(out_dir .. "/cfb-cycle.ppt", patch(pos, dirstart))
    write_all(out_dir .. "/cfb-outofrange.ppt", patch(pos, 0xfffffffd))
end

-- PDFs with a classic xref table and uncompressed streams.
local function write_pdf(path, bodies)
    local pdf, offsets = "%PDF-1.7\n%bounded\n", {}
    for i, body in ipairs(bodies) do
        offsets[i] = #pdf + 1
        pdf = pdf .. i .. " 0 obj\n" .. body .. "\nendobj\n"
    end
    local xref = #pdf + 1
    local out = pdf .. "xref\n0 " .. (#bodies + 1) .. "\n0000000000 65535 f \n"
    for i = 1, #bodies do
        out = out .. string.format("%010d 00000 n \n", offsets[i] - 1)
    end
    out = out .. "trailer\n<< /Size " .. (#bodies + 1) ..
        " /Root 1 0 R >>\nstartxref\n" .. (xref - 1) .. "\n%%EOF\n"
    write_all(path, out)
end

local function stream(data)
    return "<< /Length " .. #data .. " >>\nstream\n" .. data .. "\nendstream"
end
do
    write_pdf(out_dir .. "/pdf-selfcycle.pdf", {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [2 0 R] /Count 1 /MediaBox [0 0 180 180] >>",
    })
    write_pdf(out_dir .. "/pdf-branchcycle.pdf", {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R 3 0 R] /Count 2 /MediaBox [0 0 180 180] >>",
        "<< /Type /Pages /Kids [2 0 R 2 0 R] /Count 2 /MediaBox [0 0 180 180] >>",
    })
    -- Fan-out 2 through 20 internal levels down to one leaf: without a
    -- visit budget this revisits nodes 2^21 times before any cap stops it.
    local bodies = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R 3 0 R] /Count 2 /MediaBox [0 0 180 180] >>",
    }
    for lvl = 3, 21 do
        bodies[lvl] = ("<< /Type /Pages /Kids [%d 0 R %d 0 R] /Count 2 " ..
            "/MediaBox [0 0 180 180] >>"):format(lvl + 1, lvl + 1)
    end
    bodies[22] = "<< /Type /Pages /Kids [23 0 R 23 0 R] /Count 2 /MediaBox [0 0 180 180] >>"
    bodies[23] = "<< /Type /Page /Parent 22 0 R /MediaBox [0 0 180 180] /Contents 24 0 R >>"
    bodies[24] = stream("")
    write_pdf(out_dir .. "/pdf-branch21.pdf", bodies)
    -- Recognized content with one unsupported operator (stroke): converts
    -- with a loss warning, and --strict must reject it with exit 3.
    local content = "BT /F1 12 Tf 1 0 0 1 20 60 Tm (Stroke loss) Tj ET " ..
        "20 20 m 40 40 l S"
    write_pdf(out_dir .. "/pdf-loss.pdf", {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 180 180] >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 180 180] " ..
            "/Resources << /Font << /F1 5 0 R >> >> /Contents 4 0 R >>",
        stream(content),
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
    })
end
print("bounded fixtures written to " .. out_dir)
