// Customized automatic frames have already passed the shared native gate.
function __iso_gate(frame) {
    const roll = random() * 100;
    return manual || (__iso_controls?.customize ? __iso_controls.burstFrame > 0 : roll > threshold);
}
