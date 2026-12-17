-- Exercise the interactive prompt with a kernel-console TERM and xterm.
local directory = arg[0]:match("^(.*)/[^/]+$") or "."
package.path = directory .. "/vendor/?.lua"

local ffi = require("ffi")
local P = require("tam_test.process")
ffi.cdef[[
int openpty(int *master, int *slave, char *name, const void *term, const void *size);
long read(int fd, void *data, unsigned long size);
long write(int fd, const void *data, unsigned long size);
int fcntl(int fd, int command, ...);
]]
local C = ffi.C

local binary, fixtures, work = table.unpack(arg)
local word, pages = fixtures .. "/word.docx", fixtures .. "/pages.pdf"

local function session(term, exercise)
    local master, slave = ffi.new("int[1]"), ffi.new("int[1]")
    assert(C.openpty(master, slave, nil, nil, nil) == 0, "openpty")
    local fd = master[0]
    local started, child = pcall(function()
        assert(C.fcntl(fd, 4, ffi.cast("int", 2048)) == 0, "nonblocking master")
        return P.spawn({ binary }, { env = { TERM = term }, cwd = work,
            terminal = { master = fd, slave = slave[0] } })
    end)
    C.close(slave[0])
    if not started then C.close(fd); error(child, 0) end

    local buffer, output, eof = ffi.new("char[8192]"), "", false
    local function read_until(predicate)
        local deadline = P.now() + 10
        while not predicate() and P.now() < deadline do
            local n = eof and 0 or tonumber(C.read(fd, buffer, 8192))
            if n > 0 then
                output = output .. ffi.string(buffer, n)
                assert(#output < 1024 * 1024, "prompt transcript exceeded limit")
            elseif n == 0 or ffi.errno() == 5 then
                eof = true
                P.sleep(0.005)
            elseif ffi.errno() == 11 or ffi.errno() == 4 then
                P.sleep(0.005)
            else
                error("read PTY failed (errno " .. ffi.errno() .. ")")
            end
        end
        assert(predicate(), output)
    end

    local function send(data)
        assert(C.write(fd, data, #data) == #data, "could not write prompt input")
    end

    local ok, message = pcall(exercise, send, function(prompt)
        read_until(function() return output:find(prompt, 1, true) end)
    end, child)
    if ok then
        ok, message = pcall(read_until, function() return eof and child:poll() ~= nil end)
    end
    C.close(fd)
    local result = child:finish()
    if not ok then error(message, 0) end
    return result.code, output
end

local function play(term, input, want)
    local code, output = session(term, function(send) send(input) end)
    assert(code == (want or 0), output)
    return output
end

local function has(text, fragment)
    assert(text:find(fragment, 1, true), text)
end

local function has_doc(path)
    has(P.read(path), "Word café")
end

for _, term in ipairs({ "linux", "xterm-256color" }) do
    local dest = work .. "/terminal-" .. term .. ".txt"
    local text = play(term, word .. "\n1\n" .. dest .. "\n")
    has(text, "Input file")
    has(text, "Output file")
    has_doc(dest)
end

local corrected = work .. "/corrected.txt"
local correction = play("xterm-256color", work .. "/missing.docx\n" .. word .. "\n9\n1\n" .. corrected .. "\n")
local _, input_count = correction:gsub("Input file:", "")
local _, format_count = correction:gsub("Output format %[1%]:", "")
assert(input_count >= 2 and format_count >= 2, correction)
has(correction, "cannot read")
has(correction, "Choose 1-5")
has_doc(corrected)

for _, case in ipairs({
    { "linux", "", "Input file: ", false },
    { "linux", word .. "\n", "Output format [1]: ", false },
    { "linux", word .. "\n1\n", "Output file [", false },
    { "linux", "", "Input file: ", true },
    { "xterm-256color", word .. "\n1\n", "Output file [", true },
}) do
    local code, text = session(case[1], function(send, wait_for, child)
        if case[2] ~= "" then send(case[2]) end
        wait_for(case[3])
        if case[4] then
            P.sleep(0.15)
            child:signal(2)
        else
            send("\4")
        end
    end)
    assert(code == (case[4] and 130 or 0), text)
    if case[4] then assert(not text:find("Interrupted system call", 1, true), text) end
end

local confirm, replacement = work .. "/confirm.txt", work .. "/confirm-new.txt"
P.write(confirm, "original\n")
has(play("xterm-256color", word .. "\n1\n" .. confirm .. "\nn\n" .. replacement .. "\n"),
    "Overwrite? [y/N]")
assert(P.read(confirm) == "original\n")
has_doc(replacement)
play("xterm-256color", word .. "\n1\n" .. confirm .. "\ny\n")
has_doc(confirm)

local copy = work .. "/copy.pdf"
P.write(copy, P.read(pages))
has(play("xterm-256color", copy .. "\n5\n\n"), work .. "/copy-out.pdf")
assert(io.open(work .. "/copy-out.pdf", "rb")):close()
assert(P.read(copy) == P.read(pages))

local pdf_source, pdf_dest = work .. "/pdf-source.pdf", work .. "/pdf-file.pdf"
P.write(pdf_source, P.read(pages))
has(play("xterm-256color", pdf_source .. "\n5\n-\n" .. pdf_dest .. "\n"),
    "Choose a file for binary PDF output.")
assert(io.open(pdf_dest, "rb")):close()

local spaced, absolute = work .. "/space name.docx", work .. "/space out.txt"
P.write(spaced, P.read(word))
play("linux", spaced .. "\n1\n" .. absolute .. "\n")
has_doc(absolute)
play("linux", "space name.docx\n1\nrelative out.txt\n")
has_doc(work .. "/relative out.txt")
P.write(work .. "/-dash.docx", P.read(word))
play("linux", "-dash.docx\n1\n-dash.txt\n")
has_doc(work .. "/-dash.txt")
