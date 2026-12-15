/*
 * Copyright 2026 ValeEng
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
/*
 * Simulation setup -- maps a parsed InputConfig onto the spody-core
 * structs that drive a propagation.
 *
 * Threading model
 *   The setup is split in two phases that mirror spody-core's
 *   shared/per-thread contract:
 *
 *     SimulationShared   owns the read-only resources that may be
 *                        safely shared across worker threads:
 *                          - MappedEphemerisData (DE440)
 *                          - HarmonicGravityData (e.g. GRGM1200)
 *                        Built once on the main thread.
 *
 *     SimulationWorker   owns the per-thread mutable handles, the
 *                        force-model context, the integrator workspace,
 *                        the spacecraft and the third-body arrays.
 *                        One per propagation. References the
 *                        SimulationShared by const pointer (no ownership).
 *
 *
 * Lifecycle:
 *
 *     SimulationShared shared;
 *     spody_build_shared(&cfg, &shared, &err);
 *
 *     SimulationWorker w;
 *     spody_build_worker(&cfg, &shared, &w, &err);
 *
 *     ... spody_run_simulation(&cfg, &w, &err) ...
 *
 *     spody_free_worker(&w);
 *     spody_free_shared(&shared);
 *
 * Partial-failure cleanup is automatic in both builders: only the
 * resources successfully initialised so far are released.
 */
#ifndef SPODY_SIM_SETUP_H
#define SPODY_SIM_SETUP_H

#include "app_diagnostics.h"
#include "toml_input.h"
#include "spody_core.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------
 * Shared, read-only resources (one per process).
 *
 * Threading: every field is read-only after spody_build_shared returns,
 * so a single instance may be safely shared by reference across worker
 * threads. The spody-core *Data structs themselves are documented as
 * thread-safe to share.
 * ------------------------------------------------------------------ */
typedef struct {
    MappedEphemerisData med;
    HarmonicGravityData hgd;
    /* Earth-only inputs (populated iff cfg->central_body == Earth).
     * MappedEOPData parses finals2000A.all once at process start;
     * MappedIAU2006Data parses the three IERS series tables (X, Y,
     * s+XY/2) at the same time. Both are read-only post-build and can
     * be safely shared across worker threads. */
    MappedEOPData       eop_data;
    MappedIAU2006Data   iau2006_data;
    /* Drag-only: CelesTrak space weather table (daily F10.7/Ap rows).
     * Parsed once when force_model.drag = true; read-only afterwards,
     * safe to share across worker threads. */
    MappedSpaceWeatherData sw_data;
    /* Drag-only, optional: density calibration k(t) from
     * force_model.density_scale_file (node table). Stateless read-only
     * queries -> shared across workers, no per-thread handle needed.
     * The scalar force_model.density_scale is per worker (see
     * SimulationWorker.ds_one): it can differ between batch cases. */
    MappedDensityScale     ds_data;

    unsigned init_med : 1;
    unsigned init_hgd : 1;
    unsigned init_eop : 1;
    unsigned init_iau : 1;
    unsigned init_sw  : 1;
    unsigned init_ds  : 1;
} SimulationShared;

/* Receiver of one trajectory record: t is the file time label (s),
 * y = (x, y, z, vx, vy, vz) in km, km/s, central-inertial. */
typedef void (*SpodyStateSinkFn)(double t, const double y[6], void *user);

/* ------------------------------------------------------------------
 * Per-worker state (one per thread / per propagation).
 *
 * Holds the spody-core per-thread handles bound to the shared data,
 * the spacecraft (per-worker so future constellations can have one
 * spacecraft per worker), the force-model context, the third-body
 * arrays, and the integrator workspace.
 *
 * `shared` is a non-owning pointer: the SimulationShared instance must
 * outlive every worker that references it.
 * ------------------------------------------------------------------ */
typedef struct {
    const SimulationShared *shared;   /* not owned; must outlive *this */

    MappedEphemeris    eph;
    HarmonicGravity    hg;
    /* Earth-only per-thread handles. MappedEOP carries a per-thread
     * lookup cache (cached_idx + cached_valid) so we cannot share one
     * across worker threads; MappedIAU2006 carries the XYS node cache
     * of spody_iau2006_xys_interp (the stencil on the fixed hourly
     * grid), per thread for the same reason. Both reference the
     * read-only Shared data above. */
    MappedEOP          eop;
    MappedIAU2006      iau2006;
    /* Drag-only per-thread space weather handle (carries a last-hit
     * lookup cache, so one per worker like MappedEOP). */
    MappedSpaceWeather sw;
    Spacecraft         sat;
    /* The body's registry tide model completed with the gravity
     * file's GM, radius and permanent term; ctx.tides points here
     * when force_model.solid_tides is set. */
    SpodySolidTides    tides;
    /* The case's scalar force_model.density_scale as a one-node k(t)
     * table (ctx.density_scale points here when there is no node file
     * and k != 1). Inline storage: no heap, nothing to free. */
    MappedDensityScale ds_one;
    double             ds_one_mjd;
    double             ds_one_k;
    ForceModelContext  ctx;
    IntegratorAllData  integ;
    /* The breakdown each RHS call leaves behind (ctx.rhs_breakdown
     * points here during a step-mode run that writes
     * accelerations_file): the accelerations writer reuses it for the
     * state the integrator has just accepted. */
    ForceBreakdown     rhs_bd;

    /* Heap-owned, parallel: third_naif[i] <-> third_mu[i]. */
    int    *third_naif;
    double *third_mu;
    int     n_third;

    /* Prepended to the lines the run prints while it propagates (the
     * IMPACT notice). Empty for a single run; a batch sets it to
     * "[i/n] <case id>: " so lines from parallel cases can be told
     * apart in the terminal and the log. */
    char    log_prefix[128];

    /* Optional in-memory receiver of the trajectory records: called
     * with exactly the (t, y) written to csv_file / bin_file, in the
     * same order, whether or not those files are open. NULL (the
     * memset default) = none. Set by the caller after
     * spody_build_worker; `state_sink_user` is not owned. The sink
     * cannot fail the run: it records its own trouble in its user
     * data for the caller to check afterwards. */
    SpodyStateSinkFn state_sink;
    void            *state_sink_user;

    /* Init flags drive cleanup -- each handle's free() is only called
     * when the corresponding setup actually succeeded. */
    unsigned init_eph     : 1;
    unsigned init_hg      : 1;
    unsigned init_eop_w   : 1;
    unsigned init_iau_w   : 1;
    unsigned init_sw_w    : 1;
    unsigned init_integ   : 1;
} SimulationWorker;

/* ------------------------------------------------------------------
 * Builders / destructors
 * ------------------------------------------------------------------ */

/* Open the shared data files (ephemeris, gravity coefficients) named
 * by cfg. Returns SPODY_OK or an error code with *err filled in. On
 * failure any partially-initialised resource is released. */
int  spody_build_shared(const InputConfig *cfg,
                        SimulationShared *shared, SpodyError *err);

/* Release everything owned by shared. Safe on a zero-initialised
 * struct. */
void spody_free_shared (SimulationShared *shared);

/* Everything that must hold for ONE run configuration before a worker
 * is built on it: the full spody_validate_input rule set on the
 * config's final values (a batch case is the base plus its overrides
 * and deltas, so a valid base does not make a valid case), then the
 * run window against every data table `shared` opened -- ephemeris,
 * EOP, space weather. Pure check: builds nothing, touches nothing,
 * cheap enough to run on every case of a batch up front.
 *
 * spody_build_worker calls it first, so every worker (single run,
 * batch case, calibrate arc) is covered; cmd_batch also calls it on
 * every case before the parallel loop, to report the cases it will
 * skip before any of them runs. */
int  spody_check_case(const InputConfig *cfg,
                      const SimulationShared *shared, SpodyError *err);

/* Build a worker against an already-built shared. Sets up the
 * per-thread eph/hg handles, spacecraft, force-model context,
 * third-body arrays, integrator workspace and initial state.
 *
 * On entry the integrator is left at t = 0 with y = [position_km,
 * velocity_kms] from the TOML; ctx.et0 is set to cfg->et_start_s, so
 * the ephemeris is queried at the correct absolute epoch from step 1. */
int  spody_build_worker(const InputConfig *cfg,
                        const SimulationShared *shared,
                        SimulationWorker *w, SpodyError *err);

/* Release everything owned by w (handles, third-body arrays,
 * integrator workspace). Does NOT touch the SimulationShared the
 * worker references. Safe on a zero-initialised struct. */
void spody_free_worker (SimulationWorker *w);

/* Collapse cfg's initial state to the one representation the
 * propagator consumes: a central-inertial cartesian (position,
 * velocity) pair. Rewrites cfg->position_km / velocity_kms in place,
 * sets cfg->initial_frame = SPODY_FRAME_CENTRAL_INERTIAL and
 * cfg->init_kind = SPODY_INIT_CARTESIAN, and is a cheap no-op when
 * the state is already in that form.
 *
 * Batch mode MUST call this on the base config before applying any
 * case: per-case CSV columns land on position_km / velocity_kms, and
 * an offset is only meaningful once the base it is added to is in a
 * known frame. Applying offsets first and rotating the sum afterwards
 * would interpret ICRF offsets as frame-relative components -- for a
 * lunar orbit_plane state that displaces a case by more than the
 * offset it asked for.
 *
 * Requires an already-built `shared` (the rotation is evaluated at
 * cfg->et_start_s from the ephemeris / orientation providers). Builds
 * only the handles those providers read -- no worker, no harmonics, no
 * integrator workspace. A no-op for central_inertial (already resolved)
 * and for synodic_rotating (CR3BP's own basis). */
int  spody_resolve_initial_state_icrf(InputConfig *cfg,
                                      const SimulationShared *shared,
                                      SpodyError *err);

#ifdef __cplusplus
}
#endif

#endif /* SPODY_SIM_SETUP_H */
