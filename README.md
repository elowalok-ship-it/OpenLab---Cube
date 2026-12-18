# OpenLab Cube
### An open science-learning project

**Institutional home:** Government Technical College, Ikotun  
**Development team:** Anointed Innovators  
**Theme alignment:** Open Science — Leaving No One Behind

OpenLab Cube is an interactive, locally accessible science-learning platform developed to help learners investigate scientific ideas through observation, measurement and practical activities.

The current prototype brings together four learning areas:

1. **Light intensity investigation** — LDR-based comparisons and BH1750 illuminance readings.
2. **Environmental monitoring** — temperature and relative-humidity readings, including comparison of DHT11 and DHT22 sensors.
3. **Conductance investigation** — comparative investigation of electrical conduction in selected samples. The present prototype should not be treated as a calibrated absolute-conductivity meter.
4. **Digital microscope** — digital specimen viewing, image capture and calibrated image measurement, subject to the stated calibration conditions.

The dashboard is designed to operate locally through the ESP32 access point. Internet access is not required for the local dashboard operation.

## Why we are sharing this project

We want educators, learners, makers and researchers to be able to inspect the project, understand how it was developed, reproduce appropriate parts, identify limitations and contribute improvements. The aim is to make practical science learning more accessible and collaborative.

## Repository contents

- `firmware/` — controller firmware.
- `hardware/` — circuit diagrams, component layout and enclosure/design files.
- `images/` — prototype and module photographs.
- `videos/` — short demonstrations (large videos may be linked from an external video host).
- `learning-resources/` — scientific explanations and learner activities.
- `documentation/` — setup, bill of materials, architecture and limitations.

Some folders are initially empty and will be populated as verified materials are prepared. Do not assume an empty folder represents a completed design package.

## Current prototype status

This repository is an evolving record of the prototype. Before reproducing it, check the exact firmware version, wiring documentation, required libraries and limitations. A feature shown in a photograph or video should not automatically be assumed to be fully calibrated or validated.

## Attribution

Please acknowledge:

**Government Technical College, Ikotun — institutional home**  
**Anointed Innovators — development team**

Individual student and staff contributors will be credited in the project documentation where consent and school approval permit.

## How to contribute

Please read [CONTRIBUTING.md](CONTRIBUTING.md) before proposing changes. Contributions may include code improvements, tested circuit documentation, translations, accessible learning activities, reproducibility reports and carefully documented experiments.

## Licensing

- Software: MIT License (see `LICENSE`).
- Educational text, photographs and videos: intended for CC BY 4.0, subject to confirmation of ownership and permissions for each item.
- Hardware design files: intended for CERN-OHL-S v2 where the team owns the relevant design rights. The applicable licence and notices will be added to each hardware design package before publication.

Third-party libraries, tools, images and components remain subject to their own licences and terms. Do not assume this repository's licences relicense third-party materials.
