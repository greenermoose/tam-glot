"""Build compact PDF cases directly from ISO 32000-1 structures."""

from pathlib import Path
import struct
import sys
import zlib


def stream(data, extra=b""):
    data = zlib.compress(data)
    return (b"<< /Length %d /Filter /FlateDecode " % len(data)
            + extra + b" >>\nstream\n" + data + b"\nendstream")


def write_pdf(path, scan):
    pdf = bytearray(b"%PDF-1.7\n%\xee\xee\xee\xee\n")
    index = [(0, 0, 65535), (2, 6, 0), (2, 6, 1), (2, 6, 2)]

    def object_(number, body):
        assert number == len(index)
        index.append((1, len(pdf), 0))
        pdf.extend(b"%d 0 obj\n" % number + body + b"\nendobj\n")

    if scan:
        content = b"q 144 0 0 144 20 20 cm /I1 Do Q"
        resources = b"/XObject << /I1 5 0 R >>"
    else:
        # The second baseline is painted first.
        content = (b"BT /F1 12 Tf 1 0 0 1 20 60 Tm (Second line) Tj "
                   b"1 0 0 1 20 100 Tm (First line) Tj ET")
        resources = b"/Font << /F1 5 0 R >>"
    object_(4, stream(content))
    if scan:
        object_(5, stream(bytes([255, 0, 32, 128]),
                          b"/Type /XObject /Subtype /Image /ColorSpace /DeviceGray "
                          b"/BitsPerComponent 8 /Width 2 /Height 2"))
    else:
        object_(5, b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>")
    bodies = [
        b"<< /Type /Catalog /Pages 2 0 R >>",
        b"<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 180 180] >>",
        b"<< /Type /Page /Parent 2 0 R /Resources << " + resources
        + b" >> /Contents 4 0 R >>",
    ]
    offsets, object_data = bytearray(), bytearray()
    for i, data in enumerate(bodies, 1):
        offsets.extend(b"%d %d " % (i, len(object_data)))
        object_data.extend(data + b" ")
    object_(6, stream(offsets + object_data,
                      b"/Type /ObjStm /N 3 /First %d" % len(offsets)))
    offset = len(pdf)
    index.append((1, offset, 0))
    entries = b"".join(struct.pack(">BIH", *item) for item in index)
    pdf.extend(b"7 0 obj\n"
               + stream(entries, b"/Type /XRef /Size 8 /Root 1 0 R /W [1 4 2]")
               + b"\nendobj\nstartxref\n%d\n%%%%EOF\n" % offset)
    path.write_bytes(pdf)


directory = Path(sys.argv[1])
write_pdf(directory / "xref.pdf", scan=False)
write_pdf(directory / "scan.pdf", scan=True)
