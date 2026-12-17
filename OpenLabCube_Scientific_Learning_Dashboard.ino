
#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include <math.h>
#include <Preferences.h>
#include "DHT.h"
#include <BH1750.h>

// =======================================
// OPENLAB CUBE - FOUR MODULE CONTROLLER
// Working modules:
// 1. LIGHT
// 2. TEMPERATURE AND HUMIDITY
// Planned modules:
// 3. MICROSCOPE
// 4. CONDUCTIVITY
//
// Board: Classic ESP32 DevKit V1 / WROOM
// =======================================

// ---------------- WIFI ACCESS POINT ----------------

const char* apName = "OpenLab-Cube";
const char* apPassword = "openlab123";

// Fixed access-point address used by the dashboard and ESP32-CAM.
IPAddress apIP(192, 168, 4, 1);
IPAddress apGateway(192, 168, 4, 1);
IPAddress apSubnet(255, 255, 255, 0);

WebServer server(80);

// Microscope calibration is stored on the main ESP32, not just in a browser.
Preferences microscopePrefs;
float microscopePixelsPerMm = 40.9259f; // pooled calibration: (205 + 163.33) / (5 + 4)
bool microscopeCalibrationSaved = false;

// ---------------- PIN CONFIGURATION ----------------

// Light module
const int LDR1_COMPARISON_PIN = 34; // 5 mm LDR: comparative resistance/voltage
const int LDR2_COMPARISON_PIN = 35; // 10 mm LDR: comparative resistance/voltage
const int LDR3_DARK_PIN       = 36; // Third LDR: dedicated dark-ON circuit sensor (VP)
const int LED_DARK_ON_PIN = 25; // Dark-ON LED/transistor control output

// Environmental module
const int DHT11_PIN = 27;
const int DHT22_PIN = 32;

// Bio-conductivity module (ADS1115 + two-electrode cell)
const int I2C_SDA_PIN = 21;
const int I2C_SCL_PIN = 22;
const int COND_DRIVE_A = 26;
const int COND_DRIVE_B = 33;
const float COND_SERIES_RESISTOR_OHMS = 10000.0;
const uint8_t ADS1115_ADDRESS = 0x48;  // ADDR connected to GND
Adafruit_ADS1115 ads;
bool adsReady = false;
BH1750 lightMeter;
bool bh1750Ready = false;
float illuminanceLux = NAN;
float conductivityResistance = NAN;
float conductivityMicroSiemens = NAN;
float conductivityCellVoltage = NAN;
float conductivityCurrentmA = NAN;
bool conductivityValid = false;
String conductivityStatus = "ADS1115 not detected";
#define DHT11_TYPE DHT11
#define DHT22_TYPE DHT22

DHT dht11(DHT11_PIN, DHT11_TYPE);
DHT dht22(DHT22_PIN, DHT22_TYPE);

// ---------------- LDR CONFIGURATION ----------------

const float FIXED_RESISTOR = 10000.0;
const float SUPPLY_VOLTAGE = 3.3;

const int BRIGHT_THRESHOLD_MV = 2400;
const int DARK_THRESHOLD_MV   = 500;

// ---------------- LIGHT LIVE VALUES ----------------

int ldr1mV = 0; // 5 mm LDR on GPIO34
int ldr2mV = 0; // 10 mm LDR on GPIO35
int ldr3mV = 0; // Dark-ON control LDR on GPIO36

float ldr1Resistance = 0;
float ldr2Resistance = 0;
float ldr1Current = 0;
float ldr2Current = 0;

int darknessPercent = 0;
int ledBrightness = 0;
bool darkLedState = false;

// ---------------- ENVIRONMENT LIVE VALUES ----------------

float temperatureC = NAN;       // Primary display value: DHT22
float humidityRH = NAN;          // Primary display value: DHT22
float temperatureDHT11 = NAN;
float humidityDHT11 = NAN;
float temperatureDHT22 = NAN;
float humidityDHT22 = NAN;

bool dht11Valid = false;
bool dht22Valid = false;

unsigned long lastDHTRead = 0;
unsigned long environmentSampleSeq = 0;
const unsigned long DHT_INTERVAL = 2500; // DHT22 requires >=2 seconds between reads

// =======================================
// DASHBOARD HTML
// =======================================

const char webpage[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">

<title>OpenLab Cube</title>

<style>

body {
  font-family: Arial, sans-serif;
  background: #eef2f7;
  margin: 0;
  color: #172033;
}

header {
  background: #123b32;
  color: white;
  padding: 18px;
  text-align: center;
}

nav {
  display: grid;
  grid-template-columns: repeat(2, 1fr);
  gap: 8px;
  padding: 12px;
}

button {
  border: 0;
  border-radius: 9px;
  padding: 13px 6px;
  background: #dce5e2;
  font-weight: bold;
}

button.active {
  background: #16794b;
  color: white;
}

main {
  padding: 12px;
}

.panel {
  background: white;
  padding: 16px;
  border-radius: 12px;
  margin-bottom: 12px;
  box-shadow: 0 2px 7px #0001;
}

.grid {
  display: grid;
  grid-template-columns: repeat(2, 1fr);
  gap: 10px;
}

.value {
  font-size: 24px;
  font-weight: bold;
  color: #16794b;
  margin-top: 8px;
}

.environment-value {
  font-size: 30px;
  font-weight: bold;
  color: #16794b;
  margin-top: 8px;
}

.small {
  color: #667085;
  font-size: 13px;
}

.bar {
  height: 14px;
  background: #e5e7eb;
  border-radius: 10px;
  overflow: hidden;
}

.fill {
  height: 100%;
  background: #e6a817;
  width: 0%;
}

canvas { width: 100%; height: 170px; }
table th, table td { padding: 7px 5px; border-bottom: 1px solid #e5e7eb; font-size: 13px; }
input, select { font-size: 16px; border: 1px solid #cbd5e1; border-radius: 7px; margin: 5px 0 10px; }
button { cursor: pointer; margin: 4px 3px 4px 0; }
@media (min-width: 760px) { nav { grid-template-columns: repeat(4, 1fr); } main { max-width: 1100px; margin: auto; } }


.hidden {
  display: none;
}

.status {
  font-weight: bold;
  color: #16794b;
}

.error {
  color: #dc2626;
  font-weight: bold;
}

.environment-card {
  text-align: center;
  padding: 20px 10px;
}

</style>
</head>

<body>

<header>
  <h2>OPENLAB CUBE</h2>
  <div>Modular Science Laboratory</div>
</header>

<nav>

  <button class="active"
    onclick="showModule('light',this)">
    1. LIGHT
  </button>

  <button onclick="showModule('temperature',this)">
    2. TEMPERATURE
  </button>

  <button onclick="showModule('microscope',this)">
    3. MICROSCOPE
  </button>

  <button onclick="showModule('conductivity',this)">
    4. CONDUCTIVITY
  </button>

</nav>

<main>

<!-- ================================= -->
<!-- LIGHT MODULE -->
<!-- ================================= -->

<section id="light">

<details class="panel" open>
  <summary><b>LEARN: Light, resistance and illuminance</b></summary>
  <p><b>Scientific idea:</b> An LDR is a photoresistor. Its resistance generally decreases as incident light increases. In the fitted voltage divider (3.3 V → LDR → ADC junction → 10 kΩ → GND), the ADC-node voltage normally rises as the LDR receives more light.</p>
  <p><b>Two different measurements:</b> The LDR circuit gives voltage and calculated resistance for comparing light response. The BH1750 is a digital illuminance sensor and reports lux (lx), a measure of illuminance. LDR voltage or resistance is not itself a lux reading.</p>
  <p><b>Equations:</b> For this divider, R(LDR) = 10,000 × (3300 / V<sub>mV</sub> − 1) Ω; divider current I = V<sub>node</sub> / 10,000 Ω. These calculations assume the stated resistor arrangement and a 3.3 V supply.</p>
  <p><b>Practical:</b> Shine the same torch at the same distance on each LDR, then cover each sensor. Record voltage, resistance and lux. Explain why two LDR sizes may respond differently. The Dark-ON circuit is a separate threshold-switching demonstration.</p>
  <p><b>Think:</b> Why can the LDR resistance change while the lux reading stays nearly constant if the torch position is unchanged?</p>
</details>

<div class="panel">
  <h3>Light Investigation</h3>
  <div class="small">
    Analogue LDR and automatic lighting experiment
  </div>
  <p>Connection:
    <span class="status">ESP32 online</span>
  </p>
  <div class="small">LDR 1 (5 mm): GPIO34 | LDR 2 (10 mm): GPIO35 | LDR 3 (Dark-ON control): GPIO36 (VP) | LED: GPIO25</div>
</div>

<div class="grid">

<div class="panel">
  <div class="small">BH1750 illuminance</div>
  <div class="value" id="luxValue">-- lx</div>
  <div class="small" id="luxStatus">Digital lux sensor status: checking</div>
</div>

<div class="panel">
  <div class="small">LDR 1 (5 mm) resistance</div>
  <div class="value" id="resistance">--</div>
</div>

<div class="panel">
  <div class="small">LDR 1 (5 mm) divider current</div>
  <div class="value" id="current">--</div>
</div>

<div class="panel">
  <div class="small">LDR 2 (10 mm) resistance</div>
  <div class="value" id="resistance2">--</div>
</div>

<div class="panel">
  <div class="small">LDR 2 (10 mm) divider current</div>
  <div class="value" id="current2">--</div>
</div>

<div class="panel">
  <div class="small">LDR 1 voltage</div>
  <div class="value" id="voltage1">--</div>
</div>

<div class="panel">
  <div class="small">LDR 2 (10 mm) voltage</div>
  <div class="value" id="voltage2">--</div>
</div>

<div class="panel">
  <div class="small">LDR 3 voltage (Dark-ON control)</div>
  <div class="value" id="voltage3">--</div>
</div>

</div>

<div class="panel">
  <h3>Automatic Dark Light</h3>

  <div class="small">Darkness detected</div>

  <div class="value" id="darkness">--%</div>

  <div class="bar">
    <div class="fill" id="darkbar"></div>
  </div>

  <p>LED output:
    <b id="brightness">--%</b>
  </p>

  <p>LED status:
    <b id="ledstatus">--</b>
  </p>
</div>

<div class="panel">
  <h3>LDR 1 (5 mm) Resistance Graph</h3>

  <canvas id="chart" width="600" height="250"></canvas>

  <div class="small">
    Live resistance readings over time
  </div>
</div>

<div class="panel">
  <h3>LDR comparison: live experiment</h3>
  <p class="small">Relative light response only. This system is not calibrated in lux. The resistance/current calculations assume each divider is wired 3.3 V → LDR → ADC junction → 10 kΩ → GND.</p>
  <table style="width:100%;border-collapse:collapse" id="ldrCompareTable">
    <thead><tr><th align="left">Measurement</th><th>LDR1 (5 mm)</th><th>LDR2 (10 mm)</th></tr></thead>
    <tbody>
      <tr><td>ADC voltage</td><td id="cmpV1">--</td><td id="cmpV2">--</td></tr>
      <tr><td>Resistance</td><td id="cmpR1">--</td><td id="cmpR2">--</td></tr>
      <tr><td>Divider current</td><td id="cmpI1">--</td><td id="cmpI2">--</td></tr>
      <tr><td>Divider output (% of 3.3 V)</td><td id="cmpL1">--</td><td id="cmpL2">--</td></tr>
    </tbody>
  </table>
  <p class="small">With this divider orientation, more light normally lowers LDR resistance and raises the ADC-node voltage. Actual response depends on the LDR characteristics and geometry.</p>
</div>
<div class="panel">
  <h3>Comparison graph – resistance over time</h3>
  <canvas id="ldrCompareChart" width="700" height="260"></canvas>
  <p class="small">Both sensors are plotted together. Use the same light source and distance for a fair comparison.</p>
  <button onclick="exportCSV('light')">Export light data (CSV)</button>
</div>
<div class="panel">
  <h3>Dark-ON output history</h3>
  <p>Actual LED/transistor output state: <b id="darkActualState">--</b></p>
  <canvas id="darkStateChart" width="700" height="180"></canvas>
  <p class="small">The step trace records the actual GPIO25 output state, not just the analogue darkness estimate.</p>
</div>
<div class="panel">
  <h3>Experiment Instructions</h3>

  <ol>
    <li>Shine a torch on LDR 1.</li>
    <li>Observe its resistance and current.</li>
    <li>Cover LDR 1 and observe the changes.</li>
    <li>Shine the same light on LDR 1 (5 mm) and LDR 2 (10 mm), then compare their voltages, calculated resistances and divider currents.</li>
    <li>Cover each comparison LDR separately and observe how its readings change.</li>
    <li>Shine light on LDR 3 to make the Dark-ON LED switch OFF.</li>
    <li>Cover LDR 3 to make the Dark-ON LED switch ON.</li>
  </ol>
</div>

</section>


<!-- ================================= -->
<!-- TEMPERATURE AND HUMIDITY MODULE -->
<section id="temperature" class="hidden">

<details class="panel">
  <summary><b>LEARN: Temperature and relative humidity</b></summary>
  <p><b>Temperature</b> describes how hot or cold the air is and is displayed in degrees Celsius (°C). <b>Relative humidity (RH)</b> is the percentage of water vapour present in air compared with the maximum amount the air could hold at the same temperature.</p>
  <p><b>Scientific relationship:</b> Relative humidity depends on both water-vapour content and temperature. If air is warmed without adding or removing water vapour, its relative humidity generally decreases; cooling it generally increases RH until saturation may be reached.</p>
  <p><b>Investigation:</b> Place the DHT11 and DHT22 close together in the same air. Record both readings and calculate ΔT = T<sub>22</sub> − T<sub>11</sub> and ΔRH = RH<sub>22</sub> − RH<sub>11</sub>. A difference is a comparison, not proof that either sensor is correct. DHT22 is the primary display sensor in this setup; do not average the two.</p>
  <p><b>Think:</b> If temperature rises while the amount of water vapour stays the same, what usually happens to relative humidity, and why?</p>
</details>

<div class="panel">
  <h3>Environmental Monitor</h3>
  <div class="small">Dual-sensor comparison: DHT22 (primary) and DHT11 (reference)</div>
  <p>DHT22 status: <span id="dht22status" class="status">Waiting for reading...</span></p>
  <p>DHT11 status: <span id="dht11status" class="status">Waiting for reading...</span></p>
</div>

<div class="panel">
  <h3>DHT22 – Primary Environmental Reading</h3>
  <div class="grid">
    <div class="panel environment-card">
      <div class="small">Temperature</div>
      <div class="environment-value" id="temperatureValue">-- °C</div>
      <div class="small">Degrees Celsius</div>
    </div>
    <div class="panel environment-card">
      <div class="small">Relative Humidity</div>
      <div class="environment-value" id="humidityValue">-- %</div>
      <div class="small">Percentage relative humidity</div>
    </div>
  </div>
</div>

<div class="panel">
  <h3>DHT11 – Comparison Reading</h3>
  <div class="grid">
    <div class="panel environment-card">
      <div class="small">Temperature</div>
      <div class="environment-value" id="temperature11Value">-- °C</div>
    </div>
    <div class="panel environment-card">
      <div class="small">Relative Humidity</div>
      <div class="environment-value" id="humidity11Value">-- %</div>
    </div>
  </div>
</div>

<div class="panel">
  <h3>Sensor Comparison</h3>
  <p>Temperature difference (DHT22 − DHT11): <b id="tempDifference">-- °C</b></p>
  <p>Humidity difference (DHT22 − DHT11): <b id="humidityDifference">-- %RH</b></p>
  <p class="small">Differences show how the two sensors compare; they do not by themselves establish which sensor is correct.</p>
</div>

<div class="panel">
  <h3>Environmental Observations (based on DHT22)</h3>
  <p>Temperature: <b id="tempObservation">Waiting for sensor...</b></p>
  <p>Humidity: <b id="humidityObservation">Waiting for sensor...</b></p>
  <p class="small">These are simple observations, not medical or laboratory safety classifications.</p>
</div>

<div class="panel">
  <h3>Experiment Instructions</h3>
  <ol>
    <li>Place both sensors close together in the same room, without touching each other.</li>
    <li>Record both temperature and humidity readings.</li>
    <li>Compare the readings and calculate their differences.</li>
    <li>Repeat in another room and at another time of day.</li>
    <li>Keep both sensors away from direct sunlight, heaters and fan airflow.</li>
  </ol>
</div>

<div class="panel">
  <h3>Timestamped environmental log</h3>
  <p class="small">One row is saved for each new sensor acquisition, not for every dashboard refresh. Times use the phone/computer clock.</p>
  <div style="overflow-x:auto"><table style="width:100%;border-collapse:collapse" id="envLogTable"><thead><tr><th>Time</th><th>DHT22 °C</th><th>DHT11 °C</th><th>Δ °C</th><th>DHT22 %RH</th><th>DHT11 %RH</th><th>Δ %RH</th></tr></thead><tbody></tbody></table></div>
  <p id="envSummary" class="small">Waiting for measurements.</p>
  <button onclick="exportCSV('environment')">Export environmental log (CSV)</button>
  <button onclick="clearLog('environment')">Clear environmental log</button>
</div>
<div class="panel">
  <div class="small">DHT11 data pin: GPIO27</div>
  <div class="small">DHT22 data pin: GPIO32</div>
  <div class="small">Reading interval: 2.5 seconds</div>
</div>
</section>


<!-- MICROSCOPE MODULE -->
<!-- ================================= -->

<section id="microscope" class="hidden">

<details class="panel">
  <summary><b>LEARN: Digital microscopy and image measurement</b></summary>
  <p><b>Image formation:</b> The lens forms an optical image; the camera sensor converts it into pixels. Digital zoom enlarges displayed pixels but does not reveal additional optical detail. Resolution is the ability to distinguish nearby details, not simply the number of pixels.</p>
  <p><b>Calibration:</b> Keep the lens, focus, camera position, image resolution and specimen plane unchanged. Place a known ruler length in the same plane. Calculate scale = reference pixels ÷ reference length (mm). Current provisional pooled scale: about 40.93 pixels/mm.</p>
  <p><b>Measurement:</b> Specimen dimension (mm) = measured image distance (pixels) ÷ pixels per mm. Measure between visible endpoints/edges. The result is an estimated image-plane dimension; focus, perspective, edge selection and calibration affect accuracy.</p>
  <p><b>Magnification is different:</b> displayed magnification = physical size of the displayed image ÷ actual specimen size. Browser zoom and screen size change displayed magnification. Pixel calibration alone does not establish optical magnification.</p>
  <p><b>Practical:</b> Capture Leaf A, Leaf B or another specimen; identify visible structures; calibrate with the ruler; measure a visible length and width; save the specimen record.</p>
  <p><b>Think:</b> Why must the ruler and specimen be at the same height/focus plane?</p>
</details>

<div class="panel">
  <h3>Digital Microscope</h3>
  <p class="small">General-purpose specimen examination using the ESP32-CAM. Add leaves or any other sample; each specimen is recorded separately.</p>
  <label for="cameraUrl">Camera stream URL</label>
  <input id="cameraUrl" type="url" value="http://192.168.4.50:81/stream"
    style="width:100%;box-sizing:border-box;padding:10px;margin:8px 0;border:1px solid #cbd5e1;border-radius:8px">
  <button onclick="connectCamera()">Connect camera</button>
  <p id="cameraStatus" class="small">Camera status: not checked. Camera address: 192.168.4.50</p>
</div>

<div class="panel">
  <img id="cameraFeed" alt="ESP32-CAM live feed"
    style="width:100%;min-height:180px;object-fit:contain;background:#111827;border-radius:8px">
  <p class="small">Live stream: 192.168.4.50:81. Camera status is checked on port 80.</p>
  <button onclick="captureMicroscopeFrame()">Capture specimen image</button>
  <p id="captureStatus" class="small">Use the camera capture endpoint to open a still image in a new tab.</p>
</div>

<div class="panel">
  <h3>Microscope scale calibration</h3>
  <p class="small">Place the ruler and specimen at the same height and focus plane. Keep camera position, lens, focus and image resolution unchanged. Calibration estimates image-plane dimensions; it is not a measurement of optical magnification.</p>
  <p>Current scale: <b id="currentScaleValue">40.93 pixels/mm</b></p>
  <p id="calibrationStatus" class="small">Loading saved calibration...</p>
  <label for="knownLengthMm">Known reference length (mm)</label>
  <input id="knownLengthMm" type="number" min="0.001" step="any" value="5" style="width:100%;padding:10px;box-sizing:border-box">
  <label for="knownLengthPx">Reference length on image (pixels)</label>
  <input id="knownLengthPx" type="number" min="1" step="any" value="205" style="width:100%;padding:10px;box-sizing:border-box">
  <button onclick="calibrateMicroscope()">Calculate and save calibration</button>
  <p id="calibrationResult">Provisional calibration: 40.93 pixels/mm.</p>
  <p class="small">Recalibrate whenever the camera/lens position, focus, resolution or specimen-plane height changes.</p>
</div>

<div class="panel">
  <h3>Specimen examination and measurement</h3>
  <label for="specimenId">Specimen ID</label>
  <input id="specimenId" type="text" maxlength="24" placeholder="e.g. L01" value="L01" style="width:100%;padding:10px;box-sizing:border-box">
  <label for="specimenName">Specimen name / type</label>
  <input id="specimenName" type="text" maxlength="50" placeholder="e.g. Leaf A" value="Leaf A" style="width:100%;padding:10px;box-sizing:border-box">
  <label for="specimenObservation">Visible features / observations</label>
  <textarea id="specimenObservation" maxlength="300" rows="3" placeholder="Describe visible veins, texture, fibres, particles or other features" style="width:100%;padding:10px;box-sizing:border-box"></textarea>
  <p class="small">Measure a straight-line distance on the captured image in pixels. For a curved specimen, measure shorter straight segments or use a suitable image-analysis method; do not treat a single straight line as the curved length.</p>
  <label for="specimenLengthPx">Specimen length (pixels)</label>
  <input id="specimenLengthPx" type="number" min="0" step="any" placeholder="Enter measured length in pixels" style="width:100%;padding:10px;box-sizing:border-box">
  <label for="specimenWidthPx">Specimen width (pixels)</label>
  <input id="specimenWidthPx" type="number" min="0" step="any" placeholder="Enter measured width in pixels" style="width:100%;padding:10px;box-sizing:border-box">
  <button onclick="calculateSpecimenMeasurements()">Calculate dimensions</button>
  <p id="specimenResult">Load calibration, then enter pixel measurements.</p>
  <button onclick="saveSpecimenRecord()" style="background:#16794b;color:white">Save specimen record</button>
  <p id="specimenSaveStatus" class="small">Records are saved in this browser on this device.</p>
</div>

<div class="panel">
  <h3>Specimen register</h3>
  <div style="overflow-x:auto"><table id="specimenTable" style="width:100%;border-collapse:collapse">
    <thead><tr><th align="left">Date/time</th><th>ID</th><th>Specimen</th><th>Length (mm)</th><th>Width (mm)</th><th>Scale (px/mm)</th><th>Observation</th></tr></thead>
    <tbody></tbody>
  </table></div>
  <p id="specimenSummary" class="small">No specimen records saved yet.</p>
  <button onclick="exportMicroscopeCSV()">Export specimen records (CSV)</button>
  <button onclick="clearSpecimenRecords()">Clear specimen records</button>
</div>

</section>


<!-- ================================= -->
<!-- BIO-CONDUCTIVITY MODULE -->
<!-- ================================= -->

<section id="conductivity" class="hidden">

<details class="panel">
  <summary><b>LEARN: Electrical resistance and conductance in samples</b></summary>
  <p><b>Scientific idea:</b> Dissolved ions can carry electric charge through a liquid. Resistance (R) describes opposition to current; conductance (G) is its reciprocal: G = 1/R. The dashboard reports a calculated conductance in microsiemens (µS) from the two-electrode cell.</p>
  <p><b>Interpretation:</b> Under the same electrode spacing, immersion depth, sample volume, temperature and measurement procedure, a higher conductance reading indicates that the tested cell/sample combination allowed more current for the applied measurement conditions.</p>
  <p><b>Important distinction:</b> Conductance (µS) is not conductivity (µS/cm or mS/cm). Absolute conductivity requires a validated cell constant and calibration with a known conductivity standard. This current setup is for comparative conductance investigations; do not present its µS display as calibrated absolute conductivity.</p>
  <p><b>Fair test:</b> Keep electrode geometry and sample preparation constant, rinse electrodes between samples, avoid electrode contact, and repeat each sample at least three times. Record actual visible changes separately from electrical readings.</p>
  <p><b>Think:</b> Why would changing the distance between electrodes affect the reading even if the sample itself did not change?</p>
</details>

<div class="panel">
  <h3>Bio-conductivity Investigation</h3>
  <p class="small">Two identical stainless-steel electrodes measure comparative electrical conductance in prepared sample extracts. The controller reverses excitation polarity to reduce electrode polarization.</p>
  <p>ADS1115 status: <b id="adsStatus">Checking...</b></p>
  <label for="sampleName">Sample being tested</label>
  <select id="sampleName" style="width:100%;padding:11px;margin-top:8px;border:1px solid #cbd5e1;border-radius:8px">
    <option value="Lime">Lime</option>
    <option value="Tomato">Tomato</option>
    <option value="Cassava">Cassava</option>
    <option value="Pineapple">Pineapple</option>
    <option value="Irish potato">Irish potato</option>
    <option value="Water control">Water control</option>
    <option value="Other">Other sample</option>
  </select>
  <label for="sampleId">Sample ID / material description</label>
  <input id="sampleId" type="text" maxlength="40" placeholder="e.g. Material A – lime extract" style="width:100%;padding:10px;box-sizing:border-box;margin-top:6px">
  <label for="trialNumber">Trial number</label>
  <input id="trialNumber" type="number" min="1" max="99" value="1" style="width:100%;padding:10px;box-sizing:border-box;margin-top:6px">
  <label for="electroObservation">Electrochemical / visual observation</label>
  <select id="electroObservation" style="width:100%;padding:10px;box-sizing:border-box;margin-top:6px">
    <option value="No visible change observed">No visible change observed</option>
    <option value="Bubbles observed">Bubbles observed</option>
    <option value="Electrode discoloration">Electrode discoloration</option>
    <option value="Sample colour changed">Sample colour changed</option>
    <option value="Deposits on electrode">Deposits on electrode</option>
    <option value="Other / describe in notes">Other / describe in notes</option>
  </select>
  <label for="electroNotes">Additional observation notes</label>
  <input id="electroNotes" type="text" maxlength="100" placeholder="Describe what you actually observed" style="width:100%;padding:10px;box-sizing:border-box;margin-top:6px">
  <button onclick="measureConductivity()" style="margin-top:10px;width:100%;background:#16794b;color:white">Measure sample now</button>
  <p id="conductivityMessage" class="small">Keep electrode spacing and immersion depth the same for every sample.</p>
</div>

<div class="grid">
  <div class="panel">
    <div class="small">Sample resistance</div>
    <div class="value" id="sampleResistance">--</div>
  </div>
  <div class="panel">
    <div class="small">Relative conductance</div>
    <div class="value" id="sampleConductance">--</div>
  </div>
  <div class="panel">
    <div class="small">Measurement status</div>
    <div class="value" id="sampleValidity" style="font-size:18px">WAITING</div>
  </div>
  <div class="panel">
    <div class="small">Selected sample</div>
    <div class="value" id="sampleDisplayed" style="font-size:18px">--</div>
  </div>
</div>

<div class="panel">
  <h3>Comparative Conductance Graph</h3>
  <canvas id="conductivityChart" width="600" height="260"></canvas>
  <p class="small">The graph shows measured relative conductance in µS. These are comparative readings, not calibrated conductivity in mS/cm.</p>
</div>

<div class="panel">
  <h3>Conductivity experiment data log</h3>
  <p class="small">Electrical readings are sensor-derived. Electrochemical effects are learner observations and must not be inferred from the electrical readings alone.</p>
  <div style="overflow-x:auto"><table style="width:100%;border-collapse:collapse" id="condLogTable"><thead><tr><th>Time</th><th>Sample / ID</th><th>Trial</th><th>Voltage (V)</th><th>Current (mA)</th><th>Resistance (kΩ)</th><th>Relative G (µS)</th><th>Observation</th></tr></thead><tbody></tbody></table></div>
  <p id="condSummary" class="small">No conductivity measurements recorded yet.</p>
  <button onclick="exportCSV('conductivity')">Export conductivity log (CSV)</button>
  <button onclick="clearLog('conductivity')">Clear conductivity log</button>
</div>
<div class="panel">
  <h3>Fair-test procedure</h3>
  <ol>
    <li>Prepare and label each sample extract consistently.</li>
    <li>Rinse both stainless-steel electrodes with clean water between samples.</li>
    <li>Keep electrode spacing, immersed length and sample volume constant.</li>
    <li>Place both electrodes in the sample without allowing them to touch.</li>
    <li>Press Measure sample now and record the displayed conductance.</li>
    <li>Repeat each sample at least three times and compare the average.</li>
  </ol>
  <p class="small"><b>Important:</b> This module measures comparative conductance. Do not describe the displayed value as absolute conductivity until the cell has been calibrated with a conductivity standard and a cell constant.</p>
</div>

</section>

</main>


<script>

// =======================================
// OPENLAB CUBE DASHBOARD LOGIC
// Logs are stored in this browser's localStorage.
// =======================================
const STORE_KEYS = { light:'olc_light_v2', environment:'olc_env_v2', conductivity:'olc_cond_v2', dark:'olc_dark_v2', microscope:'olc_microscope_v1' };
const readStore = key => { try { return JSON.parse(localStorage.getItem(key)||'[]'); } catch(e) { return []; } };
const writeStore = (key, rows) => localStorage.setItem(key, JSON.stringify(rows));
const stamp = () => new Date().toLocaleString();
let lightRows=readStore(STORE_KEYS.light), envRows=readStore(STORE_KEYS.environment), condRows=readStore(STORE_KEYS.conductivity), darkRows=readStore(STORE_KEYS.dark);
let lastEnvSeq=-1, lastLedState=null, cameraActive=false, pixelsPerMm=40.9259;
let microscopeRows=readStore(STORE_KEYS.microscope);
let lightHistory1=[], lightHistory2=[], darkHistory=[];

function showModule(name, button) {
  document.querySelectorAll('main section').forEach(section=>section.classList.add('hidden'));
  document.getElementById(name).classList.remove('hidden');
  document.querySelectorAll('nav button').forEach(b=>b.classList.remove('active'));
  if(button) button.classList.add('active');
  if(name==='microscope'){connectCamera();loadMicroscopeCalibration();renderMicroscopeLog();} else disconnectCamera();
  if(name==='conductivity') document.getElementById('adsStatus').textContent='Ready for measurement';
  if(name==='light') { drawLdrCompare(); drawDarkState(); }
  if(name==='temperature') renderEnvironmentLog();
}

function resistanceText(r) { return r>=1000000?(r/1000000).toFixed(2)+' MΩ':(r/1000).toFixed(2)+' kΩ'; }
function drawLineChart(id, a, b, labelA, labelB) {
  const c=document.getElementById(id); if(!c)return; const x=c.getContext('2d'),w=c.width,h=c.height;
  x.clearRect(0,0,w,h); x.strokeStyle='#94a3b8'; x.beginPath(); x.moveTo(42,12); x.lineTo(42,h-28); x.lineTo(w-10,h-28); x.stroke();
  const all=a.concat(b).filter(Number.isFinite); if(all.length<2)return;
  const lo=Math.min(...all), hi=Math.max(...all), range=Math.max(hi-lo,1);
  [[a,'#16794b'],[b,'#2563eb']].forEach(([arr,color])=>{ if(arr.length<2)return; x.strokeStyle=color;x.lineWidth=2.5;x.beginPath();arr.forEach((v,i)=>{const px=42+i*(w-55)/Math.max(1,49),py=h-28-(v-lo)/range*(h-48);i?x.lineTo(px,py):x.moveTo(px,py);});x.stroke(); });
  x.font='13px Arial';x.fillStyle='#16794b';x.fillText(labelA,50,14);x.fillStyle='#2563eb';x.fillText(labelB,160,14);
}
function drawLdrCompare(){drawLineChart('ldrCompareChart',lightHistory1,lightHistory2,'LDR1 5mm Ω','LDR2 10mm Ω');}
function drawDarkState(){const c=document.getElementById('darkStateChart');if(!c)return;const x=c.getContext('2d'),w=c.width,h=c.height;x.clearRect(0,0,w,h);x.strokeStyle='#94a3b8';x.beginPath();x.moveTo(42,15);x.lineTo(42,h-25);x.lineTo(w-10,h-25);x.stroke();x.fillStyle='#64748b';x.fillText('ON',8,35);x.fillText('OFF',5,h-35);if(!darkHistory.length)return;x.strokeStyle='#d97706';x.lineWidth=3;x.beginPath();darkHistory.slice(-50).forEach((p,i)=>{let xx=42+i*(w-55)/Math.max(1,49), yy=p.on?32:h-32;if(i===0)x.moveTo(xx,yy);else{x.lineTo(xx,darkHistory.slice(-50)[i-1].on?32:h-32);x.lineTo(xx,yy);}});x.stroke();}

async function updateDashboard(){try{const r=await fetch('/api/light',{cache:'no-store'});const d=await r.json();
  document.getElementById('luxValue').textContent=(d.bh1750Ready&&d.lux>=0)?Number(d.lux).toFixed(1)+' lx':'-- lx';
  document.getElementById('luxStatus').textContent=d.bh1750Ready?'BH1750 connected':'BH1750 not detected - LDR comparison remains available';
  document.getElementById('resistance').textContent=resistanceText(d.resistance);document.getElementById('current').textContent=d.current_mA.toFixed(3)+' mA';
  document.getElementById('resistance2').textContent=resistanceText(d.resistance2);document.getElementById('current2').textContent=d.current2_mA.toFixed(3)+' mA';
  document.getElementById('voltage1').textContent=d.voltage1.toFixed(3)+' V';document.getElementById('voltage2').textContent=d.voltage2.toFixed(3)+' V';document.getElementById('voltage3').textContent=d.voltage3.toFixed(3)+' V';
  document.getElementById('darkness').textContent=d.darkness+'%';document.getElementById('darkbar').style.width=d.darkness+'%';document.getElementById('brightness').textContent=d.brightness+'%';
  const led=!!d.ledOn;document.getElementById('ledstatus').textContent=led?'ON':'OFF';document.getElementById('darkActualState').textContent=led?'ON':'OFF';
  document.getElementById('cmpV1').textContent=d.voltage1.toFixed(3)+' V';document.getElementById('cmpV2').textContent=d.voltage2.toFixed(3)+' V';document.getElementById('cmpR1').textContent=resistanceText(d.resistance);document.getElementById('cmpR2').textContent=resistanceText(d.resistance2);document.getElementById('cmpI1').textContent=d.current_mA.toFixed(3)+' mA';document.getElementById('cmpI2').textContent=d.current2_mA.toFixed(3)+' mA';
  document.getElementById('cmpL1').textContent=(d.voltage1/3.3*100).toFixed(1)+'% divider output';document.getElementById('cmpL2').textContent=(d.voltage2/3.3*100).toFixed(1)+'% divider output';
  lightHistory1.push(d.resistance);lightHistory2.push(d.resistance2);if(lightHistory1.length>50)lightHistory1.shift();if(lightHistory2.length>50)lightHistory2.shift();drawLdrCompare();
  const row={time:stamp(),v1:d.voltage1,v2:d.voltage2,r1:d.resistance,r2:d.resistance2,i1:d.current_mA,i2:d.current2_mA,ledOn:led,darkness:d.darkness};lightRows.push(row);if(lightRows.length>1000)lightRows.shift();writeStore(STORE_KEYS.light,lightRows);
  if(lastLedState===null||lastLedState!==led){darkHistory.push({time:stamp(),on:led});darkRows.push({time:stamp(),on:led,ldr3V:d.voltage3});if(darkHistory.length>50)darkHistory.shift();if(darkRows.length>1000)darkRows.shift();writeStore(STORE_KEYS.dark,darkRows);lastLedState=led;drawDarkState();}
 }catch(e){console.log('Light controller not responding');}}

function renderEnvironmentLog(){const body=document.querySelector('#envLogTable tbody');if(!body)return;body.innerHTML='';envRows.slice(-100).reverse().forEach(r=>{const tr=document.createElement('tr');[r.time,r.t22,r.t11,r.dt,r.h22,r.h11,r.dh].forEach(v=>{const td=document.createElement('td');td.textContent=v??'—';tr.appendChild(td);});body.appendChild(tr);});if(envRows.length){const vals=envRows.filter(r=>r.t22!==null);const avg=vals.length?vals.reduce((a,r)=>a+r.t22,0)/vals.length:NaN;document.getElementById('envSummary').textContent=`${envRows.length} saved readings. DHT22 average temperature: ${Number.isFinite(avg)?avg.toFixed(1)+' °C':'not available'}.`;}}
async function updateEnvironment(){try{const r=await fetch('/api/environment',{cache:'no-store'}),d=await r.json();const setStatus=(id,v)=>{const e=document.getElementById(id);e.textContent=v?'CONNECTED - Reading successfully':'Reading error - check wiring/sensor';e.className=v?'status':'error';};setStatus('dht22status',d.dht22Valid);setStatus('dht11status',d.dht11Valid);
  document.getElementById('temperatureValue').textContent=d.dht22Valid?d.temperatureDHT22.toFixed(1)+' °C':'-- °C';document.getElementById('humidityValue').textContent=d.dht22Valid?d.humidityDHT22.toFixed(1)+' %':'-- %';document.getElementById('temperature11Value').textContent=d.dht11Valid?d.temperatureDHT11.toFixed(1)+' °C':'-- °C';document.getElementById('humidity11Value').textContent=d.dht11Valid?d.humidityDHT11.toFixed(1)+' %':'-- %';
  if(d.dht22Valid&&d.dht11Valid){const dt=d.temperatureDHT22-d.temperatureDHT11,dh=d.humidityDHT22-d.humidityDHT11;document.getElementById('tempDifference').textContent=dt.toFixed(1)+' °C';document.getElementById('humidityDifference').textContent=dh.toFixed(1)+' %RH';
    if(d.sampleSeq!==lastEnvSeq){envRows.push({time:stamp(),t22:d.temperatureDHT22.toFixed(1),t11:d.temperatureDHT11.toFixed(1),dt:dt.toFixed(1),h22:d.humidityDHT22.toFixed(1),h11:d.humidityDHT11.toFixed(1),dh:dh.toFixed(1)});if(envRows.length>1000)envRows.shift();writeStore(STORE_KEYS.environment,envRows);lastEnvSeq=d.sampleSeq;renderEnvironmentLog();}
  }else{document.getElementById('tempDifference').textContent='-- (both sensors required)';document.getElementById('humidityDifference').textContent='-- (both sensors required)';}
  if(d.dht22Valid){document.getElementById('tempObservation').textContent=d.temperatureDHT22<20?'Relatively cool':d.temperatureDHT22>30?'Relatively warm':'Moderate room temperature';document.getElementById('humidityObservation').textContent=d.humidityDHT22<40?'Relatively low humidity':d.humidityDHT22>70?'Relatively high humidity':'Moderate relative humidity';}else{document.getElementById('tempObservation').textContent='DHT22 unavailable';document.getElementById('humidityObservation').textContent='DHT22 unavailable';}
 }catch(e){document.getElementById('dht22status').textContent='Connection error';document.getElementById('dht11status').textContent='Connection error';}}

function renderConductivityLog(){const body=document.querySelector('#condLogTable tbody');if(!body)return;body.innerHTML='';condRows.slice(-100).reverse().forEach(r=>{const tr=document.createElement('tr');[r.time,r.sample,r.trial,r.voltage,r.current,r.resistance,r.conductance,r.observation].forEach(v=>{const td=document.createElement('td');td.textContent=v??'—';tr.appendChild(td);});body.appendChild(tr);});document.getElementById('condSummary').textContent=condRows.length?`${condRows.length} saved trial(s). Values are comparative and not calibrated absolute conductivity.`:'No conductivity measurements recorded yet.';}
function drawConductivityGraph(){const c=document.getElementById('conductivityChart');if(!c)return;const x=c.getContext('2d'),w=c.width,h=c.height;x.clearRect(0,0,w,h);x.strokeStyle='#94a3b8';x.beginPath();x.moveTo(40,10);x.lineTo(40,h-30);x.lineTo(w-10,h-30);x.stroke();const arr=condRows.slice(-12);if(!arr.length)return;const max=Math.max(1,...arr.map(p=>Number(p.conductance)));const bw=Math.max(15,(w-70)/arr.length-8);arr.forEach((p,i)=>{const xx=48+i*((w-65)/arr.length),bh=Number(p.conductance)/max*(h-65);x.fillStyle='#16794b';x.fillRect(xx,h-31-bh,bw,bh);x.fillStyle='#172033';x.font='11px Arial';x.fillText(String(p.sample).slice(0,8),xx,h-12);});}
async function measureConductivity(){const sample=document.getElementById('sampleName').value;const sampleId=document.getElementById('sampleId').value.trim()||sample;const trial=document.getElementById('trialNumber').value||'1';const observation=document.getElementById('electroObservation').value+(document.getElementById('electroNotes').value.trim()?': '+document.getElementById('electroNotes').value.trim():'');const msg=document.getElementById('conductivityMessage');msg.textContent='Measuring. Keep electrodes still.';try{const r=await fetch('/api/conductivity?sample='+encodeURIComponent(sampleId),{cache:'no-store'}),d=await r.json();document.getElementById('adsStatus').textContent=d.adsReady?'CONNECTED':'NOT DETECTED';document.getElementById('sampleDisplayed').textContent=d.sample||sampleId;document.getElementById('sampleValidity').textContent=d.valid?'VALID':'CHECK CELL';document.getElementById('sampleResistance').textContent=d.valid?resistanceText(d.resistance):'--';document.getElementById('sampleConductance').textContent=d.valid?d.conductance_uS.toFixed(2)+' µS':'--';msg.textContent=d.message;if(d.valid){const row={time:stamp(),sample:sampleId,trial:Number(trial),voltage:Number(d.cellVoltage_V).toFixed(4),current:Number(d.current_mA).toFixed(4),resistance:(d.resistance/1000).toFixed(3),conductance:Number(d.conductance_uS).toFixed(3),observation};condRows.push(row);if(condRows.length>1000)condRows.shift();writeStore(STORE_KEYS.conductivity,condRows);renderConductivityLog();drawConductivityGraph();}}catch(e){msg.textContent='Could not reach the controller. Check Wi-Fi connection.';}}

async function connectCamera(){
  const url=document.getElementById('cameraUrl').value.trim();
  const feed=document.getElementById('cameraFeed');
  const status=document.getElementById('cameraStatus');
  if(!url){status.textContent='Enter the camera stream URL first.';return;}
  let stream;
  try{stream=new URL(url);}catch(e){status.textContent='Invalid camera URL.';return;}
  cameraActive=true;
  status.textContent='Checking camera connection...';
  feed.onerror=()=>{status.textContent='Camera stream failed. Check camera power, Wi-Fi, IP address and port 81.';};
  feed.src='';
  const statusUrl=stream.protocol+'//'+stream.hostname+'/status';
  try{
    const response=await fetch(statusUrl,{cache:'no-store',mode:'cors'});
    if(!response.ok)throw new Error('HTTP '+response.status);
    const camera=await response.json();
    if(!camera.online)throw new Error('Camera reports offline');
    status.textContent='Camera ONLINE at '+stream.hostname+'. Starting live stream...';
    feed.src=url+(url.includes('?')?'&':'?')+'t='+Date.now();
  }catch(e){
    status.textContent='Camera not responding at '+stream.hostname+'. Confirm it is connected to OpenLab-Cube and that /status works on port 80.';
    feed.removeAttribute('src');
  }
}
function disconnectCamera(){const feed=document.getElementById('cameraFeed');if(feed&&cameraActive){feed.removeAttribute('src');cameraActive=false;document.getElementById('cameraStatus').textContent='Camera paused while another module is active.';}}
async function loadMicroscopeCalibration(){try{const r=await fetch('/api/microscope/calibration',{cache:'no-store'}),d=await r.json();if(d.pixelsPerMm>0)pixelsPerMm=Number(d.pixelsPerMm);document.getElementById('currentScaleValue').textContent=pixelsPerMm.toFixed(2)+' pixels/mm';document.getElementById('calibrationStatus').textContent=d.saved?'Calibration restored from ESP32 memory.':'Provisional calibration loaded; verify with ruler before precision measurements.';document.getElementById('calibrationResult').textContent=(d.saved?'Saved calibration: ':'Provisional calibration: ')+pixelsPerMm.toFixed(2)+' pixels/mm.';}catch(e){document.getElementById('calibrationStatus').textContent='Could not retrieve calibration from controller; using provisional 40.93 pixels/mm.';}}
async function calibrateMicroscope(){const mm=Number(document.getElementById('knownLengthMm').value),px=Number(document.getElementById('knownLengthPx').value);if(!(mm>0&&px>0)){document.getElementById('calibrationResult').textContent='Enter positive reference length and pixel length.';return;}const next=px/mm;try{const r=await fetch('/api/microscope/calibration?pixelsPerMm='+encodeURIComponent(next),{method:'POST',cache:'no-store'});const d=await r.json();if(!r.ok||!d.saved)throw new Error(d.message||'Save failed');pixelsPerMm=next;document.getElementById('currentScaleValue').textContent=pixelsPerMm.toFixed(2)+' pixels/mm';document.getElementById('calibrationStatus').textContent='Calibration saved in the main ESP32 non-volatile memory.';document.getElementById('calibrationResult').textContent=`Saved scale: ${pixelsPerMm.toFixed(2)} pixels/mm.`;}catch(e){document.getElementById('calibrationResult').textContent='Calculated '+next.toFixed(2)+' pixels/mm, but saving failed. Check controller connection.';}}
function calculateSpecimenMeasurements(){const lp=Number(document.getElementById('specimenLengthPx').value),wp=Number(document.getElementById('specimenWidthPx').value);if(!(pixelsPerMm>0)||!Number.isFinite(lp)||lp<=0||!Number.isFinite(wp)||wp<=0){document.getElementById('specimenResult').textContent='Enter positive pixel measurements for both length and width, and ensure calibration is available.';return null;}const length=lp/pixelsPerMm,width=wp/pixelsPerMm;document.getElementById('specimenResult').textContent=`Estimated image-plane dimensions: length ${length.toFixed(2)} mm; width ${width.toFixed(2)} mm. Scale used: ${pixelsPerMm.toFixed(2)} pixels/mm.`;return {length,width,lengthPx:lp,widthPx:wp};}
function saveSpecimenRecord(){const id=document.getElementById('specimenId').value.trim(),name=document.getElementById('specimenName').value.trim(),dims=calculateSpecimenMeasurements();if(!id||!name||!dims){document.getElementById('specimenSaveStatus').textContent='Enter a specimen ID, specimen name and both pixel measurements first.';return;}const row={time:stamp(),id,name,lengthMm:dims.length.toFixed(2),widthMm:dims.width.toFixed(2),lengthPx:dims.lengthPx,widthPx:dims.widthPx,scale:pixelsPerMm.toFixed(4),observation:document.getElementById('specimenObservation').value.trim()};microscopeRows.push(row);if(microscopeRows.length>500)microscopeRows.shift();writeStore(STORE_KEYS.microscope,microscopeRows);renderMicroscopeLog();document.getElementById('specimenSaveStatus').textContent='Specimen '+id+' saved in this browser.';}
function renderMicroscopeLog(){const body=document.querySelector('#specimenTable tbody');if(!body)return;body.innerHTML='';microscopeRows.slice(-100).reverse().forEach(r=>{const tr=document.createElement('tr');[r.time,r.id,r.name,r.lengthMm,r.widthMm,r.scale,r.observation].forEach(v=>{const td=document.createElement('td');td.textContent=v??'—';tr.appendChild(td);});body.appendChild(tr);});document.getElementById('specimenSummary').textContent=microscopeRows.length?microscopeRows.length+' specimen record(s) saved in this browser.':'No specimen records saved yet.';}
function exportMicroscopeCSV(){const headers=['time','specimen_id','specimen_name','length_mm','width_mm','length_pixels','width_pixels','pixels_per_mm','observation'];const csv=[headers.join(','),...microscopeRows.map(r=>[r.time,r.id,r.name,r.lengthMm,r.widthMm,r.lengthPx,r.widthPx,r.scale,r.observation].map(v=>'"'+String(v??'').replace(/"/g,'""')+'"').join(','))].join('\n');const blob=new Blob([csv],{type:'text/csv;charset=utf-8'}),a=document.createElement('a');a.href=URL.createObjectURL(blob);a.download='OpenLabCube_microscope_specimens.csv';a.click();URL.revokeObjectURL(a.href);}
function clearSpecimenRecords(){if(!confirm('Clear all microscope specimen records saved in this browser?'))return;microscopeRows=[];writeStore(STORE_KEYS.microscope,microscopeRows);renderMicroscopeLog();}
function captureMicroscopeFrame(){const url='http://192.168.4.50/capture';window.open(url,'_blank');document.getElementById('captureStatus').textContent='Opened the camera still-image endpoint in a new tab. Save the image from the browser if required.';}
function exportCSV(which){let rows=[],headers=[];if(which==='light'){rows=lightRows;headers=['time','ldr1_voltage_V','ldr2_voltage_V','ldr1_resistance_ohm','ldr2_resistance_ohm','ldr1_current_mA','ldr2_current_mA','ldr3_darkness_percent','dark_led_on'];}else if(which==='environment'){rows=envRows;headers=['time','DHT22_temp_C','DHT11_temp_C','temperature_difference_C','DHT22_RH','DHT11_RH','humidity_difference_RH'];}else{rows=condRows;headers=['time','sample','trial','cell_voltage_V','current_mA','resistance_kOhm','relative_conductance_uS','electrochemical_observation'];}const csv=[headers.join(','),...rows.map(r=>headers.map(h=>{const map={ldr1_voltage_V:r.v1,ldr2_voltage_V:r.v2,ldr1_resistance_ohm:r.r1,ldr2_resistance_ohm:r.r2,ldr1_current_mA:r.i1,ldr2_current_mA:r.i2,ldr3_darkness_percent:r.darkness,dark_led_on:r.ledOn,DHT22_temp_C:r.t22,DHT11_temp_C:r.t11,temperature_difference_C:r.dt,DHT22_RH:r.h22,DHT11_RH:r.h11,humidity_difference_RH:r.dh,cell_voltage_V:r.voltage,current_mA:r.current,resistance_kOhm:r.resistance,relative_conductance_uS:r.conductance,electrochemical_observation:r.observation};let v=map[h]??r[h]??'';return '"'+String(v).replace(/"/g,'""')+'"';}).join(','))].join('\n');const blob=new Blob([csv],{type:'text/csv;charset=utf-8'}),a=document.createElement('a');a.href=URL.createObjectURL(blob);a.download='OpenLabCube_'+which+'_log.csv';a.click();URL.revokeObjectURL(a.href);}
function clearLog(which){if(!confirm('Clear the saved '+which+' experiment log on this device?'))return;if(which==='environment'){envRows=[];writeStore(STORE_KEYS.environment,envRows);renderEnvironmentLog();}else if(which==='conductivity'){condRows=[];writeStore(STORE_KEYS.conductivity,condRows);renderConductivityLog();drawConductivityGraph();}}

// =======================================
// AUTOMATIC DASHBOARD UPDATES
// =======================================

setInterval(updateDashboard, 1000);
setInterval(updateEnvironment, 2500);
updateDashboard();
updateEnvironment();
renderEnvironmentLog();
renderConductivityLog();
renderMicroscopeLog();
loadMicroscopeCalibration();
drawConductivityGraph();
drawDarkState();
document.getElementById('adsStatus').textContent = 'Waiting for controller measurement';


</script>

</body>
</html>
)rawliteral";


// =======================================
// LIGHT MODULE SENSOR READING
// =======================================

void readLightModule() {

  // BH1750 provides illuminance in lux; this is distinct from LDR resistance.
  if (bh1750Ready) {
    float lux = lightMeter.readLightLevel();
    illuminanceLux = (isfinite(lux) && lux >= 0.0f) ? lux : NAN;
  }

  // LDR 1 (5 mm) and LDR 2 (10 mm) are comparison sensors.
  // LDR 3 is dedicated to the Dark-ON LED control circuit.
  ldr1mV = analogReadMilliVolts(LDR1_COMPARISON_PIN);
  ldr2mV = analogReadMilliVolts(LDR2_COMPARISON_PIN);
  ldr3mV = analogReadMilliVolts(LDR3_DARK_PIN);

  // For both comparison sensors, use the same divider topology:
  // 3.3V -> LDR -> ADC junction -> 10k resistor -> GND.
  if (ldr1mV > 0 && ldr1mV < 3300) {
    ldr1Resistance = FIXED_RESISTOR * ((3300.0 / ldr1mV) - 1.0);
  } else {
    ldr1Resistance = (ldr1mV <= 0) ? 10000000.0 : 0.0;
  }

  if (ldr2mV > 0 && ldr2mV < 3300) {
    ldr2Resistance = FIXED_RESISTOR * ((3300.0 / ldr2mV) - 1.0);
  } else {
    ldr2Resistance = (ldr2mV <= 0) ? 10000000.0 : 0.0;
  }

  // Divider current for each comparison circuit.
  ldr1Current = (ldr1mV / 1000.0) / FIXED_RESISTOR;
  ldr2Current = (ldr2mV / 1000.0) / FIXED_RESISTOR;

  // LDR 3 alone controls the Dark-ON LED. With the LDR connected
  // from 3.3V to the ADC node and 10k from node to GND, voltage
  // falls as it gets darker.
  darknessPercent = map(ldr3mV, BRIGHT_THRESHOLD_MV, DARK_THRESHOLD_MV, 0, 100);
  darknessPercent = constrain(darknessPercent, 0, 100);

  // Hysteresis prevents rapid switching near the threshold.
  if (!darkLedState && ldr3mV <= DARK_THRESHOLD_MV) {
    darkLedState = true;
  } else if (darkLedState && ldr3mV >= (DARK_THRESHOLD_MV + 250)) {
    darkLedState = false;
  }

  ledBrightness = darkLedState ? 100 : 0;
  digitalWrite(LED_DARK_ON_PIN, darkLedState ? HIGH : LOW);

}


// =======================================
// ENVIRONMENT SENSOR READING
// =======================================

void readEnvironmentModule() {
  const unsigned long currentTime = millis();
  if (currentTime - lastDHTRead < DHT_INTERVAL) return;
  lastDHTRead = currentTime;
  environmentSampleSeq++;

  // Read each sensor once per interval. DHT22's minimum interval is 2 seconds.
  const float h11 = dht11.readHumidity();
  const float t11 = dht11.readTemperature();
  const float h22 = dht22.readHumidity();
  const float t22 = dht22.readTemperature();

  dht11Valid = !isnan(h11) && !isnan(t11);
  dht22Valid = !isnan(h22) && !isnan(t22);

  if (dht11Valid) {
    humidityDHT11 = h11;
    temperatureDHT11 = t11;
  }
  if (dht22Valid) {
    humidityDHT22 = h22;
    temperatureDHT22 = t22;
    // Preserve the original primary environmental variables for DHT22.
    humidityRH = h22;
    temperatureC = t22;
  }

  Serial.print("DHT11: ");
  if (dht11Valid) {
    Serial.print(temperatureDHT11, 1); Serial.print(" C, ");
    Serial.print(humidityDHT11, 1); Serial.println(" %RH");
  } else Serial.println("reading failed");

  Serial.print("DHT22: ");
  if (dht22Valid) {
    Serial.print(temperatureDHT22, 1); Serial.print(" C, ");
    Serial.print(humidityDHT22, 1); Serial.println(" %RH");
  } else Serial.println("reading failed");
}


// =======================================
// SEND LIGHT MODULE DATA
// =======================================

void sendLightData() {

  String json = "{";

  json += "\"voltage1\":" +
          String(ldr1mV / 1000.0, 3) + ",";

  json += "\"voltage2\":" +
          String(ldr2mV / 1000.0, 3) + ",";

  json += "\"voltage3\":" +
          String(ldr3mV / 1000.0, 3) + ",";

  json += "\"resistance\":" +
          String(ldr1Resistance, 1) + ",";

  json += "\"resistance2\":" +
          String(ldr2Resistance, 1) + ",";

  json += "\"current_mA\":" +
          String(ldr1Current * 1000.0, 4) + ",";

  json += "\"current2_mA\":" +
          String(ldr2Current * 1000.0, 4) + ",";

  json += "\"darkness\":" +
          String(darknessPercent) + ",";

  json += "\"brightness\":" + String(ledBrightness) + ",";
  json += "\"ledOn\":" + String(darkLedState ? "true" : "false") + ",";
  json += "\"bh1750Ready\":" + String(bh1750Ready ? "true" : "false") + ",";
  json += "\"lux\":" + String(isfinite(illuminanceLux) ? illuminanceLux : -1.0f, 2) + ",";
  json += "\"sampleMillis\":" + String(millis());

  json += "}";

  server.send(200, "application/json", json);

}


// =======================================
// SEND ENVIRONMENT MODULE DATA
// =======================================

void sendEnvironmentData() {
  String json = "{";
  json += "\"sampleSeq\":" + String(environmentSampleSeq) + ",";
  json += "\"dht11Valid\":";
  json += (dht11Valid ? "true" : "false");
  json += ",\"dht22Valid\":";
  json += (dht22Valid ? "true" : "false");

  if (dht11Valid) {
    json += ",\"temperatureDHT11\":" + String(temperatureDHT11, 1);
    json += ",\"humidityDHT11\":" + String(humidityDHT11, 1);
  }
  if (dht22Valid) {
    json += ",\"temperatureDHT22\":" + String(temperatureDHT22, 1);
    json += ",\"humidityDHT22\":" + String(humidityDHT22, 1);
  }
  json += "}";
  server.send(200, "application/json", json);
}


// =======================================
// BIO-CONDUCTIVITY MODULE
// =======================================

// Read the same two-electrode cell in both excitation polarities.
// ADS1115 A0 = source side of 10k resistor
// ADS1115 A1 = electrode 1 side of 10k resistor
// ADS1115 A2 = electrode 2 / second drive node
//
// This is a comparative conductance instrument, not a calibrated
// laboratory conductivity meter.

bool readOneConductivityPolarity(float &rSample, float &vCellOut, float &currentOut) {
  const int16_t rawA0 = ads.readADC_SingleEnded(0);
  const int16_t rawA1 = ads.readADC_SingleEnded(1);
  const int16_t rawA2 = ads.readADC_SingleEnded(2);
  const float vA0 = ads.computeVolts(rawA0);
  const float vA1 = ads.computeVolts(rawA1);
  const float vA2 = ads.computeVolts(rawA2);
  const float vResistor = fabs(vA0 - vA1);
  const float vCell = fabs(vA1 - vA2);
  if (vResistor < 0.002) return false;
  const float currentA = vResistor / COND_SERIES_RESISTOR_OHMS;
  if (currentA < 0.0000001) return false;
  rSample = vCell / currentA;
  vCellOut = vCell;
  currentOut = currentA;
  return isfinite(rSample) && rSample >= 0;
}

void readConductivityModule() {
  conductivityValid = false;
  conductivityResistance = NAN;
  conductivityMicroSiemens = NAN;

  if (!adsReady) {
    conductivityStatus = "ADS1115 not detected. Check 3.3V, GND, SDA, SCL and ADDR.";
    return;
  }

  float resistanceSum = 0;
  float voltageSum = 0;
  float currentSum = 0;
  int validReads = 0;

  // Drive only during a measurement. Leave both electrodes floating between tests.
  pinMode(COND_DRIVE_A, OUTPUT);
  pinMode(COND_DRIVE_B, OUTPUT);

  // Two balanced polarity phases reduce (but do not eliminate)
  // electrode polarization effects.
  for (int polarity = 0; polarity < 2; polarity++) {
    if (polarity == 0) {
      digitalWrite(COND_DRIVE_A, HIGH);
      digitalWrite(COND_DRIVE_B, LOW);
    } else {
      digitalWrite(COND_DRIVE_A, LOW);
      digitalWrite(COND_DRIVE_B, HIGH);
    }

    delay(8);

    // Take several readings in each polarity and average the resistance.
    for (int n = 0; n < 6; n++) {
      float r = 0, vCell = 0, currentA = 0;
      if (readOneConductivityPolarity(r, vCell, currentA) && r > 1.0 && r < 100000000.0) {
        resistanceSum += r;
        voltageSum += vCell;
        currentSum += currentA;
        validReads++;
      }
      delay(3);
    }
  }

  // Return both pins to a non-driving state between measurements.
  pinMode(COND_DRIVE_A, INPUT);
  pinMode(COND_DRIVE_B, INPUT);

  if (validReads < 4) {
    conductivityStatus = "No stable cell reading. Check electrode contact, sample and wiring.";
    return;
  }

  conductivityResistance = resistanceSum / validReads;
  if (conductivityResistance <= 0) {
    conductivityStatus = "Invalid resistance calculation.";
    return;
  }

  conductivityMicroSiemens = 1000000.0 / conductivityResistance;
  conductivityCellVoltage = voltageSum / validReads;
  conductivityCurrentmA = (currentSum / validReads) * 1000.0;
  conductivityValid = true;
  conductivityStatus = "Measurement complete. Compare samples using identical cell geometry.";
}

void sendConductivityData() {
  String sample = server.hasArg("sample") ? server.arg("sample") : "Unlabelled";
  sample.replace("\\", "");
  sample.replace("\"", "'");
  sample.replace("\n", " ");
  sample.replace("\r", " ");

  readConductivityModule();

  String json = "{";
  json += "\"adsReady\":" + String(adsReady ? "true" : "false") + ",";
  json += "\"valid\":" + String(conductivityValid ? "true" : "false") + ",";
  json += "\"sample\":\"" + sample + "\",";
  if (conductivityValid) {
    json += "\"resistance\":" + String(conductivityResistance, 1) + ",";
    json += "\"conductance_uS\":" + String(conductivityMicroSiemens, 3) + ",";
    json += "\"cellVoltage_V\":" + String(conductivityCellVoltage, 4) + ",";
    json += "\"current_mA\":" + String(conductivityCurrentmA, 4) + ",";
  } else {
    json += "\"resistance\":0,";
    json += "\"conductance_uS\":0,";
    json += "\"cellVoltage_V\":0,";
    json += "\"current_mA\":0,";
  }
  json += "\"message\":\"" + conductivityStatus + "\"";
  json += "}";

  server.send(200, "application/json", json);
}


// =======================================
// MICROSCOPE CALIBRATION API
// =======================================

void sendMicroscopeCalibration() {
  String json = "{\"pixelsPerMm\":" + String(microscopePixelsPerMm, 4) +
                ",\"saved\":" + String(microscopeCalibrationSaved ? "true" : "false") + "}";
  server.send(200, "application/json", json);
}

void saveMicroscopeCalibration() {
  if (!server.hasArg("pixelsPerMm")) {
    server.send(400, "application/json", "{\"saved\":false,\"message\":\"Missing pixelsPerMm\"}");
    return;
  }
  float value = server.arg("pixelsPerMm").toFloat();
  if (!isfinite(value) || value < 1.0f || value > 100000.0f) {
    server.send(400, "application/json", "{\"saved\":false,\"message\":\"Calibration value outside allowed range\"}");
    return;
  }
  microscopePixelsPerMm = value;
  microscopePrefs.putFloat("pxPerMm", microscopePixelsPerMm);
  microscopeCalibrationSaved = true;
  sendMicroscopeCalibration();
}

// =======================================
// SETUP
// =======================================

void setup() {

  Serial.begin(115200);

  microscopePrefs.begin("microscope", false);
  float storedScale = microscopePrefs.getFloat("pxPerMm", 40.9259f);
  if (isfinite(storedScale) && storedScale >= 1.0f && storedScale <= 100000.0f) {
    microscopePixelsPerMm = storedScale;
    microscopeCalibrationSaved = microscopePrefs.isKey("pxPerMm");
  }
  Serial.printf("Microscope scale: %.4f pixels/mm (%s)\n", microscopePixelsPerMm,
                microscopeCalibrationSaved ? "saved" : "provisional default");

  // Light module setup
  // LDR1 5mm=GPIO34, LDR2 10mm=GPIO35, LDR3 Dark-ON=GPIO36(VP), LED=GPIO25.

  pinMode(LDR1_COMPARISON_PIN, INPUT);
  pinMode(LDR2_COMPARISON_PIN, INPUT);
  pinMode(LDR3_DARK_PIN, INPUT);
  pinMode(LED_DARK_ON_PIN, OUTPUT);

  analogReadResolution(12);

  analogSetPinAttenuation(
    LDR1_COMPARISON_PIN,
    ADC_11db
  );

  analogSetPinAttenuation(
    LDR2_COMPARISON_PIN,
    ADC_11db
  );

  analogSetPinAttenuation(
    LDR3_DARK_PIN,
    ADC_11db
  );

  digitalWrite(LED_DARK_ON_PIN, LOW);


  // Bio-conductivity module setup
  pinMode(COND_DRIVE_A, INPUT);
  pinMode(COND_DRIVE_B, INPUT);

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  adsReady = ads.begin(ADS1115_ADDRESS, &Wire);
  if (adsReady) {
    ads.setGain(GAIN_ONE); // ±4.096 V range; inputs remain within 0–3.3 V
    Serial.println("ADS1115 detected at address 0x48.");
  } else {
    Serial.println("WARNING: ADS1115 not detected. Conductivity module unavailable.");
  }

  // BH1750 shares the existing I2C bus (GPIO21 SDA / GPIO22 SCL).
  bh1750Ready = lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE, 0x23, &Wire);
  if (!bh1750Ready) {
    bh1750Ready = lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE, 0x5C, &Wire);
  }
  Serial.println(bh1750Ready ? "BH1750 detected." : "WARNING: BH1750 not detected at 0x23 or 0x5C.");

  // Environmental module setup

  dht11.begin();
  dht22.begin();

  Serial.println("DHT11 initialized on GPIO27.");
  Serial.println("DHT22 initialized on GPIO32.");


  // Start Wi-Fi access point at a known address.
  WiFi.mode(WIFI_AP);
  if (!WiFi.softAPConfig(apIP, apGateway, apSubnet)) {
    Serial.println("WARNING: Access-point IP configuration failed.");
  }
  WiFi.softAP(apName, apPassword);

  Serial.println();
  Serial.println("OPENLAB CUBE STARTED");

  Serial.print("Dashboard IP: ");
  Serial.println(WiFi.softAPIP());


  // Dashboard page

  server.on("/", []() {

    server.send_P(
      200,
      "text/html",
      webpage
    );

  });


  // Light module endpoint

  server.on("/api/light", []() {

    readLightModule();

    sendLightData();

  });


  // Environmental module endpoint

  server.on("/api/environment", []() {

    sendEnvironmentData();

  });

  // Bio-conductivity endpoint
  server.on("/api/conductivity", HTTP_GET, []() {
    sendConductivityData();
  });


  // Microscope calibration persistence endpoints
  server.on("/api/microscope/calibration", HTTP_GET, []() {
    sendMicroscopeCalibration();
  });
  server.on("/api/microscope/calibration", HTTP_POST, []() {
    saveMicroscopeCalibration();
  });

  // Start server

  server.begin();

  Serial.println("Web dashboard ready.");

}


// =======================================
// MAIN LOOP
// =======================================

void loop() {

  server.handleClient();

  readEnvironmentModule();

}
