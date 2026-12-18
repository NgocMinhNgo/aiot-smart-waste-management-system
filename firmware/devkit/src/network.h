#pragma once

// Starts the network task on core 0. It talks to the rest of the firmware only through `shared`.
void startNetworkTask();
