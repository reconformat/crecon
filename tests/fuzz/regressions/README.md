# Fuzzing regressions

Inputs that once crashed or hung `fuzz-wall` or `fuzz-meld` (named `*.wll` or `*.mld` by what
they were fed to), kept with the fix. The `fuzz-replay-wall` and `fuzz-replay-meld` tests replay
every file here, and the fixtures, on every build; the Fuzz workflow seeds libFuzzer with them.
