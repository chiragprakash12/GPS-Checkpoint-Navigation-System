# GPS-Checkpoint-Navigation-System
A portable GPS-based checkpoint navigation device using ESP32, NEO-6M GPS and HMC5883L magnetometer.

## Overview

The GPS-Based Checkpoint Navigation System is a portable navigation device developed using the ESP32 microcontroller. It helps users navigate between predefined geographical checkpoints using GPS positioning and digital compass sensing.

The system provides navigation information through a compact OLED display and allows users to enter and manage checkpoints through a locally hosted webpage.

## Features

- GPS-based location detection using NEO-6M.
- Compass heading measurement using HMC5883L.
- Distance and direction calculation to selected checkpoints.
- OLED-based graphical navigation interface.
- Local Wi-Fi webpage for checkpoint management.
- Physical push-button controls.
- Automatic checkpoint progression.
- GPS READY and checkpoint completion indications.
- Rechargeable battery-powered design.

## Hardware Components

- ESP32-WROOM-32
- NEO-6M GPS Module
- HMC5883L Magnetometer
- 0.96-inch SH1106 OLED Display
- Two Push Buttons
- 3.7V Li-ion Battery
- TP4056 Charging Module
- Miniature Slide Switch

## Software and Libraries

- Arduino IDE
- Embedded C/C++
- TinyGPS++
- U8g2
- Wire
- ESP32 Wi-Fi and WebServer Libraries
- HTML, CSS and JavaScript

## Working Principle

The NEO-6M GPS module provides geographical coordinates to the ESP32. The HMC5883L measures magnetic heading, allowing the controller to calculate the direction towards the selected checkpoint.

The ESP32 processes the information and displays navigation details on the OLED screen. Users can enter checkpoint coordinates through a webpage hosted by the ESP32.

When a checkpoint is reached, the system updates its reference location and selects the next pending checkpoint.

## Project Documentation

Refer to the Documentation folder for the project report, circuit diagram, block diagram, flowchart and OLED interface diagram.

## Current Limitations

- GPS accuracy depends on satellite visibility.
- Compass readings can be affected by magnetic interference.
- The current navigation calculation provides straight-line distance rather than actual mapped route distance.
- Offline map-based navigation is not currently implemented.

## Future Improvements

- Integration of route-based distance calculation.
- Improved GPS filtering and compass calibration.
- Offline mapping capabilities.
- Better power optimization.
- Improved enclosure and hardware integration.

## Author

Developed as an academic embedded systems and robotics project.

## License

To be decided.

<img width="1280" height="720" alt="image" src="https://github.com/user-attachments/assets/bd91f5bf-7609-4c13-89d5-b8cdb8897cd4" />
<img width="960" height="1280" alt="image" src="https://github.com/user-attachments/assets/47c500ec-08c3-440a-9689-5bb94bba3eee" />










