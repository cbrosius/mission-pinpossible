# Mission PINpossible - Smart Meter PIN Discovery System


This project is an ESP-IDF application designed to automate the process of unlocking smart energy meters (e.g., modern digital electricity meters in Germany) by brute-forcing the PIN. It uses an optical head (like the HICHI-Optik-Head) to simulate button presses and read the SML (Smart Message Language) output to verify success.

## Features

- **Automated PIN Brute-Forcing**: Iterates through a configured range of PINs (0000-9999).
- **Optical Interface**: Uses an IR LED (TX) to send pulses simulating a flashlight button press.
- **SML Validation**: continuously monitors the infrared interface (RX) for SML messages. It detects if the meter has unlocked extended data (e.g., instantaneous power usage) to confirm the correct PIN.
- **Web Interface**: A modern, responsive web UI to control and monitor the process.
    - Real-time status updates (Current PIN, Attempts, Success status).
    - Configuration of timing parameters (pulse duration, delays).
    - Start/Stop controls.
- **Persistent Configuration**: Settings are saved to NVS (Non-Volatile Storage) on the ESP32.

## Hardware Requirements

- **ESP32 Development Board** (or similar ESP-IDF supported SoC).
- **Optical Read/Write Head**:
    - **TX (IR LED)**: Connected to a GPIO (Default: GPIO 21). Used to send signals to the meter.
    - **RX (Phototransistor)**: Connected to a GPIO (Default: GPIO 20). Used to read SML data from the meter.

## Configuration

The application hosts a web server that allows you to configure the following parameters:

### General
- **Start PIN**: The PIN to start trying from (Default: 0).
- **End PIN**: The PIN to stop at (Default: 9999).
- **Meter Type**: Unidirectional or Bidirectional.

### Timings (Critical for reliable operation)
- **Init Delay**: Delay before starting a new PIN attempt (ms).
- **Digit Delay**: Delay between entering digits (ms).
- **Pulse Duration**: Length of a "short" button press (ms).
- **Pulse Gap**: Time between pulses (ms).
- **Long Pulse**: Length of a "long" button press (for confirmation) (ms).
- **PIN Attempt Delay**: Wait time after a failed or finished attempt before retrying (ms).

### Hardware
- **TX GPIO**: Pin number for the IR LED.
- **RX GPIO**: Pin number for the SML Reader.

### WiFi
- **SSID & Password**: set in the wifi_credentials.h file (see wifi_credentials_template.h for an example)

## Usage

1.  **Build and Flash**:
    ```bash
    idf.py build
    idf.py -p COMx flash monitor
    ```
2.  **Connect**:
    -   The device will connect to the configured WiFi (or defaults if not set).
    -   Access the web interface via the device's IP address.
3.  **Start**:
    -   Go to the web interface.
    -   Adjust timings if necessary for your specific meter model.
    -   Click "Start"
    -   Monitor the "Current PIN" and "Last SML Status".
4.  **Success**:
    -   When the correct PIN is found (validated by receiving extended SML data), the process will stop, and the correct PIN will be displayed.

## API Endpoints

The web server provides a simple REST API:

-   `GET /`: Serves the Web UI.
-   `GET /api/status`: Returns current status (PIN, active state, SML status) in JSON.
-   `POST /api/start`: Starts the brute force process. 
    -   Body: `{"start_pin": 1234, "end_pin": 9999}` (optional arguments)
-   `POST /api/stop`: Stops the process.
-   `GET /api/config`: Retrieves current configuration.
-   `POST /api/config`: Updates configuration.

## Development

-   **Main Logic**: `main/pin_brute_force.c` handles the state machine and timing for PIN entry.
-   **SML Parsing**: `main/sml_parser.c` decodes the binary SML stream to find OBIS codes.
-   **Web Server**: `main/web_server.c` handles HTTP requests and serves the static frontend.
