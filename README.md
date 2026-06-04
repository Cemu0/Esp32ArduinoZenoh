# Esp32 Arduino Zenoh PlatformIO Example

ESP32 Arduino firmware that connects to a Zenoh network and subscribes to messages on `rt/chatter`. It can receive messages published by any Zenoh-compatible node — including a ROS 2 talker running over the Zenoh RMW middleware.

## Architecture

```
[ROS 2 talker] --> rmw_zenoh_cpp --> Zenoh router --> WiFi --> [ESP32 subscriber]
```

The ESP32 scouts for a Zenoh router on the local network (or you can set a fixed IP), then subscribes to the configured key expression and prints received messages to the serial monitor.

## Requirements

- [PlatformIO](https://platformio.org/) (CLI or VS Code extension)
- ESP32 dev board
- ROS 2 Jazzy on the host machine (for the test described below)

## Setup

### 1. WiFi credentials

Copy the template and fill in your network details:

```bash
cp include/secret.h.template include/secret.h
```

Edit `include/secret.h`:

```c
#define WIFI_SSID     "your-network-name"
#define WIFI_PASSWORD "your-password"
```

`secret.h` is gitignored and never committed.

### 2. Configure the key expression (optional)

In `src/main.cpp`, adjust these defines to match your use case:

```c
#define KEYEXPR "0/chatter/**"       // ROS 2 /chatter topic mapped by rmw_zenoh_cpp
#define MODE    "client"           // "client" to connect to a router, "peer" for P2P
#define LOCATOR ""                 // leave empty to scout, or set e.g. "tcp/192.168.1.100:7447"
```

### 3. Build and flash

```bash
pio run -t upload
pio device monitor
```

## Testing with ROS 2 Jazzy via rmw_zenoh_cpp

### Install the Zenoh RMW

```bash
sudo apt install ros-jazzy-rmw-zenoh-cpp
```

### Before starting — kill any existing ROS 2 daemon

If ROS 2 was previously started with a different RMW (e.g. the default FastDDS), the daemon must be stopped first or it will conflict with rmw_zenoh_cpp:

```bash
pkill -9 -f ros && ros2 daemon stop
```

### Terminal 1 — start the Zenoh router

The Zenoh RMW needs a running router for client-mode connections:

```bash
source /opt/ros/jazzy/setup.bash
ros2 run rmw_zenoh_cpp rmw_zenohd
```

### Terminal 2 — run the ROS 2 talker over Zenoh

```bash
source /opt/ros/jazzy/setup.bash
export RMW_IMPLEMENTATION=rmw_zenoh_cpp
ros2 run demo_nodes_cpp talker
```

### Terminal 3 — run the ROS 2 listener over Zenoh (optional, verify host side)

```bash
source /opt/ros/jazzy/setup.bash
export RMW_IMPLEMENTATION=rmw_zenoh_cpp
ros2 run demo_nodes_cpp listener
```

The ESP32 serial monitor will print the same messages that the ROS 2 listener receives, confirming end-to-end Zenoh connectivity between ROS 2 and the microcontroller.

> **Note:** rmw_zenoh_cpp maps ROS 2 topics to Zenoh key expressions as `rt/<topic_name>`.  
> To subscribe to a different topic, update `KEYEXPR` in `src/main.cpp` accordingly.

## Project structure

```
Esp32ArduinoZenoh/
├── include/
│   ├── secret.h            # WiFi credentials (gitignored, create from template)
│   └── secret.h.template   # Copy this to secret.h
├── src/
│   └── main.cpp            # Arduino sketch — Zenoh pull subscriber
├── platformio.ini
└── README.md
```

## Dependencies

- [zenoh-pico](https://github.com/eclipse-zenoh/zenoh-pico) — fetched automatically by PlatformIO via `lib_deps`
