# Changelog

All notable changes to SpOdy are listed here. Format roughly follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versions
match the git tags published on `github.com/ValeEng/spody/releases`.

## Unreleased

### Changed

- **Step mode writes the accelerations file at almost no cost.** With
  `output.mode = "step"` and an `accelerations_file`, the breakdown
  of each record is now the one the integrator computed at that
  accepted state (its last force evaluation of the step), instead of
  a fresh evaluation of every force. ISS, 3 days, step mode: RK45
  1.85 s &rarr; 1.58 s (1.60 s without the file), DOP853 0.75 s
  &rarr; 0.71 s. Every file is byte-identical to before: trajectory
  and accelerations, step and fixed mode, RK45 and DOP853, TT time
  scale and adaptive harmonics degree, on an ISS case with every
  force on (SRP, Earth radiation, solid tide, relativity, three third
  bodies) and on the GPS, GLONASS, CR3BP and batch examples.
- **spody-core: one force chain.** `spody_force_rhs_default` and
  `spody_force_breakdown` now run the same internal function, so the
  breakdown total equals the integrator's acceleration by
  construction and a new force is added in one place.
  `ForceModelContext` gains `rhs_breakdown` (NULL by default: no
  change for existing callers). Past `SPODY_FM_MAX_THIRD` third
  bodies, the breakdown total now includes every body, as the RHS
  does (the app allows at most that many, so no app output changes).
- **One stepping loop for both output modes** (`sim_run.c`). Fixed and
  step mode repeated the step clipping, discontinuity stops, adaptive
  degree, event check and the impact close; they now share one loop
  and differ only in what an accepted step writes (100 lines fewer).
  Byte-identical outputs on 17 cases: the set above plus impacts in
  both modes with RK45 and DOP853 (trajectory, accelerations and
  events files).

- **Trajectory binaries carry their start epoch** (`SPDYOUT_` format
  version 2). Bytes 16&ndash;23 of the header, two zero words until
  now, hold the ET of `t = 0` as a double, the exact value the writer
  used: a propagation's `et_start_s` (each batch case its own), a
  converter's first record (the same double as the time anchor of its
  conversion log), NaN when the scenario has no `et_start_s`. The file
  size and every record are unchanged: on the GPS G11, GLONASS R03,
  CR3BP L4 and batch examples, the seven bundled references
  reconverted and the 30 ISS calibration arcs, the records are
  byte-identical to those written before this change. Version 1 files are still
  read, without an epoch; a reader of an earlier release refuses
  version 2 files. spody-core writes and reads the header in one place
  (`spody_write_trajectory_header` / `spody_read_trajectory_header`)
  instead of four converter copies; `spody_io.read_trajectory_epoch`
  is its Python mirror. The ISS reference in
  `examples/iss_drag_calibration/` is regenerated in version 2, with
  its conversion log.
- **`spody calibrate` checks the reference's epoch.** A version 2
  reference whose start epoch differs from `et_start_s` is refused,
  with both epochs and their distance in seconds.

### Removed

- **spody-core `spody_dense_eval`**, deprecated since 2026-10-05: the
  cubic Hermite for RK45 steps had no caller, since the output grid,
  the events and the discontinuity stops all use
  `spody_dense_state_rv6`. The `SPODY_DEPRECATED` macro, used only by
  it, goes too. The name stays reserved for a future dense output
  independent of the integration method. No output changes
  (byte-identical on the 17 regression cases).

### Fixed

- **`h_max` limits backward steps too** (spody-core
  `spody_propagate_untilend` with `t_end` in the past). The cap compared
  the signed step with `h_max`, so a negative step was never limited:
  on one period of a circular LEO with `h_max` = 20 s, DOP853 stepped
  back by up to 152.6 s (40 steps against 292 forward) and RK45 by
  22.4 s. Both now cap `|h|` and keep the sign, so the backward run
  takes the same 292 steps as the forward one. The app propagates
  forward only: every output is byte-identical (GPS G11 with RK45 and
  DOP853, GLONASS R03, CR3BP L4, batch demo).
- **The Analysis-tab diff no longer compares samples taken at
  different times.** When the two time columns agreed within 1 ms it
  subtracted the samples directly, so B at `t + dt` was taken as
  simultaneous with A at `t`: two copies of the same ISS orbit
  (7.65 km/s) 0.9 ms apart read 6.90 m of difference, 0.000 m once
  interpolated. B is now always interpolated onto A's grid (on
  coinciding grids that returns B's own samples bit for bit). Two
  files whose start epochs differ are refused with the distance in
  seconds (the GLONASS R03 run against its CODE SP3 reference: 918 s);
  a file without a start epoch is compared from `t = 0`, with
  `(start epochs not checked)` in the plot title and the info panel.

- **Kepler's equation converges for every eccentricity below 1**
  (spody-core `spody_kepler_solve_E`, its twin `spopy.kepler_solve_E`;
  used by the Keplerian `[initial_state]` with `anomaly_type = "mean"`
  and by the form's Keplerian &harr; Cartesian swap). Plain Newton from
  the Danby seed could fail near e &rarr; 1 and small mean anomaly,
  where the slope 1 &minus; e cos E vanishes: at e = 0.999 and
  M = 0.0058 rad it diverged to E &asymp; 4&times;10<sup>14</sup>, and
  at M = 0.0058 + 2&times;10<sup>&minus;17</sup> rad it stopped after
  its 30 iterations with a residual of 5&times;10<sup>&minus;11</sup>,
  a 4.8 cm error in the initial position of an a = 200 000 km orbit.
  The solver now keeps the bracket that always holds the root
  ([M, M + e], or [M &minus; e, M] for M &lt; 0) and bisects when a
  Newton step would leave it (Danby 1988; Press et al. 2007). Checked
  on 48 228 (e, M) pairs up to e = 1 &minus; 10<sup>&minus;6</sup>:
  worst residual 4.4&times;10<sup>&minus;16</sup>, the 129 pairs plain
  Newton failed on all converge. Where plain Newton converged the root
  is the same within rounding: bit-identical up to e = 0.1; above, at
  most 7.2 % of the pairs differ, by at most
  4.4&times;10<sup>&minus;16</sup> rad up to e = 0.99,
  8.3&times;10<sup>&minus;16</sup> rad at e = 0.999 and
  9.5&times;10<sup>&minus;15</sup> rad at e = 1 &minus;
  10<sup>&minus;6</sup>, where the slope 1 &minus; e cos E is
  smallest. The C solver and the Python twin are bit-identical on
  all 48 228 pairs. The bundled examples use Cartesian states and are
  byte-identical.
- **Non-finite numbers are refused in every scenario value.** TOML 1.0
  floats include `nan`, `inf` and `-inf`, and a NaN passes any range
  check written as "below the minimum or above the maximum": an
  `initial_state.position_km = [nan, ...]`, `duration_s = inf`,
  `et_start_s = nan` or `events.eclipse_threshold = nan` passed
  `spody validate`. Every float of the scenario and of the Monte Carlo
  file must now be finite (`'<section>.<key>' must be a finite
  number`), and `spody convert gp` refuses a non-finite element
  instead of printing a NaN state. Valid inputs are unaffected: the
  bundled examples are byte-identical (the multi-threaded
  `debris_impact_demo` writes the same 32 event records, in an order
  that already varied between runs).

## v0.5.0-beta &mdash; 2026-11-10

### Added

- **Process noise in the Monte Carlo: Gauss-Markov density per case**
  (`[montecarlo.process_noise].density = { sigma_ln, tau_s,
  interval_s, scenario_value_is }`, manual ch. 14). Every dispersed
  case multiplies the drag density by exp(eta(t)), eta a first-order
  Gauss-Markov process sampled exactly at nodes every `interval_s`
  (Gillespie 1996) and interpolated linearly, on top of its own
  calibration; the nominal stays deterministic. The noise draws from a
  separate stream domain (spody-core `spody_random_stream_init_domain`,
  Philox counter word 2 = 1), so the drawn initial states, parameters
  and nominal are bit-identical with or without it, and a run without
  the section is bit-identical to before. Checked on a GRACE-FO-like
  orbit (24 h, 1000 cases, sigma_ln 0.08, tau 6 h): the in-track sigma
  agrees with the linear theory within 2-4 % at 6, 12 and 24 h (96 m
  at 24 h); halving `interval_s` moves it by 0.04 %; 1 and 8 threads
  give identical moments.
- **Process noise: density noise that follows the geomagnetic
  activity** (`[montecarlo.process_noise].density.ap_doubling`,
  manual ch. 14). The standard deviation of each node becomes
  `sigma_ln (1 + Ap / ap_doubling)`, Ap the 3-hourly index of the
  scenario's space-weather file (observed, or its forecast rows);
  the Gauss-Markov recursion takes the per-node sigma (spody-core
  `spody_gauss_markov_nodes`, new optional `scale` argument; without
  it the values are bit-identical). Without the key a run is
  bit-identical to before. Checked in the G5 storm of 10 May 2024
  against the linear theory with a time-varying response: within
  2-4 % at 6, 12 and 24 h (399 m vs 390 m at 24 h). Sized on GRACE-FO
  (sigma_ln 0.063, ap_doubling 64, tau 15 h) and validated on October
  2024: at 48-72 h the starts outside the 95 % region drop from
  14-16 % (no forecast noise) to 8-10 %, about as with a constant
  sigma chosen from the Ap at the start.
- **Process noise: Gauss-Markov RIC acceleration per case**
  (`[montecarlo.process_noise].acceleration = { sigma_m_s2 = [R, I,
  C], tau_s, interval_s }`, manual ch. 14), for the forces the model
  leaves out. One Gauss-Markov process per axis, interpolated
  linearly and applied in each case's own RIC axes; its streams are
  separate from the density noise and the once-per-case draws.
  Checked on a two-body 490 km orbit (1000 cases, 24 h): R, I, C
  sigmas agree with the Clohessy-Wiltshire covariance driven by the
  same process within 1-3 % (in-track, cross-track) and 1-9 %
  (radial), sampling error 2.2 %.
- **Process noise: once-per-revolution acceleration**
  (`[montecarlo.process_noise].acceleration_1rev`, same keys as
  `acceleration`): per RIC axis A cos u + B sin u with A, B
  Gauss-Markov, for the coherent orbit-periodic forces that make the
  cross-track error grow linearly (GRACE-FO, February 2024: 0.31 m at
  6 h, 0.83 m at 24 h). Checked against the linear CW variance within
  1-5 % on R, I, C up to 24 h. `tau_s` of both acceleration entries
  may now be one number or `[R, I, C]`.
- **GUI: process noise in the Uncertainty tab** (manual ch. 4, 14). A
  `[montecarlo.process_noise]` group with the three entries, each
  switched on by its own check box: `density` (with
  `scenario_value_is` and the optional `ap_doubling`), `acceleration`
  and `acceleration_1rev` (sigma per R, I, C axis; one `tau_s` for the
  three axes or one per axis). Before, saving a file from the GUI
  dropped the section. Checked by loading and re-saving files with
  each entry: the section comes back key for key and the engine draws
  byte-identical samples from the re-saved file. A file may now
  disperse process noise only.
- **spody-core `SpodyEmpiricalAccel` / `spody_force_empirical`**: an
  empirical acceleration given as a node table in the satellite's RIC
  axes (`ForceModelContext.empirical_accel`), with optional
  once-per-revolution columns (cos u, sin u of the argument of
  latitude); NULL keeps every run bit-identical.
- **spody-core `spody_gauss_markov_nodes`**: exact sampling of a
  first-order Gauss-Markov process at given times, and stream domains
  (`spody_random_stream_init_domain`); every existing stream is
  unchanged.

- **Second adaptive integrator: `integrator.type = "dop853"`**
  (manual ch. 6). Dormand-Prince 8(5,3), order 8 with embedded
  estimators of order 5 and 3 (Hairer, Norsett, Wanner, *Solving ODE
  I*, 2nd ed., 1993, sect. II.10); coefficients identical to Hairer and
  Wanner's `dop853.f`. `rel_tol` keeps its meaning: the RSS-step block
  norm of RKDP45, applied to the combined estimate
  err5^2 / sqrt(err5^2 + 0.01 err3^2). Measured at equal error against
  RKDP45: GPS G11 (7 d) 2.5x fewer RHS evaluations, LAGEOS-2 (7 d,
  no shadow) 4.5-4.9x, ISS with NRLMSISE drag (3 d, with the stops
  below) 2.6x; cost on par with Orekit's DormandPrince853; 1e-14 runs
  agree with RKDP45 within 0.4 mm. ISS Monte Carlo, 200 cases at
  `rel_tol = 1e-11`: 24.7 s -> 6.6 s, sigma and bias within 1 mm of
  RKDP45. Limits: the fixed output grid and the events still use the
  endpoint quintic Hermite of RKDP45 (DOP853's own dense output is not
  implemented yet). `rkdp45` stays the default of the examples and of
  a new form; the form's `type` combo offers both schemes.
- **`integrator.discontinuity_stops`** (optional bool; default `true`
  with `dop853`, `false` with `rkdp45`). The NRLMSISE-00 inputs (3-hour
  Ap bins, daily F10.7, day of year) jump on the 3-hour UTC grid; a
  Runge-Kutta step across a jump loses its order (Hairer, Norsett,
  Wanner 1993, sect. II.6). With the stops on and drag active, the step
  lands 1 ms before each boundary and a step of at most 2 ms crosses
  it. ISS, `rel_tol = 1e-11`: error 2 m -> 1.1 mm with `dop853`, 4 cm
  -> 0.14 mm with `rkdp45`, for +1.1 % / +0.1 % RHS evaluations; the
  1e-14 runs of the two integrators move from 27 mm to 0.09 mm apart.
  With SRP, the shadow contacts (penumbra and umbra entry/exit of every
  occulter) are located after each step on the step's dense output
  (eclipse-event residuals + Brent); a step that crossed one is redone
  from its start and stops on it. LAGEOS-2 with SRP (7 d, 46 shadow
  passes): `dop853` error 2.16 m -> 7.9 mm at 1e-10 and 0.28 m ->
  0.15 mm at 1e-12 (+18 % RHS), 1 cm reached with 27796 RHS against
  117059 for `rkdp45`; the 1e-14 runs of the two integrators move from
  32 mm to 0.45 mm apart. No drag and no SRP: no check is made.
  Off, earlier `rkdp45` results reproduce bit for bit; Monte Carlo
  outputs stay identical at 1 and 8 threads with the stops on.
  spody-core: `spody_next_force_discontinuity`,
  `SPODY_DISC_STOP_EPS_S`. In the form: a `discontinuity_stops`
  checkbox under `[integrator]` that follows the scheme when one is
  picked; the key is always written.
- **Monte Carlo uncertainty propagation: `spody uncertainty
  montecarlo <name>.uq.toml`** (manual ch. 14, new). A separate
  uncertainty file (closed schema, table `[montecarlo]`) names a
  scenario, N, a seed, an initial-state error (sigmas + correlation or
  a full covariance, in RIC or ICRF) and uncertain parameters (the
  physical batch targets; normal with `sigma` / `sigma_percent`, lognormal with
  `sigma_percent` / `sigma_ln` and a required `scenario_value_is =
  "mean" | "median"`). The run propagates the nominal (bit-identical
  to `spody propagate`) and the N cases in parallel, keeping only the
  scenario's dynamics (its output files and every event but the
  impact are ignored and listed), and writes: the nominal
  (`SPDYOUT_`), the bias and covariance about the mean at every epoch
  in ICRF plus curvilinear position moments (`SPDYUQM_`, new), every
  case at chosen snapshots (`SPDYUQC_`, new), a RIC sigma / bias / RMS
  table (`_sigma.uq.csv`), the impacts of every case (`SPDYEVTB`), and
  closes the log with the impact count and its 95 % interval (Wilson;
  1 − 0.05^(1/N) with no impact). Random numbers: Philox4x64-10 in
  spody-core (`spody_random`, counter-based, one independent stream
  per case and quantity) with Wichura's AS241 inverse normal; the
  statistics are folded in case order, so every output is
  bit-identical for any thread count (checked on 1 vs 8 threads).
  Checked against an independent numpy recomputation (covariance
  within 2e-15 of a sigma), a `spody batch` rerun of the samples file
  (every case bit for bit) and a 200 km reentry (125 of 200 cases
  impacting). A sample outside a parameter's physical domain, a case
  that cannot run or a case that fails numerically stops the run with
  the list; nothing is dropped silently. `--samples-only` writes the
  drawn cases (a valid batch cases file) and stops. `propagate`,
  `batch` and `validate` refuse a scenario that contains
  `[montecarlo]`. `spody_io` gains `read_uq_moments` /
  `read_uq_clouds`.
- **spody-core: `spody_random`, `spody_getrotmatrix_ric2icrf` /
  `_icrf2ric`, `spody_symmat_cholesky`, `spody_symmat_eigen_jacobi`.**
  Philox4x64-10 written from Salmon et al. (SC'11) and checked against
  the Random123 known-answer vectors and numpy's Philox; uniforms on
  the open grid (k + ½)·2⁻⁵²; AS241 within 4e-16 of scipy. Jacobi keeps
  relative accuracy on small eigenvalues (used to report a covariance
  that is not positive definite).

- **GUI: Uncertainty tab and Monte Carlo views** (manual ch. 4, 8, 9,
  14). A fourth tab edits `<name>.uq.toml` files with the Run tab's
  layout (TOML row, form, live TOML preview, terminal): scenario
  picked from the working dir with its object kind, duration and
  output step read back; initial-state error as RIC / ICRF sigmas with
  an optional correlation or a 6x6 covariance (symmetric editors);
  parameters with the scenario value shown and `scenario_value_is`
  required for a lognormal. **Draw samples** (`--samples-only`),
  **RUN** and **Stop** run on the shared runner into the tab's own
  terminal; **Open results in Analysis** opens the run's moments
  file. A run launched from the tab is bit-identical to the same run
  from the command line (moments, clouds, nominal; events equal once
  sorted). The Run tab no longer lists `*.uq.toml`; File > Open routes
  them to the new tab, and File > New / Save / Save As act on the tab
  shown. Analysis reads `SPDYUQM_` and `SPDYUQC_`: position and
  velocity sigma in RIC, curvilinear vs RIC sigma, correlations, bias
  with a +/-2 standard-error band, RMS about the nominal, n(t); 2D
  clouds (I-R, I-C, C-R, and I-R curvilinear) with each snapshot's
  3-sigma ellipse; **Cloud 3D**, a dedicated scene with its own
  options bar (`PlotSpec.options_bar`), axes stretched to one sigma,
  each snapshot's 3-sigma covariance ellipsoid, the count of cases
  outside it (2.9 % for a Gaussian in 3D; 29 of 500 in RIC and 19 in
  curvilinear at 3 days on the ISS example) and a reading guide. Info
  rows for both files, numbers never in scientific notation.
  `force_model.density_scale` joins the GUI's batch target list (the
  engine already accepted it). New example `examples/iss_montecarlo/`
  (ISS, 3 days, 500 cases, about a minute on 8 threads).

- **Integration in TT around the Earth: `integrator.time_scale =
  "tt"`** (optional; default `"tdb"`, every earlier run bit for bit).
  The IERS Conventions 2010 (TN36 sec. 10.3) give TT or TCG as the
  independent variable of geocentric satellite equations of motion;
  SpOdy advances TDB, like Tudat. The two differ by a periodic
  +/-1.657 ms annual term, so a TDB integration moves an Earth
  satellite along track by v * Delta(TDB - TT): up to 1.54 m in 7 days
  on a LEO and 0.79 m on GPS (early January / July), 0.08 / 0.04 m in
  April. With `"tt"` the integrator's time is TT from the start
  instant; ephemerides, Earth rotation and space weather still get ET
  (`spody_ctx_et`: tt + (TDB-TT)(tt), < 6e-13 s off), and every file
  keeps ET - et0 as its time column, on the same ET grid
  (`spody_ctx_label`, `spody_ctx_t_of_label`). Checked, two-body LEO
  and GPS, 7 days, January / April / July: "tt" agrees with Orekit
  13.1.8 to 1 mm and GMAT R2025a (both TT-based) to a few mm, "tdb"
  with Tudat (TDB) to 0.3 mm, the two groups apart by exactly
  v * Delta(TDB - TT); eclipse contacts of a "tt" run within 0.3 us of
  Orekit on the same trajectory. Cost 1-4 % (one TDB-TT evaluation per
  force call). Earth only: refused for the Moon (its analogue is TCL,
  IAU 2024 Resolution II) and CR3BP. A TOML without the key runs in
  TDB, bit for bit; the form writes the key on every high-fidelity
  scenario and the bundled examples state `time_scale = "tdb"`. GUI:
  `time_scale` row in `[integrator]`, shown for the Earth; `spody
  validate` prints the scale.

- **Body shapes: `force_model.body_shape` (required),
  `"ellipsoid"` or `"equatorial_sphere"`.** With `"ellipsoid"` every
  body the NAIF kernel `pck00011` models as an oblate spheroid (Earth
  6378.1366 x 6356.7519 km, Mars, Mercury, the giant planets) has that
  shape, about its IAU spin axis taken at mid-run, for: the shadow of
  the SRP force and of the eclipse event (the limb in the plane of
  satellite, body centre and Sun, found in closed form by stretching
  the polar axis into a sphere, the construction of Adhya et al., J.
  Spacecraft Rockets 41(1), 2004, extended to the lit fraction); IMPACT
  (contact with the spheroid); altitude crossings (geodetic altitude,
  Bowring, the same routine as the atmosphere model). The Moon, Venus
  and the Sun are spheres in the kernel and do not change.
  `"equatorial_sphere"` is the sphere of the equatorial radius of
  earlier releases, bit for bit. Effect on the Earth: shadow contacts
  move by up to 18 s on the ISS, 7.5 s on a polar LEO, 4 s on GPS,
  < 0.1 s in GEO; SRP with A/m = 0.01 m^2/kg drifts 28 m along track
  in 7 days on the ISS orbit (< 0.3 m on a polar orbit with the Sun in
  its plane, cm on GPS); IMPACT and altitudes move by up to 21 km of
  height over the poles (an object 6 km above the North Pole was
  declared impacted). Checks, same trajectories: shadow contacts
  within 1.1 ms of GMAT's `EclipseLocator` (SPICE, exact ellipsoid)
  and 0.6 ms of Orekit 13.1.8; geodetic altitudes of every crossing
  and impact within 2e-6 mm of SPICE `recgeo` on the same pole and
  0.27 m of Orekit's ITRF ellipsoid (the IAU pole has no nutation).
  Cost within run-to-run noise (0-3 %): limb and geodetic altitude are
  computed only where the polar and the equatorial sphere disagree.
  The accelerations and trajectory files are unchanged in format; in
  the events file `distance_km - radius_km` is the geodetic altitude
  with the ellipsoid. GUI: `body_shape` row in `[force_model]`; the
  impact maps and CSV give the geodetic latitude for an ellipsoid run
  on the Earth (`spopy.bf_to_geodetic`, twin of the engine's routine,
  agrees with SPICE to 4e-16 rad); `spody validate` prints the shape.

- **Earth radiation pressure** (`force_model.earth_radiation_pressure
  = true`): sunlight reflected by the Earth (albedo, dayside only) and
  its thermal infrared, with the latitude- and season-dependent albedo
  and emissivity of Knocke, Ries & Tapley (1988) (the original paper
  could not be consulted; coefficients as quoted by the literature and
  Orekit). Each surface element is a Lambertian emitter, weighted by
  the angle between its normal and the satellite (NASA TM 104596);
  the sum runs over 72 directions seen from the satellite (6
  Gauss-Legendre nodes in the cosine of the nadir angle x 12
  azimuths), since `cos(theta) dA / d^2` is the element's solid
  angle. Earth only: any other central body is refused, and the form
  shows the box only for the Earth. Uses the `[spacecraft.srp]` area
  and `Cr`. Off by default; every existing run is byte-identical
  (75/75). Checks: a uniformly bright sphere gives the exact
  `M (R/r)^2`; against an independent 20 000-ray quadrature of the
  same model, 1e-4..4e-4 median and 2e-3 worst relative difference at ISS,
  GRACE-FO, GPS and GEO. Effect after 1 / 7 days (Cr 1.3): ISS 0.54 /
  4.0 m, GRACE-FO 0.84 / 4.5 m, GPS 1.17 / 8.4 m, GEO 0.76 / 5.4 m.
  Cost about 15 % of run time. Not cross-checked against Orekit 13.1,
  whose `KnockeRediffusedForceModel` integrates over a cap of
  `asin(R/r)` instead of `acos(R/r)` (fixed upstream in 2026, issue
  852) and weights elements by the geocentric angle: those two choices
  reproduce exactly the 2.8 / 0.10 / 0.034 ratios Orekit 13.1 shows
  against SpOdy in LEO / GPS / GEO. The accelerations file gains
  `acc_earthradiation` (`SPDYACC_` version 4, 432-byte records;
  versions 1-3 still read).

- **General relativity** (`force_model.general_relativity = true`):
  the Schwarzschild term of the central body, IERS Conventions 2010
  sec. 10.3 eq. 10.12 first line, with `beta = gamma = 1` and the GM
  of the central term. Off by default; every existing run is
  byte-identical (75/75 regression files); a non-boolean value is
  refused. Checks: acceleration against the formula evaluated to 40
  digits, 8.4e-16 relative at most; effect (on minus off) after 1 /
  7 days: ISS 2.59 / 18.1 m (Orekit 2.59 / 18.1), GRACE-FO 2.53 /
  17.9 m (Orekit 2.53 / 17.9), GPS 0.33 / 2.33 m and GEO 0.17 /
  1.17 m (Orekit identical to the centimetre), LRO 0.03 / 0.19 m
  (Tudat identical). The Lense-Thirring and de Sitter lines of the
  same equation (1e-11..1e-12 of gravity) are not modelled. The
  accelerations file gains `acc_relativity` (`SPDYACC_` version 3,
  408-byte records; versions 1 and 2 still read). Form: a
  `general_relativity` box; plots: a "relativity" line.

- **Solid-body tides** (`force_model.solid_tides`). The Moon and the
  Sun deform the Earth, the Earth and the Sun deform the Moon, and
  the deformed body pulls a satellite differently from the rigid field
  in the gravity file. One key both switches the force on and states
  the gravity file's tide system: `"tide_free"` adds the whole tide,
  `"zero_tide"` leaves out the permanent part the file already holds
  (Earth only); absent = no tide, and every existing run is
  byte-identical (75/75 regression files). The model is IERS 2010
  sec. 6.2.1, frequency-independent step: Earth degrees 2&ndash;3 with
  the anelastic Table 6.3 Love numbers and the degree-4 `k(+)` terms,
  raised by Moon and Sun; Moon degree 2 with `k2 = 0.024116` (GRAIL,
  GRGM1200B label), raised by Earth and Sun. The model is a property
  of the central body's registry row, the force is one body-agnostic
  function. The tide stops at the field's degree: degree 3 needs
  `harmonics_degree >= 3`, the `k(+)` terms need 4 (about 0.5 % of
  the Earth's tide each on the ISS); a run without harmonics is
  refused. Checks:
  - acceleration against an independent implementation (tide
    potential summed term by term, gradient by differences):
    1.6e-9 relative on the ISS, 6.5e-10 on LRO, 1.3e-9 / 2.0e-9 with
    the tide capped at degree 2 / 3;
  - effect over 7 days (tide on minus off): ISS 22.5 m after 1 day,
    211 m after 7 (Orekit 21.4 / 203 m), GPS 0.31 / 2.1 m (Orekit
    0.33 / 2.4 m), LRO 73 / 256 m (Tudat 73.0 / 255.6 m). Orekit also
    applies the frequency-dependent corrections and the pole tide,
    which this step leaves out: that is the 3&ndash;10 % gap (Orekit
    run as one propagation at a 1e-7 m position tolerance);
  - a zero-tide copy of EIGEN-6C4 run as `"zero_tide"` matches the
    tide-free file run as `"tide_free"` to 0.3 mm over 7 days;
  - GRGM1200B's label gives k2 but not the tide system: fits of the
    NASA LRO orbit (initial state and SRP coefficient estimated) over
    ten arcs of 2016 and 2024 cut the cross-track residual with the
    full tide in 9 of 10, so the lunar field is used tide-free.
  Cost: 2&ndash;4 % of run time. The accelerations file gains an
  `acc_solidtides` column (`SPDYACC_` version 2, 384-byte records);
  version-1 files still read, with a zero tide column. The form has a
  `solid_tides` choice, the per-force plots a "solid tide" line.

- **Every `spody convert` writes a log beside its output.**
  `<output>.log` holds the command, the app and spody-core versions,
  every file read and the file written with size and SHA-256 (for the
  GNSS converters also the EOP file and the IAU 2006 tables), the
  converter's own messages and the result; a failed conversion is
  logged as `FAILED` with the output marked not valid, and a
  conversion whose log cannot be created does not start. The reference
  binaries of `sp3`, `glonass`, `gps` and `oem` keep time relative to
  their first record: the log now gives that anchor as ET to 17
  significant digits and as a hexadecimal float (the exact double),
  with its UTC reading, so every absolute epoch is recoverable as
  `ET = t0 + t`. The SHA-256 is SpOdy's own (FIPS 180-4), checked
  against Python's `hashlib` on 18 files from 0 bytes to 252 MB. Data
  written is unchanged. `convert gp` writes no file and stays without
  a log for now.

- **`frame = "central_body_fixed_rotating"` &mdash; initial states in
  a rotating body-fixed frame (ECEF-style).** `central_body_fixed`
  takes the velocity as the inertial one written on the body-fixed
  axes and only rotates it; that convention is kept, and now said
  everywhere (manual, the form's hint, the startup summary line
  `initial frame`). A state from a GNSS receiver, an SP3 file read by
  hand or another tool's ECEF / ITRF output carries a velocity
  relative to the rotating Earth instead, and entered that way it
  started the run on another orbit, off by |&omega;&times;r|: 1.93 km/s at
  GPS altitude, 0.49 km/s in LEO, 4.4 m/s in low lunar orbit. The new
  frame applies the transport theorem v = R v<sub>rot</sub> +
  &omega;&times;r. For the Earth &omega; is the nominal rotation about
  the ITRS z axis, as in the GNSS converters: an ECEF state entered
  here gives the converter's ICRF state bit for bit, and the round trip
  ICRF &rarr; ECEF &rarr; engine closes to 5e-6 mm and 5e-10 mm/s. For
  the Moon &omega; comes from the DE440 libration (2.6615e-6 rad/s,
  0.03&deg; from the PA z axis on the LRO epoch). Cartesian input only
  &mdash; Keplerian elements are inertial and are refused with a pointer
  to `central_body_fixed`. The GUI offers the frame for Cartesian
  input and converts on a frame flip through the inertial state; the
  spopy twin is `bf_angular_velocity_icrf`. Existing inputs and every
  bundled example are unchanged (spody-core adds
  `spody_bf_angular_velocity_icrf`).

- **`spody convert gp` &mdash; general-perturbation elements to the
  ICRF state a propagation starts from.** Eight mean elements in, the
  six numbers of an `[initial_state]` block out, printed rather than
  written: it is the only `convert` sub-command that leaves no file
  behind, and it behaves like `help`.

  The elements in a TLE or an OMM are *mean* elements of the SGP4
  theory, so handing them to a numerical integrator is a physical
  error and not an approximation. The theory has to be run first, and
  it answers in TEME &mdash; a frame nothing else in SpOdy speaks.
  This runs it and rotates the answer.

  What comes out is exact where it can be and honest about where it
  cannot: the rotation agrees with three independent implementations
  to centimetres and the propagator is bit-identical to the published
  reference vectors, while the state itself carries the kilometre-level
  accuracy of the fit it came from. The output says so in its own
  comment header, because seventeen printed digits invite the opposite
  conclusion.

  Requires the engine to be built with the SGP4 module (spody-core
  `e129d60` or later) and the IERS EOP plus IAU 2006 tables the other
  frame-aware converters already need.

- **Per-object life markers in the events log
  (`INITIAL_STATE` / `FINAL_STATE`).** Every propagated object now
  writes one record at `t = 0` and one at whatever ended its run
  (planned duration, impact, or stop-class altitude crossing). They
  are unconditional, like the always-on IMPACT check, and they are not
  predicates &mdash; no trigger condition is evaluated and nothing can
  suppress them.

  They close a hole a trigger-only log could not: an object that stays
  between two altitude thresholds for the whole run crosses nothing,
  so it wrote nothing, and was indistinguishable from an object that
  was never propagated &mdash; including in its own denominator, which
  silently inflated every per-object percentage computed from the
  file. The `case_idx` values in a batch log are now the complete list
  of propagated cases, so post-processing gets the batch size from the
  log instead of from `cases.csv`.

  One marker is written per body whose distance needs no ephemeris
  query: the central body in high fidelity, both primaries in CR3BP.
  Field layout follows the altitude-crossing convention, so
  `distance_km - radius_km` is the altitude for a marker exactly as it
  is for a crossing.

- **Altitude-band analysis reads the markers.** The band each object
  starts in is now *measured* from its `INITIAL_STATE` altitude rather
  than inferred from the direction of its first crossing, and the
  analysis window comes from `FINAL_STATE` rather than from the
  earliest of (planned duration, impact, stop trigger). Objects that
  never crossed a threshold are first-class, with one full-window
  segment in their birth band. Where the measured and inferred start
  bands disagree the Info tab reports it as **Start-band mismatches**:
  the two can only differ if a crossing went unrecorded, which points
  at `refined = false` with a step long enough to jump a whole band.

  Files written before the markers keep the old inference path, and on
  a file carrying both the two agree bit for bit.

- **`Band snapshot at t` plot + `Band snapshot` CSV export.** The
  instantaneous companion of the cumulative band views: one bar per
  band holding the objects in it at a single instant, chosen in days
  in *Plot options &rarr; Altitude-band snapshot*. Objects whose run
  had already ended get their own bar, and stay in the CSV with
  `band = -1`, so a fraction is always a fraction of the original
  population rather than of a denominator that shrinks as a debris
  cloud dies.

- **CR3BP runs now record the parameters they were integrated with.**
  A CR3BP scenario names its primary pair and nothing else &mdash; the
  separation `L` and the two GM values are resolved from the engine's
  tables at load time &mdash; so neither a saved TOML nor a run folder
  said which numbers produced the trajectory. `spody propagate`,
  `spody batch` and `spody validate` now print `L`, `mu1`, `mu2`, the
  mass ratio `mu` and the synodic `omega` in their opening block at 15
  significant digits, and the form writes the same values as a comment
  block under `[cr3bp]` in every TOML it saves.

  The comment is re-derived from `spody_const.h` on every save and is
  never read back, so it cannot drift from what the engine resolves;
  since the per-run snapshot is a byte-for-byte copy of the input, the
  block travels with the output binaries. The `validate` summary also
  gained a `dynamics model` line, printed under either model.

  The bundled `cr3bp_em_l4` example carries the block, and writing it
  out is what exposed the bug below.

- **Run window checked against the ephemeris coverage.** A
  `simulation.et_start_s` / `duration_s` pair the `.spody` file does
  not cover is refused at setup, with the coverage printed in ET and
  UTC MJD, instead of reading past the mapped records: the engine had
  no range check there and died with an access violation
  (`0xC0000005`) leaving an empty output file. Checked on the base
  window right after the load and again per batch case and calibrate
  window, since both move the epoch. Chapter 13 lists the message.

### Changed

- **`force_model.srp` and `force_model.drag` are no longer batch
  targets.** A batch varies values inside one physical model; which
  forces act is the scenario's choice, and the scenario opens once the
  resources they need. A `[batch.columns]` entry on either switch is
  refused at load, with a hint to run one batch per configuration.
  No bundled example used them. The Monte Carlo never accepted them.
- **A batch column on a parameter of a force that is off is refused**
  (manual ch. 7). Before, a `Cr` column with SRP off, a `Cd` or
  `density_scale` column with drag off, or a mass column with no force
  depending on the mass was silently ignored: every case equalled the
  nominal while the cases file said otherwise. The load now stops with
  the column, the target and the reason; the same rule as the Monte
  Carlo (one shared function). The form flags such a row (orange
  *Target*, reason in the tooltip) as soon as the force is switched
  off. The four bundled batch examples pass the new check unchanged.
- **Every run writes its log; `output.log_file` is deprecated.** The
  log used to exist only when the scenario set `output.log_file`; now
  every command that runs a simulation writes one, and does not start
  if it cannot open it (as `spody convert` already did):
  `spody propagate` writes `<ts>_<simulation.name>.log` in the run
  folder (`<name>_<ts>.log` with `--out`, or beside the TOML when there
  is no `output_dir`); `spody batch` writes `<ts>_<batch>.log` as
  before, now always; `spody calibrate` writes
  `<ts>_<simulation.name>.log` in its run folder (it had no log);
  `spody uncertainty montecarlo` writes `<ts>_<name>.uq.log`, refusals
  included. A scenario that still sets `output.log_file` runs as
  before, with a `spody: warning:` line saying the key is ignored; its
  value no longer names the file. The GUI shows the log checkbox
  checked and locked, no longer writes the key, and drops it when it
  loads a TOML, so saving cleans the scenario. Trajectory, batch and
  conversion outputs are unchanged: 75 of 75 regression files
  bit-identical.
- **Batch cases in RIC use the engine's rotation.** The GUI rotated
  RIC cases with its own `spody_gui.frames.ric_basis`; it now calls
  `spopy.rotations.ric_to_icrf`, the bit-identical Python twin of the
  new spody-core `spody_getrotmatrix_ric2icrf` (`icrf_to_ric` /
  `_icrf2ric` give the inverse). Checked on 200008 states: no matrix
  differs in any bit, the same degenerate states are refused. The old
  copy differed from the engine in the last bit (up to 5.6e-16) on
  about 20 % of states; the `debris_ric_demo` rotated cases file is
  byte-identical before and after.
- **`spody propagate` times the integration with a monotonic
  microsecond clock.** The `done in` line now prints six decimals and
  uses the same wall clock as `spody batch` (`omp_get_wtime`) instead
  of `clock()`, whose 1 ms step on Windows made runs under ~50 ms
  unmeasurable and which counts CPU rather than wall time on Linux and
  macOS. Results are unchanged bit for bit; only the reported time
  moves.
- **`force_model.body_shape` is required.** It changes shadows,
  impacts and altitudes, so every input states which shape it runs; a
  TOML without it is refused with a message naming the two values.
  `body_shape = "equatorial_sphere"` reproduces an existing scenario
  bit for bit (see the next item for Mars). The bundled examples now
  say `"ellipsoid"`; their results do not change (no SRP near the
  Earth, the Moon is a sphere). The form starts new scenarios on the
  ellipsoid and loads a TOML without the key as `"equatorial_sphere"`,
  what it ran.

- **`MARS_RADIUS` is the equatorial radius, 3396.19 km** (was the
  polar 3376.20, the only body not on its equatorial one), with
  `MARS_RADIUS_POLAR` for the spheroid. With `"equatorial_sphere"` an
  object at the Martian equator was declared impacted 20 km below the
  surface; now the sphere is the equatorial one, as for every body.

- **The central two-body term takes the GM of the gravity file; the
  Moon's GM is DE440's.** Normalized spherical-harmonic coefficients
  hold only with the GM they were estimated with, so a run with a
  harmonics file now uses that file's GM for the central term too (the
  setup log says so on the `gravity` line, to 17 digits). For the
  Earth nothing changes: EIGEN-6C4's GM is `EARTH_MU` to the bit. For
  the Moon the central term used `MOON_MU` = 4902.8005821478, the DE405
  value GMAT still carries, against 4902.8001224453 in GRGM1200B: a
  field inconsistent by 9.4e-8. `MOON_MU` itself becomes DE440's
  4902.8001184575496 (GRAIL era, 8e-10 from GRGM1200B); it still
  serves a Moon without harmonics, the Moon as a third body and the
  Earth&ndash;Moon CR3BP. Measured effects:
  - LRO, 6 days, degree 80: **161 m along-track** (0.4 m radial),
    growing linearly; the same with degree 150. The 2009 SPICE
    reference cannot arbitrate: at degree 150 it leaves a
    &minus;99 m/day along-track drift of its own (initial state, SRP
    off), which no physical GM could absorb. The choice rests on the
    consistency of the field.
  - Earth orbits (Moon as third body): GPS G11 7 days 1.6 mm, ISS
    1.1 mm, the 64 batch cases under 0.05 mm.
  - Earth&ndash;Moon CR3BP: mass ratio 0.0121505853505625 &rarr;
    0.0121505842153643; the L4 example moves 6.5 m in 30 days, and a
    periodic orbit rebuilt with the new ratio still closes to
    3.0e-5 km, as scipy's DOP853 does.
  - Converters, SGP4 and every other output: byte-identical.
  Keplerian elements stay a representation of the state, read and
  shown with the body's GM as the ephemeris defines it (`MOON_MU`,
  DE440) both at input and in the GUI, so they round-trip exactly; the
  file's GM is a parameter of the field model, not of the conversion.
  The two estimates differ by 4e-6 km^3/s^2, below the uncertainty of
  either.

- **The GUI's Earth rotation follows the engine's chain, 20&times;
  faster.** Body-fixed (ITRS) plots, the impact latitude/longitude
  views and the animated ITRF triad rotated every sample with a
  separate call that looked up the data folder and the EOP file each
  time: 223&nbsp;&micro;s a sample, 4.8 s for a 15-day run at 60 s. One
  call now rotates the whole time grid (`spopy.icrf_to_itrs_many`):
  **10&nbsp;&micro;s a sample, 0.23 s**. The rotation is now the engine's
  own chain: it applies the IERS celestial-pole offsets dX, dY that
  the GUI left out (0.1&ndash;0.4 mas, 1&ndash;2 cm on the surface, 5 cm at
  GNSS radius) and interpolates X, Y, s on the engine's hourly grid.
  Against `spody convert sp3` on the G11 week the GUI rotation went
  from 57 mm rms (91 mm max) to **2.5 mm rms (3.2 mm max)**, so the
  body-fixed states the Run form writes are read back by the engine
  as the same state. Moon rotation values are unchanged.

- **Earth rotation angle from a two-part UT1 date.** The engine
  formed UT1 as one Julian Date in a double (`MJD + 2400000.5`),
  which resolves only 40&nbsp;&micro;s of UT1: the Earth rotation angle
  moved in steps, up to 3&times;10<sup>-9</sup> rad off (1.8 cm on
  the surface, 7 cm at GNSS radius). It now keeps the date in two
  parts, as SOFA does: the angle agrees with SOFA's `era00` to
  1.7&times;10<sup>-11</sup> rad (0.5 mm at GNSS radius). Effect:
  `spody convert sp3 | gps | glonass` states move by up to 67 mm
  (30 mm rms); propagations by at most 5.5 mm (ISS, 15 days), 35
  &micro;m for GPS G11 over a week, 0.3 mm for one-day LEO cases; the
  G11 week against IGS final orbits is unchanged (50.68 m first day,
  581.64 m over 7 days); `spody convert gp` moves by 35 &micro;m. SGP4
  itself is unchanged: it keeps the reference's own one-double epoch.
  spody-core's `spody_iau2006_era` / `spody_gmst1982` now take the
  date as `(jd1, jd2)`.

- **Earth runs evaluate the IAU 2006 X, Y, s series a quarter as
  often.** The series (~70&nbsp;&micro;s a call) is evaluated on a fixed
  hourly grid and interpolated with a 4-node cubic; each time the run
  crossed into the next hour all four nodes were recomputed, three of
  which were already in memory. The nodes still in the stencil are now
  kept and only the new one is evaluated (any slide of 1&ndash;3 nodes,
  forward or backward). Every node is computed at the same grid
  instant as before, so outputs are **bit-identical**. Measured:
  `gps_g11_validation` 0.485 s &rarr; 0.447 s (&minus;7.9 %),
  `iss_drag_calibration` 5.41 s &rarr; 5.27 s (&minus;2.7 %), a batch of
  64 one-day LEO cases 3.09 s &rarr; 2.74 s (&minus;11.3 %) on one thread
  and 0.86 s &rarr; 0.78 s (&minus;9.2 %) on eight (spody-core
  `spody_iau2006_xys_interp`).

- **Fixed-grid samples and event states carry the integrator's own
  accuracy.** Between two integrator steps the state was a cubic
  Hermite on position and velocity, which loses an order on the
  velocity: on a LEO day against the analytic two-body solution the
  grid velocity was off by 3.4 mm/s at `rel_tol` 1e-9 (0.85 mm/s at
  1e-10, 32&nbsp;&micro;m/s at 1e-12) where the step nodes are good to 14&nbsp;&micro;m/s
  (0.7&nbsp;&micro;m/s, 35 nm/s). The dense output is now a quintic Hermite that
  also matches the accelerations at both ends of the step &mdash; the
  derivatives the integrator already holds, so no force evaluation is
  added &mdash; and grid samples sit at the level of the nodes, position
  and velocity alike (13.6&nbsp;&micro;m/s, 0.72&nbsp;&micro;m/s, 37 nm/s). Event
  localisation uses the same interpolant: on the lunar-impact example
  at `rel_tol` 1e-9 the impact time moves from 134 &micro;s off to 8 &micro;s and
  the altitude crossing from 216 &micro;s to 8 &micro;s, the trigger velocity from
  0.2&ndash;0.35 mm/s off to 0.01 mm/s (reference: the same run at 1e-13).
  The earlier "sub-microsecond" claim held only at tight tolerances.
  Wall time is unchanged. Every `mode = "fixed"` output moves
  accordingly &mdash; by 0.3 mm or less in position and 0.18 mm/s or less
  in velocity on the bundled examples &mdash; while the integrator steps,
  `mode = "step"` and the GPS validation RMS (50.70 m first day,
  581.63 m over seven) are unchanged.

- **Every run lists the data it uses.** Right after loading, a
  propagation, batch or calibration prints a *data sources* block:
  for each external table it loaded (ephemeris, gravity field, EOP,
  IAU 2006 series, space weather, density-scale nodes) the path, the
  size in bytes and the modification date, the coverage, and where
  the run window falls in it &mdash; Bulletin B, measured or IERS
  prediction for the EOP; observed or forecast for the space
  weather &mdash; plus the TAI&minus;UTC in force. It goes through the
  log functions, so it heads the saved `log_file` too: a run log now
  says which data produced it.

- **A warning when drag runs on forecast space weather.** Past the
  last observed day `SW-All.csv` holds CelesTrak's daily forecast;
  the drag window check accepted it without a word, while the EOP
  check has always warned about the IERS prediction. A run whose
  window reaches past the last observed day now prints
  `spody: warning: run window ... extends past the last observed
  space weather` (once, for the base window) and goes on.

- **Two runs started in the same second keep separate folders.**
  The run folder is named after the start time to the second, and a
  second run in the same `output_dir` within that second reused the
  first one's folder: same file names, so one run's results were
  overwritten while both reported success and pointed at the folder.
  Two propagations launched together (3600 s and 7200 s) left one
  folder holding only the 7200 s results, 6 tries out of 6. A clash
  now gets its own folder, `<ts>-1`, `<ts>-2`, ...; creating a folder
  is atomic, so each run owns the name it created. The Analysis tab
  groups `<ts>-N` folders as runs like any other. Runs that do not
  clash keep exactly the same folder name as before.

- **Batch impact notices name their case.** The `IMPACT: body ...`
  line a case prints when it hits the central body carried no case
  id, so in a batch running several threads the notices interleaved
  with other cases' progress and could not be told apart (seen on
  `debris_impact_demo`, 4 threads). In a batch the line now starts
  with the same `[i/n] <id>:` prefix as the case's other lines; a
  single run prints it exactly as before.

- **The run log now holds the engine's own diagnoses.** `log_file`
  copied everything the app printed but nothing printed inside
  spody-core, so a run that stopped on a damaged ephemeris saved
  only `error: ... spody_setup_MappedEphemerisData failed` and not
  the reason (`... the file looks truncated, regenerate it`), which
  reached the terminal alone. The log mirror moved from the app into
  spody-core (`spody_io`: `spody_log_open_mirror`,
  `spody_log_printf`, `spody_log_eprintf`), the app now only uses
  it, and every message the library prints goes through it: loaders
  (ephemeris, harmonics, EOP, IAU 2006 series, space weather,
  density scale), the integrator, and the converters (123 call
  sites; debug-build traces are untouched). Terminal output is
  unchanged: stdout and stderr compared line by line on eleven
  commands, successful and failing. Output files are byte-identical.
  Library errors and warnings that went to stdout (bad ephemeris
  magic or version, unsupported body, degree above the file's
  maximum, integrator iteration limit, ASCII coefficient-count
  mismatch) now go to stderr like every other error.

- **Six RHS evaluations per RK45 step instead of seven.** The
  Dormand&ndash;Prince 7S tableau evaluates its last stage exactly
  where the next step starts, and the engine now keeps that
  derivative instead of computing it again &mdash; also after a
  rejected attempt, where the state had not moved. Output is
  byte-identical on every bundled example (`gps_g11_validation`,
  `lro_6day`, `debris_impact_demo` events included) and on an
  eccentric lunar orbit under the adaptive degree; `n_rhs` drops by
  one seventh (78624 &rarr; 67393 on `gps_g11_validation`,
  322756 &rarr; 276649 on `lro_6day`) and wall time by 13&ndash;14 %.
  RK45 only: RK4 is untouched. A stepping loop that retunes the
  force model between steps tells the integrator through the new
  `spody_integrator_invalidate_fsal`; the adaptive harmonics degree
  does so on its own, through the return value `spody_adapt_hgdegree`
  now carries. Requires spody-core `1899ca6` or later.

- Events `.bin` files are two records per object per body longer than
  before, so a fresh events log is **not byte-comparable** with one
  archived before this change. Trajectory and acceleration binaries
  are unaffected (verified bit-identical on the GPS-G11 scenario).
- The altitude-band CSV export header gained an `object_source` line
  (`all_propagated` / `only_with_crossings`) stating whether its rows
  are the whole population &mdash; i.e. whether `n_objects` is a valid
  denominator. Readers that skip a fixed number of header lines
  instead of filtering on `#` need one more.

- **Perturbation budget plot (Analysis tab, accelerations files).**
  Each perturbing force as a share of the sum of the magnitudes, the
  central two-body term excluded, with its time-averaged share in the
  legend. Answers *which* perturbation owns a drift: because the
  shares are normalised, the overall growth of `|a|` divides out and
  what is left is composition alone.

  The shares divide magnitudes, so they sum to the sum of the norms
  and not to `|Σa|` &mdash; a "who is pushing, and how hard" chart,
  not a vector decomposition of the net perturbation. They are drawn
  as filled curves on a logarithmic axis rather than a 100%-stack: a
  stack only reads when the contributors sit within a decade of each
  other, true at GNSS/GEO altitudes and false in LEO, where the
  harmonics take 99.99% and every other band falls below one pixel.
- **Acceleration views name each third body.** The per-force
  breakdown collapsed the per-body data the binary already carries
  into a single `3rd-body` line, so it could not answer "is this the
  Moon or the Sun?". Both per-force views now resolve each slot back
  to its name through the run folder's `input.toml` snapshot (the
  binary records only how many bodies were active), falling back to
  positional labels when the snapshot is missing or disagrees on the
  count. Forces switched off for the run are omitted from the legend
  instead of being drawn flat at the axis.

- **Acceleration views pick a readable time unit** (seconds, minutes,
  hours or days) from the span they draw, matching the events views;
  a 6-day run no longer labels its x axis `500000`. In an overlay the
  first file fixes the unit for the whole axis, so files of different
  durations cannot end up on silently different scales.

- **Rotating-frame batch cases now target the propagator's own frame.**
  RIC / LVLH case CSVs were always rotated into ICRF, which is correct
  only under `high_fidelity`. Under `cr3bp` the propagator consumes
  synodic components, so the rotated offsets were unusable there and
  the pipeline bailed out with a message telling the user to set
  `et_start_s` and an ephemeris file &mdash; neither of which exists in
  a CR3BP run.

  The rotation now targets ICRF under `high_fidelity` (unchanged) and
  the synodic rotating frame under `cr3bp`. The derived file is named
  after the target (`_wrt_icrf.csv` / `_wrt_synodic.csv`), and the
  status line, preview header and Generate message all name it, so
  LVLH numbers cannot be read against the wrong axes.

  Under CR3BP the local basis is built from the state relative to the
  **primary**, not to the barycentre the block is expressed in: a
  local vertical taken at the barycentre points along the
  primary-primary line, which for a close orbit is nearly
  perpendicular to the real one. The nearer primary is chosen and
  named in the status line. Keplerian input goes through the same
  chain the engine uses, so the basis is built on the state the engine
  actually starts from.

  Verified: the three rotated axes match `lvlh_basis` exactly in both
  models; a 4-case CR3BP batch run through the engine lands its
  initial states within 5e-12 km and 3e-14 m/s of the intended
  offsets; the `high_fidelity` path still writes `_wrt_icrf.csv` with
  identical numbers.

### Deprecated

- **spody-core `spody_dense_eval`** (cubic Hermite inside an RK45
  step): unused by the engine, whose output grid, events and
  discontinuity stops all go through `spody_dense_state_rv6`. A caller
  now gets a compiler warning (`SPODY_DEPRECATED`; define
  `SPODY_ALLOW_DEPRECATED` to silence it). The name is kept for a
  future dense output independent of the integrator.

### Removed

- **spody-core 2.0.0: unused and unfinished API removed.** The
  `mission` module (`spody_mission.h`, deprecated earlier in this
  cycle) and the buffered binary log it wrote through
  (`SpodyLogBuffer`, `spody_log_append` / `_flush` / `_read_header` /
  `_dump_csv`): the app never used them, it drives the integrator,
  the events and its own writers directly; the text log mirror stays.
  The `RK78` and `VERLET` integrator methods, which setup accepted and
  whose every step then failed with a null-pointer error: the enum
  now lists only what exists (RK4, RK45). `IntegratorOptions.abs_tol`,
  set and never read: the RK45 step control has only `rel_tol`, and
  the header now says what that tolerance is. Together with the
  two-part date of `spody_iau2006_era` / `spody_gmst1982` this breaks
  the library API, hence the major version; no result changes.

- **spody-core's partial ephemeris loader**
  (`spody_setup_partialMappedEphemerisData`). It copied only the
  records of a time window into memory, but nothing called it, it
  read past the record array for a window outside the file, and it
  leaked every record it copied (the free function releases mapped
  records only). It also saved nothing: the normal loader maps the
  file, so the operating system reads only the pages a run touches.
  A `.spody` converted from a subset of the DE chunks (the setup
  wizard's shorter profiles) is unaffected: it is a complete file
  with a shorter coverage, loaded as usual. The commented-out older
  version of the loader went with it.

### Fixed

- **`spody convert gp` prints `frame = "central_inertial"`.** It
  printed `frame = "icrf"`, a value the scenario parser refuses, so the
  pasted block failed at Validate. The state itself is unchanged.
- **A TOML file starting with a UTF-8 byte-order mark is read.** The
  scenario and `.uq.toml` loaders refused it with `line 1: missing =`;
  PowerShell 5.1 writes such files. The mark is now skipped; a file
  without it reads exactly as before.
- **Re-run tab: the life markers no longer count as events.** Every
  case writes `INITIAL_STATE` / `FINAL_STATE`, so on a log carrying
  them **Any event** ticked every case and a survivor showed
  `kind=4` as its last event. They are now skipped: on
  `examples/debris_impact_demo` (10 cases, 6 impacts) **Any event**
  ticks 6 cases instead of 10 and the 4 survivors read `(survived)`.
  The rerun TOML also makes `eop_file`, `iau2006_dir`,
  `space_weather_file` and `density_scale_file` absolute, which were
  left relative to the source folder and broke the rerun of an Earth
  batch.
- **Diff plots against an SP3 reference.** A reference with no
  velocities (`spody convert sp3` writes zeros) was interpolated with
  the cubic Hermite using v = 0 as the slope, and its velocity diff was
  A's velocity itself. It is now read with a 10-node Lagrange polynomial
  on positions, its derivative as velocity, on matching grids too (new
  `spopy.interp_lagrange`, bit-identical to spody-core
  `spody_interp_lagrange` on 144 000 values). GPS G11 against the IGS
  final orbit: 1164.0 m RMS over 7 days, the same as an independent
  absolute-time comparison; a circular orbit sampled every 5 min with a
  repeated midnight epoch is recovered every 60 s to 1.1e-7 m and
  3.9e-9 m/s.
- **GNSS examples carry the converter's current initial states.**
  `examples/gps_g11_validation` and `glonass_r03_validation` held the
  June-2026 states, from before the Earth angular-velocity fix: off by
  11.8 m / 2.8 mm/s (GPS) and 24 m / 4 mm/s (GLONASS, whose
  `et_start_s` was also 0.48 ms early). With the regenerated states the
  7-day RMS against the precise orbits is 1164 m for G11 (was 581 m)
  and 804 m for R03 (was 1425 m): a few mm/s of broadcast velocity
  decide this benchmark (manual ch. 15).
- **`force_model.density_scale` as a batch column or Monte Carlo
  parameter now changes the drag force.** The constant density factor
  was turned into its one-node k(t) table once, from the scenario, and
  shared by every case: a batch column or a `[montecarlo.parameters]`
  entry on it changed the case's configuration but not the force, so
  every case ran with the scenario's value (since the key became a
  batch target, 2026-07-06). Measured on GRACE-FO, 6 h: a Monte Carlo
  dispersing only `density_scale` (lognormal, `sigma_ln = 0.3`) gave
  sigma = 0 on every axis; it now gives 34.7 m in-track (1000 cases),
  matching `spacecraft.drag.Cd` with the same distribution (34.1 m,
  within the 2 % sampling error), and a batch case with k = 1.3 is
  bit-identical to the single run with `density_scale = 1.3`, which is
  bit-identical to `Cd` x 1.3. Single runs, `density_scale_file` runs
  and the 75-file regression suite are bit-identical to before. A
  case override of `density_scale` on a scenario with
  `density_scale_file`, silently ignored before, is now refused per
  case (the Monte Carlo already refused it at load). The bundled
  `examples/iss_montecarlo` disperses `density_scale`: its spread
  grows accordingly.
- **A batch case switching drag on over a drag-free scenario ran at
  zero density.** The space weather table is opened once, from the
  scenario; such a case found no table and was bit-identical to the
  drag-free case (GRACE-FO, 6 h: 104 m from the true drag run). Fixed
  by removing the force switches from the batch targets (see
  *Changed*).
- **Earth angular velocity: the true rotation, polar motion included**
  (spody-core 5b0a6c0). The &omega; of the transport theorem, used by
  `initial_state.frame = "central_body_fixed_rotating"` and by `spody
  convert gps` / `convert glonass` to turn an ECEF velocity into an
  inertial one, was the nominal rotation rate about the ITRS z axis.
  The Earth rotates about the CIP, which polar motion tilts from that
  axis by a few tenths of an arcsecond (0.25&Prime; on 2024-01-21): the
  inertial velocity was off by &omega;&theta;r, about 0.7 mm/s in LEO,
  1 mm/s at LAGEOS and 2 mm/s at GNSS radius, which grows to hundreds
  of metres along track in a few days. &omega; is now read from the
  engine's own rotation, for every body, in axis-angle form (exact for
  a fixed axis; the difference quotient used until now for the Moon
  under-reads |&omega;| by sin(&omega;h)/(&omega;h), negligible there,
  6 mm/s at GNSS radius for the Earth). Measured from a precise-orbit
  state propagated with the full force model: LAGEOS-2 (ILRS) error
  at 60 h **373 m &rarr; 13.5 m**; GRACE-FO C (GNV1B) at 1 h
  **8.3 m &rarr; 0.15 m**. Regression: 73 of 75 reference outputs bit
  for bit; `convert gps` / `convert glonass` velocities move by
  1.8&ndash;2.3 mm/s, positions unchanged (on broadcast states the
  change is hidden by the broadcast velocity's own mm/s error: 5 of 10
  one-day GPS predictions improve). ICRF inputs are untouched.
  `spopy.bf_angular_velocity_icrf` follows; its `earth_rate` argument
  is gone.

- **Eclipse events at `eclipse_threshold = 0` and `1` fire at the
  contact.** The event looked for the root of "lit fraction minus
  threshold", but the fraction is exactly 0 all through the umbra and
  exactly 1 all through sunlight. With threshold 0 the root finder
  stopped on the first probe inside the umbra, anywhere up to one
  integrator step past the true contact: up to 7 s late in LEO, 54 s
  on GPS and 32 s in GEO, every entry and exit logged inside the
  umbra. With threshold 1 the predicate never changed sign and no
  event was ever logged. The two contacts are now found on the
  angular separation, `c - (b - a)` for the umbra and `c - (a + b)`
  for the penumbra (the same boundaries the lit-fraction computation
  already branches on); intermediate thresholds keep "fraction minus
  threshold", which crosses inside the penumbra. Checked on the same
  trajectories (ISS, a polar LEO, GPS and GEO; spherical Earth of the
  same radius in every tool) against three independent detectors:
  Orekit 13.1.8 `EclipseDetector` geometry, 386 contacts at thresholds
  0, 0.5 and 1, agree to 0.3 &micro;s; GMAT R2025a `EclipseLocator`
  (SPICE `gfoclt`), 282 umbra and penumbra contacts, to 0.5 ms, the
  millisecond of its report; Tudat's shadow function sampled every
  millisecond, 282 contacts, to 0.5 ms. The SRP force is untouched:
  runs without `[events]` are byte-identical.

- **`spody convert sp3` reads the file's own time system.** It took
  every SP3 epoch as GPS time. The ILRS orbits of LAGEOS and ETALON
  are UTC: read as GPS they landed 18.000 s early, about 100 km along
  a LAGEOS track, without any error. The converter now reads the
  header's time system (GPS, GAL, QZS, IRN, BDT, TAI, UTC, GLO; SP3-a
  and SP3-b are GPS by definition) and refuses any other value. The
  same instant written in the seven scales converts to the same
  epoch; the first LAGEOS-2 epoch of week 2298 now matches an
  independent UTC to ET conversion to the microsecond. IGS / MGEX
  files (GPS time) are read as before, apart from the next item.

- **Converter epochs no longer pass through a whole Julian Date.**
  `convert sp3`, `gps` and `glonass` built each epoch as one JD in a
  double, which resolves only 40 &micro;s: the labels scattered by up
  to 29 &micro;s around their nominal value, a few cm at GNSS speeds.
  They now use the exact day difference from J2000 (as `convert oem`
  already did); what is left between consecutive labels is the real
  TDB&minus;TT drift (0.36 &micro;s over 15 min). Converted G11 and R03
  states move by up to 5 cm (22&ndash;26 mm rms); propagations are
  unchanged.

- **Harmonics files are checked for completeness.** The loader stops
  at the first row past the requested degree, which silently dropped
  any coefficient listed out of order and accepted a missing or
  duplicated one as zero or as the last value. Every coefficient from
  degree 2 up to the requested one must now appear exactly once, or
  the file is refused with the offending (n, m). The bundled fields
  load unchanged.

- **Batch summaries keep the whole error message, and an over-long
  `iau2006_dir` says so.** A case's error text (up to 511 characters)
  was stored with its "skipped by the pre-check:" / "setup:" prefix in
  a slot of the same size, so the final list of failed cases could
  lose the last ~26 characters. An `iau2006_dir` long enough to
  truncate the probe path was reported as "does not contain
  tab5.2a.txt"; it is now refused as too long. The build is now clean
  under gcc `-Wall -Wextra`.

- **Earth runs and conversions refused outside the EOP table.** Past
  the last row of `finals2000A.all` (or before its first, 1973-01-02)
  the ICRF&harr;ITRF rotation has no data, and the engine silently
  replaced it with the identity: the gravity field, the drag geometry
  and a body-fixed initial state stopped turning with the Earth, the
  run finished normally and nothing was printed. A 14-day LEO run
  crossing the end of the bundled table drifted 2.4 km within hours
  of the boundary and 47.9 km after eight days, against the same run
  with the last EOP row held. The run window is now checked against
  the table like it is against the ephemeris &mdash; on the base
  window at load, and again per batch case and calibrate window
  &mdash; and refused with the coverage in UTC MJD. The four
  frame-aware converters (`sp3`, `gps`, `glonass`, `gp`) refuse any
  epoch outside the table instead of writing ECEF or TEME labelled
  ICRF. A window that reaches past the last *measured* row, into the
  IERS prediction, runs with a warning. Measured means Bulletin B or
  a Bulletin A UT1&minus;UTC flagged `I`: Bulletin B alone lags real
  time by about a month and would have warned on measured data.
  Everything inside the table is byte-identical: GPS and GLONASS
  conversions, `gp`, the GPS 7-day and ISS 15-day propagations, a
  64-case Earth batch, LRO and CR3BP. Chapter 13 lists the messages.

- **No data race on the first harmonics evaluation of a batch.**
  The choice between the HPC and the reference harmonics kernel
  (`SPODY_HG_NONHPC`) was cached in a static variable filled on the
  first call, which every batch thread could write at once: harmless
  in practice (they all wrote the same value) but undefined behaviour
  in C. The choice is now made when the field is loaded, before any
  thread starts, and the RHS only reads it. Output is byte-identical
  with either kernel and the run time is unchanged (GPS 7-day, best of
  9: 0.505 s before and after).

- **Memory-mapped data files are released on unmap (Windows).** The
  mapping helper behind the `.spody` ephemeris loader kept the
  file-mapping handle open after mapping a file: one handle leaked
  per load, and the file stayed in use &mdash; not
  deletable or replaceable &mdash; for the rest of the process even
  after it was unmapped. 1000 map/unmap cycles went from 1000 leaked
  handles to none, and the file can be deleted right after the
  unmap. Output is byte-identical.

- **A DE440 conversion no longer succeeds with records missing.**
  `spody convert ephemeris` treated a damaged ASCII chunk as a clean
  end of file and a missing chunk as something to skip, and exited 0
  either way. A chunk with a wrong coefficient count in record 500
  produced 499 of its 1143 records; a chunk cut inside its last
  record dropped it behind a misleading "clone record" notice; and a
  conversion of chunks 1950, 2050, 2150 with 2050 missing wrote a
  file with a 100-year hole. The engine indexes records by
  arithmetic, so a lunar run inside the hole (2060) finished with
  exit 0 and the spacecraft 4.4 km off after one hour, and one after
  it (2170) crashed (`0xC0000005`). Now any unreadable, damaged or
  missing chunk stops the conversion with exit 1 and a message naming
  the chunk and the record. The conversion is written to
  `de440.spody.tmp` and replaces `de440.spody` only when it has
  succeeded, so a failed conversion leaves the previous file
  untouched (before, it was emptied at the start). The engine and
  `spopy` also refuse a `.spody` whose records are not contiguous,
  such as one converted earlier with a chunk missing. Successful
  conversions are byte-identical (one chunk, three chunks), and so is
  every propagation in the regression set.

- **A damaged `.spody` ephemeris is refused instead of crashing.**
  The engine trusted the file's header. A file cut inside the header,
  or with `bytes_per_record = 0`, crashed it with an integer division
  by zero (`0xC0000094`) and no message; one cut after that field
  underflowed the payload size and failed with a generic setup
  error; an inconsistent record size or body layout read the
  coefficients shifted, up to past the end of the file; and a copy
  interrupted mid-record ran with exit 0, its coverage silently
  shrunk and reported as a "subset file", while the Analysis tab
  refused the same file. The engine and `spopy` now check the header
  before using it, with the same rules and messages: header size,
  record size against the coefficient count, body layout, a whole
  and non-zero number of records. All six damaged files tried are
  refused with a message in both; the bundled DE440 files load
  unchanged, and every propagation, conversion and batch in the
  regression set, including the lunar `batch_demo`, is
  byte-identical.

- **Malformed rows in a harmonics file are refused, not misread.**
  The `.tab` loader trusted every data row. A row missing its
  coefficients crashed the MSVC build without a message
  (`0xC0000409`) and silently wrote a zero or garbage coefficient in
  the gcc one; an order `m < 0` wrote before the coefficient array;
  an order `m > n` stored the coefficient in another degree's slot
  and the run finished with a different trajectory and no warning.
  Such rows now stop the load with the line number and the reason
  (`harmonics: line 46: degree/order n=2 m=3 outside 0 <= m <= n`);
  blank lines, such as a trailing empty line, are skipped. Every
  bundled model loads to byte-identical coefficients at full degree
  (EIGEN-6C4 to 2190, GRGM1200A and GRGM1200B to 1200), and every
  propagation, conversion and batch in the regression set is
  byte-identical.

- **A full disk no longer ends a run or a conversion with success.**
  Output is written through stdio buffers (1 MiB for trajectory,
  CSV and accelerations), and the final flush happens in `fclose`,
  whose result nobody checked: on a full disk up to the last
  megabyte of a file was lost (about 18,700 trajectory samples)
  while the run printed "done" and exited 0. Every file SpOdy writes
  is now checked at close, in the app and in spody-core: run outputs,
  the aggregated batch events file, the copy of the input TOML, the
  `calibrate` nodes file, and the `sp3`, `gps`, `glonass`, `oem`,
  `harmonics_icgem` and `ephemeris` converters. A failure names the
  file and exits non-zero; a batch whose cases all ran but whose
  events file was cut short says so and exits 1. The log file is a
  copy of the terminal, so a failure there is a warning and the exit
  code is kept. Verified by forcing the final flush to fail on each
  file: every one went from exit 0 to a named error, and the log
  from silence to a warning. Output is byte-identical when nothing
  fails: GNSS, OEM, ICGEM and DE440 conversions, `gp`, the GPS 7-day
  and ISS 15-day propagations, a 64-case Earth batch and the
  `calibrate` nodes.

- **The Analysis tab could show results of a previously loaded file.**
  Derived event results (the digest behind the Info rows and event
  timelines, the impact latitude/longitude projection, the
  altitude-band reconstruction) are cached per loaded array, keyed by
  the array's memory address, size and first/last times. numpy gives
  a freed buffer to the next array of the same size, so loading a
  file, then another, then a regenerated version of the first (same
  record count, same start and end times) could reuse the stale
  entries: reproduced in 50 of 50 trials on the `debris_impact_demo`
  events file. An array's entries are now dropped the moment it is
  freed, before its address can be reused: 0 of 50, while repeated
  views of the same loaded file still hit the cache.

- **The GUI writes CSV column names that are not TOML bare keys.**
  The `[batch.columns]` keys are the user's CSV column names, and the
  GUI wrote every key unquoted. A column such as `mass kg` produced a
  file that no longer parsed; `srp.Cr` parsed as a table `srp` with a
  key `Cr`, so the engine refused the batch with no entry for column
  `srp.Cr`. Keys that are not bare (letters, digits, `_`, `-`) are
  now written in quotes, in key lines, inline tables and sub-table
  headers. A batch with columns `mass kg` and `srp.Cr` saved by the
  GUI now validates and runs, with results byte-identical to the
  same batch with bare names; every bundled example input is saved
  to exactly the same text as before.

- **UT1 no longer drifts by up to 1 s on a leap-second day.** IERS
  publishes UT1&minus;UTC, which jumps by +1 s between a leap day and
  the next (&minus;0.407 s &rarr; +0.591 s on 2016-12-31). The daily
  rows were interpolated as published, so the jump was spread over
  the whole leap day: UT1, and with it the Earth rotation angle, was
  wrong by half a second at noon and by almost a second at midnight
  &mdash; up to 0.5 km of frame rotation at LEO radius and 1.9 km at
  GPS radius, in every ICRF&harr;ITRF conversion that day. A LEO run
  with a degree-20 field starting 2016-12-30 12:00 moved by 0.08 m
  at 24 h, 1.8 m at 48 h and 4.9 m at 72 h. UT1&minus;TAI, which is
  continuous, is now what gets interpolated (the IERS convention),
  in the engine and in `spopy.MappedEOP`, which still match bit for
  bit. The 25 leap days since 1973 are the only ones affected:
  every other day is byte-identical, including the GNSS
  conversions, `gp`, the GPS 7-day and ISS 15-day propagations and a
  64-case Earth batch.

- **Drag no longer vanishes past the daily space weather.** CelesTrak's
  `SW-All.csv` is daily for about 45 days past the download and then
  monthly for some 15 years, with the 3-hour Ap left blank. The run
  window was checked against the last row of the file, but the
  NRLMSISE-00 inputs need the daily rows: past the last one the
  density lookup failed and the drag force was silently zero. An ISS
  day in September 2026 on the bundled file came out bit-identical
  with drag on and off, where the same day in July 2024 differs by
  7.6 km. The window now ends at the last daily row (spody-core
  `mjd_last_daily`), and such a run is refused with the dates. Runs
  inside the daily part are byte-identical.

- **Every batch case is checked before any runs.** A case is the base
  TOML plus its overrides and deltas, but only the base and the raw
  cells were validated: a `mass_kg` delta larger than the base mass
  ran with A/m forced to zero (no drag, no SRP), a negative
  `duration_s` finished at once, and a case moved outside the space
  weather table ran without drag. `spody batch` now builds every
  case's final configuration first and checks it with the full
  single-run validator plus its window against the ephemeris, EOP and
  space-weather tables. Failing cases are listed before anything runs
  and skipped; the rest of the batch runs and the summary counts them.
  The same gate runs for every worker, so `calibrate` arcs are covered
  too. Case ids must now be unique, non-empty and made of letters,
  digits, `_`, `-`, `.`: two rows with one id wrote the same files,
  concurrently in a parallel batch, and an id is part of every file
  name. Every per-case output of the bundled batch examples, a 64-case Earth batch,
  `calibrate` on the ISS example (30 arcs + `k_nodes.csv`), the GPS
  and ISS propagations are byte-identical.

- **Run warnings now reach the log file.** `[output].log_file` is
  documented as a copy of everything the engine prints, but three
  warnings were written straight to stderr and never reached it: the
  run window reaching into the IERS EOP prediction, the window
  extending past the density-scale nodes, and `calibrate` dropping a
  configured density scale. They go through the same log function as
  every other message now, in single runs and in the batch log alike.
  Terminal output and every result file are unchanged.

- **No trajectory sample past an impact.** The driver drained the
  fixed output grid up to the end of the accepted step and checked the
  events afterwards, so a step that contained the impact could leave
  one grid sample inside the body &mdash; up to 2 km below the surface
  in `debris_impact_demo` &mdash; followed by the impact record at an
  earlier time, and the file's time axis ran backwards on its last two
  records. In `step` mode the file simply ended on the step-end state
  inside the body, with no impact record at all. Events are now
  checked before the grid is drained, the drain stops strictly before
  the trigger, and both modes close on the trigger state at its own
  time: time is strictly increasing in every file, and the last record
  is always the physical end of the run. Runs that do not end on an
  event are byte-identical.

- **Event localisation ran as a bisection.** `spody_solver_brent`, the
  root finder behind every refined IMPACT / ECLIPSE / ALT_CROSSING
  trigger, found the right instant every time and took 42 residual
  evaluations to do it: its fallback guard was an XOR that was true
  exactly when the interpolated step was *good*, on top of a
  formulation that closes the bracket by bisection once the iterates
  approach the root from one side. It is now Brent's zeroin, the
  formulation `spody_solver.h` always cited, converging in 3&ndash;15
  evaluations. Event times move by at most the solver tolerance times
  the step (1e-12 &times; h) on altitude crossings and by less than the
  ULP of the ephemeris epoch (6e-8 s) on eclipses; trajectories are
  unchanged byte for byte except an impact endpoint, which moves by
  tens of nanometres. Requires spody-core `8e217bb` or later.

- **`cr3bp_em_l4` now actually starts at L4.** Its initial state was
  35 m off in x and 5 m off in y, and the dynamics amplified that into
  a 410 m epicycle (max at day 21) over the 30-day run &mdash; measured
  against `((1/2 - mu) * L, (sqrt(3)/2) * L, 0)`. The offset was a
  precision loss in how the state was computed, not a constants
  mismatch: `x` is reproducible to the digit from `mu` truncated to
  `0.0121505` (7 significant digits), worth 32.9 m, plus 2.2 m from
  rounding the coordinate to 2 decimals. Choosing between the GMAT /
  DE405 mu (`0.012150585609` = 1/(1 + 81.30056)) and the one the engine
  resolves from `EARTH_MU` / `MOON_MU` (`0.0121505853505625`) accounts
  for 10 cm of it.

  Because `x = (1/2 - mu) * L`, `dx = L * dmu`: one dropped digit of
  `mu` displaces L4 by 38 m. With the state written to 9 decimals the
  deviation from L4 now stays below 1 &micro;m for the whole run
  (measured max 2.7e-07 m, `|v| < 3e-16 km/s`), so the example is an
  exact equilibrium test and any metre-scale drift is a regression. Its
  output binary changes accordingly &mdash; runs archived before this
  release are not comparable.

- **The user-manual cover announced a two-release-old version.**
  `build_pdf.py` held the version as its own hardcoded `APP_VERSION`,
  kept in step with the others "by convention", and it had been left
  at `0.2.0-beta` while every constant `docs/RELEASES.md` lists moved
  on to `0.4.1-beta`. The cover of the tracked PDF &mdash; the copy
  read from GitHub, and the one no automated step regenerates &mdash;
  therefore claimed v0.2.0-beta. Only the label was affected: the
  chapters were current as of the last rebuild, and the PDF is back at
  110 pages with the right version on the cover.

  The duplicate is now gone rather than merely re-synced: the cover
  version is read from `spody_gui.__version__`, so a release bumps
  three constants instead of four and this particular way of drifting
  no longer exists. It is parsed, not imported &mdash; the script runs
  from a bare interpreter and an arbitrary working directory during
  the release bundle build, before `spody_gui` is importable &mdash;
  and a `__version__` it cannot find is a hard error, not a silent
  fallback to a stale default.

- **`acc_total` in the accelerations file could differ from what the
  integrator used.** The breakdown promises a total bit-identical to
  the right-hand side at the same state, but it added the third bodies
  as one pre-summed pair while the right-hand side adds them one at a
  time after SRP and drag: with two or more third bodies next to a
  non-zero SRP or drag, the last bits could round differently. The
  difference hides under the two-body term in low orbits and grows
  with distance: on an SRP + Moon + Sun configuration, 0 of 2000
  directions differed at 26 600 km, 1 at GEO, 17 at 200 000 km and 67
  (3.4 %) at lunar distance, by one to eight units in the last place
  of a component. The total is now accumulated in the right-hand
  side's order and matches it in every sample, at every radius and in
  every example. The per-force columns, the trajectories and every
  other output are byte-identical; no example's accelerations file
  changes.

- **Fixed-mode output grid wandered off its epochs with a non-integer
  interval.** Each sample time was the previous one plus
  `interval_s`, one rounding per record. With an interval that is not
  a whole number of seconds the error accumulates: 6.3 &micro;s after
  seven days at 1.1 s, and in the simulation 0.1 ms after a month at
  1.1 s and 0.5 ms after a year at 33.3 s. Worse, the last grid sample
  could land a few microseconds short of `duration_s`, and the final
  state was then appended as well: the GPS 7-day example run at 1.1 s
  closed on two records 6 &micro;s apart (549 002 records instead of
  549 001). Sample *k* is now *k* &times; `interval_s`, one rounding
  from the exact product: every record of that run and of
  `cr3bp_closure_test` (interval 1049.446 s) sits exactly on its
  nominal epoch and the duplicate is gone. The states move only with
  their epochs (at most 2.4 cm at the same index on the 1.1 s run).
  Integer intervals give the same times as before; every other
  example and output is byte-identical.

- **An output file named after a Windows device wrote nothing and
  reported success.** `nul.bin`, `con.csv`, `NUL` as an `[output]`
  file or as a converter's output made Windows open the device instead
  of a file: `propagate` printed `done`, exited 0 and left no file
  behind; `aux`, `COM1` and
  `LPT9` failed with a bare "cannot open". Every `[output]` file
  (`csv_file`, `bin_file`, `log_file`, `accelerations_file`,
  `events_log`, for every dynamics model) and the output of
  `convert harmonics_icgem`, `sp3`, `glonass`, `gps` and `oem` is now
  checked against `CON`, `PRN`, `AUX`, `NUL`, `CONIN$`, `CONOUT$`,
  `COM0`&ndash;`COM9` and `LPT0`&ndash;`LPT9`, in any case and with any
  extension, and refused with a message that names the device. The
  rule applies on every platform, so an input behaves the same
  wherever it runs. Names that only begin like a device
  (`console.bin`, `nullx.bin`, `com10.bin`, `prn_.bin`) are accepted,
  and so is every bundled example; outputs are byte-identical.

- **Closing the GUI could kill a run and then stay open.** With a run
  in progress and unsaved form edits, closing the window asked first
  whether to stop the run and only then whether to save: answering
  *Yes* to the first and *Cancel* to the second left the window open
  with its run already killed. The save prompt now comes first; the
  run is stopped only when the window really closes, and a *Cancel*
  at either prompt leaves both the form and the run untouched.

- **The GUI's run console leaked a process object per run, slowed
  down quadratically on large reads and garbled split characters.**
  Each run's `QProcess` stayed alive, as a child of the runner, for
  the whole session (30 runs left 30 behind; now 0). A read carrying
  many lines was split off one line at a time, copying the rest of
  the buffer each time: 20 000 lines took 128 ms, 80 000 lines 10 s of
  frozen GUI; one split per read now takes 42 ms and 172 ms. Each read
  was decoded on its own, so a non-ASCII character (an accented
  folder name in a path) cut between two reads came out as two
  replacement characters: 4 of the 39 possible cuts of such a line
  were garbled, now none. On ASCII output the lines shown are
  unchanged.

- **A click during a slow Analysis-tab render could re-enter it.**
  Tiling many plots, building a 3D scene with third bodies or the Sun,
  and every other operation behind the wait cursor pumped the event
  loop to keep the window painting, and the pump let user input
  through: a click on another file in the tree while a tile was being
  drawn replaced the loaded data under the subplots still to come, so
  one figure could mix two files without a word. The pumps now paint
  only: clicks and keys wait in the queue and are handled once the
  operation finishes, as with any busy window. Checked with a real
  Windows click during a pumped loop: handled inside the loop before,
  after it now.

## v0.4.1-beta &mdash; 2026-08-05

### Added

- **Adaptive harmonics degree — `[force_model].harmonics_adaptive`.**
  The expansion degree was fixed for a whole propagation, so an
  eccentric orbit paid its closest-approach degree for the entire
  revolution. With the new flag on, the engine re-picks the degree
  before every integrator step from the distance to the central body,
  using `harmonics_degree` as the ceiling.

  The degree-*n* term of the potential carries `(R_ref / r)^n`, so
  requiring it below a relative threshold gives the degree directly as
  `N(r) = ln(1/eps) / ln(r / R_ref)`. Only the ratio appears: there is
  no per-body or per-model constant to calibrate, and the same rule
  serves the Moon, the Earth and anything added later. It deliberately
  ignores the decay of the coefficients themselves, which makes it an
  upper bound rather than a fit — the safe direction for a truncation
  rule, and the difference from the Kaula-type estimate that was tried
  and withdrawn for under-predicting on rough fields.

  **This is not an accuracy trade.** The threshold sits below the
  resolution of double precision, so the dropped terms cannot alter
  the accumulated acceleration:

  | run | fixed | adaptive | speed-up | difference |
  |-----|------:|---------:|---------:|------------|
  | Lunar ELFO, 365 d, N = 80 | 32.1 s | 14.0 s | 2.3&times; | none, bit for bit |
  | GPS, 7 d, N = 70 | 0.686 s | 0.184 s | 3.7&times; | none, bit for bit |

  Bit for bit over 453,447 and 672 records respectively, with the same
  accepted and rejected step counts — the step controller takes the
  identical sequence, which is the evidence that the per-step degree
  is not perturbing it. The degree is held constant across all stages
  of a step for exactly that reason: a degree that changed between
  stages would make them sample different vector fields, and the
  embedded error estimate would read the model jump as truncation
  error.

  Batch runs were verified separately, since the truncation degree
  lives in the per-thread `HarmonicGravity` handle rather than in the
  shared coefficient table: a 6-case lunar batch is bit-identical
  between 1 and 4 threads, across repeated threaded runs, against the
  fixed-degree batch, and against the same case run as a single
  `propagate`. Speed-up holds under threading (2.46&times; at one
  thread, 2.41&times; at four).

  Omitting the key reproduces earlier runs bit for bit, so it is safe
  to add to an existing TOML. `harmonics_adaptive = true` with
  `harmonics_degree = 0` is rejected: a point-mass body has no
  expansion to truncate.

### Changed

- **Analysis-tab event views now scale to ten-million-record logs.**
  A full pass over the event views of a 10.25M-record, 5-band,
  2500-case debris batch went from 335 s to 12 s, and every repeat
  touch of an already-loaded file is now effectively free. The Info
  tab used to be rebuilt on every plot-tree click and cost 1.3 s a
  time even warm; it is now memoized per loaded file and is not
  rebuilt at all while its tab is off-screen. Worst individual view
  (band population over time) went 132.7 s &rarr; 0.65 s, the event
  timeline 31.4 s &rarr; 0.42 s.

  Two mechanisms. First, a shared per-file derivation in
  `spody_gui/analysis/derived.py`: the per-kind split, the
  crossed-altitude clusters with their ascending/descending split,
  the eclipse pairing and the body-fixed impact projection are
  computed once and read by the Info rows and by every event plot,
  so the four impact maps and the 3D impact scene share ONE
  projection instead of re-rotating every impact five times. Second,
  display budgets: no event view hands matplotlib more markers or
  polygon vertices than the canvas can resolve. The marker timeline
  is thinned to one marker per canvas column past 4000 points per
  series, and the band-population step function is sampled on a
  2000-node grid instead of one node per segment boundary (twenty
  million of them on a batch this size).

  Both budgets are announced in the plot title when they engage
  (`thinned to canvas resolution`, `sampled on N nodes`), and below
  the budgets the output is bit-for-bit what it was &mdash; small and
  mid-sized runs keep every exact timestamp and every exact
  transition. The Info rows are unchanged at any size: the 54 rows of
  the 10M benchmark match the previous implementation character for
  character, and every 2D event plot on the regression files renders
  pixel-identically.

  Under those two, the individual costs that the profiling turned up:
  `numpy` only uses radix sort for 16-bit-and-narrower integers, so
  the stable sort grouping crossings by case took 5.2 s on 10M
  `int64` where the identical permutation costs 0.17 s once the ids
  are narrowed; `legend(loc="best")` re-scans every plotted point
  looking for a free corner, which on a ten-million-marker timeline
  cost more than drawing the markers; and the band reconstruction was
  taking a ~900 MB struct copy of the events array plus a 400 MB
  pairwise matrix for the nearest-threshold snap, both now avoided.

### Fixed

- **Impact lat/lon (equirectangular) raised on a run with no central-
  body texture.** The no-texture branch asked matplotlib for
  `ax.grid(color=None)`, which is not a colour and raises
  `ValueError`, so the view died half-drawn. The Mollweide variant
  was unaffected.

## v0.4.0-beta &mdash; 2026-08-01

### Added

- **`orbit_plane` initial-state frame (Ely's OP frame).** New
  `[initial_state].frame = "orbit_plane"`, valid under
  `high_fidelity` with `central_body = "Moon"`, for both Cartesian
  and Keplerian input. Axes, built once from the state at
  `et_start_s` and then held inertial: `z` along the normal to the
  Earth's apparent orbit about the Moon (`r_E × v_E`), `x` along
  `I_p × z` with `I_p` the lunar pole, `y` completing the triad.
  The engine rotates to the integrator's `central_inertial` basis at
  setup, exactly like `central_body_fixed`, and the emitted TOML
  keeps the frame name.

  This is the frame the lunar frozen-orbit literature states its
  elements in, and the distinction is not cosmetic: the lunar
  equator and the Earth's apparent orbit plane are ~6.8&deg; apart,
  so the same inclination number denotes a different orbit in each.
  Entering a published frozen ELFO against the lunar equator can put
  it up to 13&deg; off the frozen family &mdash; the eccentricity
  then grows secularly and the orbit impacts within months, which
  reads as a propagator bug but is a frame mismatch.

  The perturbing body is implicit (Moon &rarr; Earth) and gated in
  the validator; the rotation itself is written against an arbitrary
  NAIF pair, so widening it later is a validator change plus a
  config key. A degenerate configuration (perturber orbiting in the
  central body's equatorial plane, which leaves `x` undefined) is
  rejected rather than silently given an arbitrary node.

  GUI: the frame appears in the `[initial_state]` combo when the
  central body is the Moon, and participates in the lossless swap
  cache like the other frames &mdash; flipping between any two of
  the three high-fidelity frames re-expresses the typed values in
  place. `spopy.rotations.icrf_to_orbit_plane` is the twin of the
  engine branch.

- **`spody propagate` reports the integrator's workload.** After the
  timing line it now prints how many steps were accepted, how many
  trial steps were rejected, and how many times the dynamics were
  evaluated:

  ```
    done in 6.394 s (final state at t=603900 s)
    integrator: 11232 accepted steps, 0 rejected, 78624 RHS evaluations
  ```

  Wall-clock time alone cannot compare the cost of a propagation across
  machines, compilers or system load; the evaluation count can, because
  it measures the work rather than how fast this box happened to do it.
  It also makes the tolerance/cost trade-off legible: on the bundled
  GPS G11 example, tightening `rel_tol` from `1e-10` to `1e-14`
  multiplies the RHS evaluations by ten and leaves the residual against
  the IGS precise orbits unchanged at 581 m, because past that point
  the error is the force model's, not the integrator's.

  The counters live in the engine (`spody-core`), so they cover every
  caller, and `n_rhs` includes the evaluations spent on rejected steps
  &mdash; that work really was done.

- **Exact ephemeris velocities and full state vectors.** spody-core
  gains two public queries next to `spody_get_ephposition`:
  `spody_get_ephvelocity` (ICRF km/s) and `spody_get_ephstate`
  (`[x, y, z, vx, vy, vz]`, km and km/s). Rates come from the
  analytic derivative of the DE440 position Chebyshev series
  (second-kind Clenshaw recurrence rescaled by the granule width) —
  exact by construction, no finite differences, no new data files;
  the position half is bit-identical to the existing query, and the
  per-handle cache keeps a separately-validated velocity slot so
  mixed position/state call patterns never see stale rates.
  `spopy.Ephemeris` mirrors the API with `velocity()` / `state()`
  in zero-ULP lockstep with the C side. Validated against SPICE
  (`spkezr` on `de440s.bsp`): max 1.2e-7 km / 1.4e-14 km/s over
  3200 states spanning 1900&ndash;2100. Scripts that estimated body
  velocities with 60 s finite differences (~4 &micro;m/s error on
  the Moon) can now query them exactly.

- **Stop button on the Run form.** A red **Stop** next to the green
  **RUN** kills the engine process in flight (same action as
  **Run &gt; Stop** / <kbd>Ctrl</kbd>+<kbd>.</kbd>, which stays);
  RUN is now disabled while a run is active instead of erroring in
  the console. On Windows the stop is an immediate kill &mdash;
  previously the GUI froze for a 2 s graceful-close attempt the
  console engine could never honour.

- **Time window for the altitude-band CSV export.** The Plot options
  dialog gains a `bands window: 0 to [N] days` field (active while the
  Altitude bands export is selected): leave it blank for the whole run
  or type an upper bound to restrict the per-element occupancy table to
  the first *N* days of sim time. Segments straddling the bound are
  clipped and only crossings up to it count as entries; the window is
  recorded in the CSV `#`-header and the filename. The Info tab and the
  band plots are unchanged &mdash; they still cover the whole run.

### Changed

- **The rotated-preview button now writes the file too**, and is
  relabelled **Rotate + refresh** (was *Refresh preview*). It rotates
  the source CSV to `<stem>_wrt_icrf.csv` and then redraws the preview,
  so the file a run would consume can be opened and checked
  beforehand. The *automatic* refresh &mdash; which fires on the source
  path, the frame combo and the column table &mdash; stays read-only:
  it redraws the table and never touches the filesystem.

- **Earth-centred propagation is roughly 9&times; faster.** The IAU 2006
  precession-nutation series &mdash; 3084 terms, each a 14-term linear
  combination plus a sine and a cosine &mdash; was re-evaluated at every
  force evaluation, because the gravity field has to be computed in the
  Earth-fixed frame and the frame was rebuilt from scratch each time.

  Measured on the bundled GPS G11 case at degree 70: **73 of the 85
  microseconds** spent per evaluation went into the rotation, not the
  gravity field. The consequence was visible in a way that looked odd
  until explained &mdash; the cost barely depended on the harmonic
  degree, since going from degree 2 to degree 70 (850&times; the
  coefficients) added only 12 &micro;s on top of a fixed 73.

  `X`, `Y` and `s` are now interpolated with a cubic through nodes one
  hour apart. They move about 650 and 340 milliarcseconds over eight
  days, so the interpolation reproduces the exact series to 3&times;10
  <sup>-7</sup> mas &mdash; tens of nanometres at GNSS radius, two
  orders of magnitude below the uncertainty of the EOP inputs
  themselves. The Earth rotation angle and polar motion are **not**
  interpolated: ERA advances 15 arcsec per second, so interpolating it
  is the one thing here that would genuinely cost accuracy, and both
  are cheap closed forms.

  The nodes sit on a fixed grid anchored at J2000 rather than a window
  following the current time, so the result cannot depend on the step
  sequence the integrator happened to take.

  Effect on the bundled 7-day GPS G11 case: **6.28 s &rarr; 0.68 s**,
  with the residual against IGS final orbits unchanged at 581 m and a
  trajectory difference against the exact evaluation of 0.023 mm.
  `spody_iau2006_xys` is unchanged and remains the exact path for
  validating the series itself. Moon-centred propagation is unaffected
  &mdash; it uses the lunar libration angles.

- **`force_model.harmonics_degree = 0` switches the gravity field
  off.** The engine could always run without one, but the input schema
  could not say so: `harmonics_file` was mandatory and the degree was
  clamped to `[2, 2200]`. Degree `0` now means a point-mass central
  body, and `harmonics_file` becomes optional because nothing reads it.

  Combined with `third_bodies`, this gives a pure ephemeris-driven
  restricted N-body problem &mdash; the two-body baseline you want when
  isolating what the gravity field actually contributes, or when
  reproducing a restricted three-body setup against real planetary
  ephemerides rather than the idealised `cr3bp` dynamics model.

  Degree `1` remains rejected: it would only shift the origin to the
  centre of mass, which the central-body convention already assumes.
  The GUI validator and tooltip follow the same rule.

- **Every third body now casts a shadow, not just the central one.**
  The SRP eclipse used to be computed against a single occulting body,
  which the application always set to the central body. An object in
  lunar orbit therefore never saw the **Earth occult the Sun** &mdash;
  a first-order term in cislunar space, not a refinement &mdash; and an
  Earth orbiter never felt a solar eclipse. The occulter list is now
  the central body plus every third body except the Sun, built once at
  setup: whatever you chose to model also casts a shadow, so there is
  no new TOML key and no hidden heuristic.

  When two bodies cover the Sun at the same time their shadows on the
  solar disc may overlap, so the hidden area is their **union**, not
  the sum: the engine subtracts the overlap pair by pair
  (inclusion&ndash;exclusion). Terms needing three bodies over the same
  piece of the Sun are dropped and the result is clamped into the
  bracket `1 - sum(g_i) <= lit <= min_i (1 - g_i)`, which holds
  whatever those terms would have been.

  Measured on a lunar orbit through the total lunar eclipse of
  2025-03-14 (A/m = 0.02 m&sup2;/kg, 12 h arc): the Earth occults the
  Sun from 04:37 to 09:34 UTC, 167 of 721 samples change &mdash; up to
  **full** occultation where the old model reported full sunlight
  &mdash; for an accumulated &Delta;v of 9.2e-4 m/s, about 17 m of
  position over the arc. On the 133 samples where the Moon's limb and
  the Earth cut the solar disc at once, adding the two shadows without
  the overlap correction would have been wrong by up to 0.18 of the
  disc.

  Runs with a single occulter are **unchanged bit for bit** (verified
  against the previous implementation over 2.65M configurations
  covering all four Montenbruck &amp; Gill branches); the eclipse
  *event* stays deliberately per-occulter, so "eclipsed by the Moon"
  and "eclipsed by the Earth" remain separate events with their own
  thresholds and disagree with the force during a double eclipse.

- **Re-run "Survivors" preset now means "did not impact".** It
  previously selected only cases with *zero* events, so a case that
  logged altitude crossings or eclipses but never crashed was
  excluded from both Survivors and Crashed. Survivors is now the
  exact complement of Crashed (IMPACT).

- **Engine module split: tabulated-data primitives consolidated in
  `spody_interp`.** `spody_bracket_index` and `spody_interp_linear`
  moved out of `spody_math` (verbatim, no behaviour change), so all
  interpolation — bracketing lookup, linear nodes, cubic Hermite
  dense output, and the future SPK Type 9/13 interpolants — lives
  in one module; `spody_math` stays algebra/geometry. Only affects
  code including the engine headers directly.

- **From CR3BP... converter uses exact ephemeris rates.** The
  pulsating-frame transform in the `[initial_state]` converter dialog
  derived the primary-primary relative velocity from a &plusmn;60 s
  central difference of ephemeris positions; it now queries
  `spopy.Ephemeris.state()` directly (~5 &micro;m/s correction on the
  Earth&ndash;Moon rate, which feeds l&#775;, the frame axes and the
  angular-rate term of the converted velocity).

### Fixed

- **Batch offsets are now applied in ICRF, whatever frame the initial
  state was written in.** A batch case used to be applied to
  `position_km` / `velocity_kms` and only *then* rotated into the
  integrator's frame (`spody_apply_batch_case`, then
  `spody_build_worker`), so each per-row offset was consumed in
  whatever basis `[initial_state].frame` named &mdash; while the GUI's
  RIC / LVLH pipeline produces offsets in ICRF. The two only agreed
  when the frame was `central_inertial`. With a `central_body_fixed`
  or `orbit_plane` initial state every case in the sweep was silently
  displaced: for a lunar `orbit_plane` state, by *more than the offset
  itself* (1.47 km of error on a 1 km offset), with no diagnostic.

  `spody batch` now calls the new `spody_resolve_initial_state_icrf`
  once, before the case loop: it collapses `[initial_state]` to the
  single representation the propagator consumes &mdash; a
  central-inertial cartesian pair &mdash; so every case adds its
  offsets to a base that is already in a known frame. Keplerian input
  in any frame works too; previously the GUI refused it outright,
  since a Keplerian block has no cartesian keys for the offsets to
  land on.

  The fix is engine-side on purpose: the TOML keeps the frame the user
  wrote, and any front end (or a hand-written TOML run from the
  terminal) gets the corrected behaviour without having to know the
  ordering rule. `spody propagate` is bit-identical &mdash; it always
  rotated after the state was final &mdash; and so is a batch whose
  initial state was already `central_inertial`.

  GUI: the reference orbit that defines the RIC / LVLH axes is now
  taken from the form's canonical cartesian-inertial state instead of
  the raw `[initial_state]` keys, so the rotation basis is built in
  ICRF no matter which `(kind, frame)` the elements were typed in.

- **The rotated cases CSV can no longer go stale.** `<stem>_wrt_icrf
  .csv` was written at Generate only. The source CSV is an external
  file, so editing it left the form unmodified &mdash; Run then skipped
  the save-and-rotate step and launched against the previous rotation,
  with no diagnostic and silently wrong rows. (Pressing *Re-read
  columns* did not help: it runs with the form's loading guard up, so
  it does not mark the form dirty either.)

  Run now rebuilds the rotated CSV before every launch, after the save
  prompt, so it is always derived from the numbers about to be
  propagated. It is unconditional rather than "only when Generate did
  not just run": keeping the guarantee in one place is worth one small
  CSV write per launch. The one case that is skipped is answering
  *Discard* at the unsaved-changes prompt &mdash; the run then uses the
  TOML on disk, so rotating with the form's unsaved reference orbit
  would desync the CSV from what is actually propagating. A missing
  source CSV aborts the launch with a message instead of running stale
  rows.

- **Polar motion: the sign of `x_p` was inverted.** The Earth
  body-fixed rotation built its polar-motion matrix as
  `R3(-s') . R2(+x_p) . R1(-y_p)`, but both pole coordinates enter
  negated. The pole was therefore tilted by exactly `2*x_p` &mdash;
  around 200 mas for a typical `x_p` of 0.1 arcsec.

  What that was worth: about **6 m on the Earth's surface**, so
  anything expressed in the body-fixed frame (impact latitude and
  longitude, ground tracks, altitude crossings) carried that offset;
  and about **0.2 m of in-track orbit error over a week** at GNSS
  altitude. Moon-centred propagation is unaffected &mdash; it uses the
  lunar libration angles, not this chain.

  The routine carried a comment stating it had been verified
  bit-perfect against `erfa.pom00`, SOFA's reference implementation.
  It had been &mdash; against `pom00(-x_p, y_p, s')`. The check had
  been handed an already-negated `x_p`, so it confirmed the error
  instead of catching it, and the unit test never compared against
  SOFA at all, so it passed either way.

  The fix was found by propagating the same case through Orekit, Tudat
  and GMAT with every input harmonised: all three agreed with each
  other to within 4 cm and disagreed with SpOdy by 0.2 m, which pointed
  straight at the body-fixed rotation. The rotation now matches
  `erfa.pom00` to 0.000 mas across a spread of pole positions, and the
  residual spread between the four propagators is 0.02&ndash;0.04 m
  &mdash; SpOdy inside the group rather than outside it.

  Published validation figures are unchanged at their quoted precision
  (GPS G11 against IGS final orbits: 46 m at one day, 581 m at seven).

- **Re-run tab labelled altitude crossings as `kind=2`.** The
  "last event" column mapped only IMPACT and ECLIPSE, so an
  `ALT_CROSSING` (added later) fell through to the raw enum int. It
  now reads `ALT_CROSSING`, matching the Analysis events table.

- **&le;1 ULP Earth-position divergence in spopy.** The Earth branch
  of the EMB&harr;Earth/Moon split in `spopy.ephemeris` divided by
  `1+EMRAT` where spody-core multiplies by the rounded reciprocal;
  the operation order now matches the C engine exactly (sub-mm
  effect, but the bit-identity sweep demands zero-ULP).

## v0.3.1-beta &mdash; 2026-07-14

### Added

- **From CR3BP... state converter in the Run form.** A button next
  to the `[initial_state]` frame combo (high-fidelity only) opens a
  popup that converts a CR3BP synodic-rotating state &mdash; the JPL
  periodic-orbit catalog convention; dimensional or nondimensional
  with its characteristic length L, centered on the barycenter or
  either primary of a curated pair &mdash; into the central-body
  ICRF cartesian state at `et_start_s`, and inserts it into the form
  (frame/kind snap to `central_inertial`/`cartesian`, swap cache
  re-seeded). The mapping is the instantaneous pulsating-frame
  transform on the form's `[ephemeris]` file: actual primary
  separation, axes and angular rate (plus radial pulsation) at the
  epoch, so both primaries land exactly on their DE440 states.
  Pure in-process spopy math &mdash; no engine call; the dialog
  keeps its fields across reopens so testing several points along
  one catalog orbit is paste &rarr; Convert &rarr; Insert. Manual
  ch. 5 (dialog) + ch. 10 (pulsating frame convention).

- **spoviz in-scene playback widgets + API reference.**
  `spoviz.widgets` adds an opt-in, pure-VTK UI layer for standalone
  viewers (no Qt in the process): `PlaybackBar` (play/pause, speed
  cycling, click-to-jump timeline slider, epoch readout through a
  caller-supplied formatter) and `OptionsPanel` (menu button
  dropping down declarative checkbox toggles). Button icons are
  rendered at runtime with numpy — no font glyphs, no image assets.
  The spody GUI keeps its Qt animation bar and Scene-options dialog
  and never instantiates these. `python/spoviz/README.md` documents
  the full library API (Scene3D, decoration, bodies, textures,
  widgets, Qt host) with four end-to-end examples.

- **Events timeline (density) plot.** A companion to the marker
  *Events timeline* for large files: the same y-rows (IMPACT, ECLIPSE,
  one per crossed altitude) rendered as a time-binned count heatmap
  (`np.histogram` per row) instead of individual markers. The marker
  timeline is unchanged &mdash; on a million-event file its dense smear
  still reads as an at-a-glance pattern; the density view stays fast
  and legible where the scatter turns solid.

### Changed

- **The 3D engine is now `spoviz`, an in-repo visualization
  library.** `python/spoviz/` owns the whole time-dynamic 3D stack,
  Cesium-style: `Scene3D` (pure VTK + numpy scene engine &mdash; layered
  multi-frustum renderers, textured bodies, animated trajectories /
  frame triads / direction arrows, day/night sun light, star-map
  skybox, picking, camera), `spoviz.decoration` (ephemeris-driven
  third bodies, sun illumination and animated body-fixed frame,
  taking explicit callables/tables instead of GUI context),
  `spoviz.bodies` (NAIF/colour/sizing catalog) and `spoviz.textures`
  (equirectangular meridian-roll + ICRF skybox fixups). PySide6
  appears in exactly one module (`spoviz.qt.SceneWidget`), so the
  scene engine renders on an offscreen `vtkRenderWindow` with no Qt
  in the process &mdash; the enabler for scripted/notebook renders and a
  future bulk PNG export. The GUI is unchanged:
  `spody_gui/vtk_canvas.py` is now a compatibility shim (`VtkCanvas`
  subclasses `SceneWidget`) and `analysis/scene3d.py` keeps its
  historical signatures as glue that resolves run folders, texture
  assets and `spody_const.h` values before delegating to the
  library.
- **Altitude-band analysis is vectorised and cached.** The per-band
  occupancy reconstruction (Info tab, the four band plots, the CSV
  exports) no longer loops over the crossing records in Python: one
  `lexsort` groups every crossing by (object, time) and band
  membership / entries / dwell / population come from `np.diff` /
  `np.bincount` / `cumsum`. Results are bit-identical to the previous
  implementation; it runs ~6x faster (a 2-million-event file drops from
  ~6.2 s to ~1.1 s) and the only remaining loop is over the handful of
  bands. A content-keyed cache shared by the Info tab, the plots and
  the exports computes one reconstruction per loaded file instead of
  re-running it on every Info-tab switch / plot click (subsequent
  touches are effectively free), so large events files no longer freeze
  the Analysis tab.
- **Every events plot picks a readable time unit** (`s` / `min` / `h` /
  `days`) from the plotted span, so days-long batch runs stop labelling
  their axes with raw six-digit second counts.

### Fixed

- **License metadata in `python/pyproject.toml`** wrongly declared
  MIT; it now says Apache-2.0, matching the repository `LICENSE` and
  the per-file headers. Metadata-only &mdash; no code change.

## v0.3.0-beta &mdash; 2026-07-07

### Added

- **Altitude-band occupancy analysis (Analysis tab).** The
  `[[events.altitude_crossing]]` thresholds are now read as ordered
  altitude bands (0 < h_a < h_b < ...) and the Info tab reports, per
  band, the entries, time in band, per-visit duration and &mdash; in
  batch &mdash; population min/avg/max and objects visiting,
  reconstructed from the crossing records alone (direction from the
  radial velocity at each trigger; the per-object window truncates at
  impact or a stop-class crossing). Four dedicated plots join the
  events tree under an **Altitude bands** folder: *Time per band*
  (bars), *Band occupancy timeline* (single-object Gantt), *Band
  population over time* (batch stacked step-area of how many objects
  sit in each band) and *Per-case time in band* (batch heatmap). The
  **Event timeline** plot gains one row per crossed altitude (labelled
  with the altitude instead of the raw enum), ascending/descending
  split by marker. `spody_io` exposes `EVENT_KIND_ALT_CROSSING` and the
  events table labels the kind (previously shown as the raw `2`).

- **Reorganised CSV export (Plot options).** The single *Export CSV*
  button becomes an **Export CSV box**: a radio list of export types
  plus one *Export* button acting on the selected one. Each type greys
  out by data availability, so the user sees which exports exist and
  why one is unavailable. Three types today: **Plot lines (as drawn)**
  (every `Line2D` on the figure, as before), **Altitude bands (per
  batch element)** (one row per case, ascending, a `time / entries`
  pair per band &mdash; entries count crossings *into* a band only,
  never exits) and **Impact points (lat/lon + time of flight)** (one
  row per IMPACT: case id, body-fixed latitude / longitude and time of
  flight; enabled when the file has an impact on a body with a
  body-fixed frame).

- **Unit combo on `output.interval_s`.** The fixed-mode sampling
  interval in the `[output]` form now carries the same
  `s | min | h | days` unit combo as `simulation.duration_s`, so a
  daily or weekly ephemeris cadence no longer has to be typed as a raw
  second count. The TOML still stores SI seconds; the combo only
  changes the displayed / typed unit (auto-picked on load), so the
  engine and all readers are unchanged.

- **Density calibration in the GUI + bundled ISS bench.** The
  `[force_model]` form gains the `density_scale` /
  `density_scale_file` rows (Earth-only, dropped from the emitted
  TOML when drag is off) and a **Calibrate...** button next to the
  file row: a minimal dialog (reference `.bin` + fit window in
  hours) launches `spody calibrate` through the shared runner, the
  button flips to a disabled *Calibrating...*, the per-window
  report streams live into the Run-tab console (Stop works), and on
  success the emitted `k_nodes.csv` path is auto-filled into the
  form (clearing the constant key to honour the XOR). New bundled
  example `examples/iss_drag_calibration/`: the NASA/JSC ISS OEM of
  2024-07-03 (bundled &mdash; historical OEMs are not
  re-downloadable) with its converted 15-day reference and a
  ready-to-run TOML using the OEM's own mass / drag area / Cd;
  the full 15-day calibration fits 15 nodes (k sliding 0.79
  &rarr; 0.52 across the JSC forecast horizon, in-track rms
  2.5&ndash;3 km &rarr; 8&ndash;40 m per window) in ~3 minutes.

- **`spody calibrate` subcommand.** Fits the time-varying drag
  density-scale `k(t)` against a full-state reference trajectory,
  engine-side: the reference span is cut into sliding windows
  (`--window <hours>`, default 24), each window re-anchors the
  initial state on the reference and propagates a drag-off/drag-on
  arc pair, both are resampled onto the reference epochs (cubic
  Hermite) and the in-track residuals give the closed-form
  least-squares `k` per window. Emits `k_nodes.csv` in exactly the
  `density_scale_file` format plus a per-window report (k, 1-sigma,
  raw vs post-fit in-track rms) and a pooled constant-`k`
  equivalent. Degenerate windows (drag signal < 1 mm rms, or a
  non-positive fitted `k` from a manoeuvre) are skipped with a
  warning. Closed-loop check on a 3-day ISS arc vs the NASA/JSC
  OEM: in-track rms 8.35 km (`k = 1`) &rarr; 0.46 km with the
  fitted 3-node table. Manual chapter 12 documents the command,
  chapter 11 the method.

- **`spody convert oem`.** CCSDS OEM text (e.g. the NASA/JSC public
  ISS ephemerides) &rarr; `SPDYOUT_` full-state reference binary.
  Accepts `REF_FRAME` ICRF/EME2000/J2000 (SPICE convention: no
  rotation, no EOP needed) and `TIME_SYSTEM` UTC/TDB; skips
  comments and covariance blocks; multi-file concatenation with
  first-file-wins overlap deduplication. Epochs are built from the
  midnight JD so the text field's full resolution survives (a
  full-magnitude JD would quantise at ~40 &micro;s &asymp; 30 cm
  along a LEO track). Cross-checked bit-for-bit (states) and to
  0.0 s (time axis) against an independent Python parse of the ISS
  files.

- **Density calibration factor for drag** (`force_model.density_scale`
  / `density_scale_file`). The drag force can now apply a
  multiplicative correction to the NRLMSISE-00 density: a constant
  factor (`density_scale = 1.15`, batch-targetable) or a
  time-varying piecewise-linear node table (`density_scale_file`,
  plain-text `mjd,k` rows, clamped outside the node span with a
  console warning on partial run-window coverage). Rationale and
  numbers in the manual's *Drag validation and ballistic
  calibration* section (chapter 11): empirical thermosphere models
  run 20&ndash;40% hot at 400&ndash;500 km around solar maximum, and
  the calibrated factor belongs in a dedicated key rather than in a
  misdeclared `Cd`. Both keys are drag-only and mutually exclusive;
  the default (1.0 / absent) is bit-identical to previous behaviour.
  Engine side: `MappedDensityScale` loader/evaluator in
  spody-core's atmosphere module plus generic `spody_bracket_index`
  / `spody_interp_linear` primitives in `spody_math`.

- **Altitude-crossing events.** New
  `[[events.altitude_crossing]]` array-of-tables registers any
  number of altitude triggers, each measured against the central
  body or any third body (HF) / one of the two primaries (CR3BP).
  Fires on **every sign change** of `|r_sat - r_body| -
  body_radius - altitude_km`, so the same band logs both the
  ascending and the descending crossing of one orbit. Per-event
  refinement is on by default (Brent + dense output,
  sub-microsecond localisation inside the accepted step) and can
  be opted out with `refined = false` for catalog-style runs with
  many bands. Action is `log` by default and accepts `stop` /
  `log_and_stop`. Direction is recoverable post-hoc from the
  radial velocity at trigger. The form gains a collapsible
  `Enable altitude crossings` panel under `[events]` (parallel
  to the existing eclipse toggle) with a body / altitude /
  action / refined table and Add / Remove buttons; body combos
  auto-track the model's valid bodies.

- **Sun illumination in the 3D scene (day/night terminator).** New
  Scene-options checkbox (on by default, HF scenes only): the body
  spheres &mdash; central body and textured third-body markers
  &mdash; are lit by a directional light aimed from the Sun's true
  direction (spopy ephemeris, sampled on the trajectory time grid
  and re-aimed on every animation tick) instead of the camera
  headlight. The night side stays barely visible (low ambient, hard
  day/night contrast), a thin orange ring on the central body marks
  the terminator explicitly, the Moon marker shows its actual phase
  in Earth-centred scenes, and the terminator sweeps the rotating
  surface during playback.
  Trajectories, arrows, triads, marker pucks and the Sun's own
  marker keep their flat emissive colours. Hidden for CR3BP scenes
  (no epoch in the synodic frame). Also fixes a latent import bug
  from the July analysis-package split (`from . import assets,
  paths` in scene3d resolving inside the subpackage) that broke any
  HF 3D scene with third-body markers enabled.

- **NRLMSISE-00 atmosphere model in the engine (native port).**
  spody-core gains `spody_nrlmsise00.{h,c}`: a double-precision,
  fully re-entrant C translation of the official NRL Fortran
  distribution (Picone et al. 2002, a public-domain U.S. Government
  work) &mdash; `gtd7` plus the `gtd7d` "effective total mass
  density for drag" variant, daily-Ap and 3-hour-Ap-history modes,
  coefficient tables generated verbatim from the original `BLOCK
  DATA`. Validated against the reference test driver bundled with
  the NRL distribution: all 17 published cases match to the printed
  7 significant digits (max relative deviation 4.5e-7),
  plus a 20,000-case random sweep against an independent evaluation
  of the same Fortran with no deviation above single-precision
  noise.

- **Atmospheric drag (Earth).** New `force_model.drag` toggle
  (optional, default `false` &mdash; existing TOMLs are untouched)
  integrates cannonball drag with NRLMSISE-00 density: geodetic
  WGS-84 sub-satellite point, observed previous-day F10.7 + 81-day
  centered average + the 7-element 3-hour Ap history (storm-time
  mode) from a CelesTrak `SW-All.csv` given via the new
  `force_model.space_weather_file` key, air co-rotation in the
  relative velocity. Ballistic input via the new
  `[spacecraft.drag]` sub-block (`area_m2` XOR `am_drag`, plus
  `Cd`) or the `debris.am_drag`/`debris.Cd` pair; all four are
  batch override targets, as is the toggle. The engine refuses a
  run whose window falls outside the space-weather table (the Ap
  history needs 3 days of lead-in) and points at the CelesTrak
  update URL. The form gains the matching Earth-only rows, the
  SRP-style drag sub-blocks and the batch targets. Registry-driven
  under the hood: a future Mars atmosphere is one registry row,
  not a rewrite. Verified end-to-end on a 2-day ISS arc against
  the NASA/JSC public OEM (radial/cross residuals at tens of
  meters; the in-track drag signal has the right sign and
  magnitude, with the expected offset from JSC's forecast-based
  solar activity vs the observed July 2026 F10.7 spike + ap 76
  storm), and the density the engine applies matches an
  independent pymsis reconstruction to 1e-5 across the arc.
  GPS-G11 7-day regression (drag off) bit-identical.
  Setup-wizard integration: `SW-All.csv` is a new wizard card
  (*Space weather* group, shows the last-observed date after
  download) and joins `finals2000A.all` in the startup
  freshness probe &mdash; CelesTrak regenerates the table daily,
  so the probe offers a one-click refresh whenever the server
  copy is newer.

- **Manual: drag validation and ballistic calibration**
  (chapter 11). New section documenting how to validate a
  drag-enabled propagation against public orbit products
  (NASA/JSC ISS ephemeris pairs, ESA Swarm `SP3ACOM` POD +
  `DNSAPOD` density): the density/ballistic-coefficient
  degeneracy, the single-scale least-squares calibration with
  calibration/hold-out split, measured numbers (NRLMSISE-00
  median +38% vs POD-derived density at 470&ndash;500 km around
  the 2024 solar maximum; ~200 m/day in-track with a calibrated
  ballistic factor against cm-level truth), the pitfalls
  (forecast references, manoeuvres inside the arc), and the SRP
  analogue of the same calibration logic.

### Changed

- **Engine ET&harr;UTC chain now includes TDB&minus;TT (SPICE
  `deltet`) &mdash; deliberate physics change.** Previously the
  engine treated ET&nbsp;&asymp;&nbsp;TT on both directions of the
  conversion (self-consistently, so validation residuals cancelled),
  which mislabeled every ET by up to &plusmn;1.657&nbsp;ms against
  true TDB &mdash; visible as a &plusmn;25&nbsp;mas ERA offset
  (~3&nbsp;m at GPS radius, Earth-fixed) versus the GUI conversion
  and SPICE. `spody_et_to_mjd_utc` now subtracts the `deltet`
  periodic term (new `spody_tdb_minus_tt`, `DELTET_*` constants from
  the NAIF LSK in `spody_const.h`) before the leap chain, and the
  GNSS converters (`convert gps/glonass/sp3`) add it in the TT&rarr;
  TDB direction, so emitted ET timestamps are true TDB
  (+0.479&nbsp;ms at the 2024 GPS validation epoch). Effects:
  converted ICRF states are unchanged (the relabel cancels in the
  rotation), the 7-day GPS-G11 propagation moves &lt;0.2&nbsp;mm,
  and the day-1 / 7-day SP3 residuals are unchanged (45.97&nbsp;m /
  581.06&nbsp;m RMS); ET values in outputs and `et_start_s` written
  by the converters shift by the deltet term, breaking bit-compat
  with pre-change artifacts by design. Validated by a zero-ULP
  C&harr;Python sweep over 20&nbsp;000 epochs (1972&ndash;2035)
  against the SPICE-validated Python twin.
- **`spody_gui.time_conv` becomes `spopy.time`.** The UTC&harr;ET
  datetime/ISO helpers move into `spopy` next to the engine-twin
  chain (leap table &mdash; moved from `spopy.eop` &mdash;, `deltet`,
  ET&rarr;UTC MJD), making `spopy/time.py` the single Python home of
  time conversions, in lockstep with `spody_time.c`. GUI imports
  updated; no behavior change on the form fields beyond the engine
  alignment above.
- **Maintainability refactor (engine + GUI), behavior-preserving.**
  spody-core grows `spody_time.{h,c}` as the single home of the
  calendar/time-scale helpers (Meeus Gregorian&rarr;JD, the
  leap-second chain, ET&rarr;UTC MJD) that were previously
  copy-pasted across the GNSS converters and the EOP/atmosphere
  readers; `spody_const.h` is cleaned up (single J2000 name,
  `JD_MJD_EPOCH`, centralized GPS week constants). GLONASS TOCs and
  the ERA UT1 bridge now use the exact leap chain at any post-1972
  epoch instead of the fixed post-2017 offset (bit-identical for
  post-2017 data). On the Python side `spody_gui/constants.py`
  becomes the single reading point of `spody_const.h` &mdash; parsed
  in dev checkouts *and* in PyInstaller bundles (the header now
  ships inside the bundle) &mdash; and the Python leap table lives
  only in `spopy.eop.LEAP_TABLE_MJD`. The two GUI monoliths are
  split into packages with stable extension points:
  `spody_gui/analysis/` (PlotSpec registry &mdash; a new view is one
  function + one spec entry) and `spody_gui/form/` (declarative
  catalog + one builder per TOML section, composed as mixins).
  Verified by an identical assembled plot registry, a lossless
  form round-trip, and a byte-identical 7-day Earth propagation
  against the pre-refactor engine.
- **New developer guide.** `docs/developer-guide.md` documents the
  system map, build recipes, coding conventions (naming, constants,
  license headers) and step-by-step extension recipes (new TOML
  section, analysis view, event kind, central body, force model).

- **Lossless [initial_state] swaps.** The form's cart&harr;kep
  and ICRF&harr;BF swaps used to chain spopy conversions on
  every click; after a handful of back-and-forth flips the
  displayed numbers drifted at the ULP / 1e-12 level. A new
  four-representation cache (one entry per `(kind, frame)`
  combo, populated from the visible block on every
  `editingFinished`) makes toggles a plain lookup: zero
  in-loop conversions, bit-for-bit round-trips across repeated
  flips. The cache invalidates wholesale when something the
  conversion depends on changes (et_start_s, central_body,
  dynamics_model, anomaly_type, reference_body, ephemeris.file).
- `[events]` no longer requires `eclipse_threshold` when
  present; the section now hosts the
  `[[events.altitude_crossing]]` array alongside eclipse, and
  either feature can be enabled independently.

### Fixed

- **Partial DE440 conversions (wizard "modern era" profile) crashed
  the engine at load.** The `.spody` loader kept the memory-mapped
  header (read-only pages) and, on detecting a subset file &mdash;
  header epochs written from `header.440`'s full span while the
  records cover only the converted chunks &mdash; patched the epochs
  in place: an access violation right after the `!It is a subset!`
  console lines. The header is now always a private heap copy,
  reconciled against the records (one informative line instead of
  the alarming block), and the converter itself refreshes the
  on-disk header epochs after writing, so newly converted subsets
  are born self-consistent. `spopy.Ephemeris` applies the same
  reconciliation. Verified: a modern-era-only run is bit-identical
  to the same run against the full DE440.
- **Re-run tab could not open modern run folders.** It looked for
  the aggregated events file under its legacy name
  (`<batch>_events.bin`) while post-run-folder-refactor runs
  timestamp-prefix every file (`<ts>_<batch>_events.bin`). Both
  names are accepted now, like the snapshot lookup already did.
- **A WIP-launched run now reloads the per-run snapshot.** After a
  successful run from a `.wip.toml` draft the form used to reload
  the origin file; it now loads the `<ts>_input.toml` snapshot the
  engine copied into the run folder (the only surviving record of
  what actually ran &mdash; the draft is deleted). Non-WIP runs keep
  the current behaviour (form stays on the source TOML).
- Stray Italian words in user-facing messages ("re-run selettivo"
  in the Re-run tab warnings, "Errore file ..." in the converter's
  perror output) translated to English.

## v0.2.0-beta &mdash; 2026-06-25

Headline: **CR3BP joins high-fidelity as a selectable dynamics
model**, and the GUI grows three orthogonal usability slices on
top of that &mdash; Keplerian initial-state input, full run-folder
hygiene (timestamp-prefixed files + WIP-TOML protection), and a
third **Info** tab in the Analysis pane that summarises any loaded
binary together with the run snapshot. Other notable additions:
the engine grows a `central_body_fixed` initial-state frame so
the user can type IC directly in ITRS / PA; the Analysis tab gets
a Plot-options frame selector that re-projects state-vector and
Keplerian-angle plots into the central body's body-fixed basis;
a UTC overlay on the 3D scene tracks the playback epoch; a busy
cursor + status message smooth over long renders; third-body
markers now spin with their own body-fixed frame; an `Export CSV`
action lands on every 2D plot; and an optional ICRF-aligned star-
map background ships for the 3D scenes. The spopy package gains
`kepler` + `cr3bp` mirrors of the engine helpers.

### Added

- **CR3BP dynamics model.** `simulation.dynamics_model = "cr3bp"`
  switches the propagator to the synodic-rotating-frame
  Circular Restricted 3-Body Problem. A new `[cr3bp]` block selects
  the primary pair (today: `primary_1 = "Earth"`, `primary_2 = "Moon"`),
  the integrator uses dimensional km / km/s, and impact events are
  auto-wired on both primaries with their standard radii.
  Validated against scipy DOP853 on an L1 Lyapunov: one-period
  closure 30 microns / 1.6e-10 km/s, sample-by-sample agreement
  21 microns over the orbit. The new frame `synodic_rotating`
  is mutually exclusive with `central_inertial` per dynamics
  model.
- **CR3BP Analysis support.** The plot tree filters per
  `dynamics_model`: HF-only views (impact lat/lon equirect /
  Mollweide / heatmap / 3D-on-body, accel breakdown, eclipse)
  are hidden in CR3BP; a new **Jacobi constant** plot under
  the *CR3BP* category surfaces the integrator's conservation
  diagnostic (5e-9 relative drift at the RKDP45 1e-13 floor).
  Osculating orbital elements stay available with a primary
  selector in the Scene options dialog: the synodic state is
  shifted to one primary's frame and `omega x r_rel` is added to
  the velocity so a, e, i, raan, aop, nu are computed in the
  instantaneous inertial frame anchored on that primary.
- **CR3BP 3D scene.** The synodic-frame view renders the two
  primaries as fixed spheres at the cached barycenter-offset
  positions, plus the spacecraft trajectory; the Scene options
  dialog hides HF-only sections (third bodies, body-fixed triad,
  scene-frame switch) for CR3BP runs.
- **Timestamp-prefixed run-folder files.** Every file the engine
  writes inside `output/<ts>/` now carries that folder's timestamp
  as a prefix: snapshots become `<ts>_input.toml`, trajectories
  `<ts>_<scenario>_state.bin`, etc. Editors and re-load workflows
  cannot conflate a snapshot with the sibling source TOML up the
  tree.
- **Auto-create `output_dir` on first run.** The engine mkdir's
  the parent `output_dir` (single level) before the timestamped
  child &mdash; fresh checkouts no longer need a manual
  `mkdir output/` before the first propagation lands.
- **Unified load/save UX.** A always-visible top bar above the
  tabs hosts the shared **Working dir** field + **Browse&hellip;**
  button; both the Run tab's *.toml combo and the Analysis tab's
  bin tree consume that one path. Inside the Run tab a dedicated
  row above the form widget hosts the TOML combo (recursively
  scanned from the working dir, *output* included so snapshots
  appear) plus **Load TOML&hellip; / Save / Save As&hellip;** buttons.
  The combo entries display compactly as `<parent>/<file>` with
  the full relative path one hover away via tooltip; the working
  directory auto-adopts the closest ancestor with both `output/`
  and a TOML when a file is opened from outside the current scope
  (so a deep snapshot pulls up the scenario folder, not the run
  subdir).
- **WIP draft TOML.** Saving a TOML whose folder already contains
  `.bin` output (a snapshot, or a source TOML whose runs landed
  beside it) diverts to a sibling `<stem>.wip.toml` sidecar &mdash;
  the file every existing run depends on is preserved. A one-time
  popup announces the divert; subsequent saves to the same WIP
  are silent. WIPs are tagged `(draft)` in the TOML combo.
  Successful runs launched from a WIP unlink the draft (its
  content has just been snapshotted into the new run folder)
  and auto-load the "starting file" the WIP was derived from.
- **Keplerian initial state.** `[initial_state]` accepts an
  optional `kind = "keplerian"` switch that takes the six
  classical orbital elements (`semi_major_axis_km`, `eccentricity`,
  `inclination_deg`, `raan_deg`, `arg_periapsis_deg`, `anomaly_deg`
  with `anomaly_type = "true" | "mean"`) plus a `reference_body`
  selector. HF runs default `reference_body = "central"`; CR3BP
  runs require `"primary_1"` or `"primary_2"` and the engine
  chains the synodic-frame transformation so the Keplerian state
  around one primary lands in the integrator's synodic frame.
  Cartesian (`kind = "cartesian"`, the default) parses unchanged.
  The GUI form swaps blocks live with automatic conversion in
  either direction via the new `spopy.kepler` /  `spopy.cr3bp`
  modules, so flipping the selector keeps the user's input.
- **Plot options dialog + Export CSV.** A `Plot options&hellip;`
  button rides on the matplotlib toolbar row in the Analysis tab.
  Today it hosts a single Export CSV action that dumps every
  `Line2D` on the active figure (single, overlay, tile modes
  supported) as a `.csv` with one section per subplot; wait
  cursor + status line during the write, auto-close on success.
- **3D starfield background.** A `Show starfield` toggle in the
  Scene-options dialog replaces the dark background with an
  equirectangular star map wrapped via `vtkSkybox.Sphere`. The
  asset (Solar System Scope Milky Way 8K, CC BY 4.0) ships
  through the Setup wizard alongside the Moon / Earth textures
  and is re-projected on first use so the catalogue lines up with
  the ICRF axes (pole = +Z, RA=0 = +X) &mdash; the wizard image is
  in galactic coordinates, so the conversion chains a standard
  ICRF&rarr;galactic rotation (Liu et al. 2011) before sampling.
  The rotated copy is cached on disk; the toggle state is
  persisted in QSettings.
- **3D camera-pose preservation.** Re-renders of the SAME file
  (Scene-options toggle, animation refresh) keep the user's
  pan / zoom; only a switch to a different file triggers the
  ResetCamera auto-fit.
- **Analysis Info tab.** A third tab alongside *Plot* and *Table*
  in the Analysis right pane shows a per-kind key/value summary
  of the loaded binary: run-context block sourced from the
  snapshot TOML (central body, dynamics model, CR3BP primaries +
  mass ratio, ET start, planned duration, ephemeris, cases CSV)
  plus a kind-specific block. Trajectory files surface t-range /
  span / &Delta;t stats, |r| and |v| ranges, initial and final
  state, and osculating Kepler elements at t0 / tf (HF only).
  Acceleration files surface |a_total| min/max/mean/RMS, per-
  force RMS (2-body / harmonics / 3rd-body / SRP / drag), and
  integrated time in shadow. Events files surface IMPACT and
  ECLIPSE counts, impact timing min/mean/median/max in seconds
  with auto-scaled (min/h/d) labels, complete-eclipse pairing
  with min/avg/max duration, and for batch logs also the per-
  case stats (cases impacted, total cases from the CSV,
  survivors, impact rate). When the active plot is one of the
  *Diff (pick 2 files)* specs the tab appends |&Delta;r| / |&Delta;v|
  max/mean/RMS/final, linear |&Delta;r| growth in km/day, and the
  RIC-frame |&Delta;| breakdown (max + RMS) in A's frame.
- **`central_body_fixed` initial-state frame.**
  `[initial_state].frame = "central_body_fixed"` lets the user
  type the IC (Cartesian or Keplerian-derived) in the central
  body's body-fixed basis at `et_start_s` (Earth ITRS, Moon PA).
  `sim_setup` re-uses the same `get_bf_rotation` callback the
  force model evaluates at every step to lift the IC into the
  integrator's `central_inertial` frame before the run begins;
  downstream sees a plain inertial state. The GUI form's frame
  combo gains the value when the central body has a registered
  orientation provider (CR3BP and unsupported bodies hide the
  option); flipping the combo does a live in-place rotation of
  the typed values via spopy so the displayed numbers track
  the new basis without losing data.
- **Analysis Plot-options frame selector.** Plot Options grows
  a Plot-frame radio (ICRF / body-fixed). State-vector plots
  (|r|, |v|, x/y/z, vx/vy/vz, XY/XZ/YZ projections) and
  Keplerian-angle plots (RAAN, AOP, &nu;, e-vs-&omega;) re-
  render in the selected basis on the fly; magnitudes
  (a, e, i, |r|, |v|) plot identically in both frames and the
  title suffix is the only visible change there. CR3BP runs
  and central bodies without an orientation provider fall back
  to ICRF.
- **Eccentricity vs argument of periapsis plot.** A phase-space
  view under *Orbital elements*: e on Y, &omega; on X. Useful
  for spotting drift patterns (J2 / 3rd-body) that the per-
  element curves smooth out across the run.
- **3D scene UTC overlay.** A `vtkTextActor` 2D anchored at the
  bottom-right of the 3D canvas shows the UTC corresponding to
  the current animation tick (`et_start + t_anim_s` converted
  via `spody_gui.time_conv.et_to_utc`). Updates on every slider
  / play tick and on right-tab switches; clears when the canvas
  leaves 3D or the run has no `et_start_s`.
- **3rd-body markers spin in 3D scenes.** When a third body has
  a registered orientation provider (Earth ITRS via
  `spopy.icrf_to_itrs`, Moon PA via DE440 libration angles),
  the textured sphere now rotates per-tick alongside its
  position so the surface features (continents / mares) track
  the body's actual attitude across the run. Same provider the
  central body uses; bodies without one (Sun, planets) keep
  the previous behaviour.
- **Busy-cursor + status message around slow renders.** A
  reusable `_busy(message)` context manager flips the cursor to
  the wait shape and writes a "Working: ..." note in the panel
  info label across file loads, single / diff / tile / overlay
  dispatches, and the per-body loop in `_add_third_bodies`
  (periodic `processEvents` keeps the message pump alive).
  Quick-win against Windows' "Not Responding" label.

### Changed

- **GUI run CWD.** Snapshots and WIP files live deep inside
  `output/<ts>/`. Running them now uses the scenario root as
  CWD (via the same project-root walk-up the working dir uses)
  so the TOML's `output_dir = "output"` resolves to the scenario
  folder's `output/` and not to ANOTHER nested
  `output/<new-ts>/` &mdash; the latter would have hit Windows'
  MAX_PATH within a handful of iterations.
- **Form button strip.** The **Load&hellip;** and **Generate**
  buttons are gone from the form's internal top row. Load is now
  the top bar's **Load TOML&hellip;** button; Generate's job is
  fully covered by the top bar's **Save / Save As** (write the
  TOML + refresh recents / working dir / analysis tree).
- **Analysis tab full-depth scan.** The Analysis file tree scans
  `.bin` files fully recursively under the working dir (was
  capped at 3 levels). Picking a working dir that hosts many
  scenarios (e.g. `examples/`) surfaces every bin under it; only
  build / VCS / venv noise is pruned (`__pycache__`, `.git`,
  `.venv`, `venv`, `build`, `dist`, `node_modules`).
- **Analysis local working-dir row removed.** The Analysis tab's
  own *Working dir* field + *Change&hellip;* button are gone; the
  shared top-bar field is the single source of truth. A small
  **Refresh** button stays next to the file tree for manual
  re-scans after dropping bins in by hand.

### Fixed

- **Sun arrow / third-body markers missing at first render.** The
  per-body filter treated an empty `scene_options.show_bodies`
  set as "hide every body", which was the dataclass default
  before the user opened the Scene-options dialog. The Analysis
  panel now seeds the set from the loaded snapshot's
  `force_model.third_bodies` before the first 3D dispatch.
- **Wrong body orientation on equirectangular planetary
  textures.** The W/2-column meridian roll that the lunar SVS
  TIFF already went through is now applied to every body
  texture (JPEG / PNG / TIFF). Bodies whose published texture
  places the prime meridian at the image centre (Solar System
  Scope Earth, ...) used to land 180&deg; off, which only
  became visible once the 3rd-body markers started spinning
  (the "lit Australia at 14 UTC" report). Cache filename is
  `<stem>_uv0.png`; the lunar `<stem>_pa.png` predecessor is
  ignored on first run.
- **Wizard star-map asset min size.** The Solar System Scope 8K
  Milky Way JPEG (~1.9 MB on disk) was flagged truncated
  against a wrong 4 MB floor; lowered to 1 MB so the real file
  passes and a half-finished download still trips.

## v0.1.3-beta &mdash; 2026-06-22

The Phase 2 release. Earth joins the Moon as a supported central
body end-to-end (engine + GUI + validation example + manual). Two
new converter sub-commands extend the validation workflow to GNSS
ground-truth comparisons (IGS SP3 precise orbits and RINEX-NAV
broadcast). Bundled `spody-core` library bumped to **1.2.0** to
reflect the API and binary-format changes (see *Changed* below).

### Added

- **Earth as a supported `central_body`.** `force_model
  .central_body = "Earth"` selects an Earth-centred propagation
  with IAU 2006/2000A_R06 + IERS EOP for the inertial-to-ITRS
  rotation (driven by `R_GCRS->ITRS = W * R3(+ERA) * Q`, evaluated
  at every harmonics step). The schema gains two Earth-only
  required fields, `force_model.eop_file` (path to
  `finals2000A.all`) and `force_model.iau2006_dir` (path to the
  directory containing `tab5.2{a,b,d}.txt`).
- **Wizard manages the Earth data set.** Four new asset cards:
  the EIGEN-6C4 `.gfc` Earth gravity-model file, the IERS EOP
  `finals2000A.all`, the IAU 2006 X/Y/s+XY/2 conventions tables,
  and the NASA Blue Marble texture. The `.gfc` is auto-converted
  to GRGM-style `eigen-6c4.tab` via `spody convert
  harmonics_icgem` the same way DE440 ASCII chunks are turned
  into `de440.spody`. Per-100-degree progress is streamed into
  the wizard's status line.
- **EOP startup freshness check.** Every launch issues one
  HTTP HEAD request to the upstream `finals2000A.all` URL and
  compares the server `Last-Modified` + `Content-Length` against
  the local file's mtime + size. If the server's copy is newer, a
  non-blocking pop-up offers to open the wizard. Silent on
  success and on transient network failure.
- **`spody convert harmonics_icgem`** &mdash; CLI sub-command that
  converts an ICGEM `.gfc` file to the GRGM-style `.tab` format
  the engine reads. Optional `--max-degree N` truncates the
  output. Used by the wizard for EIGEN-6C4; usable manually for
  any other ICGEM model (EGM2008, etc.).
- **`spody convert sp3`** &mdash; CLI sub-command that converts
  one or more IGS SP3 precise-orbit files into a SpOdy `SPDYOUT_`
  reference binary in the central-body inertial frame, applying
  `R_ITRS->ICRF(t)` per record. **Multi-file mode** concatenates
  daily SP3 files into a week-or-more-long cm-precision reference;
  single-file calls are bit-for-bit identical to the previous
  behaviour. Used by `examples/gps_g11_validation/` (GPS-only IGS
  Final products) and `examples/glonass_r03_validation/` (CODE
  MGEX multi-GNSS for GLONASS R03).
- **`spody convert glonass`** &mdash; CLI sub-command that
  converts one or more RINEX-NAV files (GLONASS broadcast) into a
  single `SPDYOUT_` reference binary with continuous 0-anchored
  time axis. Multi-file input concatenates daily nav files into a
  week-or-more-long reference; calling with one file reproduces
  the single-file behaviour bit-for-bit. Used by the new
  `examples/glonass_r03_validation/` example (7 daily RINEX files,
  167.5 h reference).
- **`spody convert gps`** &mdash; CLI sub-command that converts
  one or more RINEX-NAV GPS files into a single `SPDYOUT_`
  reference binary. Unlike GLONASS broadcast (which carries
  `(r, v)` directly), GPS broadcast carries Kepler-with-corrections
  elements per record, so the converter propagates each record to
  its own TOC per IS-GPS-200 sect. 20.3.3.4.3 (positions) +
  Remondi 2004 (analytic velocity derivatives) to extract `(r, v)`
  at broadcast-OD precision (`~few m / few cm/s`). Multi-file from
  the start, same 0-anchored time convention as `sp3` / `glonass`.
  Used by `examples/gps_g11_validation/` to bootstrap the initial
  state, replacing the previous 4th-order Lagrange forward
  derivative on SP3 positions (which gave the SP3 secant rather
  than the true Keplerian tangent &mdash; `|v0|` was ~3.57 km/s vs
  the correct ~3.87 km/s, a 7-8% bootstrap artefact that swamped
  the residual at `t = 0`).
- **3D rotating ITRF triad and Earth animation.** The 3D orbit
  plot animates the active central body's body-fixed rotation in
  real time: IAU 2006 + EOP for Earth (textured globe and ITRF
  triad both rotate in lock-step), DE440 libration for the Moon
  (already shipped in v0.1.2-beta). The textured Moon now
  appears as the **third-body marker** in Earth-centred scenes
  too, so it stays recognisable at its true &sim;384,000 km
  distance.
- **Pure-Python Earth-orientation in `spopy`** &mdash; new
  modules `spopy.MappedEOP` (IERS finals2000A.all parser) and
  `spopy.icrf_to_itrs(et, eop)` (rotation), wrapping `pyerfa` and
  matching the C engine at machine epsilon. Mirrors the existing
  `spopy.lunar_libration_angles` / `spopy.icrf_to_moon_pa` pair.
- **Two GNSS validation examples shipped**:
  - `examples/glonass_r03_validation/` &mdash; propagates GLONASS
    slot 03 for 167.5 h from its first 2024-01-21 broadcast TOC.
    Day-by-day RMS vs broadcast (`srp=false`, `N=70`, Moon+Sun):
    176 -> 367 -> 577 -> 803 -> 1026 -> 1232 -> 1425 m. Day-1 RMS
    matches the 177 m broadcast-OD floor; the secular growth is
    the unmodelled in-track perturbation forces signature.
  - `examples/gps_g11_validation/` &mdash; propagates GPS PRN 11
    for 167.75 h with **broadcast IC** (via the new `convert gps`
    Kepler-with-corrections) and **cm-precision SP3 ground
    truth**. Day-by-day RMS: 46 -> 128 -> 212 -> 300 -> 390 ->
    484 -> 581 m. Day-1 RMS is &sim;4&times; smaller than the
    GLONASS baseline because (a) the broadcast IC is clean
    (`|Δr|` at `t = 0` = 2.3 m vs the previous 5-point Lagrange
    bootstrap's 7-8% velocity artefact, which translated to
    &gt; 120 m at `t = 0`), and (b) the SP3 reference is cm-level
    truth, whereas the GLONASS broadcast reference carries a
    &sim;258 m broadcast-OD floor of its own (independently
    verified by diffing the GLONASS broadcast directly against the
    CODE MGEX multi-GNSS SP3). See chapter 11 for the
    multi-reference comparison and the broadcast-OD floor
    derivation.

### Changed

- **`harmonics_degree` schema range bumped from `[2, 1200]` to
  `[2, 2200]`** to accommodate the EIGEN-6C4 / EGM2008 Earth
  coefficient sets (degree 2190). The effective upper bound at
  run time stays the degree declared in the chosen
  `harmonics_file`.
- **`|Δr| distribution` and `|Δr| CDF` stats boxes** now report
  **RMS** alongside the percentile budgets. The RMS is the
  canonical single-number summary in OD / conjunction work; it
  complements the distribution-free percentiles that already
  cover non-normal error distributions.
- **GLONASS / SP3 reference binaries are now time-0-anchored.**
  The time column of every record is `et_record - et_first`,
  matching the propagator's emit-trajectory convention so a diff
  against a propagation lines up sample-by-sample at `t = 0`.

### Fixed

- **`spody_bf_rotation_earth` prototype now visible to gcc /
  clang.** A missing forward `typedef` of `ForceModelContext` in
  `spody_earth_orientation.h` caused gcc / clang to construct a
  fresh function-local struct type from the parameter list,
  rejecting the implementation as a prototype mismatch. The
  Windows MSVC build was lenient and the bug only surfaced as a
  Linux / macOS CI failure on every commit since v0.1.2-beta.
  Forward typedef in the header fixes it.

## v0.1.2-beta &mdash; 2026-06-12

One day after v0.1.1-beta, mostly bug-fix + UX polish driven by
testing the bundle on a fresh Windows install and pushing a 9577-
case LRO debris run through the analysis tab.

### Fixed

- **Windows bundle no longer fails on fresh installs.** The MinGW-
  built `spody.exe` previously imported `libgcc_s_seh-1.dll`,
  `libwinpthread-1.dll`, `libstdc++-6.dll` and `libgomp-1.dll`
  from PATH, which a typical end-user Windows install does not
  have, so the wizard's first `spody convert` call exited with
  `STATUS_DLL_NOT_FOUND` (0xC0000135). The release CI now passes
  `-DCMAKE_EXE_LINKER_FLAGS=-static` so the runner is a single
  self-contained executable.
- **Settings paths self-heal on launch.** The Settings dialog
  previously inherited stale paths from a developer-mode QSettings
  on the same machine (e.g. an absolute build-folder path that did
  not exist on a fresh install), and never auto-populated on first
  run. `SettingsStore.ensure_bundled_defaults()` now overwrites
  any empty or now-missing path with the bundled fallback (the
  `spody.exe` next to the launcher, the wizard-downloaded Moon
  texture under `data/`). Custom paths that still resolve are
  preserved.
- **Wizard's auto-convert no longer hangs on fresh installs.**
  The C runner `spody.exe` now ships with unbuffered stdout
  (above) so the converter emits thousands of per-record lines
  one syscall at a time. The wizard previously waited for
  `finished` before reading the pipe, so Windows' default 64 KB
  pipe buffer filled, the converter blocked on `write`, and the
  GUI was stuck on `converting...` with no exit. The wizard
  now drains `readyReadStandardOutput` like `runner.py` already
  does for the propagation path, so the pipe always has free
  space.

  *Indirect consequence*: on machines where the prior hang
  produced a half-written `de440.spody`, subsequent
  `spody batch` invocations crashed at startup with
  `STATUS_ACCESS_VIOLATION` while reading the corrupt records.
  With the convert always running to completion, the on-disk
  ephemeris is consistent and the crash goes away.
- **Survival timeline no longer freezes the GUI on 9k+ cases.**
  Above 200 cases the per-row Rectangle artist path is bypassed
  in favour of a single `LineCollection`, and the 9000-text-label
  Y axis is replaced by a descriptive label
  (`<N> cases -- earliest impact at top, survivors at bottom`).
  Reverse-sort information is preserved without the rank-vs-
  case-idx ambiguity numeric ticks would imply.

### Changed

- **3D impact view: instanced GPU rendering.** 9k+ impact
  markers used to be drawn as N individual `vtkSphereSource`
  actors, which CPU-bottlenecks at ~1k+ markers and freezes the
  canvas on a 9577-case batch. The new `VtkCanvas.add_points()`
  consolidates them into a single `vtkGlyph3DMapper` actor with
  per-point uchar RGB scalars -- one GPU-instanced draw call
  regardless of count. Pan / rotate fluid again.
- **Frame triads unified across every 3D plot.** PA is the
  primary (bright RGB, `2.10 × R_moon`) and ICRF the secondary
  (muted RGB, `1.80 × R_moon`, opacity 0.25). Whichever frame
  the scene's coordinates use, the convention is identical so
  the reader always finds body-fixed in the saturated triad and
  inertial in the faded one. The orbit-3D plots gain the same
  triad pair (previously had none); they degrade gracefully to
  scene-frame only when the per-run `input.toml` snapshot or
  ephemeris is unreachable.
- **`spody.exe` stdout / stderr unbuffered.** Progress lines used
  to arrive at the GUI terminal pane in ~4 KB chunks because libc
  defaults stdout to fully block-buffered when piped. Both
  streams now use `setvbuf(_IONBF)` so output streams live as it
  is emitted. (`_IOLBF` was the original picks but the Microsoft
  UCRT silently treats it as `_IOFBF`, and `_IOLBF` / `_IOFBF`
  with a NULL buffer and size 0 is undefined and crashed the
  binary with `STATUS_STACK_BUFFER_OVERRUN`.)

### Added

- **`|Δr| distribution`** -- new diff plot. Histogram of the
  per-sample position-error magnitude with `min(60, sqrt(N))`
  bins. Descriptive-stats box (median / p95 / max) pinned in
  the bottom-right corner.
- **`|Δr| empirical CDF`** -- new diff plot. Steps-post line of
  the empirical CDF in [0..1]. Descriptive-stats box reports
  median, p95, p99, p99.9 and max -- the canonical
  **distribution-free** percentile budgets for regression work
  (no normality assumption, unlike `mean ± 2σ`).

## v0.1.1-beta &mdash; 2026-06-11

The second public drop, six days after the alpha. Focused on the
batch-input workflow, the analysis-tab impact views, and the form
ergonomics around frames, paths, and time units.

### Added

- **LVLH cases_frame for batch input** &mdash; rotating-frame batch
  CSVs can now declare `cases_frame = "lvlh"` alongside the existing
  `"ric"` option. The GUI rotates the source CSV to ICRF at
  Generate-TOML, applying the NASA / Goddard convention
  (`z = -r_hat`, `y = -h_hat`, `x = y x z`). Drops in directly for
  the output of debris-evolution tools that emit fragments in LVLH.
- **Metadata-column sentinel** &mdash; a `[batch.columns]` entry
  whose target is the empty string (`L_char_m = ""` or
  `{ target = "" }`) marks the column as bookkeeping. The C parser
  type-checks it but never applies it; the form surfaces this as
  the **"(unassigned)"** target choice. Lets a cases CSV preserve
  every column of its source binary (fragment characteristic
  length, debris IDs, classification tags) without dragging those
  into the propagator. Symmetric on load.
- **Aggregated batch-events file (SPDYEVTB)** &mdash; replaces the
  per-case `<batch>_<i>_evt.bin` files with a single
  `<batch>_events.bin` carrying `int32 case_idx + 4-byte pad +
  EventRecord` records (88 bytes each). Python reader auto-detects
  the magic so old files still read.
- **Per-run timestamp folder** &mdash; `spody.exe` creates
  `<output_dir>/<UTC-ISO8601>/` at launch, copies the source TOML
  inside as `input.toml`, and rewrites every output path to live
  there. Each invocation is self-contained and the Analysis tab
  groups files by run folder automatically.
- **Five new batch-event analysis views**:
  - Time-to-impact histogram
  - Survival timeline per case
  - Impact lat/lon equirectangular map (Moon Principal Axes)
  - Impact lat/lon Mollweide projection
  - Impact density heatmap (Mollweide, 2.5&deg; bins)
  - 3D impact view with PA + ICRF frame triads and Sun arrow on a
    textured Moon (uses the bundled NASA SVS LROC color texture)
- **`spopy` Python package** &mdash; pure-Python DE440 ephemeris
  reader + ICRF&lt;-&gt;Moon PA rotations, numpy-only. Bit-identical
  to the C engine (104/104 checks pass at `atol=1e-9` km/rad,
  `rtol=1e-14`, &sim;1 ULP IEEE 754). Powers the impact lat/lon
  views; available as a standalone re-implementation of the
  read-side spody-core helpers.
- **UTC &lt;-&gt; ET converter** &mdash; `simulation.et_start_s` now
  has a dual ET/UTC cell with arrow buttons. Conversion is
  bit-identical to SPICE `str2et` / `et2utc` (same `deltet`
  algorithm with `K`, `EB`, `M0`, `M1` constants plus the
  hard-coded IERS Bulletin C leap-seconds table).
- **Duration unit combo** &mdash; `simulation.duration_s` now has a
  `s | min | h | days` selector. The TOML always carries seconds;
  switching the combo rescales the visible number. Auto-picks the
  largest unit on load.
- **Data-dir-aware ephemeris / harmonics dropdowns** &mdash; the
  free-text path pickers in `[force_model]` and `[ephemeris]`
  became combo boxes populated from the wizard-managed data dir,
  filtered by category and central body. A `(custom)` fallback
  preserves out-of-data-dir paths so existing TOMLs round-trip.
- **Output naming refactor** &mdash; `[output]` is now 5 checkboxes
  + 1 `output_dir` picker with live path preview. Streams are
  auto-named `<sim_name>_state_icrf.{csv,bin}`,
  `<sim_name>_acc_icrf.bin`, `<sim_name>_events.bin`,
  `<sim_name>.log`.
- **Plot / Table tabs in Analysis** &mdash; the right pane became
  a QTabWidget. Table view shows the raw binary as a spreadsheet
  with Ctrl+C TSV copy.
- **Moon texture as an optional wizard asset** &mdash; the Setup
  wizard can download the NASA SVS LROC color 2K equirectangular
  TIFF; the impact views fall back to a flat-grey sphere when the
  texture is absent.

### Changed

- **`[batch.columns]` mode field** &mdash; columns can declare
  `{ target = ..., mode = "delta" }` to add the CSV value to the
  TOML base instead of replacing it. Pairs naturally with rotating-
  frame batches where the CSV cells are deltas in the rotating
  frame to be added to the inertial reference.
- **Form path semantics** &mdash; paths in TOML are now consistently
  resolved against the TOML's own directory (matching spody's own
  rule); relative paths in `cases_file` etc. no longer depend on
  the GUI's cwd.
- **Frame-aware rotated preview** &mdash; the cases-CSV rotated
  preview header and error strings now cite the active frame
  (`"post LVLH -&gt; ICRF"`, `"LVLH rotation has nothing to do"`)
  instead of hardcoding RIC.

### Fixed

- Column-mapping table no longer silently drops `(unassigned)`
  rows on emit; they now produce the metadata sentinel so the
  validator does not complain about the missing entry.
- `_apply_loaded_batch_columns` honours the empty-target sentinel
  on TOML load, preserving the user's explicit `(unassigned)`
  choice against the name-based heuristic.
- Survival-timeline view counts cases correctly even when only
  `input.toml` is in the run folder (cases CSV resolution walks
  up two ancestor levels).
- 3D impact-view Moon texture: PNG transcode cache works around
  the vtkTIFFReader / LZW-with-predictor bug; the cached PNG is
  rolled by W/2 so the prime meridian lines up with VTK's u=0.

### Documentation

- User manual brought current with every visible change since the
  alpha. New chapters covering the SPDYEVTB events file, the
  Plot/Table split, the impact-view catalog, the spopy package,
  the asset-dropdown UI, the UTC&lt;-&gt;ET converter, the rotating-
  frame batch input (RIC + LVLH), the metadata-column sentinel,
  and the duration unit combo.

### Internal

- `spody-core` bumped to track the kind-agnostic `check_events`
  refactor, the per-force acceleration outputs, and the opt-in
  eclipse-detection knob `[events].eclipse_threshold`.
- Filesystem / timestamp / path helpers extracted into `app_io`
  so future tooling can reuse them.

### Known limitations (unchanged from v0.1.0-alpha)

- Bundles ship for Windows / Linux x86_64 / macOS arm64 only.
- No drag model, no Moon-other-than-PA frame mode, no in-app cases
  CSV generator UI.
- Python is pinned to 3.9 in the release pipeline because of the
  PyInstaller / apiset interaction on some end-user Win10 builds;
  the workaround (runtime hook) is on the v0.1.2 backlog.

## v0.1.0-alpha &mdash; 2026-06-05

First public drop. Setup wizard + Run tab + Analysis tab + diff
plots + tile dashboard + 14-chapter user manual. Three OS bundles
(Win / Linux / macOS arm64) + sha256 sidecars + the user manual PDF.

Published at
[github.com/ValeEng/spody/releases/tag/v0.1.0-alpha](https://github.com/ValeEng/spody/releases/tag/v0.1.0-alpha).
