# Dependencies

A C17 compiler, POSIX C library, Make and the static libtam core
archive build the executable. GNU-compatible assembly embeds the
bundled fonts. The program uses no external converters. It uses libtam
for Unicode handling, URI safety, and descriptor writes.

The bundled sources and fonts are listed in UPSTREAM.md. The ordinary
tests use the shell, standard file utilities, Python for PTY coverage,
and checked-in fixtures. Poppler utilities provide independent
development checks when installed. LibreOffice is used to produce
reference fixtures.
