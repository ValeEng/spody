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
 * Propagation driver. See sim_run.h for the sampling/output contract.
 *
 * Hot loop layout (fixed mode):
 *
 *   emit_traj  (t = 0, y0)
 *   emit_accel (t = 0, y0)               -- if accelerations enabled
 *   k = 1, t_next = dt
 *   while (integ.t < t_end):
 *       clip integ.h to land on t_end if it would overshoot
 *       onestep
 *       event_check(refined) on every configured event
 *       while t_next <= integ.t (and t_next < t_trigger if one fired):
 *           y_q = dense_state_rv6(integ, t_next)   -- quintic
 *           emit_traj  (t_next, y_q)
 *           emit_accel (t_next, y_q)      -- if accelerations enabled
 *           t_next = ++k * dt
 *       if a stop-class event fired -> emit_traj (t_trigger, y_trigger)
 *                                      + STOP
 *
 * The events are checked BEFORE the grid is drained: a stop-class
 * trigger inside the step caps the drain, so the file never carries a
 * grid sample past the impact -- a state inside the body, later than
 * the trigger record that closes the file. The last record of a run
 * that ended on an event is that event's state, at its own time, off
 * the grid.
 *
 * Step mode skips the dense-output drain: emit_traj / emit_accel run
 * once per accepted step on integ.y, after the event check, and a step
 * that contained a stop-class trigger is closed on the trigger state
 * instead of its own end, which lies inside the body.
 *
 * IMPACT predicate uses the per-thread ephemeris cache built into
 * spody_get_ephposition: the integrator's last RHS stage (FSAL, c=1.0)
 * has just queried each body at the same `et`, so the event check is
 * a cache hit -- no extra Chebyshev evaluation per step.
 */
#include "sim_run.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <string.h>

#include "central_body.h"        /* spody_central_body_get (alt crossings) */
#include "spody_events.h"        /* SpodyEvent, EventRecord, refined check */
#include "spody_forcemodels.h"   /* ForceBreakdown, spody_force_breakdown  */
#include "toml_input.h"          /* spody_lookup_body_by_naif              */
#include "app_diagnostics.h"     /* spody_log_printf                       */

/* --------------------------------------------------------------------------
 * Trajectory writer (CSV + binary)
 * -------------------------------------------------------------------------- */

/* Close one run output. The writes above go through a 1 MiB stdio
 * buffer, so a full disk can surface only here: as the stream error
 * flag or as the final flush inside fclose. The first failure becomes
 * the run's error (an earlier one wins), so a truncated file never
 * reports success. */
static void close_output(FILE *fp, const char *path, int *rc, SpodyError *err) {
    if (!fp) return;
    int write_failed = ferror(fp);
    if ((fclose(fp) != 0 || write_failed) && *rc == SPODY_OK) {
        spody_error_set(err, SPODY_ERR_IO,
                "write failed on '%s' (%s): the file is incomplete",
                path, strerror(errno));
        *rc = SPODY_ERR_IO;
    }
}

static int write_csv_header(FILE *fp) {
    return fprintf(fp,
        "# t [s], x [km], y [km], z [km], vx [km/s], vy [km/s], vz [km/s]\n") < 0
        ? -1 : 0;
}

/* Discontinuity stops (integrator.discontinuity_stops). t_disc is the
 * next known jump of the force model, from spody_next_force_discontinuity
 * after the previous step. A step that would cross it is shortened to
 * land SPODY_DISC_STOP_EPS_S before it; from there a step of at most
 * twice that crosses it. Returns 1 for that crossing step, with the step
 * the controller had proposed in *h_keep: the caller restores it and
 * drops the FSAL derivative, evaluated before the jump, once the step
 * is done. */
static int clip_to_discontinuity(SimulationWorker *w, double t_disc,
                                 double *h_keep) {
    double gap = t_disc - w->integ.t;
    if (isinf(gap)) return 0;
    if (gap <= 1.5 * SPODY_DISC_STOP_EPS_S) {
        *h_keep = w->integ.h;
        if (w->integ.h > gap + SPODY_DISC_STOP_EPS_S)
            w->integ.h = gap + SPODY_DISC_STOP_EPS_S;
        return 1;
    }
    if (w->integ.h > gap - SPODY_DISC_STOP_EPS_S)
        w->integ.h = gap - SPODY_DISC_STOP_EPS_S;
    return 0;
}

/* After a step: the next stop, or 1 when the step crossed a located
 * discontinuity (a shadow contact) and has been undone -- state back
 * to the start of the step, the proposed step kept; the next pass of
 * the loop stops on the contact. */
static int next_stop_or_undo(SimulationWorker *w, double *t_disc) {
    *t_disc = spody_next_force_discontinuity(&w->ctx, &w->integ);
    if (*t_disc > w->integ.t) return 0;
    double h_prop = w->integ.h;
    spody_set_integrator_state(&w->integ, w->integ.t_old, w->integ.y_old);
    w->integ.h = h_prop;
    return 1;
}

static int emit_trajectory(FILE *csv, FILE *bin, const SimulationWorker *w,
                           double t, const double y[6]) {
    if (w->state_sink) w->state_sink(t, y, w->state_sink_user);
    if (csv) {
        if (fprintf(csv,
                    "%.15e,%.15e,%.15e,%.15e,%.15e,%.15e,%.15e\n",
                    t, y[0], y[1], y[2], y[3], y[4], y[5]) < 0) {
            return -1;
        }
    }
    if (bin) {
        double rec[7] = { t, y[0], y[1], y[2], y[3], y[4], y[5] };
        if (fwrite(rec, sizeof(double), 7, bin) != 7) return -1;
    }
    return 0;
}

/* --------------------------------------------------------------------------
 * Accelerations writer
 *
 * Records are `ForceBreakdown` structs from spody-core, written verbatim
 * (one struct per record, including the n_third counter and the
 * SPODY_FM_MAX_THIRD per-body slots even when only the first n_third are
 * populated). The reader can mmap the data section as a flat
 * `ForceBreakdown[]` array.
 * -------------------------------------------------------------------------- */

#define SPODY_ACC_MAGIC   "SPDYACC_"
/* v2 (2026-09): acc_solidtides[3] appended after eclipse_fraction
 * (record 360 -> 384 bytes). v3 (2026-09): acc_relativity[3] appended
 * after it (408 bytes). v4 (2026-09): acc_earthradiation[3] (432
 * bytes). Older records are the same layout cut short; spody_io reads
 * all four. */
#define SPODY_ACC_VERSION 4u

static int write_acc_header(FILE *fp) {
    if (fwrite(SPODY_ACC_MAGIC, 1, 8, fp) != 8) return -1;
    uint32_t hdr[4] = {
        SPODY_ACC_VERSION,
        (uint32_t)sizeof(ForceBreakdown),   /* record_size in bytes */
        0u,
        0u
    };
    if (fwrite(hdr, sizeof(uint32_t), 4, fp) != 4) return -1;
    return 0;
}

/* One record at (t, y). When (t, y) is the state the integrator has just
 * accepted and the RHS left its breakdown in ctx.rhs_breakdown (step
 * mode), that breakdown is written: the last RHS call of an accepted
 * RK45/DOP853 step is the FSAL one at that state, and fsal_valid plus
 * the equal total confirm it. Otherwise the forces are evaluated again.
 * Both ways write the same bytes. */
static int emit_breakdown(FILE *fp, SimulationWorker *w,
                          double t, const double *y) {
    if (!fp) return 0;
    ForceBreakdown *last = w->ctx.rhs_breakdown;
    ForceBreakdown bd;
    const ForceBreakdown *rec = &bd;
    if (last && y == w->integ.y && t == w->integ.t && w->integ.fsal_valid
        && memcmp(last->acc_total, w->integ.f_now + 3,
                  sizeof last->acc_total) == 0) {
        last->t = spody_ctx_label(&w->ctx, t);
        rec = last;
    } else {
        spody_force_breakdown(&w->ctx, t, y, &bd);
    }
    if (fwrite(rec, sizeof *rec, 1, fp) != 1) return -1;
    return 0;
}

/* --------------------------------------------------------------------------
 * Events writer
 *
 * One `EventRecord` per trigger, written verbatim. The events log is
 * opt-in (cfg->events_log non-empty) but the IMPACT check is always on
 * -- if disabled, triggers still stop the propagation, they just are
 * not recorded.
 *
 * A log that exists always opens with an INITIAL_STATE record per
 * propagated object and closes with a FINAL_STATE one (see
 * emit_life_markers): those are not triggers, they are the object's
 * life span, and they are unconditional exactly like the IMPACT check.
 * -------------------------------------------------------------------------- */

#define SPODY_EVT_MAGIC   "SPDYEVT_"
#define SPODY_EVT_VERSION 1u

/* Aggregated batch events file: SPDYEVTB v1 record is a BatchEventRecord
 * (88 bytes), prepended with int32 case_idx + 4-byte pad so the embedded
 * EventRecord stays 8-byte aligned. Single-propagate runs continue to
 * write the legacy EventRecord (SPDYEVT_, 80 bytes) so existing readers
 * and existing files keep working. */
#define SPODY_EVTB_MAGIC   "SPDYEVTB"
#define SPODY_EVTB_VERSION 1u

/* BatchEventRecord itself lives in sim_run.h (uncertainty.c reads the
 * file back). Compile-time guard: any drift in its layout would break
 * the Python reader, so fail the build instead of silently producing
 * files that can't be parsed. */
#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(BatchEventRecord) == 88,
               "BatchEventRecord must be 88 bytes for SPDYEVTB v1");
#endif

static int write_evt_header(FILE *fp) {
    if (fwrite(SPODY_EVT_MAGIC, 1, 8, fp) != 8) return -1;
    uint32_t hdr[4] = {
        SPODY_EVT_VERSION,
        (uint32_t)sizeof(EventRecord),
        0u,
        0u
    };
    if (fwrite(hdr, sizeof(uint32_t), 4, fp) != 4) return -1;
    return 0;
}

static int write_batch_evt_header(FILE *fp) {
    if (fwrite(SPODY_EVTB_MAGIC, 1, 8, fp) != 8) return -1;
    uint32_t hdr[4] = {
        SPODY_EVTB_VERSION,
        (uint32_t)sizeof(BatchEventRecord),
        0u,
        0u
    };
    if (fwrite(hdr, sizeof(uint32_t), 4, fp) != 4) return -1;
    return 0;
}

int spody_open_batch_events(const char *path, FILE **out_fp) {
    *out_fp = NULL;
    FILE *fp = fopen(path, "wb");
    if (!fp) return -1;
    /* Small buffer: events are rare; tying memory up here for nothing. */
    setvbuf(fp, NULL, _IOFBF, 4096);
    if (write_batch_evt_header(fp) < 0) {
        fclose(fp);
        return -1;
    }
    *out_fp = fp;
    return 0;
}

static int emit_event(FILE *fp, const SpodyEvent *ev,
                      const ForceModelContext *ctx) {
    if (!fp) return 0;
    EventRecord r;
    r.t           = spody_ctx_label(ctx, ev->t_trigger);   /* ET - et0 */
    r.kind        = (int)ev->kind;
    r.naif_id     = ev->naif_id;
    r.radius_km   = ev->radius_km;
    r.distance_km = ev->distance_at_trigger;
    for (int i = 0; i < 6; ++i) r.y[i] = ev->y_trigger[i];
    if (fwrite(&r, sizeof r, 1, fp) != 1) return -1;
    return 0;
}

/* Append one BatchEventRecord under a critical section so concurrent
 * cases in a parallel batch don't interleave their bytes. `local_ok` is
 * a function-local auto variable so each thread has its own copy of the
 * return value -- declaring it outside the critical would make it shared
 * and last-writer-wins. */
static int emit_event_batch(BatchEventSink *sink, const SpodyEvent *ev,
                            const ForceModelContext *ctx) {
    if (!sink || !sink->fp) return 0;
    BatchEventRecord r;
    r.case_idx     = sink->case_idx;
    r._pad         = 0;
    r.ev.t           = spody_ctx_label(ctx, ev->t_trigger);   /* ET - et0 */
    r.ev.kind        = (int)ev->kind;
    r.ev.naif_id     = ev->naif_id;
    r.ev.radius_km   = ev->radius_km;
    r.ev.distance_km = ev->distance_at_trigger;
    for (int i = 0; i < 6; ++i) r.ev.y[i] = ev->y_trigger[i];

    int local_ok;
    #ifdef _OPENMP
    #pragma omp critical(batch_events)
    #endif
    {
        local_ok = (fwrite(&r, sizeof r, 1, sink->fp) == 1);
    }
    return local_ok ? 0 : -1;
}

/* Life markers (INITIAL_STATE / FINAL_STATE).
 *
 * One pair per propagated object, written unconditionally: they are not
 * predicates and never go through check_events. Their job is to make
 * the log complete -- an object confined between two altitude
 * thresholds fires nothing at all, and without a marker it is
 * indistinguishable from an object that was never run. They also carry
 * the analysis window (t0 .. t_end) and the starting altitude, so the
 * post-processing no longer has to reach for the run's input snapshot.
 *
 * Written once per body whose distance is available without an
 * ephemeris query: the central body in HF, both primaries in CR3BP
 * (where neither is "central" and each carries a fixed synodic
 * reference point). Third-body markers are deliberately skipped -- the
 * band analysis is central-body only, so they would cost one ephemeris
 * query per case and per marker for no consumer today.
 *
 * The record is built by copying the body's IMPACT event, which already
 * holds the right naif_id / radius_km / reference point, and handing it
 * to the same two sinks as any trigger -- so the wire format stays
 * known in exactly one place, batch runs keep their critical section,
 * and `distance_km - radius_km` is the altitude for a marker exactly as
 * it is for an altitude crossing. */
static int emit_life_markers(spody_event_kind kind, double t,
                             const double y[6],
                             const SpodyEvent *events, int n_events,
                             const ForceModelContext *ctx,
                             FILE *evt_fp, BatchEventSink *batch_sink) {
    if (!evt_fp && !batch_sink) return 0;

    for (int i = 0; i < n_events; ++i) {
        if (events[i].kind != SPODY_EVENT_KIND_IMPACT) continue;

        if (!events[i].has_ref_point && events[i].naif_id != ctx->naif_central)
            continue;   /* third body: distance needs the ephemeris */

        SpodyEvent m = events[i];   /* naif_id, radius_km, shape, ref point */
        m.kind      = kind;
        m.t_trigger = t;
        for (int k = 0; k < 6; ++k) m.y_trigger[k] = y[k];
        m.distance_at_trigger = spody_event_body_distance(&events[i], ctx, t, y);

        if (evt_fp && emit_event(evt_fp, &m, ctx) < 0) return -1;
        if (batch_sink && emit_event_batch(batch_sink, &m, ctx) < 0) return -1;
    }
    return 0;
}

/* --------------------------------------------------------------------------
 * Event list
 *
 * IMPACT is always on: one SpodyEvent per body in the force model
 *   - central body : threshold = ctx->R_central
 *   - each third   : threshold from BODY_TABLE (equatorial radius)
 * action = LOG_AND_STOP (an impact ends the propagation).
 *
 * ECLIPSE is opt-in (cfg->eclipse_event_enabled): one SpodyEvent on the
 * central body as occulter, threshold = cfg->eclipse_threshold,
 * action = LOG (informational, propagation continues).
 *
 * Third bodies with no known radius are skipped silently (the validator
 * already gates names against BODY_TABLE). Heap-owned, freed in cleanup.
 * -------------------------------------------------------------------------- */
/* Give an HF event the shape of its body (force_model.body_shape), spin
 * axis at mid-run as for the SRP occulters in sim_setup. A sphere, or
 * a body missing from the table, leaves the event as constructed. */
static void set_event_body_shape(SpodyEvent *ev, const InputConfig *cfg) {
    SpodyBodyShape s;
    double et_shape = cfg->et_start_s + 0.5 * cfg->duration_s;
    if (spody_lookup_body_shape(ev->naif_id, cfg->body_shape, et_shape, &s) != 0
        || !(s.r_pol > 0.0)) return;
    ev->polar_radius_km = s.r_pol;
    ev->pole[0] = s.pole[0];
    ev->pole[1] = s.pole[1];
    ev->pole[2] = s.pole[2];
}

static int build_events(const InputConfig *cfg, const SimulationWorker *w,
                        SpodyEvent **out_events, int *out_n,
                        SpodyError *err) {
    *out_events = NULL;
    *out_n      = 0;

    /* CR3BP branch: two IMPACT-at-point events (one per primary) plus
     * any [[events.altitude_crossing]] entries referencing those
     * primaries. No third bodies, no eclipse (validator rejects). */
    if (cfg->dynamics_model == SPODY_DYN_CR3BP) {
        int p1_naif = 0, p2_naif = 0;
        double r1_km = 0.0, r2_km = 0.0;
        if (spody_lookup_third_body(cfg->cr3bp_primary_1, &p1_naif, NULL, &r1_km) != 0 ||
            spody_lookup_third_body(cfg->cr3bp_primary_2, &p2_naif, NULL, &r2_km) != 0) {
            spody_error_set(err, SPODY_ERR_INTERNAL,
                    "cr3bp primary name not resolvable to a body (internal)");
            return SPODY_ERR_INTERNAL;
        }
        int cap = 2 + cfg->n_altitude_crossings;
        SpodyEvent *ev = (SpodyEvent *)calloc((size_t)cap, sizeof *ev);
        if (!ev) {
            spody_error_set(err, SPODY_ERR_INTERNAL,
                    "out of memory allocating cr3bp event array");
            return SPODY_ERR_INTERNAL;
        }
        double ref1[3] = { w->ctx.cr3bp_x1, 0.0, 0.0 };
        double ref2[3] = { w->ctx.cr3bp_x2, 0.0, 0.0 };
        ev[0] = spody_event_impact_at_point(p1_naif, ref1, r1_km,
                                             SPODY_EVENT_ACTION_LOG_AND_STOP);
        ev[1] = spody_event_impact_at_point(p2_naif, ref2, r2_km,
                                             SPODY_EVENT_ACTION_LOG_AND_STOP);
        int n = 2;
        for (int i = 0; i < cfg->n_altitude_crossings; ++i) {
            const AltitudeCrossingSpec *ac = &cfg->altitude_crossings[i];
            int    matches_p1 = (strcmp(ac->body_name, cfg->cr3bp_primary_1) == 0);
            const double *ref = matches_p1 ? ref1 : ref2;
            int    naif       = matches_p1 ? p1_naif : p2_naif;
            double body_r     = matches_p1 ? r1_km   : r2_km;
            ev[n] = spody_event_altitude_crossing_at_point(
                    naif, ref, body_r, ac->altitude_km,
                    (spody_event_action)ac->action);
            ev[n].refined = ac->refined;
            n++;
        }
        *out_events = ev;
        *out_n      = n;
        return SPODY_OK;
    }

    int cap = 1 + w->n_third + (cfg->eclipse_event_enabled ? 1 : 0)
              + cfg->n_altitude_crossings;
    SpodyEvent *ev = (SpodyEvent *)calloc((size_t)cap, sizeof *ev);
    if (!ev) {
        spody_error_set(err, SPODY_ERR_INTERNAL,
                "out of memory allocating event array (%d entries)", cap);
        return SPODY_ERR_INTERNAL;
    }

    int n = 0;
    /* IMPACT: central body. */
    ev[n] = spody_event_impact(w->ctx.naif_central, w->ctx.R_central,
                               SPODY_EVENT_ACTION_LOG_AND_STOP);
    set_event_body_shape(&ev[n], cfg);
    n++;

    /* IMPACT: third bodies. */
    for (int i = 0; i < w->n_third; ++i) {
        double r_km = 0.0;
        if (spody_lookup_body_by_naif(w->third_naif[i], NULL, NULL, &r_km) != 0
            || r_km <= 0.0) {
            continue;
        }
        ev[n] = spody_event_impact(w->third_naif[i], r_km,
                                   SPODY_EVENT_ACTION_LOG_AND_STOP);
        set_event_body_shape(&ev[n], cfg);
        n++;
    }

    /* ECLIPSE: central body as occulter, informational (LOG only). */
    if (cfg->eclipse_event_enabled) {
        ev[n] = spody_event_eclipse(w->ctx.naif_central, w->ctx.R_central,
                                    cfg->eclipse_threshold,
                                    SPODY_EVENT_ACTION_LOG);
        set_event_body_shape(&ev[n], cfg);
        n++;
    }

    /* [[events.altitude_crossing]]: one ALT_CROSSING event per spec.
     * Body is the central body OR one of the configured third bodies
     * (validator guarantees this). Body radius is looked up from the
     * body table so the engine has the threshold = R_body + altitude_km. */
    for (int i = 0; i < cfg->n_altitude_crossings; ++i) {
        const AltitudeCrossingSpec *ac = &cfg->altitude_crossings[i];
        int    naif  = 0;
        double r_km  = 0.0;
        const SpodyCentralBodySpec *cb = spody_central_body_get(cfg->central_body);
        if (cb && strcmp(ac->body_name, cb->name) == 0) {
            naif = cb->naif;
            r_km = cb->radius_km;
        } else if (spody_lookup_third_body(ac->body_name, &naif, NULL, &r_km) != 0
                   || r_km <= 0.0) {
            /* Validator already gates this, but defensive: skip rather
             * than wire an event that would never fire correctly. */
            continue;
        }
        ev[n] = spody_event_altitude_crossing(naif, r_km, ac->altitude_km,
                                               (spody_event_action)ac->action);
        ev[n].refined = ac->refined;
        set_event_body_shape(&ev[n], cfg);
        n++;
    }

    *out_events = ev;
    *out_n      = n;
    return SPODY_OK;
}

/* Run the refined check on every configured event after an accepted
 * step. Kind-agnostic and action-aware:
 *   - the per-kind latch lives inside spody_event_check_refined (this
 *     loop has no special-case for already-fired events);
 *   - the per-event action drives behaviour on a new fire:
 *       LOG          -> write an EventRecord, keep propagating
 *       STOP         -> stop, no log entry
 *       LOG_AND_STOP -> write an EventRecord, stop
 *
 * Today the only kind is IMPACT, but altitude / eclipse / apsis entries
 * plug in unchanged: ev->kind selects the predicate, ev->action selects
 * the consequence.
 *
 * Returns:
 *    0 -> nothing to do (no new fire, or all new fires were LOG-only)
 *    1 -> a STOP-class event fired; events[*first_idx] is the first one
 *         (in array order, central body first by construction)
 *   -1 -> I/O error while writing the events log */
static int check_events(SpodyEvent *events, int n_events,
                        const ForceModelContext *ctx,
                        const IntegratorAllData *integ,
                        FILE *evt_fp,
                        BatchEventSink *batch_sink,
                        int *first_idx) {
    int stop = 0;
    for (int i = 0; i < n_events; ++i) {
        if (spody_event_check_refined(&events[i], ctx, integ) != 1) continue;

        const spody_event_action act = events[i].action;
        const int do_log  = (act == SPODY_EVENT_ACTION_LOG
                          || act == SPODY_EVENT_ACTION_LOG_AND_STOP);
        const int do_stop = (act == SPODY_EVENT_ACTION_STOP
                          || act == SPODY_EVENT_ACTION_LOG_AND_STOP);

        /* Two independent sinks: the legacy per-run file (evt_fp, used in
         * single-propagate runs) and the aggregated batch file
         * (batch_sink, used by cmd_batch). cmd_batch blanks the cfg's
         * events_log so evt_fp is NULL in batch mode -- the two sinks
         * never write simultaneously in normal use. */
        if (do_log) {
            if (evt_fp && emit_event(evt_fp, &events[i], ctx) < 0) return -1;
            if (batch_sink && emit_event_batch(batch_sink, &events[i], ctx) < 0)
                return -1;
        }
        if (do_stop && !stop) {
            *first_idx = i;
            stop = 1;
        }
    }
    return stop;
}

/* --------------------------------------------------------------------------
 * Main driver
 * -------------------------------------------------------------------------- */

int spody_run_simulation(const InputConfig *cfg, SimulationWorker *w,
                          BatchEventSink *batch_sink,
                          SpodyError *err) {
    spody_error_clear(err);

    FILE *csv = NULL, *bin = NULL, *acc = NULL, *evt = NULL;
    SpodyEvent *events = NULL;
    int         n_events = 0;
    int         rc = SPODY_OK;
    /* Stop-class event that ended the run, if any. Set at the two
     * termination sites below and read once by the FINAL_STATE marker,
     * which must timestamp the physical end of the propagation (the
     * trigger) rather than the end of the accepted step that contained
     * it -- the same convention the trajectory endpoint already uses. */
    const SpodyEvent *stop_ev = NULL;

    /* ----- open the requested output files ----- */
    if (cfg->csv_file[0]) {
        csv = fopen(cfg->csv_file, "w");
        if (!csv) {
            spody_error_set(err, SPODY_ERR_IO,
                    "cannot open csv_file for write: '%s'", cfg->csv_file);
            rc = SPODY_ERR_IO; goto cleanup;
        }
        setvbuf(csv, NULL, _IOFBF, 1u << 20);
        if (write_csv_header(csv) < 0) {
            spody_error_set(err, SPODY_ERR_IO, "csv header write failed: '%s'",
                    cfg->csv_file);
            rc = SPODY_ERR_IO; goto cleanup;
        }
    }
    if (cfg->bin_file[0]) {
        bin = fopen(cfg->bin_file, "wb");
        if (!bin) {
            spody_error_set(err, SPODY_ERR_IO,
                    "cannot open bin_file for write: '%s'", cfg->bin_file);
            rc = SPODY_ERR_IO; goto cleanup;
        }
        setvbuf(bin, NULL, _IOFBF, 1u << 20);
        /* t = 0 is et_start_s; a scenario without it (two-body, CR3BP)
         * has no absolute epoch: NaN. */
        double et0 = cfg->has_et_start_s ? cfg->et_start_s : NAN;
        if (spody_write_trajectory_header(bin, et0) < 0) {
            spody_error_set(err, SPODY_ERR_IO, "binary header write failed: '%s'",
                    cfg->bin_file);
            rc = SPODY_ERR_IO; goto cleanup;
        }
    }
    if (cfg->accelerations_file[0]) {
        acc = fopen(cfg->accelerations_file, "wb");
        if (!acc) {
            spody_error_set(err, SPODY_ERR_IO,
                    "cannot open accelerations_file for write: '%s'",
                    cfg->accelerations_file);
            rc = SPODY_ERR_IO; goto cleanup;
        }
        setvbuf(acc, NULL, _IOFBF, 1u << 20);
        if (write_acc_header(acc) < 0) {
            spody_error_set(err, SPODY_ERR_IO,
                    "accelerations header write failed: '%s'",
                    cfg->accelerations_file);
            rc = SPODY_ERR_IO; goto cleanup;
        }
        /* Step mode writes the accepted states themselves: let the RHS
         * keep its breakdown so emit_breakdown need not evaluate the
         * forces again. Fixed mode writes interpolated states. */
        if (cfg->output_mode == SPODY_OUT_STEP)
            w->ctx.rhs_breakdown = &w->rhs_bd;
    }
    if (cfg->events_log[0]) {
        evt = fopen(cfg->events_log, "wb");
        if (!evt) {
            spody_error_set(err, SPODY_ERR_IO,
                    "cannot open events_log for write: '%s'", cfg->events_log);
            rc = SPODY_ERR_IO; goto cleanup;
        }
        /* Events are rare (one per body, max) so no big buffer needed,
         * but a small one keeps the syscall count down on writers. */
        setvbuf(evt, NULL, _IOFBF, 4096);
        if (write_evt_header(evt) < 0) {
            spody_error_set(err, SPODY_ERR_IO,
                    "events_log header write failed: '%s'", cfg->events_log);
            rc = SPODY_ERR_IO; goto cleanup;
        }
    }

    /* ----- event list: always-on IMPACT + opt-in ECLIPSE ----- */
    if ((rc = build_events(cfg, w, &events, &n_events, err)) != SPODY_OK) {
        goto cleanup;
    }

    /* ----- initial sample (both modes) ----- */
    if (emit_trajectory(csv, bin, w, spody_ctx_label(&w->ctx, w->integ.t),
                        w->integ.y) < 0) {
        spody_error_set(err, SPODY_ERR_IO, "write failed on initial record");
        rc = SPODY_ERR_IO; goto cleanup;
    }
    if (acc && emit_breakdown(acc, w, w->integ.t, w->integ.y) < 0) {
        spody_error_set(err, SPODY_ERR_IO,
                "write failed on initial accelerations record");
        rc = SPODY_ERR_IO; goto cleanup;
    }
    if (emit_life_markers(SPODY_EVENT_KIND_INITIAL_STATE,
                          w->integ.t, w->integ.y, events, n_events,
                          &w->ctx, evt, batch_sink) < 0) {
        spody_error_set(err, SPODY_ERR_IO,
                "events_log write failed on initial-state record");
        rc = SPODY_ERR_IO; goto cleanup;
    }

    /* The run ends, and the grid samples sit, on round ET labels (file
     * time ET - et0); spody_ctx_t_of_label turns them into the
     * integrator's t, which is the same number unless it integrates in
     * TT (integrator.time_scale = "tt"). */
    const double t_end = spody_ctx_t_of_label(&w->ctx, cfg->duration_s);
    const double eps   = 1.0e-9;

    /* Adaptive harmonics degree. Both stepping loops below re-pick it
     * right after clipping h and right before the step, which is the
     * only correct place: once per step, so every stage of that step
     * sees the same field. Off, the run keeps the fixed
     * `harmonics_degree` and reproduces earlier outputs bit for bit. */
    const int adapt_hg = cfg->harmonics_adaptive;
    /* no drag and no SRP: no discontinuity to look for, no call per step */
    const int stops    = cfg->discontinuity_stops
                         && (cfg->enable_drag || cfg->enable_srp);
    double t_disc = INFINITY;
    if (stops) {
        w->ctx.disc_contact = INFINITY;
        t_disc = spody_next_force_discontinuity(&w->ctx, &w->integ);
    }

    if (cfg->output_mode == SPODY_OUT_FIXED) {
        const double dt = cfg->output_interval_s;
        /* Grid sample k sits at k * dt, one rounding away from the
         * exact product. Accumulating t_next += dt instead adds one
         * rounding per sample: with a dt that is not a whole number
         * of seconds the grid wanders off its nominal epochs (0.1 ms
         * after a month at dt = 1.1 s) and the sample on the last
         * epoch can be lost to the endpoint record. */
        long long k_next = 1;
        double label_next = dt;
        double t_next   = spody_ctx_t_of_label(&w->ctx, label_next);
        double t_last_emitted = w->integ.t;

        while (w->integ.t < t_end - eps) {
            double h_remain = t_end - w->integ.t;
            if (w->integ.h > h_remain) w->integ.h = h_remain;
            double h_keep = 0.0;
            const int crossing = stops && clip_to_discontinuity(w, t_disc, &h_keep);

            /* A changed degree is a changed vector field: the FSAL
             * derivative the integrator kept from the previous step was
             * evaluated on the old one and must not seed this step. */
            if (adapt_hg
                && spody_adapt_hgdegree(w->integ.t, w->integ.y,
                                        w->integ.h, &w->ctx)) {
                spody_integrator_invalidate_fsal(&w->integ);
            }
            int s = spody_propagate_onestep(&w->integ);
            if (s != SPODY_INTEG_OK) {
                spody_error_set(err, SPODY_ERR_INTERNAL,
                        "integrator failed (rc=%d) at t=%.6g s, h=%.6g s",
                        s, w->integ.t, w->integ.h_old);
                rc = SPODY_ERR_INTERNAL; goto cleanup;
            }
            if (crossing) {
                spody_integrator_invalidate_fsal(&w->integ);
                w->integ.h = h_keep;
            }
            if (stops && next_stop_or_undo(w, &t_disc)) continue;

            /* Events first: a stop-class trigger inside this step caps
             * the grid drain below, so no sample past the impact -- a
             * state inside the body, later than the record that closes
             * the file -- is ever written. */
            int first = -1;
            int ev_rc = check_events(events, n_events, &w->ctx, &w->integ,
                                      evt, batch_sink, &first);
            if (ev_rc < 0) {
                spody_error_set(err, SPODY_ERR_IO,
                        "events_log write failed at t=%.6g s", w->integ.t);
                rc = SPODY_ERR_IO; goto cleanup;
            }
            const double t_stop = (ev_rc > 0) ? events[first].t_trigger
                                              : t_end;

            /* Drain every grid sample that fell into the just-completed
             * interval [t_old, t]. Quintic Hermite dense output on (r, v)
             * with the step's end accelerations: the cubic on r and v
             * alone lost an order on the velocity (3.4 mm/s against the
             * integrator's 15 um/s on a LEO day at rel_tol 1e-9).
             * Strictly before the trigger: a sample landing on it would
             * duplicate the record that closes the file. */
            while (t_next <= w->integ.t + eps && t_next <= t_end + eps
                   && (ev_rc <= 0 || t_next < t_stop - eps)) {
                double y_q[6];
                spody_dense_state_rv6(&w->integ, t_next, y_q);
                if (emit_trajectory(csv, bin, w, label_next, y_q) < 0) {
                    spody_error_set(err, SPODY_ERR_IO,
                            "trajectory write failed at t=%.6g s", t_next);
                    rc = SPODY_ERR_IO; goto cleanup;
                }
                if (acc && emit_breakdown(acc, w, t_next, y_q) < 0) {
                    spody_error_set(err, SPODY_ERR_IO,
                            "accelerations write failed at t=%.6g s", t_next);
                    rc = SPODY_ERR_IO; goto cleanup;
                }
                t_last_emitted = t_next;
                label_next = (double)++k_next * dt;
                t_next = spody_ctx_t_of_label(&w->ctx, label_next);
            }

            /* A stop-class event ended the propagation inside this
             * step: close the output on the trigger state, the physical
             * end of the run, and leave. */
            if (ev_rc > 0) {
                stop_ev = &events[first];
                spody_log_printf(
                    "  %sIMPACT: body NAIF=%d, t=%.3f s, |r|=%.3f km (R=%.3f km)\n",
                    w->log_prefix, events[first].naif_id,
                    spody_ctx_label(&w->ctx, events[first].t_trigger),
                    events[first].distance_at_trigger, events[first].radius_km);
                if (emit_trajectory(csv, bin, w,
                                    spody_ctx_label(&w->ctx, events[first].t_trigger),
                                    events[first].y_trigger) < 0) {
                    spody_error_set(err, SPODY_ERR_IO,
                            "trajectory write failed on impact record");
                    rc = SPODY_ERR_IO; goto cleanup;
                }
                if (acc && emit_breakdown(acc, w,
                                          events[first].t_trigger,
                                          events[first].y_trigger) < 0) {
                    spody_error_set(err, SPODY_ERR_IO,
                            "accelerations write failed on impact record");
                    rc = SPODY_ERR_IO; goto cleanup;
                }
                goto cleanup;   /* normal termination via impact */
            }
        }

        /* If duration_s is not a clean multiple of dt, append the endpoint
         * so the user always sees the final integrator state. */
        if (t_end - t_last_emitted > eps) {
            if (emit_trajectory(csv, bin, w, spody_ctx_label(&w->ctx, w->integ.t),
                                w->integ.y) < 0) {
                spody_error_set(err, SPODY_ERR_IO,
                        "write failed on endpoint record");
                rc = SPODY_ERR_IO; goto cleanup;
            }
            if (acc && emit_breakdown(acc, w,
                                      w->integ.t, w->integ.y) < 0) {
                spody_error_set(err, SPODY_ERR_IO,
                        "accelerations write failed on endpoint record");
                rc = SPODY_ERR_IO; goto cleanup;
            }
        }
    } else {
        /* STEP mode: one record per accepted integrator step. */
        while (w->integ.t < t_end - eps) {
            double h_remain = t_end - w->integ.t;
            if (w->integ.h > h_remain) w->integ.h = h_remain;
            double h_keep = 0.0;
            const int crossing = stops && clip_to_discontinuity(w, t_disc, &h_keep);

            /* A changed degree is a changed vector field: the FSAL
             * derivative the integrator kept from the previous step was
             * evaluated on the old one and must not seed this step. */
            if (adapt_hg
                && spody_adapt_hgdegree(w->integ.t, w->integ.y,
                                        w->integ.h, &w->ctx)) {
                spody_integrator_invalidate_fsal(&w->integ);
            }
            int s = spody_propagate_onestep(&w->integ);
            if (s != SPODY_INTEG_OK) {
                spody_error_set(err, SPODY_ERR_INTERNAL,
                        "integrator failed (rc=%d) at t=%.6g s, h=%.6g s",
                        s, w->integ.t, w->integ.h_old);
                rc = SPODY_ERR_INTERNAL; goto cleanup;
            }
            if (crossing) {
                spody_integrator_invalidate_fsal(&w->integ);
                w->integ.h = h_keep;
            }
            if (stops && next_stop_or_undo(w, &t_disc)) continue;
            /* Events first, for the same reason as in fixed mode: the
             * accepted step that contains a stop-class trigger ends
             * inside the body, and that state must not be the record
             * that closes the file. */
            int first = -1;
            int ev_rc = check_events(events, n_events, &w->ctx, &w->integ,
                                      evt, batch_sink, &first);
            if (ev_rc < 0) {
                spody_error_set(err, SPODY_ERR_IO,
                        "events_log write failed at t=%.6g s", w->integ.t);
                rc = SPODY_ERR_IO; goto cleanup;
            }
            if (ev_rc > 0) {
                stop_ev = &events[first];
                spody_log_printf(
                    "  %sIMPACT: body NAIF=%d, t=%.3f s, |r|=%.3f km (R=%.3f km)\n",
                    w->log_prefix, events[first].naif_id,
                    spody_ctx_label(&w->ctx, events[first].t_trigger),
                    events[first].distance_at_trigger, events[first].radius_km);
                if (emit_trajectory(csv, bin, w,
                                    spody_ctx_label(&w->ctx, events[first].t_trigger),
                                    events[first].y_trigger) < 0) {
                    spody_error_set(err, SPODY_ERR_IO,
                            "trajectory write failed on impact record");
                    rc = SPODY_ERR_IO; goto cleanup;
                }
                if (acc && emit_breakdown(acc, w,
                                          events[first].t_trigger,
                                          events[first].y_trigger) < 0) {
                    spody_error_set(err, SPODY_ERR_IO,
                            "accelerations write failed on impact record");
                    rc = SPODY_ERR_IO; goto cleanup;
                }
                goto cleanup;   /* normal termination via impact */
            }
            if (emit_trajectory(csv, bin, w, spody_ctx_label(&w->ctx, w->integ.t),
                                w->integ.y) < 0) {
                spody_error_set(err, SPODY_ERR_IO,
                        "trajectory write failed at t=%.6g s", w->integ.t);
                rc = SPODY_ERR_IO; goto cleanup;
            }
            if (acc && emit_breakdown(acc, w,
                                      w->integ.t, w->integ.y) < 0) {
                spody_error_set(err, SPODY_ERR_IO,
                        "accelerations write failed at t=%.6g s", w->integ.t);
                rc = SPODY_ERR_IO; goto cleanup;
            }
        }
    }

cleanup:
    /* FINAL_STATE closes every run that terminated normally, whatever
     * ended it: the planned duration, an impact, or a stop-class
     * altitude crossing. A run that died (integrator failure, I/O
     * error) leaves its INITIAL_STATE unmatched on purpose -- that
     * asymmetry is the only in-file trace of a case that did not
     * complete, and post-processing should surface it rather than
     * silently treat the object as having survived the window. */
    if (rc == SPODY_OK
        && emit_life_markers(SPODY_EVENT_KIND_FINAL_STATE,
                             stop_ev ? stop_ev->t_trigger : w->integ.t,
                             stop_ev ? stop_ev->y_trigger : w->integ.y,
                             events, n_events, &w->ctx, evt, batch_sink) < 0) {
        spody_error_set(err, SPODY_ERR_IO,
                "events_log write failed on final-state record");
        rc = SPODY_ERR_IO;
    }
    close_output(csv, cfg->csv_file,           &rc, err);
    close_output(bin, cfg->bin_file,           &rc, err);
    close_output(acc, cfg->accelerations_file, &rc, err);
    close_output(evt, cfg->events_log,         &rc, err);
    w->ctx.rhs_breakdown = NULL;
    free(events);
    return rc;
}
