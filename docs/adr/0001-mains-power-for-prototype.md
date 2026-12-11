---
status: accepted
---

# Mains power for the prototype; 30-day battery deferred

The Step 1 brief asked for a battery life of at least 30 days, but the Station keeps Wi-Fi, the camera and on-device inference awake all the time and draws about 4 W, roughly 1080 mA at 3.7 V. Three 18650 cells (8500 mAh, 80% usable) would last about 7 hours, and 30 days at 4 W would need about 2.88 kWh of battery. The prototype therefore runs from a certified mains adapter, and all project wiring stays on its low-voltage side. A battery version is future work: it only becomes plausible with a "sleep, wake on Item" architecture whose whole-board sleep current is around 1 mA (about 90 days; at 10 mA it falls to about 24 days).
