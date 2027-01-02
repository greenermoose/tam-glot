-- Build the 0.2.2 section case in pure Lua 5.5: a two-section DOCX whose
-- sections carry their own headers and footers (the second inherits its
-- header), with first/even header variants recorded but not shown in
-- flowing output, an unused header part, a twice-referenced footnote, an
-- endnote, a bookmark with an internal link to it, safe and unsafe links,
-- a complex field, and inserted and deleted runs.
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

local function hdr(text)
    return '<w:hdr xmlns:w="' .. WML .. '"><w:p><w:r><w:t>' .. text ..
        '</w:t></w:r></w:p></w:hdr>'
end

local function ftr(text)
    return '<w:ftr xmlns:w="' .. WML .. '"><w:p><w:r><w:t>' .. text ..
        '</w:t></w:r></w:p></w:ftr>'
end

local footnotes = [[
<w:footnotes xmlns:w="]] .. WML .. [[">
  <w:footnote w:type="separator" w:id="-1">
    <w:p><w:r><w:t>SEPARATOR DECOY</w:t></w:r></w:p>
  </w:footnote>
  <w:footnote w:type="continuationSeparator" w:id="0">
    <w:p><w:r><w:t>CONTINUATION SEPARATOR DECOY</w:t></w:r></w:p>
  </w:footnote>
  <w:footnote w:type="continuationNotice" w:id="2">
    <w:p><w:r><w:t>CONTINUATION NOTICE DECOY</w:t></w:r></w:p>
  </w:footnote>
  <w:footnote w:id="1">
    <w:p><w:r><w:t>Repeated note text</w:t></w:r></w:p>
  </w:footnote>
  <w:footnote w:id="9">
    <w:p><w:r><w:t>UNREFERENCED NOTE DECOY</w:t></w:r></w:p>
  </w:footnote>
</w:footnotes>]]

local endnotes = [[
<w:endnotes xmlns:w="]] .. WML .. [[">
  <w:endnote w:id="5">
    <w:p><w:r><w:t>End note text</w:t></w:r></w:p>
  </w:endnote>
</w:endnotes>]]

local styles = '<w:styles xmlns:w="' .. WML .. '"></w:styles>'

local doc_xml = [[
<w:document xmlns:w="]] .. WML .. [[" xmlns:r="]] .. NS .. [[">
<w:body>
  <w:p>
    <w:r><w:t>Section one body</w:t></w:r>
    <w:r><w:footnoteReference w:id="1"/></w:r>
    <w:r><w:t xml:space="preserve"> and again</w:t></w:r>
    <w:r><w:footnoteReference w:id="1"/></w:r>
    <w:hyperlink w:anchor="target1"><w:r><w:t xml:space="preserve"> Jump to target</w:t></w:r></w:hyperlink>
    <w:bookmarkStart w:id="10" w:name="target1"/>
    <w:r><w:t xml:space="preserve"> Target text</w:t></w:r>
    <w:bookmarkEnd w:id="10"/>
  </w:p>
  <w:p>
    <w:pPr><w:sectPr>
      <w:headerReference w:type="default" r:id="rHdr1"/>
      <w:headerReference w:type="first" r:id="rHdr1First"/>
      <w:headerReference w:type="even" r:id="rHdr1Even"/>
      <w:footerReference w:type="default" r:id="rFtr1"/>
      <w:pgSz w:w="12240" w:h="15840"/>
    </w:sectPr></w:pPr>
    <w:r><w:t>Section one last para</w:t></w:r>
  </w:p>
  <w:p>
    <w:r><w:t xml:space="preserve">Section two body </w:t></w:r>
    <w:ins><w:r><w:t xml:space="preserve">Inserted words </w:t></w:r></w:ins>
    <w:del><w:r><w:delText>DELETED WORDS DECOY </w:delText></w:r></w:del>
    <w:r><w:fldChar w:fldCharType="begin"/></w:r>
    <w:r><w:instrText xml:space="preserve"> PAGE </w:instrText></w:r>
    <w:r><w:fldChar w:fldCharType="separate"/></w:r>
    <w:r><w:t>Cached field text</w:t></w:r>
    <w:r><w:fldChar w:fldCharType="end"/></w:r>
    <w:r><w:endnoteReference w:id="5"/></w:r>
    <w:hyperlink r:id="rLnk"><w:r><w:t xml:space="preserve"> External link</w:t></w:r></w:hyperlink>
    <w:hyperlink r:id="rBad"><w:r><w:t xml:space="preserve"> Unsafe link text</w:t></w:r></w:hyperlink>
  </w:p>
  <w:p>
    <w:r><w:t>Section two last para</w:t></w:r>
  </w:p>
  <w:sectPr>
    <w:footerReference w:type="default" r:id="rFtr2"/>
    <w:pgSz w:w="12240" w:h="15840"/>
  </w:sectPr>
</w:body>
</w:document>]]

write_zip(out .. "/sections.docx", {
    { "_rels/.rels", rels_xml({
        { id = "rMain", type = base .. "/officeDocument", target = "word/document.xml" },
    }) },
    { "word/document.xml", doc_xml },
    { "word/_rels/document.xml.rels", rels_xml({
        { id = "rHdr1", type = base .. "/header", target = "header1.xml" },
        { id = "rHdr1First", type = base .. "/header", target = "header1-first.xml" },
        { id = "rHdr1Even", type = base .. "/header", target = "header1-even.xml" },
        { id = "rHdrUnused", type = base .. "/header", target = "header-unused.xml" },
        { id = "rFtr1", type = base .. "/footer", target = "footer1.xml" },
        { id = "rFtr2", type = base .. "/footer", target = "footer2.xml" },
        { id = "rFn", type = base .. "/footnotes", target = "footnotes.xml" },
        { id = "rEn", type = base .. "/endnotes", target = "endnotes.xml" },
        { id = "rSty", type = base .. "/styles", target = "styles.xml" },
        { id = "rLnk", type = base .. "/hyperlink", target = "https://example.com/sections", mode = "External" },
        { id = "rBad", type = base .. "/hyperlink", target = "javascript:alert(1)", mode = "External" },
    }) },
    { "word/header1.xml", hdr("Header one") },
    { "word/header1-first.xml", hdr("FIRST HEADER DECOY") },
    { "word/header1-even.xml", hdr("EVEN HEADER DECOY") },
    { "word/header-unused.xml", hdr("UNUSED HEADER DECOY") },
    { "word/footer1.xml", ftr("Footer one") },
    { "word/footer2.xml", ftr("Footer two") },
    { "word/footnotes.xml", footnotes },
    { "word/endnotes.xml", endnotes },
    { "word/styles.xml", styles },
})

print("sections fixtures written to " .. out)
