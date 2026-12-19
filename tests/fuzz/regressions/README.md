# Fuzzing regressions

Inputs that once crashed or hung `fuzz-wall` or `fuzz-meld` (named `*.wll` or `*.mld` by what
they were fed to), kept with the fix. The `fuzz-replay-wall` and `fuzz-replay-meld` tests replay
every file here, and the fixtures, on every build; the Fuzz workflow seeds libFuzzer with them.

`seed-*.mld` are not regressions but seeds: melds crecon wrote with gzip, shuffled (float 64 and
float 32 columns) and not, so the replay tests and libFuzzer start from the inflate and
unshuffle paths (`recon-wall2meld -z`, `-z -s`, `-z -n` on wall fixtures).
