# Hardware and firmware build plan

Agreed on 2026-12-09. The team works hard on it for 1–2 weeks from that date; the demo is about 3 weeks later.

## Order

Riskiest first. Nothing in steps 1–5 waits for the AI work.

1. **Power and one servo on the bench.**
   - Measure the 5 V adapter with a multimeter.
   - Drive one MG996R from the servo rail (`docs/adr/0001-mains-power-for-prototype.md`).
2. **Cardboard body and pan–tilt trial,** following the drawings in `smartbin-v1-drawings-assembly.html`.
   - Buy the second servo and the bearing only after this trial.
3. **Sensors:** the IR item sensor and one HC-SR04 (through its echo divider), then all three HC-SR04s.
4. **Fake camera board.**
   - The ESP32-S3 runs a stub that answers classify requests over UART with a random Label, in the real message format.
   - With it the DevKit can complete a full Sort event, including Full → Rejected and the 2 s timeout → `no_label`.
5. **MQTT telemetry,** following `docs/contracts/mqtt.md`, connected to the backend.
6. **Real model on the camera board,** replacing the stub. Then run the acceptance tests.

The only coupling between the hardware work and the AI work is the UART message format. It has to be fixed early and kept stable.

## AI checkpoint: 2026-12-20

On-chip classification passes if, on the ESP32-S3 inside the real Station:
- it replies in **≤ 1 s**, and
- it labels **≥ 70%** correctly on 30 real Items.

The AI work may refine this threshold.

If it fails, switch to **plan B**:
- The camera board sends the photo over Wi-Fi to a laptop.
- The laptop runs the model and returns the Label.
- The camera board then answers the DevKit over the same UART.

Improving the on-chip version can continue alongside. The DevKit firmware does not change. Plan B makes sorting depend on the network, which goes against ADR-0002, so adopting it requires a new ADR.
