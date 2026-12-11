---
status: accepted
---

# Two boards linked by UART: the camera board classifies, the DevKit runs the Station

The Station needs about 15–17 GPIO: 2 servos, 3 HC-SR04, an item sensor, a LCD over I2C, 2 buttons, 3 LEDs and a buzzer. The ESP32-S3 camera board has very few pins left once the camera and its octal PSRAM are wired. We therefore split the work across two boards:
- the **ESP32-S3 N16R8 + OV3660 board** captures and classifies the Item;
- the **ESP32-WROOM-32 DevKit** drives the servos, sensors, LCD, LEDs and buzzer, and is the only board that talks to the network (Wi-Fi/MQTT telemetry).

The two boards are wired together over UART (TX, RX, GND). A Sort event therefore never depends on Wi-Fi, a broker or a laptop: losing the network only loses telemetry. The split also keeps servo current spikes and noise away from the camera board. We considered one board with a GPIO expander, but rejected it: inference and actuation would then share a single chip, and sorting would stay coupled to the network.

The DevKit owns each Sort event from start to end: it senses the Item, asks the camera board to classify it, checks whether the target Compartment is Full, moves the servos and reports the Sort outcome. The camera board only answers classify requests and knows nothing about servos, Compartments or the network, so it can be built and tested on its own against the request/response contract.
