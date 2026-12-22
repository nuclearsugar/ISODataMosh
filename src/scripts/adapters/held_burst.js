// The generator wraps the original frame function and its local variables in
// makeBurst(). Each gesture gets a new manual clock; the automatic clock
// continues to advance at the configured Threshold and Length.
let automatic = makeBurst(false, Math.random);
let manual = null;
let lastPress = 0;
let automaticEpoch = 0;
let automaticEnabled = true;
let manualSeed = 1;
function manualRandom() {
    manualSeed ^= manualSeed << 13;
    manualSeed ^= manualSeed >>> 17;
    manualSeed ^= manualSeed << 5;
    return (manualSeed >>> 0) / 4294967296;
}
export function setup(args) { automatic.setup(args); }
export function __iso_update(p) {
    if (p.automaticEpoch !== automaticEpoch) {
        automatic = makeBurst(false, Math.random);
        automaticEpoch = p.automaticEpoch;
    }
    automaticEnabled = !p.deactivated && (!p.customize || p.burstFrame > 0);
    if (automaticEnabled) automatic.update(p);
    if (!p.triggerHeld) {
        manual = null;
        return;
    }
    if (!manual || p.triggerPress !== lastPress) {
        manual = makeBurst(true, manualRandom);
        lastPress = p.triggerPress;
    }
    manual.update(p);
}
export function glitch_frame(frame) {
    if (automaticEnabled) automatic.run(frame, !manual);
    if (manual) manual.run(frame, true);
}
