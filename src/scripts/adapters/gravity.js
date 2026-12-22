// ISO gravity host adapter. Embedded with the pinned original by embed_scripts.py.
// Only the final motion-vector assignment quantizes the floating-point history.
const __iso_random = @RANDOM@;
const __iso_invert = @INVERT@;
let __iso_controls = null;
let __iso_history = null;
let __iso_manualHistory = null;

function __iso_clear_gravity() {
    __iso_history = null;
}

export function __iso_update(p) {
    if (!p.customize || (!__iso_random && p.amount === 0) || !__iso_controls?.customize ||
        (__iso_random ? p.automaticEpoch !== __iso_controls.automaticEpoch :
                        p.gestureEpoch !== __iso_controls.gestureEpoch))
        __iso_clear_gravity();
    if (!p.triggerHeld || (!__iso_random && p.amount === 0) || p.triggerPress !== __iso_controls?.triggerPress)
        __iso_manualHistory = null;
    __iso_controls = p;
}

export function glitch_frame(frame) {
    const p = __iso_controls;
    if (!p?.customize)
        return __iso_original_glitch_frame(frame);
    if (!__iso_random && p.amount === 0)
        return;

    const held = __iso_random && p.triggerHeld;
    const automatic = !p.deactivated && p.burstFrame > 0;
    if (__iso_random && p.burstFrame === 1) __iso_history = null;
    if (__iso_random && !automatic && !held) return;
    const field = frame.mv?.forward;
    if (!field)
        return;
    frame.mv.overflow = "truncate";
    const force = (__iso_random ? 5 : 10 * p.amount) * (__iso_invert ? -1 : 1);
    if (!__iso_random || automatic) {
        __iso_history = __iso_accumulate(field, __iso_history, force, !held);
    }
    if (held)
        __iso_manualHistory = __iso_accumulate(field, __iso_manualHistory, force, true);
}

function __iso_accumulate(field, rows, force, writeVectors) {
    if (!rows || rows.length !== field.length)
        rows = new Array(field.length);
    for (let i = 0; i < field.length; ++i) {
        const row = field[i];
        let history = rows[i];
        if (!history || history.length !== row.length) {
            history = new Float64Array(row.length);
            for (let j = 0; j < row.length; ++j)
                history[j] = row[j][1];
            rows[i] = history;
        }
        for (let j = 0; j < row.length; ++j) {
            const mv = row[j];
            const incoming = mv[1];
            // Instant variants preserve their original directional masks.
            if (__iso_random || (__iso_invert ? incoming < 0 : incoming > 0)) {
                if (writeVectors) mv[1] = history[j];
                history[j] += incoming - force;
            }
        }
    }
    return rows;
}
