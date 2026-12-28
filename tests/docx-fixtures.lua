-- Build compact DOCX test packages directly in pure Lua 5.5.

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

local function png_chunk(kind, data)
    return string.pack(">I4", #data) .. kind .. data ..
           string.pack(">I4", crc32(kind .. data))
end

local function make_png()
    local ihdr = string.pack(">I4I4BBBBB", 1, 1, 8, 2, 0, 0, 0)
    -- Uncompressed zlib stream for 1x1 RGB pixel (filter 0, RGB 255, 0, 0).
    local raw = "\0\255\0\0"
    local idat = "\x78\x01\x01" .. string.pack("<I2I2", #raw, (~#raw) & 0xffff) ..
                 raw .. string.pack(">I4", 0x03020100)
    return "\x89PNG\r\n\x1a\n" ..
           png_chunk("IHDR", ihdr) ..
           png_chunk("IDAT", idat) ..
           png_chunk("IEND", "")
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

local PNG = make_png()
local NS_PKG = "http://schemas.openxmlformats.org/package/2006/relationships"

local function build_equiv(path, opts)
    local w = opts.w
    local r = opts.r
    local wp = opts.wp
    local a = opts.a
    local pic = opts.pic
    local ns = opts.ns
    local rel_base = opts.rel_base

    local function rels_xml(items)
        local parts = { '<Relationships xmlns="' .. NS_PKG .. '">' }
        for _, it in ipairs(items) do
            local mode = it.mode and (' TargetMode="' .. it.mode .. '"') or ""
            parts[#parts + 1] = string.format(
                '<Relationship Id="%s" Type="%s" Target="%s"%s/>',
                it.id, it.type, it.target, mode)
        end
        parts[#parts + 1] = "</Relationships>"
        return table.concat(parts)
    end

    local styles = string.format([[
<%s:styles xmlns:%s="%s">
  <%s:style %s:type="paragraph" %s:styleId="TitleLike">
    <%s:pPr><%s:outlineLvl %s:val="0"/></%s:pPr>
    <%s:rPr><%s:b/></%s:rPr>
  </%s:style>
</%s:styles>]],
        w, w, ns.wml, w, w, w, w, w, w, w, w, w, w, w, w)

    local numbering = string.format([[
<%s:numbering xmlns:%s="%s">
  <%s:abstractNum %s:abstractNumId="7">
    <%s:lvl %s:ilvl="0"><%s:numFmt %s:val="decimal"/></%s:lvl>
  </%s:abstractNum>
  <%s:num %s:numId="3"><%s:abstractNumId %s:val="7"/></%s:num>
</%s:numbering>]],
        w, w, ns.wml, w, w, w, w, w, w, w, w, w, w, w, w, w, w)

    local header = string.format([[
<%s:hdr xmlns:%s="%s">
  <%s:p><%s:r><%s:t>Header banner</%s:t></%s:r></%s:p>
</%s:hdr>]], w, w, ns.wml, w, w, w, w, w, w, w)

    local footnotes = string.format([[
<%s:footnotes xmlns:%s="%s">
  <%s:footnote %s:type="separator" %s:id="-1">
    <%s:p><%s:r><%s:t>SEPARATOR DECOY</%s:t></%s:r></%s:p>
  </%s:footnote>
  <%s:footnote %s:id="1">
    <%s:p><%s:r><%s:t>Cited note</%s:t></%s:r></%s:p>
  </%s:footnote>
  <%s:footnote %s:id="2">
    <%s:p><%s:r><%s:t>UNREFERENCED NOTE DECOY</%s:t></%s:r></%s:p>
  </%s:footnote>
</%s:footnotes>]],
        w, w, ns.wml,
        w, w, w, w, w, w, w, w, w, w,
        w, w, w, w, w, w, w, w, w,
        w, w, w, w, w, w, w, w, w, w)

    local foreign = opts.decoys and
        '<other:p xmlns:other="http://example.com/other"><other:r><other:t>FOREIGN NS DECOY</other:t></other:r></other:p>'
        or ""

    local doc_xml = string.format([[
<%s:document xmlns:%s="%s" xmlns:%s="%s" xmlns:%s="%s" xmlns:%s="%s" xmlns:%s="%s">
<%s:body>
  <%s:p><%s:pPr><%s:pStyle %s:val="TitleLike"/></%s:pPr><%s:r><%s:t>DOCX Repair Title</%s:t></%s:r></%s:p>
  %s
  <%s:p>
    <%s:r><%s:t xml:space="preserve">Lead </%s:t></%s:r>
    <%s:r><%s:rPr><%s:b/></%s:rPr><%s:t>
      bold
    </%s:t></%s:r>
    <%s:r><%s:rPr><%s:i/></%s:rPr><%s:t xml:space="preserve"> italic</%s:t><%s:tab/><%s:t>after tab</%s:t><%s:br/><%s:t>line two</%s:t></%s:r>
    <%s:hyperlink %s:id="rLnk"><%s:r><%s:t xml:space="preserve"> safe link</%s:t></%s:r></%s:hyperlink>
    <%s:hyperlink %s:anchor="sec1"><%s:r><%s:t xml:space="preserve"> jump</%s:t></%s:r></%s:hyperlink>
    <%s:del><%s:r><%s:delText>DELETED TEXT</%s:delText></%s:r></%s:del>
  </%s:p>
  <%s:p>
    <%s:r><%s:t>Before image</%s:t></%s:r>
    <%s:r><%s:drawing><%s:inline><%s:extent cx="914400" cy="914400"/><%s:docPr id="1" name="Chip" descr="Inline chip"/><%s:graphic><%s:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/picture"><%s:pic><%s:blipFill><%s:blip %s:embed="rImg"/></%s:blipFill></%s:pic></%s:graphicData></%s:graphic></%s:inline></%s:drawing></%s:r>
    <%s:r><%s:t>After image</%s:t></%s:r>
  </%s:p>
  <%s:p>
    <%s:r><%s:t>Before break</%s:t><%s:br %s:type="page"/><%s:t>After break</%s:t><%s:footnoteReference %s:id="1"/></%s:r>
  </%s:p>
  <%s:p>
    <%s:pPr><%s:numPr><%s:ilvl %s:val="0"/><%s:numId %s:val="3"/></%s:numPr></%s:pPr>
    <%s:r><%s:t>First item</%s:t></%s:r>
  </%s:p>
  <%s:tbl>
    <%s:tr>
      <%s:tc><%s:p><%s:r><%s:t>Cell A</%s:t></%s:r></%s:p></%s:tc>
      <%s:tc><%s:p><%s:r><%s:t>Cell B</%s:t></%s:r></%s:p></%s:tc>
    </%s:tr>
  </%s:tbl>
  <%s:sectPr>
    <%s:headerReference %s:type="default" %s:id="rHdr"/>
    <%s:pgSz %s:w="12240" %s:h="15840"/>
  </%s:sectPr>
</%s:body>
</%s:document>]],
        w, w, ns.wml, r, ns.rel, wp, ns.wp, a, ns.dml, pic, ns.pic,
        w,
        w, w, w, w, w, w, w, w, w, w,
        foreign,
        w,
        w, w, w, w,
        w, w, w, w, w, w, w,
        w, w, w, w, w, w, w, w, w, w, w, w, w,
        w, r, w, w, w, w, w,
        w, w, w, w, w, w, w,
        w, w, w, w, w, w,
        w,
        w,
        w, w, w, w,
        w, w, wp, wp, wp, a, a, pic, pic, a, r, pic, pic, a, a, wp, w, w,
        w, w, w, w,
        w,
        w,
        w, w, w, w, w, w, w, w, w, w,
        w,
        w,
        w, w, w, w, w, w, w, w,
        w, w, w, w,
        w,
        w,
        w,
        w, w, w, w, w, w, w, w,
        w, w, w, w, w, w, w, w,
        w,
        w,
        w,
        w, w, r,
        w, w, w,
        w,
        w, w)

    local main_rels = {
        { id = "rSty", type = rel_base .. "styles", target = opts.targets.styles },
        { id = "rNum", type = rel_base .. "numbering", target = opts.targets.numbering },
        { id = "rHdr", type = rel_base .. "header", target = opts.targets.header },
        { id = "rFn",  type = rel_base .. "footnotes", target = opts.targets.footnotes },
        { id = "rImg", type = rel_base .. "image", target = opts.targets.image },
        { id = "rLnk", type = rel_base .. "hyperlink", target = "https://example.com/guide", mode = "External" },
    }
    if opts.decoys then
        main_rels[#main_rels + 1] = {
            id = "rUnusedHdr",
            type = rel_base .. "header",
            target = "./hdr/unused.xml",
        }
    end

    local files = {
        { "_rels/.rels", rels_xml({
            { id = "rMain", type = rel_base .. "officeDocument", target = opts.main_target },
        }) },
        { opts.paths.main, doc_xml },
        { opts.paths.main_rels, rels_xml(main_rels) },
        { opts.paths.styles, styles },
        { opts.paths.numbering, numbering },
        { opts.paths.header, header },
        { opts.paths.footnotes, footnotes },
        { opts.paths.image, PNG },
    }
    if opts.decoys then
        files[#files + 1] = {
            "word/document.xml",
            '<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">' ..
            '<w:body><w:p><w:r><w:t>UNREFERENCED MAIN DECOY</w:t></w:r></w:p></w:body></w:document>'
        }
        files[#files + 1] = {
            "content/nested/hdr/unused.xml",
            string.format('<%s:hdr xmlns:%s="%s"><%s:p><%s:r><%s:t>UNREFERENCED HEADER DECOY</%s:t></%s:r></%s:p></%s:hdr>',
                w, w, ns.wml, w, w, w, w, w, w, w)
        }
        files[#files + 1] = {
            "content/nested/extra.xml",
            string.format('<%s:hdr xmlns:%s="%s"><%s:p><%s:r><%s:t>UNREFERENCED PART DECOY</%s:t></%s:r></%s:p></%s:hdr>',
                w, w, ns.wml, w, w, w, w, w, w, w)
        }
    end
    write_zip(path, files)
end

local function build_inert(path)
    local rel_base = "http://schemas.openxmlformats.org/officeDocument/2006/relationships/"
    local root_rels = '<Relationships xmlns="' .. NS_PKG .. '">' ..
        '<Relationship Id="r1" Type="' .. rel_base .. 'officeDocument" Target="word/document.xml"/></Relationships>'
    local doc_rels = '<Relationships xmlns="' .. NS_PKG .. '">' ..
        '<Relationship Id="extImg" Type="' .. rel_base .. 'image" Target="https://example.com/tracker.png" TargetMode="External"/>' ..
        '<Relationship Id="extEmb" Type="' .. rel_base .. 'image" Target="file:///etc/passwd" TargetMode="External"/>' ..
        '<Relationship Id="trav" Type="' .. rel_base .. 'image" Target="../../etc/passwd"/>' ..
        '<Relationship Id="badJs" Type="' .. rel_base .. 'hyperlink" Target="javascript:alert(1)" TargetMode="External"/>' ..
        '<Relationship Id="badFile" Type="' .. rel_base .. 'hyperlink" Target="file:///etc/shadow" TargetMode="External"/>' ..
        '<Relationship Id="badType" Type="http://evil.example/hyperlink" Target="https://example.com/spoof" TargetMode="External"/>' ..
        '</Relationships>'
    local doc_xml = [[
<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"
            xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"
            xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main"
            xmlns:wp="http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing"
            xmlns:pic="http://schemas.openxmlformats.org/drawingml/2006/picture">
<w:body>
  <w:p><w:r><w:t>Keep safe text</w:t></w:r></w:p>
  <w:p><w:r><w:drawing><wp:inline><a:graphic><a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/picture"><pic:pic><pic:blipFill><a:blip r:link="extImg"/></pic:blipFill></pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r></w:p>
  <w:p><w:r><w:drawing><wp:inline><a:graphic><a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/picture"><pic:pic><pic:blipFill><a:blip r:embed="extEmb"/></pic:blipFill></pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r></w:p>
  <w:p><w:r><w:drawing><wp:inline><a:graphic><a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/picture"><pic:pic><pic:blipFill><a:blip r:embed="trav"/></pic:blipFill></pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r></w:p>
  <w:p><w:hyperlink r:id="badJs"><w:r><w:t>JS text</w:t></w:r></w:hyperlink></w:p>
  <w:p><w:hyperlink r:id="badFile"><w:r><w:t>File text</w:t></w:r></w:hyperlink></w:p>
  <w:p><w:hyperlink r:id="badType"><w:r><w:t>Spoof text</w:t></w:r></w:hyperlink></w:p>
</w:body>
</w:document>]]
    write_zip(path, {
        { "_rels/.rels", root_rels },
        { "word/document.xml", doc_xml },
        { "word/_rels/document.xml.rels", doc_rels },
    })
end

local dir = assert(arg[1], "expected output directory")

build_equiv(dir .. "/equiv-transitional.docx", {
    w = "w", r = "r", wp = "wp", a = "a", pic = "pic",
    ns = {
        wml = "http://schemas.openxmlformats.org/wordprocessingml/2006/main",
        rel = "http://schemas.openxmlformats.org/officeDocument/2006/relationships",
        wp  = "http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing",
        dml = "http://schemas.openxmlformats.org/drawingml/2006/main",
        pic = "http://schemas.openxmlformats.org/drawingml/2006/picture",
    },
    rel_base = "http://schemas.openxmlformats.org/officeDocument/2006/relationships/",
    main_target = "word/document.xml",
    paths = {
        main = "word/document.xml",
        main_rels = "word/_rels/document.xml.rels",
        styles = "word/styles.xml",
        numbering = "word/numbering.xml",
        header = "word/header1.xml",
        footnotes = "word/footnotes.xml",
        image = "word/media/chip.png",
    },
    targets = {
        styles = "styles.xml",
        numbering = "numbering.xml",
        header = "header1.xml",
        footnotes = "footnotes.xml",
        image = "media/chip.png",
    },
    decoys = false,
})

build_equiv(dir .. "/equiv-strict-relocated.docx", {
    w = "doc", r = "rel", wp = "draw", a = "gfx", pic = "img",
    ns = {
        wml = "http://purl.oclc.org/ooxml/wordprocessingml/main",
        rel = "http://purl.oclc.org/ooxml/officeDocument/relationships",
        wp  = "http://purl.oclc.org/ooxml/drawingml/wordprocessingDrawing",
        dml = "http://purl.oclc.org/ooxml/drawingml/main",
        pic = "http://purl.oclc.org/ooxml/drawingml/picture",
    },
    rel_base = "http://purl.oclc.org/ooxml/officeDocument/relationships/",
    main_target = "/content/nested/main.xml",
    paths = {
        main = "content/nested/main.xml",
        main_rels = "content/nested/_rels/main.xml.rels",
        styles = "content/shared/styles.xml",
        numbering = "content/shared/num.xml",
        header = "content/nested/hdr/h1.xml",
        footnotes = "content/notes/fn.xml",
        image = "assets/chip.png",
    },
    targets = {
        styles = "../shared/styles.xml",
        numbering = "../shared/num.xml",
        header = "./hdr/h1.xml",
        footnotes = "../notes/fn.xml",
        image = "/assets/chip.png",
    },
    decoys = true,
})

build_inert(dir .. "/inert-external.docx")
