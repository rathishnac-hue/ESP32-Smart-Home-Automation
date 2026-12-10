# 🏠 ESP32 Smart Home Automation System

An IoT-based Smart Home Automation System developed using an ESP32 microcontroller. The system allows users to control household lighting and door mechanisms while monitoring environmental conditions through sensors and a web-based dashboard.

## 📌 Project Overview

This project aims to improve home convenience, automation, and environmental monitoring using embedded systems and the Internet of Things (IoT).

The ESP32 acts as the main controller, processing sensor data, managing connected devices, and providing a JSON-based API for an external web dashboard.

## ✨ Features

- 💡 **Smart Lighting Control** — Control bedroom, living room, and kitchen lights.
- 🚶 **Occupancy Detection** — Use two IR sensors to estimate the number of people in Bedroom 1.
- 🌡️ **Temperature and Humidity Monitoring** — Measure environmental conditions using a DHT11 sensor.
- ❄️ **Automatic AC Indicator Control** — Control an AC indicator output based on temperature and room occupancy.
- 🔥 **Gas Level Monitoring** — Read gas sensor values and generate a warning when the configured threshold is reached.
- 🔐 **RFID-Based Door Access** — Allow configured RFID cards to trigger the door-lock servo.
- 🚪 **Automatic Door Relocking** — Relock the door after a configured delay.
- 🚗 **Garage Door Control** — Operate a garage model using a servo, a physical push button, or the web API.
- 📟 **LCD Display** — Display the Wi-Fi IP address, temperature, and gas status on a 16×2 I2C LCD.
- 🌐 **Web API Integration** — Expose device status and control endpoints for an external dashboard.
- 📶 **Wi-Fi Connectivity** — Connect the ESP32 to a local Wi-Fi network.

## 🛠️ Hardware Components

- ESP32 development board
- DHT11 temperature and humidity sensor
- MQ-series gas sensor
- Two IR obstacle sensors
- MFRC522 RFID reader and compatible RFID cards
- 16×2 LCD with I2C interface
- Servo motors for the door lock and garage model
- LEDs or compatible relay modules
- Push button
- Resistors and jumper wires
- Breadboard and suitable power supplies

*The exact components depend on the hardware assembled for the project.*

## 💻 Software and Technologies

- Arduino IDE
- C++ (Arduino framework)
- ESP32 Wi-Fi
- HTTP and JSON
- Embedded systems and IoT
- External web dashboard

### Arduino Libraries

- `WiFi.h`
- `WebServer.h`
- `DHT.h`
- `LiquidCrystal_I2C.h`
- `ESP32Servo.h`
- `SPI.h`
- `MFRC522.h`

## ⚙️ Setup Instructions

### 1. Install the Arduino IDE

Install the Arduino IDE and configure ESP32 board support.

### 2. Install the Required Libraries

Install the libraries required by the project using the Arduino IDE Library Manager, where available.

### 3. Configure Wi-Fi and RFID

Create a local `secrets.h` file containing your Wi-Fi credentials and authorized RFID card UIDs.

Use `secrets.example.h` as a template if provided. Never upload your real credentials or private card details to a public repository.

### 4. Configure the Hardware

Connect the sensors, LCD, LEDs or relay modules, RFID reader, and servo motors according to the pin configuration documented in the source code.

Ensure that the power supplies and grounds are connected appropriately.

### 5. Upload the Code

- Select the appropriate ESP32 board.
- Select the correct serial port.
- Upload the Arduino sketch.
- Open the Serial Monitor at **115200 baud** to check startup messages and the assigned IP address.

### 6. Connect the Dashboard

Connect your device and the ESP32 to the appropriate network, then enter the ESP32's local IP address into the external dashboard configured for this project.

## 🔗 API Endpoints

The ESP32 provides the following HTTP endpoints:

| Endpoint | Purpose |
|---|---|
| `/` | Check whether the API server is running |
| `/api/status` | Retrieve sensor readings and device states |
| `/api/light` | Control individual lights |
| `/api/light-test` | Run the light output self-test |
| `/api/living-all` | Control both living room lights |
| `/api/door` | Lock or unlock the door servo |
| `/api/garage` | Open, close, or toggle the garage servo |
| `/api/bedroom1-mode` | Set Bedroom 1 lighting to AUTO or MANUAL |
| `/api/bedroom1-ac` | Control the AC indicator output and its automation mode |

**Note:** These endpoints are part of the current implementation. The control endpoints should be secured with authentication before deployment beyond a trusted development environment.

## 🔒 Security Notes

- Keep `secrets.h` out of version control.
- Use `.gitignore` to exclude private configuration files.
- Do not expose the ESP32 web server directly to the public internet.
- Add authentication and authorization before using door or garage controls in a real environment.
- The gas sensor threshold must be calibrated for the specific sensor and environment. This prototype is not a certified gas or fire safety system.

## 🚀 Future Improvements

- Add authenticated access to the web API.
- Develop a responsive web or mobile dashboard.
- Improve occupancy-counting reliability.
- Add historical sensor data and visualization.
- Introduce notifications for gas-level warnings.
- Improve reliability during Wi-Fi disconnections.
- Add automated testing and better error handling.

## 🎓 Project Purpose

This project provides practical experience with microcontrollers, embedded C++, sensor integration, Wi-Fi communication, HTTP APIs, and IoT-based home automation.

---

**Project Type:** Internet of Things (IoT) / Embedded Systems  
**Platform:** ESP32  
**Language:** C++ (Arduino framework)

