-- Verify a closed consumer and signals during a named conversion.
local directory = arg[0]:match("^(.*)/[^/]+$") or "."
package.path = directory .. "/vendor/?.lua"

local ffi = require("ffi")
local P = require("tam_test.process")
ffi.cdef("int pipe(int fds[2]);")
local C = ffi.C
local binary, fixtures, work = table.unpack(arg)

local function temps()
    local found = P.run({ "find", work, "-maxdepth", "1", "-name", ".tam-glot-*" })
    assert(found.code == 0 and found.stdout == "", found.stdout .. found.stderr)
end

local function pipe()
    local fds = ffi.new("int[2]")
    assert(C.pipe(fds) == 0, "pipe failed")
    return fds[0], fds[1]
end

local function closed_consumer()
    local reader, writer = pipe()
    C.close(reader)
    local ok, result = pcall(P.run,
        { "/bin/sh", "-c", ("exec \"$@\" >&%d"):format(writer), "_", binary, fixtures .. "/word.docx" },
        { timeout = 10 })
    C.close(writer)
    if not ok then error(result, 0) end
    assert(not result.timed_out and result.code == 1, result.stderr)
    assert(result.stderr:find("Broken pipe", 1, true), result.stderr)
    temps()
end

local function interrupted(signal)
    local dest = work .. ("/signal-%d.txt"):format(signal)
    P.write(dest, "keep\n")
    local reader, writer = pipe()
    local ok, child = pcall(P.spawn,
        { "/bin/sh", "-c", ("exec \"$@\" <&%d %d>&- >/dev/null"):format(reader, writer),
            "_", binary, "-o", dest, "-" })
    C.close(reader)
    if not ok then C.close(writer); error(child, 0) end
    P.sleep(0.3)
    child:signal(signal)
    local deadline = P.now() + 10
    while child:poll() == nil and P.now() < deadline do P.sleep(0.005) end
    local exited = child:poll() ~= nil
    C.close(writer)
    local result = child:finish()
    assert(exited and result.code == 128 + signal, result.stderr)
    assert(P.read(dest) == "keep\n")
    assert(not result.stderr:find("Interrupted system call", 1, true), result.stderr)
    assert(not result.stderr:find("cannot publish", 1, true), result.stderr)
    temps()
end

closed_consumer()
interrupted(2)
interrupted(15)
