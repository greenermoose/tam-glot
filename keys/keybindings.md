# Terminal prompt controls

tam-glot uses line-oriented terminal input following the
[Tamlinux keybinding standard](https://github.com/greenermoose/tam-idol/blob/dev/keys/keybindings.md).
Enter submits the current line. An empty output format or destination
accepts the displayed default. An invalid answer is explained and the
question is asked again. The terminal handles normal line editing.

End-of-input at any question cancels the prompt with status 0 and
writes one newline; no file is touched. Ctrl-C interrupts with status
130, and SIGTERM or SIGHUP do the same as 143 and 129, without a
diagnostic or staged output.

When the chosen destination already exists, the prompt asks
`Overwrite? [y/N]`. Enter or `n` returns to the destination question
and `y` replaces the file. On the command line, replacement still
requires `--force`.
