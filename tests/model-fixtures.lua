-- Build 0.2.0 model cases in pure Lua 5.5: a DOCX with a list inside a
-- table cell and a footnote reference between runs, and a PDF page with
-- a filled rectangle beside its only text.
local out = assert(arg[1], "expected output directory")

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

local function write_zip(path, files)
    local body, cd = {}, {}
    local offset = 0
    for _, entry in ipairs(files) do
        local name, data = entry[1], entry[2]
        local crc = crc32(data)
        local lfh = string.pack("<I4I2I2I2I2I2I4I4I4I2I2",
            0x04034b50, 20, 0, 0, 0, 0, crc, #data, #data, #name, 0)
        body[#body + 1] = lfh .. name .. data
        cd[#cd + 1] = string.pack("<I4I2I2I2I2I2I2I4I4I4I2I2I2I2I2I4I4",
            0x02014b50, 20, 20, 0, 0, 0, 0, crc, #data, #data,
            #name, 0, 0, 0, 0, 0, offset) .. name
        offset = offset + #lfh + #name + #data
    end
    local cd_bytes = table.concat(cd)
    local eocd = string.pack("<I4I2I2I2I2I4I4I2",
        0x06054b50, 0, 0, #files, #files, #cd_bytes, offset, 0)
    local f = assert(io.open(path, "wb"))
    assert(f:write(table.concat(body), cd_bytes, eocd))
    assert(f:close())
end

local NS = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
local PKG_NS = "http://schemas.openxmlformats.org/package/2006/relationships"
local WML = "http://schemas.openxmlformats.org/wordprocessingml/2006/main"

local function rels_xml(items)
    local parts = { '<Relationships xmlns="' .. PKG_NS .. '">' }
    for _, it in ipairs(items) do
        local mode = it.mode and (' TargetMode="' .. it.mode .. '"') or ""
        parts[#parts + 1] = string.format(
            '<Relationship Id="%s" Type="%s" Target="%s"%s/>',
            it.id, it.type, it.target, mode)
    end
    parts[#parts + 1] = "</Relationships>"
    return table.concat(parts)
end

local base = NS
local numbering = [[
<w:numbering xmlns:w="]] .. WML .. [[">
  <w:abstractNum w:abstractNumId="7">
    <w:lvl w:ilvl="0"><w:numFmt w:val="decimal"/></w:lvl>
  </w:abstractNum>
  <w:num w:numId="3"><w:abstractNumId w:val="7"/></w:num>
</w:numbering>]]

local footnotes = [[
<w:footnotes xmlns:w="]] .. WML .. [[">
  <w:footnote w:type="separator" w:id="-1">
    <w:p><w:r><w:t>SEPARATOR DECOY</w:t></w:r></w:p>
  </w:footnote>
  <w:footnote w:id="1">
    <w:p><w:r><w:t>Model note text</w:t></w:r></w:p>
  </w:footnote>
</w:footnotes>]]

local styles = '<w:styles xmlns:w="' .. WML .. '"></w:styles>'

local item = [[
<w:p><w:pPr><w:numPr><w:ilvl w:val="0"/><w:numId w:val="3"/></w:numPr></w:pPr><w:r><w:t>%s</w:t></w:r></w:p>]]
local doc_xml = [[
<w:document xmlns:w="]] .. WML .. [[" xmlns:r="]] .. NS .. [[">
<w:body>
  <w:p>
    <w:r><w:t>Before note</w:t></w:r>
    <w:r><w:footnoteReference w:id="1"/></w:r>
    <w:r><w:t xml:space="preserve"> after note</w:t></w:r>
  </w:p>
  <w:tbl>
    <w:tr>
      <w:tc>]] .. item:format("Cell item one") .. item:format("Cell item two") .. [[</w:tc>
      <w:tc><w:p><w:r><w:t>Plain cell</w:t></w:r></w:p></w:tc>
    </w:tr>
  </w:tbl>
  <w:sectPr><w:pgSz w:w="12240" w:h="15840"/></w:sectPr>
</w:body>
</w:document>]]

write_zip(out .. "/model.docx", {
    { "_rels/.rels", rels_xml({
        { id = "rMain", type = base .. "/officeDocument", target = "word/document.xml" },
    }) },
    { "word/document.xml", doc_xml },
    { "word/_rels/document.xml.rels", rels_xml({
        { id = "rNum", type = base .. "/numbering", target = "numbering.xml" },
        { id = "rFn", type = base .. "/footnotes", target = "footnotes.xml" },
        { id = "rSty", type = base .. "/styles", target = "styles.xml" },
    }) },
    { "word/numbering.xml", numbering },
    { "word/footnotes.xml", footnotes },
    { "word/styles.xml", styles },
})

-- One-page PDF: a filled rectangle (decorative) and one line of text,
-- with a classic cross-reference table.
local function write_pdf(path, content)
    local bodies = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 200 100] >>",
        "<< /Type /Page /Parent 2 0 R /Resources << /Font << /F1 5 0 R >> >> /Contents 4 0 R >>",
        ("<< /Length %d >>\nstream\n%s\nendstream"):format(#content, content),
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
    }
    local pdf = "%PDF-1.7\n%\238\238\238\238\n"
    local offsets = {}
    for i, body in ipairs(bodies) do
        offsets[i] = #pdf
        pdf = pdf .. ("%d 0 obj\n%s\nendobj\n"):format(i, body)
    end
    local xref = #pdf
    pdf = pdf .. ("xref\n0 %d\n0000000000 65535 f \n"):format(#bodies + 1)
    for i = 1, #bodies do
        pdf = pdf .. ("%010d 00000 n \n"):format(offsets[i])
    end
    pdf = pdf .. ("trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n")
        :format(#bodies + 1, xref)
    local f = assert(io.open(path, "wb"))
    assert(f:write(pdf))
    assert(f:close())
end

write_pdf(out .. "/decor.pdf",
    "1 0 0 1 rg 10 10 50 20 re f " ..
    "BT /F1 12 Tf 1 0 0 1 20 60 Tm (Decorative page) Tj ET")

print("model fixtures written to " .. out)
