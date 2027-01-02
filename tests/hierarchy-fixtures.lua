-- Build the 0.2.1 hierarchy case in pure Lua 5.5: a DOCX with a
-- custom heading inherited through a style chain, emphasis disabled
-- by a derived character style, a nested numbered list restarting
-- at 7 (and again after the parent level advances), a style-linked
-- list item, and a rectangular 2x2 table merge.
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
        parts[#parts + 1] = string.format(
            '<Relationship Id="%s" Type="%s" Target="%s"/>',
            it.id, it.type, it.target)
    end
    parts[#parts + 1] = "</Relationships>"
    return table.concat(parts)
end

local styles = [[
<w:styles xmlns:w="]] .. WML .. [[">
  <w:style w:type="character" w:styleId="NormalEmph">
    <w:rPr><w:b/><w:i/></w:rPr>
  </w:style>
  <w:style w:type="character" w:styleId="QuietEmph">
    <w:basedOn w:val="NormalEmph"/>
    <w:rPr><w:i w:val="0"/></w:rPr>
  </w:style>
  <w:style w:type="paragraph" w:styleId="HeadingBase">
    <w:pPr><w:outlineLvl w:val="1"/></w:pPr>
    <w:rPr><w:b/></w:rPr>
  </w:style>
  <w:style w:type="paragraph" w:styleId="CustomHeading">
    <w:basedOn w:val="HeadingBase"/>
  </w:style>
  <w:style w:type="paragraph" w:styleId="StyledList">
    <w:pPr><w:numPr><w:ilvl w:val="0"/><w:numId w:val="3"/></w:numPr></w:pPr>
  </w:style>
</w:styles>]]

local numbering = [[
<w:numbering xmlns:w="]] .. WML .. [[">
  <w:abstractNum w:abstractNumId="7">
    <w:lvl w:ilvl="0">
      <w:start w:val="1"/><w:numFmt w:val="decimal"/><w:lvlText w:val="%1."/>
    </w:lvl>
    <w:lvl w:ilvl="1">
      <w:start w:val="1"/><w:numFmt w:val="decimal"/>
      <w:lvlRestart w:val="1"/><w:lvlText w:val="%2."/>
    </w:lvl>
  </w:abstractNum>
  <w:num w:numId="3">
    <w:abstractNumId w:val="7"/>
    <w:lvlOverride w:ilvl="1"><w:startOverride w:val="7"/></w:lvlOverride>
  </w:num>
</w:numbering>]]

local function item(level, text)
    return string.format(
        '<w:p><w:pPr><w:numPr><w:ilvl w:val="%d"/><w:numId w:val="3"/>'
        .. '</w:numPr></w:pPr><w:r><w:t>%s</w:t></w:r></w:p>',
        level, text)
end

local doc_xml = [[
<w:document xmlns:w="]] .. WML .. [[" xmlns:r="]] .. NS .. [[">
<w:body>
  <w:p>
    <w:pPr><w:pStyle w:val="CustomHeading"/></w:pPr>
    <w:r><w:t>Inherited heading</w:t></w:r>
  </w:p>
  <w:p>
    <w:r><w:rPr><w:rStyle w:val="NormalEmph"/></w:rPr><w:t xml:space="preserve">Loud </w:t></w:r>
    <w:r><w:rPr><w:rStyle w:val="QuietEmph"/></w:rPr><w:t>quiet emphasis</w:t></w:r>
  </w:p>
]] .. item(0, "Top one") .. item(1, "Nested seven") .. item(1, "Nested eight")
  .. item(0, "Top two") .. item(1, "Nested again seven") .. [[
  <w:p><w:r><w:t>Between lists</w:t></w:r></w:p>
  <w:p>
    <w:pPr><w:pStyle w:val="StyledList"/></w:pPr>
    <w:r><w:t>Styled top</w:t></w:r>
  </w:p>
  <w:tbl>
    <w:tr>
      <w:tc>
        <w:tcPr><w:gridSpan w:val="2"/><w:vMerge w:val="restart"/></w:tcPr>
        <w:p><w:r><w:t>Merged cell</w:t></w:r></w:p>
      </w:tc>
      <w:tc><w:p><w:r><w:t>Right one</w:t></w:r></w:p></w:tc>
    </w:tr>
    <w:tr>
      <w:tc>
        <w:tcPr><w:gridSpan w:val="2"/><w:vMerge/></w:tcPr>
        <w:p/>
      </w:tc>
      <w:tc><w:p><w:r><w:t>Right two</w:t></w:r></w:p></w:tc>
    </w:tr>
    <w:tr>
      <w:tc><w:p><w:r><w:t>Below one</w:t></w:r></w:p></w:tc>
      <w:tc><w:p><w:r><w:t>Below two</w:t></w:r></w:p></w:tc>
      <w:tc><w:p><w:r><w:t>Below three</w:t></w:r></w:p></w:tc>
    </w:tr>
  </w:tbl>
  <w:sectPr><w:pgSz w:w="12240" w:h="15840"/></w:sectPr>
</w:body>
</w:document>]]

write_zip(out .. "/hierarchy.docx", {
    { "_rels/.rels", rels_xml({
        { id = "rMain", type = NS .. "/officeDocument", target = "word/document.xml" },
    }) },
    { "word/document.xml", doc_xml },
    { "word/_rels/document.xml.rels", rels_xml({
        { id = "rNum", type = NS .. "/numbering", target = "numbering.xml" },
        { id = "rSty", type = NS .. "/styles", target = "styles.xml" },
    }) },
    { "word/numbering.xml", numbering },
    { "word/styles.xml", styles },
})

print("hierarchy fixtures written to " .. out)
