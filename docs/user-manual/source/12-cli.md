# Command-line reference

The engine `spody.exe` is a standalone command-line tool. The GUI
drives it through subprocess calls, but you can drive it yourself
&mdash; from a PowerShell prompt, from a Python script, from a CI
pipeline. This chapter documents the subcommands and their flags.

The conventions throughout the chapter:

- All path arguments are resolved relative to the **current working
  directory** of the shell that launches `spody.exe`, *except* for
  the paths inside a TOML, which are resolved relative to the
  **TOML's directory**.
- The engine returns **exit code 0** on success and **non-zero** on
  any failure (parse error, validation error, runtime error). A
  human-readable error message is printed to stderr before exit.

## Global structure

```
spody.exe <command> [arguments]
```

The eight commands are:

| Command           | Purpose                                      |
|-------------------|----------------------------------------------|
| `validate`        | parse + sanity-check an input TOML, no run   |
| `propagate`       | run a single-case simulation                 |
| `batch`           | run a multi-case sweep                       |
| `convert`         | data-file conversions (ephemeris, harmonics, SP3, GLONASS, GPS, OEM) and GP elements to a state |
| `calibrate`       | fit the drag density-scale `k(t)` nodes against a reference |
| `uncertainty montecarlo` | propagate the uncertainty of a scenario by Monte Carlo (chapter 14) |
| `maxhgdegree`     | the highest useful harmonics degree at a position |
| `info`            | print version + build info                   |

Pass `--help` or no command to print a short usage summary.

## `spody validate`

```
spody.exe validate <input.toml>
```

Loads the TOML, runs the engine's parser and the validator, and
prints either:

- a multi-line summary of the parsed configuration starting with
  `OK`, on success;
- a single-line `error: <file>:<reason>` message on failure.

The validator runs the same checks the **Validate** button in the
GUI triggers, so the verdicts agree by construction. Useful in
scripts to gate downstream work on a clean input.

**Exit codes.**

- `0` &mdash; the TOML is well-formed and internally consistent.
- `1` &mdash; parse error, validation error, or unreadable file.

## `spody propagate`

```
spody.exe propagate <input.toml> [--out <dir>]
```

Reads a TOML describing a single scenario, integrates the
trajectory, and writes the output files specified in the
`[output]` block.

Flags:

- `--out <dir>` (optional) &mdash; override the `output.*_file`
  paths' parent directory. Useful when you want to dispatch the
  same TOML against many output folders without editing the file.

**Stdout/stderr.** The engine prints a header line and per-step
diagnostics to stdout, with errors on stderr. The GUI streams
this into the terminal pane; on the command line you see it in
your shell.

**Data sources block.** After loading, a high-fidelity run lists
every external table it uses, what identifies it, and which part of
it the run window falls in (`spody batch` and `spody calibrate` print
it once, for the base window):

```
  data sources
    ephemeris : ../../data/DE440/de440.spody (102557632 bytes, modified 2026-06-03)
                12556 records, coverage 1549-12-31 .. 2650-01-25 (TDB)
    gravity   : ../../data/EIGEN-6C4/eigen-6c4.tab (252139802 bytes, modified 2026-06-20)
                degree 70, R_ref 6378.1365 km, GM 398600.44150000002 km^3/s^2 (also the central term), HPC kernel
    EOP       : ../../data/eop/finals2000A.all (3750412 bytes, modified 2026-06-20)
                1973-01-02 .. 2027-06-26; Bulletin B to 2026-05-01, measured to 2026-06-18, IERS prediction after
                run window: Bulletin B
    IAU 2006  : ../../data/iau2006  (X 1600, Y 1275, s+XY/2 66 terms)
    space wx  : ../../data/spaceweather/SW-All.csv (2879376 bytes, modified 2026-07-05)
                observed to 2026-07-04, daily forecast to 2026-08-17, monthly to 2041-10-01
                run window: observed
    density k : constant 1
    leap secs : built-in table, TAI-UTC 37 s on 2024-07-03
```

Only the tables the run loads appear (no EOP or IAU lines around the
Moon, no space weather without drag). Size and modification date tell
two downloads of the same file apart when you compare logs. The *run
window* lines say whether the run rests on final or measured data or
reaches into a forecast; the two forecast cases also print a warning
(chapter 13). The block heads the run log, which every run writes.

**CR3BP parameter block.** Under `dynamics_model = "cr3bp"` the
opening block gains the three lines below (`spody batch` and
`spody validate` print them too). The input TOML names the primary
pair and nothing else &mdash; separation and GM values come from the
engine's tables &mdash; so this is what pins down the model a given
log belongs to:

```
  cr3bp      : Earth + Moon  (L = 384400 km)
  cr3bp GM   : mu1 = 398600.4415, mu2 = 4902.80011845755 km^3/s^2
  cr3bp mu   : 0.0121505842153643  (omega = 2.66531439909159e-06 rad/s)
```

`mu = mu2 / (mu1 + mu2)` and `omega = sqrt((mu1 + mu2) / L^3)` are
derived from the three resolved values, printed at 15 significant
digits. The run log keeps them next to the results;
the form additionally writes the same values as a comment under
`[cr3bp]` in the TOML it saves (ch. 6).

**Cost report.** The run ends with two lines: the time it took, and
what the integrator actually did.

```
  done in 0.553046 s (final state at t=603900 s)
  integrator: 11232 accepted steps, 0 rejected, 67393 RHS evaluations
```

The timing brackets the integration only &mdash; parsing, ephemeris
loading and harmonics loading all happen before the clock starts, so
a 250 MB gravity file does not inflate the figure. It is wall-clock
time from a monotonic clock with microsecond resolution, so even a
run of a few milliseconds gets a meaningful figure.

The three counters measure the work rather than the machine, which is
what makes them comparable between runs on different hardware, and
between a build with and without optimisations. `RHS evaluations`
counts every evaluation of the dynamics, including those spent on
trial steps that were later rejected: that work was really done.
Both integrators reuse the derivative at the end of an accepted step
as the first stage of the next one (*first same as last*), so the
first stage costs nothing after the start:

| `type` | evaluations |
|---|---|
| `rkdp45` | 6 per attempted step, plus 1 at the start (the 7th stage of the pair is the next step's first) |
| `dop853` | 11 per attempted step, plus 1 per accepted step (the derivative at its end), plus 1 at the start |

Discontinuity stops and redone steps (chapter 6) are attempts like
any other and are counted.
`rejected` climbing into the same order of magnitude as `accepted` is
the signature of a step-size controller fighting the problem &mdash;
usually too tight a `rel_tol`, an `h_max_s` that lets the step grow
past what the dynamics allow, or a close approach.

Reading the counters against the accuracy you get is the cheapest way
to find out whether a tighter tolerance is buying anything. Past the
point where the force model's own error dominates, more evaluations
buy nothing at all.

**Exit codes.**

- `0` &mdash; the propagation reached `duration_s` without an
  unrecoverable error.
- `1` &mdash; parse error, validation error, integrator failure
  (step size driven below `h_min_s`), or I/O error.

## `spody batch`

```
spody.exe batch <input.toml> [--out <dir>]
```

Reads a TOML with a `[batch]` block and runs the parameter sweep
described by `batch.cases_file`. The TOML must contain a `[batch]`
section; running `propagate` against a batch TOML is an error,
and vice versa.

Flags:

- `--out <dir>` (optional) &mdash; override `batch.output_dir`.

**Threading.** Reads `batch.thread_number` and dispatches that
many concurrent cases through OpenMP. Use `1` for sequential
execution; the engine handles any value up to the host's logical-
CPU count.

**Exit codes.**

- `0` &mdash; every case completed successfully.
- `1` &mdash; one or more cases were skipped by the pre-check or
  failed; the other cases still run, and the engine closes with the
  summary `batch finished: K/M OK, F failed ...` followed by the list
  of failed cases (chapter 7, *Checks before the batch runs*). A
  base TOML that cannot be loaded at all also exits with 1, before
  any case.

## `spody convert`

The umbrella command for data-file conversions. Seven sub-commands
are implemented today: planetary ephemeris (`ephemeris`), ICGEM
spherical-harmonic gravity coefficients (`harmonics_icgem`), IGS
SP3 precise orbits (`sp3`), RINEX-NAV GLONASS broadcast (`glonass`),
RINEX-NAV GPS broadcast (`gps`), CCSDS OEM text ephemerides (`oem`),
and general-perturbation mean elements (`gp`). The first two are the
conversions the setup wizard triggers automatically; the four after
them produce reference binaries used in the diff-validation workflow
(chapter 11); `gp` is the odd one out and writes no file at all &mdash;
it prints the initial state a propagation starts from.

The output name of `harmonics_icgem`, `sp3`, `glonass`, `gps` and
`oem` is checked before any input is read: a Windows device name
(`nul.bin`, `con.tab`, `COM1.bin`, ...) is refused, for the same
reason as the `[output]` files (chapter 6).

**Conversion log.** Every conversion that writes a file writes
`<output>.log` beside it (`sp3_g11.bin.log`, `de440.spody.log`,
`eigen-6c4.tab.log`): the command line, the app and spody-core
versions, the start time, every file read &mdash; inputs, and for the
GNSS converters the EOP file and the three IAU 2006 tables &mdash; and
the file written, each with its size and **SHA-256**, then everything
the converter printed and the result (`OK`, or `FAILED` with the
output marked not valid). The checksums tie the log to the exact bytes
on disk: `sha256sum` (or `Get-FileHash`) on a file tells whether it is
the one the log describes. If the log cannot be created the conversion
does not start.

The reference binaries (`sp3`, `glonass`, `gps`, `oem`) store time as
seconds from their first record. Their log carries the **time anchor**
at full precision:

```
sp3: time anchor t0 = ET 759067269.18447864 s past J2000 TDB [0x1.69f3942979cffp+29] = 2024-021T00:00:00.000000 UTC
sp3: time column t = ET - t0; last record t = 604680.0001899004 s, ET 759671949.18466854 [0x1.6a3d64697a338p+29] = 2024-027T23:58:00.000000 UTC; 5040 records
```

The decimal value has 17 significant digits, enough to read back the
exact double; the bracketed hexadecimal is the same double bit for
bit (`float.fromhex` in Python, `strtod` in C). Every absolute epoch
of the file is `ET = t0 + t`. The binary carries the same `t0` in its
own header (*Output binary formats*), so a copy of the file that has
lost its log still knows its epoch. The UTC reading (ISO 8601 ordinal date,
day of year) is for people; the ET is the value to compute with.
`convert gp` writes no file and no log.

### `spody convert ephemeris`

```
spody.exe convert ephemeris <folder> <de_family> <date1> [date2 ...]
```

Converts the JPL ASCII DE-family chunks present in `<folder>`
into the internal `.spody` binary format SpOdy uses for ephemeris
queries.

Arguments:

- `<folder>` &mdash; directory containing the `header.<de_family>`
  file and the `ascpXXXXX.<de_family>` chunks. The output
  `de<de_family>.spody` is written into the **same folder**.
- `<de_family>` &mdash; the DE-family identifier (`440` for DE440,
  the only supported value today).
- `<date1> [date2 ...]` &mdash; one or more chunk identifiers
  (without the `ascp` prefix and the `.<de_family>` suffix).
  Order does not matter; the converter sorts them internally.

This is the same conversion the setup wizard runs automatically
on first launch (chapter 3, section 3.5). You typically invoke it
manually only when you have downloaded additional chunks outside
the wizard or want to regenerate `de440.spody` for any other
reason.

**Example.**

```powershell
spody.exe convert ephemeris .\data\DE440 440 01950 02050
```

Reads `data\DE440\header.440`, `data\DE440\ascp01950.440`, and
`data\DE440\ascp02050.440`. Writes `data\DE440\de440.spody`.

**Exit codes.**

- `0` &mdash; conversion succeeded.
- `1` &mdash; missing file, unreadable folder, or library failure.

### `spody convert harmonics_icgem`

```
spody.exe convert harmonics_icgem <input.gfc> <output.tab> [--max-degree N]
```

Converts an ICGEM-format spherical-harmonic gravity coefficients
file (the `.gfc` format published by GFZ Potsdam for EIGEN-6C4,
EGM2008, and most modern Earth gravity models) into the GRGM-style
`.tab` format the engine reads at run time.

Arguments:

- `<input.gfc>` &mdash; the ICGEM source file.
- `<output.tab>` &mdash; destination for the GRGM-style table.
- `--max-degree N` (optional) &mdash; truncate the output at
  degree N. Default is the full degree declared in the source
  file. Useful when you want a slimmer file for a known
  altitude regime (e.g. EIGEN-6C4 truncated to 250 is &sim;3 MB
  vs the full 252 MB).

This is the second conversion the setup wizard runs automatically
when the Earth gravity-model raw file is downloaded (chapter 3).
Manually invoking it is useful when you want a custom-truncated
table or you have downloaded a different ICGEM model.

**Example.**

```powershell
spody.exe convert harmonics_icgem .\data\EIGEN-6C4\EIGEN-6C4.gfc `
                                  .\data\EIGEN-6C4\eigen-6c4.tab
```

**Exit codes.**

- `0` &mdash; conversion succeeded.
- `1` &mdash; missing file, parse error, or write failure.

### `spody convert sp3`

```
spody.exe convert sp3 <input.sp3> [input.sp3 ...] <output.bin> <sat_id> --eop <file> --iau2006-dir <dir>
```

Converts one satellite's track from one or more IGS SP3 precise-
orbit files (format SP3-a to SP3-d, Hilla 2010) into a SpOdy
`SPDYOUT_` reference binary in the
central-body inertial frame. SP3 records carry ITRS position only
(no velocity); the converter applies `R_ITRS→ICRF(t)` per record
using the EOP + IAU 2006 tables, writes position with zero
velocity, and emits one record per SP3 epoch.

**Multi-file mode**: IGS final products ship one SP3 file per UTC
day, so a week-long cm-precision reference is 7 daily files passed
in chronological order. The converter concatenates them into one
binary with a continuous 0-anchored time axis; single-file calls
behave bit-for-bit identically to before.

Arguments:

- `<input.sp3> [input.sp3 ...]` &mdash; one or more IGS SP3-c /
  SP3-d files in chronological order. For the GPS-only IGS Final
  products (`IGS0OPSFIN_*_ORB.SP3` on BKG) only `G<NN>` ids are
  resolvable; for multi-GNSS reference (G + R + E + C + J) use a
  multi-GNSS analysis-centre product such as CODE's
  `COD0MGXFIN_*_ORB.SP3` (mirrored at `ftp.aiub.unibe.ch/CODE_MGEX/`).
- `<output.bin>` &mdash; destination `SPDYOUT_` binary (always the
  *second-to-last* positional argument).
- `<sat_id>` &mdash; 3-character SP3 satellite id (`G11`, `R03`,
  `E14`, &hellip;); always the *last* positional argument.
- `--eop <file>` &mdash; path to `finals2000A.all`.
- `--iau2006-dir <dir>` &mdash; path to the directory containing
  `tab5.2{a,b,d}.txt`.

**Time system.** Each file's epochs are read in the time system
its header declares (the first `%c` line): GPS time for IGS / MGEX
products (Galileo, QZSS and NavIC time share it), BeiDou time (14 s
behind GPS), TAI, UTC (the ILRS orbits of LAGEOS and ETALON are UTC,
converted with the leap-second table) and GLONASS time (UTC + 3 h).
SP3-a / SP3-b files, which predate that field, are GPS time. A file
declaring anything else is **refused** rather than read in the wrong
scale: 18 s of error on a LAGEOS epoch is about 100 km along track.
The per-file summary line states the scale it used (`time UTC`).

The time column of the emitted binary is **0-anchored** at the
first record across all inputs (`t_record - t_first_overall`),
matching the propagator's convention so a diff against a
propagation lines up sample-by-sample at `t = 0`.

**Example.** Used by the bundled `gps_g11_validation` example to
build the 7-day SP3 reference:

```powershell
spody.exe convert sp3 .\examples\gps_g11_validation\IGS0OPSFIN_20240210000_01D_15M_ORB.SP3 `
                      .\examples\gps_g11_validation\IGS0OPSFIN_20240220000_01D_15M_ORB.SP3 `
                      ... `
                      .\examples\gps_g11_validation\IGS0OPSFIN_20240270000_01D_15M_ORB.SP3 `
                      .\examples\gps_g11_validation\gps_g11_2024_01_21_7d_sp3_ref.bin `
                      G11 `
                      --eop .\data\eop\finals2000A.all `
                      --iau2006-dir .\data\iau2006
```

### `spody convert glonass`

```
spody.exe convert glonass <input.rnx> [input.rnx ...] <output.bin> <sat_id> --eop <file> --iau2006-dir <dir>
```

Converts one GLONASS satellite's broadcast nav track from one or
more RINEX-NAV files into a SpOdy `SPDYOUT_` reference binary in
the Earth-centred ICRF frame. Unlike SP3, GLONASS broadcast nav
carries position **and** velocity in PZ-90 every &sim;30 min, so
the resulting binary has true `(r, v)` per record (no
finite-difference velocity needed).

The converter accepts **multiple input files** as positional
arguments &mdash; the workhorse pattern for week-long-or-more
validations, since IGS-BKG ships GLONASS broadcast as one
RINEX-NAV file per UTC day. Pass the files in chronological
order; the converter walks them in sequence, scans each for the
requested slot, and appends `SPDYOUT_` records to a single
binary with a continuous 0-anchored time axis (no gap at day
boundaries). Calling with a single input reproduces the single-
file behaviour bit-for-bit.

Arguments:

- `<input.rnx> [input.rnx ...]` &mdash; one or more RINEX 3.x
  GLONASS-or-mixed nav files in chronological order.
- `<output.bin>` &mdash; destination `SPDYOUT_` binary
  (always the *second-to-last* positional argument).
- `<sat_id>` &mdash; the 3-character GLONASS slot id, e.g. `R03`
  (always the *last* positional argument).
- `--eop <file>` &mdash; path to `finals2000A.all`.
- `--iau2006-dir <dir>` &mdash; path to the directory containing
  `tab5.2{a,b,d}.txt`.

**Example.** Used by the bundled `glonass_r03_validation` example
to build the 7-day reference binary from 7 daily RINEX files:

```powershell
spody.exe convert glonass `
    .\examples\glonass_r03_validation\BRDC00WRD_R_20240210000_01D_RN.rnx `
    .\examples\glonass_r03_validation\BRDC00WRD_R_20240220000_01D_RN.rnx `
    .\examples\glonass_r03_validation\BRDC00WRD_R_20240230000_01D_RN.rnx `
    .\examples\glonass_r03_validation\BRDC00WRD_R_20240240000_01D_RN.rnx `
    .\examples\glonass_r03_validation\BRDC00WRD_R_20240250000_01D_RN.rnx `
    .\examples\glonass_r03_validation\BRDC00WRD_R_20240260000_01D_RN.rnx `
    .\examples\glonass_r03_validation\BRDC00WRD_R_20240270000_01D_RN.rnx `
    .\examples\glonass_r03_validation\glonass_r03_2024_01_21_7d_ref.bin `
    R03 `
    --eop .\data\eop\finals2000A.all `
    --iau2006-dir .\data\iau2006
```

Each file contributes its own per-file summary line on stderr
(`-> 48 records (sat=R03, &hellip;)`), followed by an aggregate
line covering the whole 7-day track.

### `spody convert gps`

```
spody.exe convert gps <input.rnx> [input.rnx ...] <output.bin> <sat_id> --eop <file> --iau2006-dir <dir>
```

Converts one GPS satellite's broadcast nav track from one or more
RINEX-NAV files into a SpOdy `SPDYOUT_` reference binary in the
Earth-centred ICRF frame. Unlike GLONASS broadcast (which carries
`(r, v, a_lunisolar)` directly in PZ-90), GPS broadcast carries a
*Kepler-with-corrections* element set per record (`sqrt_A, e, i0,
Omega0, omega, M0` + `Delta_n, OmegaDot, iDot` + harmonic
corrections `Cuc/Cus/Crc/Crs/Cic/Cis`). The converter propagates
each record to its own TOC per IS-GPS-200 sect. 20.3.3.4.3
(positions) + Remondi (2004) (analytic velocity derivatives), giving
`(r, v)` at broadcast-OD precision (`~few m / few cm/s`).

This is the recommended **initial-state bootstrap** for any
SP3-based GPS validation: replaces the 4th-order Lagrange forward
derivative of 5 SP3 positions, which gave the SP3 secant rather
than the true Keplerian tangent (`|v0|` came out 7-8% off, swamping
the propagation residual at `t = 0`). With broadcast IC the day-1
RMS measures force-model error, not bootstrap artefact.

Like `convert glonass` and `convert sp3`, multi-file inputs are
concatenated into one binary with a continuous 0-anchored time
axis.

Arguments:

- `<input.rnx> [input.rnx ...]` &mdash; one or more RINEX 3.x
  GPS-or-mixed nav files in chronological order (BKG hosts a
  GPS-only `_GN.rnx` variant; the multi-GNSS `_MN.rnx` file also
  works).
- `<output.bin>` &mdash; destination `SPDYOUT_` binary (always the
  *second-to-last* positional argument).
- `<sat_id>` &mdash; the 3-character GPS PRN, e.g. `G11`
  (always the *last* positional argument).
- `--eop <file>` &mdash; path to `finals2000A.all`.
- `--iau2006-dir <dir>` &mdash; path to the directory containing
  `tab5.2{a,b,d}.txt`.

**Example.** Used by the bundled `gps_g11_validation` example to
build the 7-day broadcast IC file:

```powershell
spody.exe convert gps `
    .\examples\gps_g11_validation\BRDC00WRD_R_20240210000_01D_GN.rnx `
    ... `
    .\examples\gps_g11_validation\BRDC00WRD_R_20240270000_01D_GN.rnx `
    .\examples\gps_g11_validation\gps_g11_2024_01_21_7d_brdc.bin `
    G11 `
    --eop .\data\eop\finals2000A.all `
    --iau2006-dir .\data\iau2006
```

Each file contributes its own per-file summary line on stderr,
followed by an aggregate line covering the whole track.

### `spody convert oem`

```
spody.exe convert oem <input.oem> [input.oem ...] <output.bin>
```

Converts one or more CCSDS OEM (Orbit Ephemeris Message) text files
&mdash; the format used by the NASA/JSC public ISS trajectory
ephemerides, among many others &mdash; into a SpOdy `SPDYOUT_`
reference binary with full `(r, v)` states. This is the reference
of choice for `spody calibrate` on LEO spacecraft: operator OEMs
carry tracking-fresh states plus, usually, mass / drag-area /
event-summary comments.

Supported subset (anything else is rejected with a message naming
the offending line):

- `REF_FRAME` &mdash; `ICRF`, `EME2000` or `J2000`. Per the SPICE
  convention J2000 &equiv; ICRF, so no rotation (and no EOP data)
  is involved.
- `TIME_SYSTEM` &mdash; `UTC` (full leap-second chain + TDB
  periodic term) or `TDB`.
- Epochs in calendar ISO form `YYYY-MM-DDThh:mm:ss[.sss]` (the
  day-of-year OEM variant is not supported).
- Ephemeris rows `epoch x y z vx vy vz` in km / km/s; optional
  trailing acceleration columns are ignored, `COMMENT` lines and
  covariance blocks are skipped, multi-segment files (several
  `META_START` blocks) are fine.

Multi-file inputs are concatenated into one binary with a
continuous 0-anchored time axis; pass them in **chronological
order**. Consecutive operator releases overlap in span, so any
record that does not advance past the last written epoch is
dropped (**first file wins**) and counted in the summary line. To
calibrate against the freshest prediction of each day, convert the
files one at a time instead.

**Example.** The ISS reference of the bundled calibration example
(chapter 15):

```powershell
spody.exe convert oem .\ISS_OEM_2024-07-03.txt .\iss_ref.bin
```

The stderr summary reports the record count, the ET span in hours
and the number of skipped overlapping records.

**Exit codes** (sp3, glonass, gps, oem).

- `0` &mdash; conversion succeeded (or wrote zero records with a
  WARNING when the requested `<sat_id>` was absent across all
  inputs).
- `1` &mdash; missing file, parse error, frame-rotation setup
  failure, or write failure.

### `spody convert gp`

```
spody.exe convert gp --epoch-mjd <utc> --n <rev/day> --ecc <-> --incl <deg>
                     --raan <deg> --argp <deg> --ma <deg> --bstar <1/ER>
                     --eop <file> --iau2006-dir <dir>
```

Takes one general-perturbation element set &mdash; the eight mean
elements a TLE or an OMM carries &mdash; and prints the ICRF state at
its epoch, in the shape of the `[initial_state]` block it is about to
become.

This is the only `convert` sub-command that writes no file. It behaves
like `help`: everything goes to stdout, so it can be redirected,
piped, or read and pasted.

**Why it is needed at all.** The elements in a TLE are *mean* elements
of the SGP4 theory, not a state. Handing them to a numerical
integrator is a physical error rather than an approximation: the
theory has to be run first, and it answers in TEME, which nothing else
in SpOdy speaks. This command runs it and rotates the answer.

**What the answer is worth.** The rotation is exact to centimetres and
the propagator matches the published reference vectors bit for bit,
and neither of those is the accuracy of the state. A GP element set is
a fit, worth kilometres, and no amount of arithmetic downstream makes
it better. The seventeen digits printed are what it costs to move a
number through a text file unchanged, not a claim about how well the
satellite is known. The output says so in a comment header, on
purpose.

**Why every element is a named flag.** Eight bare numbers in a row is
a transposition waiting to happen, and two of them &mdash; argument of
perigee and mean anomaly &mdash; carry the same units and the same
order of magnitude. Swapping those two raises no error anywhere: it
produces a healthy-looking orbit that is not the one asked for. An
element that is not a finite number (`nan`, `inf`) is refused.

**Example.**

```powershell
spody.exe convert gp --epoch-mjd 53841.745032470 --n 15.72125391 `
                    --ecc 0.0006703 --incl 51.6416 --raan 247.4627 `
                    --argp 130.5360 --ma 325.0288 --bstar 1.0e-4 `
                    --eop .\data\eop\finals2000A.all `
                    --iau2006-dir .\data\iau2006
```

```
# SGP4 at the element-set epoch, rotated TEME -> ICRF.
# What this state is worth is what a general-perturbation
# fit is worth -- kilometres -- and not what the digits
# suggest. They are here so the value survives being
# pasted, which is a different thing from being accurate.
et_start_s   = 198482035.99102461

[initial_state]
frame        = "central_inertial"
position_km  = [4085.6826275667104, -999.13905635608489, 5241.1698975079889]
velocity_kms = [2.5226906524348545, 7.2563208512806634, -0.58563608337435069]
```

The block pastes into a scenario whose `force_model.central_body` is
`"Earth"`: `central_inertial` is the ICRF axes at the Earth's centre
(chapter 10). Releases up to 0.4.1 printed `frame = "icrf"`, a value
the scenario parser refuses; change it by hand in blocks saved from
those releases.

**Sources.** SGP4 as in Spacetrack Report No. 3 (Hoots & Roehrich
1980) with the corrections collected by Vallado et al. (2006), checked
against their published reference vectors; TEME to ICRF through the
same IAU 2006 + EOP chain as the other converters (chapter 10).

**Exit codes.**

- `0` &mdash; conversion succeeded.
- `1` &mdash; an element or a table path is missing, an unknown flag
  was given, the element set was rejected by SGP4, or the EOP / IAU
  2006 tables could not be read.

## `spody calibrate`

```
spody.exe calibrate <input.toml> <reference.bin> [--window <hours>]
```

Fits the time-varying density-scale table `k(t)` of chapter 11's
*Drag validation and ballistic calibration* section &mdash;
entirely inside the engine &mdash; and writes it in exactly the
format `[force_model].density_scale_file` consumes (chapter 6).
One command closes the calibration loop: convert a reference, run
`calibrate`, point the TOML at the emitted `k_nodes.csv`. The GUI
form wraps the same command behind the **Calibrate...** button
next to `density_scale_file` (chapter 5), streaming this report
into the Run-tab console and auto-filling the path on success.
The bundled `examples/iss_drag_calibration/` scenario ships the
NASA/JSC ISS OEM plus its converted reference, ready for the whole
workflow.

Requirements, checked up front:

- the TOML is a valid single-scenario input with
  `force_model.drag = true` (the whole drag stack &mdash;
  `[spacecraft.drag]`, `space_weather_file` &mdash; must be
  configured; a density scale is unobservable otherwise);
- `[simulation].et_start_s` equals the epoch of the reference's
  first record &mdash; the same 0-anchored-time contract as the
  Analysis-tab diff workflow. A reference in format version 2 carries
  that epoch in its header (*Output binary formats* below) and is
  refused, with both epochs and their distance in seconds, when it
  differs from `et_start_s` by any amount; a version 1 reference has
  no epoch and is trusted;
- the reference is a `SPDYOUT_` binary with **full states**
  (`convert gps`, `convert glonass` or `convert oem`). SP3-derived
  binaries carry zero velocities and are rejected: each window
  re-anchors the propagation on a reference state.

Any `density_scale` / `density_scale_file` already in the TOML is
ignored (with a warning): the fit must price the raw, uncalibrated
model. The TOML's `[initial_state]` and `duration_s` are ignored
too &mdash; the calibration span is the reference span, and every
window anchors on the reference itself.

**Method.** The reference span is cut into windows of `--window`
hours (default 24; at least 6 reference samples per window, a runt
tail is folded into the last window). Per window the engine:

1. anchors the initial state on the reference record at the window
   start;
2. propagates the window twice &mdash; drag **off** and drag **on**
   at `k = 1`;
3. resamples both arcs onto the reference epochs (cubic Hermite
   between accepted steps) and projects the position residuals on
   the **in-track** axis of the reference's RIC triad;
4. solves the closed-form least squares
   `k* = -sum(I_off * dI) / sum(dI^2)` with `dI = I_on - I_off`
   (in-track drift is linear in the density scale &mdash; chapter
   11 derives why);
5. emits one node `(mjd_utc_of_window_centre, k*)`.

Windows with no usable fit are **skipped with a warning** rather
than failing the run: a drag signal below 1 mm rms in-track (widen
`--window`), or a non-positive fitted `k` (typically a manoeuvre
inside the window). The piecewise-linear evaluator bridges the gap
between the surviving nodes; if *no* window survives, the command
fails.

**Outputs.** A fresh timestamped run folder under the TOML's
`output_dir` (self-contained, like every run): the snapshot TOML,
the per-window `cal_wNNN_off.bin` / `cal_wNNN_on.bin` arcs (kept
for inspection &mdash; they are ordinary trajectory binaries the
Analysis tab can open), and `<ts>_k_nodes.csv`. The report goes to
stdout, one line per window:

```
  [ 1/15] t=    0.00..   24.00 h  n=  360  k=0.7932 +/- 0.0006  in-track rms 2685.4 -> 37.1 m
```

`n` is the number of fitted reference samples, `+/-` the 1-sigma
of the fit, and the two rms values are the raw (`k = 1`) and
post-fit in-track residuals over the window. The footer reports
the node file path and the **pooled k** (the constant-scale
equivalent over the whole span, i.e. what you would put in
`force_model.density_scale` if a single number is enough).

To use the result, copy (or reference) the node file from the
scenario and set:

```toml
[force_model]
density_scale_file = "k_nodes.csv"
```

Mind the node span: nodes sit at window *centres*, so a
propagation covering the full reference span extends half a window
past the first/last node on each side &mdash; the engine holds the
end values there and prints the chapter-6 clamp warning. That is
by design and harmless.

**Cost.** Two short propagations per window &mdash; the bundled
15-day ISS reference with 24 h windows (15 windows, 30 one-day
propagations) fits in about 13 s on a desktop computer (chapter 15).

**Exit codes.**

- `0` &mdash; at least one window produced a node and the file was
  written.
- `1` &mdash; parse/validation failure, reference format error,
  a propagation failure inside a window, or every window skipped.

## `spody uncertainty montecarlo`

```
spody.exe uncertainty montecarlo <name>.uq.toml [--samples-only]
```

Propagates the scenario named in the uncertainty file once as it is
(the nominal, case 0) and `samples` more times with the uncertain
initial state and parameters drawn at random, and writes the
statistics of the spread at every output epoch. The uncertainty file,
the statistics and every output are described in chapter 14.

- `--samples-only` &mdash; draw the cases, write the samples file
  (and the run folder's copies and log) and stop, without
  propagating. Useful to inspect the draws, or to run them as a
  `spody batch` (the log prints the `[batch.columns]` block).

The report gives the scenario outputs and events it ignores, the
nominal, the progress per chunk of cases, the output files and, last,
the impact count with its 95 % interval:

```
  ignored   : csv_file, bin_file (Monte Carlo keeps the trajectory and the
              impacts; run spody propagate on <ts>_input.toml for the rest)
  nominal   : ./out/2026-10-04T150400Z/2026-10-04T150400Z_re_nominal.uq.bin (199 records, t = 0 .. 47433.1 s)
  cases     : 200 in chunks of 64 on 8 threads
  cases     : 64 / 200 done (2.9 s)
  ...
  nominal   : impact at t = 47433.055831 s; the statistics stop there
  impacts   : 125 of 200 cases (62.50 %), 95 % interval 55.61 % .. 68.91 % (Wilson)
  impacted  : case 1 at t = 46855.860 s, case 2 at t = 31383.987 s, ... and 115 more
```

Exit codes:

- `0` &mdash; every case propagated and every output written.
- `1` &mdash; the uncertainty file or the scenario is refused, a drawn
  sample is outside its parameter's physical domain, a case fails
  the pre-check or fails numerically, or an output cannot be written.

## `spody maxhgdegree`

```
spody.exe maxhgdegree <harmonics_file> <x_km> <y_km> <z_km>
```

Gives the degree beyond which raising `harmonics_degree` cannot
change the gravity acceleration at one position. The command loads
the whole gravity file, evaluates the field's acceleration at the
position truncated at every degree from 2 to the file's own maximum,
and reports the smallest degree `n` at which the magnitude of the
acceleration agrees with the full-file value to double precision
(relative difference below 2.2e-16).

Arguments:

- `<harmonics_file>` &mdash; a `.tab` gravity file (GRGM1200B, the
  converted EIGEN-6C4, ...).
- `<x_km> <y_km> <z_km>` &mdash; the position, read as **body-fixed**
  coordinates of the central body. The answer depends mostly on the
  distance `|r|`; the direction moves it by a degree or two.

Output, one `key: value` per line on stdout:

```
numerical_max: <n>
model_max:     <degree of the file>
r_km:          <|r| of the position>
R_body_km:     <reference radius of the file>
```

`numerical_max` is the degree found, `model_max` the file's own
degree. It is an **upper bound** on the useful degree: the terms
above it are below rounding, but terms well below it can already be
too small to matter for a given arc. Chapter 6, *Choosing a harmonics
degree*, shows how to measure what an orbit really needs; the
adaptive degree (`harmonics_adaptive`) applies the same idea step by
step. Loading a degree-1200 file takes one or two seconds.

**Exit codes.** `0` on success; `1` when the file cannot be read or
its header gives no degree, or the position is zero.

## `spody info`

```
spody.exe info
```

Prints the SpOdy application version, the engine library version,
the engine library's git commit hash, and the build timestamp.

No flags; no error path.

## Examples

Quickly validating every example TOML at once on PowerShell:

```powershell
Get-ChildItem .\examples -Recurse -Filter input.toml | ForEach-Object {
    .\spody.exe validate $_.FullName
}
```

Re-running the LRO 6-day example in a fresh output folder:

```powershell
.\spody.exe propagate .\examples\lro_6day\input.toml --out C:\Temp\lro_run
```

Dispatching a batch across all logical CPUs from a shell:

```powershell
# Set thread_number = N inside the TOML, then:
.\spody.exe batch .\examples\batch_demo\input.toml
```

## Output binary formats

For completeness, the three binary formats SpOdy writes are
documented here so external tools (Python notebooks, CI
pipelines) can read them without going through the GUI.

Every binary starts with the same **24-byte header**:

| Offset | Bytes | Content                                 |
|--------|-------|-----------------------------------------|
| 0      | 8     | ASCII magic (no NUL terminator)         |
| 8      | 4     | uint32 little-endian version            |
| 12     | 4     | uint32 little-endian payload metadata   |
| 16     | 8     | reserved (two zeroed uint32); `SPDYOUT_` version 2: the start epoch (below) |

The three magics are `SPDYOUT_` for trajectories, `SPDYACC_` for
the per-force accelerations breakdown, and `SPDYEVT_` for events.
`spody batch` and `spody uncertainty montecarlo` add `SPDYEVTB`
(events of many cases, each record prefixed by its case number), and
the Monte Carlo writes `SPDYUQM_` (moments) and `SPDYUQC_` (clouds),
whose layouts are in chapter 14 (`spody_io.read_uq_moments` /
`read_uq_clouds` read them). The payload metadata is interpreted per
format:

### `SPDYOUT_` &mdash; trajectory

- Version: 2 (version 1 files, written by earlier releases, are still
  read, without a start epoch).
- Payload: `state_dim` (always `6` today, meaning `r, v`).
- Bytes 16&ndash;23: the **start epoch**, a little-endian double: the
  ET (TDB seconds past J2000) of `t = 0`, the exact value the writer
  used. A propagation writes its `et_start_s` (each batch case its
  own), a converter the epoch of its first record (the same double
  as the time anchor of its conversion log). NaN when the scenario
  has no `et_start_s` (CR3BP, two-body). Every record sits at
  `ET = epoch + t`.
- Record: 7 little-endian doubles in order
  `t, x, y, z, vx, vy, vz`.
- Record size: 56 bytes.

### `SPDYACC_` &mdash; per-force accelerations

- Version: 4 (files of versions 1&ndash;3, written before the solid
  tide, relativity and Earth radiation existed, are shorter and still
  read, with those columns at zero).
- Payload: record size in bytes (432 for version 4).
- Record (little-endian, every force always present, zero when off;
  vectors are ICRF, km/s&sup2;):

| Field | Type | Content |
|---|---|---|
| `t` | double | time [s], same label as the trajectory |
| `acc_total` | 3 doubles | sum of all forces |
| `acc_2body` | 3 doubles | central body, point mass |
| `acc_sphericalharmonics` | 3 doubles | central body, field |
| `acc_thirdbody_total` | 3 doubles | sum of the third bodies |
| `n_third` | int32 + 4 bytes padding | number of third bodies |
| `acc_thirdbody` | 8 &times; 3 doubles | one per third body, in the order of `force_model.third_bodies`; unused slots zero |
| `acc_srp` | 3 doubles | solar radiation pressure |
| `acc_drag` | 3 doubles | drag |
| `eclipse_fraction` | double | lit fraction of the Sun used by SRP (1 when SRP is off) |
| `acc_solidtides` | 3 doubles | solid tide (version 2 on) |
| `acc_relativity` | 3 doubles | general relativity (version 3 on) |
| `acc_earthradiation` | 3 doubles | Earth albedo + infrared (version 4) |

### `SPDYEVT_` &mdash; events

- Payload: record size in bytes (80).
- Record (little-endian):

| Field | Type | Content |
|---|---|---|
| `t` | double | time of the event [s] |
| `kind` | int32 | 0 IMPACT, 1 ECLIPSE, 2 ALT_CROSSING, 3 INITIAL_STATE, 4 FINAL_STATE |
| `naif_id` | int32 | the body involved (the occulter for an eclipse) |
| `radius_km` | double | the body's (equatorial) radius used by the event; for ECLIPSE, the occulter's |
| `distance_km` | double | IMPACT / ALT_CROSSING / markers: distance from the body measured against its shape, so `distance_km - radius_km` is the altitude; ECLIPSE: the lit fraction |
| `y` | 6 doubles | state at the event, ICRF, km and km/s |

`SPDYEVTB` records are the same 80 bytes preceded by an int32
`case_idx` and 4 bytes of padding (88 bytes).

A NumPy-based Python reader for these formats is the standard
companion to the GUI and lives in the `spody_io` package
distributed alongside the GUI bundle. Importing it from a script
gives you `read_trajectory`, `read_accelerations`, `read_events`,
`read_uq_moments` and `read_uq_clouds`, which return structured
`ndarray`s (`read_header` reads the 24-byte header alone;
`read_trajectory_epoch` returns a trajectory's start epoch, `None`
when the file has none).
