#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <math.h>
#include <TinyGPSPlus.h>
#include <U8g2lib.h>
#include <Preferences.h>

// ==========================================
// WIFI SETTINGS
// ==========================================

const char* AP_SSID = "NAVIGATION_DEVICE";
const char* AP_PASSWORD = "CHANGE_THIS_PASSWORD"; // Set your own password before use (8+ characters).

WebServer server(80);

// ==========================================
// HMC5883L SETTINGS
// ==========================================

#define HMC_ADDRESS 0x1E
#define SDA_PIN 21
#define SCL_PIN 22
#define GPS_RX_PIN 16   // ESP32 RX2 <- NEO-6M TX
#define GPS_TX_PIN 17   // ESP32 TX2 -> NEO-6M RX
#define NEXT_CAL_BUTTON 25
#define PREVIOUS_BUTTON 26

// Provisional north correction
#define NORTH_OFFSET_DEG -119.0

float xMin, xMax, yMin, yMax;
float xOffset = 0;
float yOffset = 0;
Preferences calibrationPrefs;
bool calibrationSaved = false, calibrationActive = false, calibrationFailed = false;
unsigned long calibrationStartedAt = 0, calibrationMessageUntil = 0;
uint32_t nextButtonCount = 0, previousButtonCount = 0, deleteButtonCount = 0;
bool nextButtonStable = HIGH, nextButtonLastReading = HIGH, nextLongPressHandled = false;
bool previousButtonStable = HIGH, previousButtonLastReading = HIGH, previousLongPressHandled = false;
unsigned long nextButtonDebounceAt = 0, nextButtonPressedAt = 0;
unsigned long previousButtonDebounceAt = 0, previousButtonPressedAt = 0;
const unsigned long BUTTON_DEBOUNCE_MS = 35;
const unsigned long CALIBRATION_HOLD_MS = 2000;
const unsigned long DELETE_HOLD_MS = 2500;

int rawX = 0;
int rawY = 0;
int rawZ = 0;

float heading = 0;

// NEO-6M GPS
TinyGPSPlus gps;
HardwareSerial GPSSerial(2);
double gpsLat = 0, gpsLng = 0;
uint32_t gpsLocationUpdateCount = 0;
float gpsSpeedKmph = 0;
bool gpsFixValid = false;
String gpsClock = "--:--:--";
unsigned long gpsReadyMessageUntil = 0;
bool gpsReadyAnnounced = false;

// 0.96-inch SH1106 128x64 OLED, sharing I2C with HMC5883L
U8G2_SH1106_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE);

// Values sent by the phone webpage for the OLED navigation display
float oledTargetBearing = -1;
float oledTargetDistance = -1;
float oledRelativeBearing = 0;
float oledEtaMinutes = -1;
String oledTargetName = "WAITING FOR GPS";
String oledTurn = "WAITING";

bool sensorOK = false;
bool headingValid = false;

const unsigned long CALIBRATION_TIME = 30000;
const int MIN_CALIBRATION_RANGE = 100;

// ==========================================
// WEBPAGE
// ==========================================

const char PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1">

<title>Checkpoint Navigation</title>

<link rel="stylesheet"
href="https://unpkg.com/leaflet@1.9.4/dist/leaflet.css"/>

<style>

* {
  box-sizing: border-box;
}

body {
  margin: 0;
  background: #101820;
  color: white;
  font-family: Arial, sans-serif;
  text-align: center;
}

header {
  padding: 15px;
  background: #172b3a;
}

h2 {
  margin: 5px;
}

.panel {
  background: #1b2935;
  margin: 12px;
  padding: 15px;
  border-radius: 12px;
}

#status {
  color: #4ade80;
  font-size: 14px;
}

#map {
  height: 320px;
  margin: 12px;
  border-radius: 12px;
}

/* Polished compass bezel and graduated dial */
#dial {
  width: min(260px, 78vw);
  height: min(260px, 78vw);
  border: 2px solid #7893a8;
  border-radius: 50%;
  margin: 18px auto;
  position: relative;
  isolation: isolate;
  background: radial-gradient(circle at 50% 46%, #20394b 0%, #142838 62%, #0b1722 100%);
  box-shadow: 0 0 0 5px rgba(91, 124, 148, 0.13),
              0 10px 28px rgba(0,0,0,0.38),
              inset 0 0 22px rgba(0,0,0,0.55);
}

#dial::before {
  content: "";
  position: absolute;
  inset: 9px;
  border: 1px solid rgba(186, 211, 229, 0.34);
  border-radius: 50%;
  pointer-events: none;
}

#dial::after {
  content: "";
  position: absolute;
  inset: 15px;
  border-radius: 50%;
  background: repeating-conic-gradient(from -1deg,
    rgba(190, 214, 230, 0.72) 0deg 1deg,
    transparent 1deg 6deg);
  -webkit-mask: radial-gradient(circle, transparent 0 86%, #000 87% 100%);
  mask: radial-gradient(circle, transparent 0 86%, #000 87% 100%);
  pointer-events: none;
}

.cardinal {
  position: absolute;
  z-index: 2;
  font-weight: 700;
  font-size: 13px;
  color: #dceaf4;
  text-shadow: 0 1px 5px #000;
}

.north {
  top: 16px;
  left: 50%;
  transform: translateX(-50%);
  color: #fb7185;
}

.south {
  bottom: 16px;
  left: 50%;
  transform: translateX(-50%);
}

.east {
  right: 17px;
  top: 50%;
  transform: translateY(-50%);
}

.west {
  left: 17px;
  top: 50%;
  transform: translateY(-50%);
}

#needle {
  position: absolute;
  z-index: 3;
  width: 15px;
  height: 91px;
  left: 50%;
  top: 50%;
  clip-path: polygon(50% 0, 100% 48%, 63% 48%, 63% 100%, 37% 100%, 37% 48%, 0 48%);
  background: linear-gradient(to bottom, #fb5268 0%, #ff8290 48%, #dce8ef 49%, #9fb4c3 100%);
  filter: drop-shadow(0 2px 4px rgba(0,0,0,0.65));
  transform: translate(-50%, -100%) rotate(0deg);
  transform-origin: 50% 100%;
  transition: transform 0.15s linear;
  will-change: transform;
}

#centerDot {
  position: absolute;
  z-index: 5;
  width: 17px;
  height: 17px;
  border-radius: 50%;
  background: radial-gradient(circle at 35% 30%, #ffffff, #a9c1d1 68%, #526b7c 100%);
  border: 2px solid #e8f2f8;
  top: 50%;
  left: 50%;
  transform: translate(-50%, -50%);
  box-shadow: 0 1px 8px rgba(0,0,0,0.7);
}

#targetDirection {
  position: absolute;
  z-index: 4;
  top: 61%;
  left: 0;
  width: 100%;
  font-size: 18px;
  font-weight: 800;
  letter-spacing: 1px;
  color: #86efac;
  text-shadow: 0 1px 5px #07131d;
}

#guidance {
  display: inline-block;
  min-width: 190px;
  padding: 10px 18px;
  border: 1px solid rgba(74, 222, 128, 0.35);
  border-radius: 999px;
  background: rgba(22, 101, 52, 0.22);
  font-size: 19px;
  font-weight: 800;
  letter-spacing: 1px;
  color: #86efac;
  margin: 8px 12px 14px;
}

button, select {
  padding: 12px;
  margin: 5px;
  border: none;
  border-radius: 8px;
  font-size: 15px;
}

button {
  background: #1684cf;
  color: white;
}

button:active {
  background: #075c96;
}

#reached {
  background: #15803d;
  font-weight: bold;
  width: 85%;
}

#reset {
  background: #b45309;
}

.info {
  font-size: 16px;
  line-height: 1.8;
}

@media (max-width: 360px) {
  #dial { width: 230px; height: 230px; }
  #guidance { min-width: 170px; font-size: 17px; }
}

</style>
</head>

<body>

<header>
<div id="clock" style="font-size:26px;font-weight:bold;margin:6px">--:--:--</div>
<div id="status">Waiting for GPS and compass...</div>
</header>

<div class="panel">

<h3>LIVE COMPASS</h3>

<div id="dial">

<div class="cardinal north">N</div>
<div class="cardinal south">S</div>
<div class="cardinal east">E</div>
<div class="cardinal west">W</div>

<div id="needle"></div>
<div id="centerDot"></div>

<div id="targetDirection">--</div>

</div>

<div id="guidance">WAITING</div>

<div class="info">
Current heading: <span id="currentHeading">--</span>°
<br>
Target bearing: <span id="targetBearing">--</span>°
<br>
Distance: <span id="distance">--</span>
<br>
GPS speed: <span id="speed">--</span> km/h
<br>
ETA: <span id="eta">--</span>
</div>

</div>

<div class="panel">

<h3>CHECKPOINT NAVIGATION</h3>

<div id="checkpointName">Set Home on map</div>

<select id="checkpointSelect"
onchange="selectCheckpoint(this.value)">

<option value="-1">Select checkpoint</option>

</select>

<br>

<button onclick="previousCheckpoint()">Previous</button>
<button onclick="nextCheckpoint()">Next</button>

<br>

<button id="reached" onclick="markReached()">
REACHED CHECKPOINT
</button>

<br>

<button id="reset" onclick="resetNavigation()">
RESET NAVIGATION
</button>

</div>

<div id="map"></div>

<div class="panel">
Your starting position and live position come from the NEO-6M GPS.
Tap the map to add checkpoints. A checkpoint is automatically marked reached
when GPS is within 5 metres for 3 consecutive GPS location updates.
</div>

<script src="https://unpkg.com/leaflet@1.9.4/dist/leaflet.js"></script>

<script>

// ==========================================
// MAP
// ==========================================

const map = L.map('map').setView([20, 0], 2); // Neutral initial view; live GPS sets the actual position.

L.tileLayer(
'https://{s}.tile.openstreetmap.org/{z}/{x}/{y}.png',
{
  attribution: 'OpenStreetMap'
}).addTo(map);

let home = null;                 // GPS-derived leg reference
let currentPosition = null;      // live NEO-6M position
let checkpoints = [];

let homeMarker = null;
let checkpointMarkers = [];

let activeIndex = 0;
let currentHeading = 0;
let targetBearing = null;
let targetDistance = null;

let homeSet = false;
let lastOledSync = 0;
let proximityConfirmCount = 0;
let lastProximityGpsSeq = -1;
const PROXIMITY_METRES = 5;
const REQUIRED_PROXIMITY_FIXES = 3;

// ==========================================
// DISTANCE
// ==========================================

function calculateDistance(a, b) {

  const R = 6371000;

  const lat1 = a.lat * Math.PI / 180;
  const lat2 = b.lat * Math.PI / 180;

  const dLat = (b.lat-a.lat) * Math.PI/180;
  const dLon = (b.lng-a.lng) * Math.PI/180;

  const h =
    Math.sin(dLat/2)**2 +
    Math.cos(lat1)*Math.cos(lat2)*
    Math.sin(dLon/2)**2;

  return R * 2 * Math.atan2(
    Math.sqrt(h),
    Math.sqrt(1-h)
  );

}

// Keep every pending checkpoint paired with its map marker, then sort
// nearest-first from the current reference point (Home / last reached CP).
function sortPendingCheckpoints() {
  if (!home || checkpoints.length < 2) {
    activeIndex = checkpoints.length ? 0 : -1;
    return;
  }

  const entries = checkpoints.map((point, index) => ({
    point,
    marker: checkpointMarkers[index],
    originalIndex: index
  }));

  entries.sort((a, b) => {
    const difference = calculateDistance(home, a.point) -
                       calculateDistance(home, b.point);
    return difference || a.originalIndex - b.originalIndex;
  });

  checkpoints = entries.map(entry => entry.point);
  checkpointMarkers = entries.map(entry => entry.marker);
  activeIndex = checkpoints.length ? 0 : -1;

  checkpointMarkers.forEach((marker, index) => {
    if (marker) marker.bindPopup("Checkpoint " + (index + 1));
  });
}

function completeActiveCheckpoint() {
  if (activeIndex < 0 || activeIndex >= checkpoints.length) return;

  const reachedPoint = checkpoints[activeIndex];
  const reachedMarker = checkpointMarkers[activeIndex];
  home = {lat: reachedPoint.lat, lng: reachedPoint.lng};

  if (reachedMarker) map.removeLayer(reachedMarker);
  checkpoints.splice(activeIndex, 1);
  checkpointMarkers.splice(activeIndex, 1);

  if (homeMarker) map.removeLayer(homeMarker);
  homeMarker = L.marker(home).addTo(map).bindPopup("Latest reference point");

  proximityConfirmCount = 0;
  sortPendingCheckpoints();
  updateDropdown();

  if (checkpoints.length === 0) {
    targetBearing = null;
    targetDistance = null;
    document.getElementById("checkpointName").innerText = "ALL CHECKPOINTS COMPLETED";
    document.getElementById("guidance").innerText = "DESTINATION REACHED";
    document.getElementById("targetBearing").innerText = "--";
    document.getElementById("distance").innerText = "--";
    document.getElementById("targetDirection").innerText = "--";
    updateCompass();
    syncOled();
    return;
  }

  updateNavigation();
}

// ==========================================
// BEARING
// ==========================================

function calculateBearing(a,b) {

  const lat1 = a.lat * Math.PI/180;
  const lat2 = b.lat * Math.PI/180;

  const dLon = (b.lng-a.lng)*Math.PI/180;

  const y = Math.sin(dLon)*Math.cos(lat2);

  const x =
    Math.cos(lat1)*Math.sin(lat2) -
    Math.sin(lat1)*Math.cos(lat2)*Math.cos(dLon);

  return (Math.atan2(y,x)*180/Math.PI+360)%360;

}

// ==========================================
// CARDINAL DIRECTION
// ==========================================

function cardinal(deg) {

  const directions = [
    "N","NNE","NE","ENE",
    "E","ESE","SE","SSE",
    "S","SSW","SW","WSW",
    "W","WNW","NW","NNW"
  ];

  return directions[
    Math.round(deg/22.5)%16
  ];

}

// ==========================================
// MAP CLICK: taps add checkpoints only. Home comes from GPS.
map.on('click', function(e) {
  const point = {lat:e.latlng.lat, lng:e.latlng.lng};
  checkpoints.push(point);
  const marker = L.marker(point).addTo(map)
    .bindPopup("Checkpoint " + checkpoints.length);
  checkpointMarkers.push(marker);
  if (homeSet) sortPendingCheckpoints();
  else activeIndex = checkpoints.length - 1;
  updateDropdown();
  updateNavigation();
});

let gpsMarker = null;
function updateGpsPosition(lat, lng, gpsSeq) {
  currentPosition = {lat:lat, lng:lng};
  if (!homeSet) {
    home = currentPosition;
    homeSet = true;
    map.setView([lat,lng], 16);
    if (checkpoints.length) sortPendingCheckpoints();
    document.getElementById("checkpointName").innerText =
      "GPS acquired. Add checkpoints.";
    updateDropdown();
  }
  if (gpsMarker) gpsMarker.setLatLng([lat,lng]);
  else gpsMarker = L.circleMarker([lat,lng], {
    radius:8, color:"#38bdf8", fillColor:"#38bdf8", fillOpacity:1
  }).addTo(map).bindPopup("Live GPS position");
  autoCheckProximity(gpsSeq);
  updateNavigation();
}

function autoCheckProximity(gpsSeq) {
  if (!currentPosition || activeIndex < 0 ||
      activeIndex >= checkpoints.length) {
    proximityConfirmCount = 0;
    return;
  }

  // Count distinct GPS location updates, not repeated webpage polls.
  const sequence = Number(gpsSeq);
  if (!Number.isFinite(sequence) || sequence <= lastProximityGpsSeq) return;
  lastProximityGpsSeq = sequence;

  const d = calculateDistance(currentPosition, checkpoints[activeIndex]);
  if (d <= PROXIMITY_METRES) {
    proximityConfirmCount++;
    if (proximityConfirmCount >= REQUIRED_PROXIMITY_FIXES) {
      completeActiveCheckpoint();
    }
  } else {
    proximityConfirmCount = 0;
  }
}

// DROPDOWN
// ==========================================

function updateDropdown() {

  const select =
    document.getElementById("checkpointSelect");

  select.innerHTML =
    '<option value="-1">Select checkpoint</option>';

  checkpoints.forEach((point,index) => {

    const option = document.createElement("option");

    option.value = index;
    option.text = "Checkpoint " + (index+1);

    select.appendChild(option);

  });

  select.value =
    activeIndex < checkpoints.length ? activeIndex : -1;

}

// ==========================================
// SELECT CHECKPOINT
// ==========================================

function selectCheckpoint(index) {

  index = Number(index);

  if (index < 0 || index >= checkpoints.length) {
    return;
  }

  activeIndex = index;

  updateNavigation();

}

// ==========================================
// PREVIOUS / NEXT
// ==========================================

function previousCheckpoint() {

  if (activeIndex > 0) {
    activeIndex--;
    updateNavigation();
  }

}

function nextCheckpoint() {

  if (activeIndex < checkpoints.length-1) {
    activeIndex++;
    updateNavigation();
  }

}

function addCurrentCheckpoint() {
  if (!currentPosition) {
    document.getElementById("checkpointName").innerText = "Cannot add: waiting for GPS fix";
    return;
  }
  const point = {lat:currentPosition.lat, lng:currentPosition.lng};
  checkpoints.push(point);
  const marker = L.marker(point).addTo(map).bindPopup("Checkpoint " + checkpoints.length);
  checkpointMarkers.push(marker);
  sortPendingCheckpoints();
  updateDropdown();
  updateNavigation();
}

function deleteSelectedCheckpoint() {
  if (activeIndex < 0 || activeIndex >= checkpoints.length) return;
  if (checkpointMarkers[activeIndex]) map.removeLayer(checkpointMarkers[activeIndex]);
  checkpoints.splice(activeIndex, 1);
  checkpointMarkers.splice(activeIndex, 1);
  sortPendingCheckpoints();
  updateDropdown();
  if (checkpoints.length) updateNavigation();
  else {
    targetBearing = null;
    targetDistance = null;
    document.getElementById("checkpointName").innerText = "ALL CHECKPOINTS COMPLETED";
    document.getElementById("targetBearing").innerText = "--";
    document.getElementById("distance").innerText = "--";
    document.getElementById("targetDirection").innerText = "--";
    document.getElementById("eta").innerText = "--";
    document.getElementById("guidance").innerText = "DESTINATION REACHED";
    updateCompass();
    syncOled();
  }
}

// ==========================================
// NAVIGATION UPDATE
// ==========================================

function updateNavigation() {

  if (!homeSet || checkpoints.length === 0) {
    return;
  }

  if (activeIndex < 0 ||
      activeIndex >= checkpoints.length) {
    return;
  }

  if (!currentPosition) {
    document.getElementById("checkpointName").innerText = "WAITING FOR NEO-6M GPS FIX";
    return;
  }
  const target = checkpoints[activeIndex];
  targetBearing = calculateBearing(currentPosition,target);
  targetDistance = calculateDistance(currentPosition,target);

  document.getElementById("targetBearing").innerText =
    targetBearing.toFixed(1);

  document.getElementById("distance").innerText =
    targetDistance >= 1000
    ? (targetDistance/1000).toFixed(2)+" km"
    : targetDistance.toFixed(1)+" m";

  document.getElementById("targetDirection").innerText =
    cardinal(targetBearing);

  const speedKmph = window.latestGpsSpeed || 0;
  document.getElementById("speed").innerText = speedKmph.toFixed(1);
  if (speedKmph >= 1.0) {
    const mins = targetDistance / (speedKmph * 1000 / 60);
    document.getElementById("eta").innerText = mins < 60 ?
      Math.ceil(mins) + " min" :
      Math.floor(mins/60) + " h " + Math.ceil(mins%60) + " min";
  } else {
    document.getElementById("eta").innerText = "Unavailable (speed too low)";
  }
  syncOled();

  let checkpointStatus = "MOVE TO CHECKPOINT " + (activeIndex+1);
  if (proximityConfirmCount > 0) {
    checkpointStatus += "  •  ARRIVAL " + proximityConfirmCount + "/" + REQUIRED_PROXIMITY_FIXES;
  }
  document.getElementById("checkpointName").innerText = checkpointStatus;

  updateDropdown();
  updateCompass();

}

// ==========================================
// REACHED CHECKPOINT
// ==========================================

function markReached() {
  // Manual confirmation uses the same remove-and-recalculate flow as GPS arrival.
  completeActiveCheckpoint();
}

// ==========================================
// RESET
// ==========================================

function resetNavigation() {

  if (homeMarker) {
    map.removeLayer(homeMarker);
  }

  checkpointMarkers.forEach(marker => {
    map.removeLayer(marker);
  });

  home = currentPosition;
  checkpoints = [];
  checkpointMarkers = [];

  homeMarker = null;
  homeSet = !!currentPosition;
  proximityConfirmCount = 0;

  activeIndex = 0;
  targetBearing = null;
  targetDistance = null;

  document.getElementById("checkpointName").innerText =
    currentPosition ? "GPS reference reset. Add checkpoints." : "Waiting for GPS fix";

  document.getElementById("targetDirection").innerText = "--";
  document.getElementById("targetBearing").innerText = "--";
  document.getElementById("distance").innerText = "--";
  document.getElementById("guidance").innerText = "WAITING";

  updateDropdown();
  updateCompass();

}

// ==========================================
// LIVE COMPASS DIAL
// ==========================================

function updateCompass() {

  if (targetBearing === null) {

    document.getElementById("needle").style.transform =
      "translate(-50%, -100%) rotate(0deg)";

    return;

  }

  const relative =
    (targetBearing-currentHeading+360)%360;

  document.getElementById("needle").style.transform =
    "translate(-50%, -100%) rotate("+relative+"deg)";

  let guidance = "";

  if (relative <= 15 || relative >= 345) {

    guidance = "GO STRAIGHT";

  } else if (relative > 165 && relative < 195) {

    guidance = "TURN AROUND";

  } else if (relative < 180) {

    guidance = "TURN RIGHT";

  } else {

    guidance = "TURN LEFT";

  }

  document.getElementById("guidance").innerText =
    guidance;

}

// ==========================================
// Send phone-computed target data to the ESP32 OLED.
async function syncOled() {
  if (Date.now() - lastOledSync < 150) return;
  lastOledSync = Date.now();
  const rel = targetBearing === null ? 0 :
    (targetBearing-currentHeading+360)%360;
  const speed = window.latestGpsSpeed || 0;
  const eta = (targetDistance !== null && speed >= 1.0) ?
    targetDistance/(speed*1000/3600)/60 : -1;
  const turn = rel <= 15 || rel >= 345 ? "STRAIGHT" :
    (rel > 165 && rel < 195 ? "UTURN" : (rel < 180 ? "RIGHT" : "LEFT"));
  const name = checkpoints.length > 0 && activeIndex >= 0 && activeIndex < checkpoints.length
    ? "CP " + (activeIndex+1) : "COMPLETE";
  const q = new URLSearchParams({bearing:targetBearing ?? -1,
    distance:targetDistance ?? -1, relative:rel, eta:eta, turn:turn, name:name});
  try { await fetch("/oled?" + q.toString(), {cache:"no-store"}); } catch(e) {}
}

// LIVE API REQUEST
// Non-overlapping requests every 150 ms for responsive dial and buttons
// ==========================================

let compassRequestRunning = false;

async function getCompass() {

  if (compassRequestRunning) {
    return;
  }

  compassRequestRunning = true;

  try {

    const response = await fetch(
      "/api?t=" + Date.now(),
      {
        cache: "no-store"
      }
    );

    if (!response.ok) {
      throw new Error("API error");
    }

    const data = await response.json();

    if (!window.buttonCountsInitialized) {
      window.lastNextCount = Number(data.nextBtn || 0);
      window.lastPreviousCount = Number(data.previousBtn || 0);
      window.lastDeleteCount = Number(data.deleteBtn || 0);
      window.buttonCountsInitialized = true;
    } else {
      const n = Number(data.nextBtn || 0), p = Number(data.previousBtn || 0);
      const d = Number(data.deleteBtn || 0);
      if (n !== window.lastNextCount) nextCheckpoint();
      if (p !== window.lastPreviousCount) previousCheckpoint();
      if (d !== window.lastDeleteCount) deleteSelectedCheckpoint();
      window.lastNextCount = n; window.lastPreviousCount = p;
      window.lastDeleteCount = d;
    }

    if (data.fix) {
      updateGpsPosition(Number(data.lat), Number(data.lng), Number(data.gpsSeq || 0));
      window.latestGpsSpeed = Number(data.speed);
      document.getElementById("speed").innerText = window.latestGpsSpeed.toFixed(1);
      document.getElementById("clock").innerText = data.time;
    } else {
      proximityConfirmCount = 0;
      lastProximityGpsSeq = -1;
      document.getElementById("clock").innerText = "--:--:--";
      document.getElementById("status").innerText = "WAITING FOR GPS FIX";
    }

    if (data.sensor && data.valid) {

      currentHeading = Number(data.heading);

      document.getElementById("currentHeading").innerText =
        currentHeading.toFixed(1);

      document.getElementById("status").innerText =
        data.fix ? "GPS READY • COMPASS CONNECTED" : "COMPASS CONNECTED • WAITING GPS";

      updateCompass();
      // Keep the OLED needle synchronized with every fresh compass heading.
      await syncOled();

    } else {

      document.getElementById("status").innerText =
        "CHECK COMPASS SENSOR";

    }

  } catch(error) {

    document.getElementById("status").innerText =
      "CONNECTION ERROR";

  }

  finally {

    compassRequestRunning = false;

    setTimeout(getCompass,150);

  }

}

updateDropdown();
getCompass();

</script>

</body>
</html>
)rawliteral";

// ==========================================
// WRITE REGISTER
// ==========================================

void writeRegister(byte reg, byte value) {

  Wire.beginTransmission(HMC_ADDRESS);
  Wire.write(reg);
  Wire.write(value);
  Wire.endTransmission();

}

// ==========================================
// INITIALIZE SENSOR
// ==========================================

bool initializeSensor() {

  Wire.begin(SDA_PIN,SCL_PIN);
  Wire.setClock(100000);

  Wire.beginTransmission(HMC_ADDRESS);

  if (Wire.endTransmission() != 0) {
    return false;
  }

  writeRegister(0x00,0x70);
  writeRegister(0x01,0x20);
  writeRegister(0x02,0x00);

  delay(100);

  Wire.beginTransmission(HMC_ADDRESS);
  Wire.write(0x0A);
  Wire.endTransmission(false);

  if (Wire.requestFrom(HMC_ADDRESS,3) != 3) {
    return false;
  }

  char a = Wire.read();
  char b = Wire.read();
  char c = Wire.read();

  return (a=='H' && b=='4' && c=='3');

}

// ==========================================
// READ RAW SENSOR
// ==========================================

bool readRawSensor() {

  Wire.beginTransmission(HMC_ADDRESS);
  Wire.write(0x03);

  if (Wire.endTransmission(false) != 0) {
    return false;
  }

  if (Wire.requestFrom(HMC_ADDRESS,6) != 6) {
    return false;
  }

  int xHigh = Wire.read();
  int xLow  = Wire.read();

  int zHigh = Wire.read();
  int zLow  = Wire.read();

  int yHigh = Wire.read();
  int yLow  = Wire.read();

  rawX = (int16_t)((xHigh<<8)|xLow);
  rawZ = (int16_t)((zHigh<<8)|zLow);
  rawY = (int16_t)((yHigh<<8)|yLow);

  return true;

}

// ==========================================
// CALIBRATION
// ==========================================

void startCalibration() {
  if (calibrationActive) return;
  xMin = 32767; xMax = -32768; yMin = 32767; yMax = -32768;
  calibrationStartedAt = millis();
  calibrationActive = true;
  calibrationFailed = false;
  Serial.println("Calibration started: rotate device slowly in different orientations.");
}

void updateCalibration() {
  if (!calibrationActive) return;
  if (readRawSensor()) {
    if (rawX < xMin) xMin = rawX;
    if (rawX > xMax) xMax = rawX;
    if (rawY < yMin) yMin = rawY;
    if (rawY > yMax) yMax = rawY;
  }
  if (millis() - calibrationStartedAt < CALIBRATION_TIME) return;

  calibrationActive = false;
  float xRange = xMax - xMin, yRange = yMax - yMin;
  if (xRange < MIN_CALIBRATION_RANGE || yRange < MIN_CALIBRATION_RANGE) {
    calibrationFailed = true;
    calibrationMessageUntil = millis() + 4000;
    Serial.println("Calibration failed: insufficient range. Hold GPIO25 for 2 seconds to retry.");
    return;
  }

  xOffset = (xMax + xMin) / 2.0f;
  yOffset = (yMax + yMin) / 2.0f;
  calibrationSaved = true;
  calibrationPrefs.begin("compass", false);
  calibrationPrefs.putFloat("xoff", xOffset);
  calibrationPrefs.putFloat("yoff", yOffset);
  calibrationPrefs.putBool("valid", true);
  calibrationPrefs.end();
  calibrationFailed = false;
  calibrationMessageUntil = millis() + 3000;
  Serial.printf("Calibration saved. X offset %.1f, Y offset %.1f\\n", xOffset, yOffset);
}

void loadCalibration() {
  calibrationPrefs.begin("compass", true);
  calibrationSaved = calibrationPrefs.getBool("valid", false);
  if (calibrationSaved) {
    xOffset = calibrationPrefs.getFloat("xoff", 0);
    yOffset = calibrationPrefs.getFloat("yoff", 0);
  }
  calibrationPrefs.end();
}

void scanButtons() {
  const unsigned long now = millis();

  // BUTTON 1 (GPIO25): short press = NEXT; hold 2 seconds = CALIBRATE.
  bool nextReading = digitalRead(NEXT_CAL_BUTTON);
  if (nextReading != nextButtonLastReading) nextButtonDebounceAt = now;
  if (now - nextButtonDebounceAt > BUTTON_DEBOUNCE_MS &&
      nextReading != nextButtonStable) {
    nextButtonStable = nextReading;
    if (nextReading == LOW) {
      nextButtonPressedAt = now;
      nextLongPressHandled = false;
    } else if (!nextLongPressHandled) {
      nextButtonCount++;
    }
  }
  nextButtonLastReading = nextReading;

  if (nextButtonStable == LOW && !nextLongPressHandled &&
      now - nextButtonPressedAt >= CALIBRATION_HOLD_MS) {
    nextLongPressHandled = true;
    startCalibration();
  }

  // BUTTON 2 (GPIO26): short press = PREVIOUS; hold 2.5 seconds = DELETE.
  bool previousReading = digitalRead(PREVIOUS_BUTTON);
  if (previousReading != previousButtonLastReading)
    previousButtonDebounceAt = now;
  if (now - previousButtonDebounceAt > BUTTON_DEBOUNCE_MS &&
      previousReading != previousButtonStable) {
    previousButtonStable = previousReading;
    if (previousReading == LOW) {
      previousButtonPressedAt = now;
      previousLongPressHandled = false;
    } else if (!previousLongPressHandled) {
      previousButtonCount++;
    }
  }
  previousButtonLastReading = previousReading;

  if (previousButtonStable == LOW && !previousLongPressHandled &&
      now - previousButtonPressedAt >= DELETE_HOLD_MS) {
    previousLongPressHandled = true;
    deleteButtonCount++;
  }
}

bool calculateHeading() {
  if (!calibrationSaved || calibrationActive) {
    headingValid = false;
    return false;
  }
  if (!readRawSensor()) {
    return false;
  }

  float correctedX = rawX-xOffset;
  float correctedY = rawY-yOffset;

  float angle =
    atan2(correctedY,correctedX)*180.0/PI;

  angle -= NORTH_OFFSET_DEG;

  while (angle < 0) angle += 360;
  while (angle >= 360) angle -= 360;

  heading = angle;

  headingValid = true;

  return true;

}

// ==========================================
// GPS time is UTC; convert to India Standard Time (UTC+5:30).
String getLocalGpsTime() {
  if (!gps.time.isValid()) return "--:--:--";
  int mm = gps.time.minute() + 30;
  int hh = (gps.time.hour() + 5 + mm/60) % 24;
  mm %= 60;
  char b[12];
  snprintf(b,sizeof(b),"%02d:%02d:%02d",hh,mm,gps.time.second());
  return String(b);
}

void drawOled() {
  oled.clearBuffer();
  oled.setFont(u8g2_font_5x7_tf);
  oled.drawStr(0,8,"CHECKPOINT NAV");
  oled.drawHLine(0,10,128);

  if (calibrationActive) {
    int remaining = (int)((CALIBRATION_TIME - (millis()-calibrationStartedAt) + 999) / 1000);
    char timer[12]; snprintf(timer,sizeof(timer),"00:%02d",max(0,remaining));
    oled.setFont(u8g2_font_6x12_tf);
    oled.drawStr(0,27,"COMPASS CALIBRATION");
    oled.setFont(u8g2_font_logisoso24_tf);
    oled.drawStr(34,55,timer);
    oled.setFont(u8g2_font_5x7_tf);
    oled.drawStr(0,63,"Rotate device slowly");
    oled.sendBuffer(); return;
  }
  if (!calibrationSaved) {
    oled.setFont(u8g2_font_6x12_tf);
    oled.drawStr(0,28,"CALIBRATION NEEDED");
    oled.drawStr(0,45,"Hold NEXT 2 sec");
    oled.drawStr(0,60,"to calibrate");
    oled.sendBuffer(); return;
  }
  if (calibrationFailed && millis() < calibrationMessageUntil) {
    oled.setFont(u8g2_font_6x12_tf);
    oled.drawStr(0,28,"CALIBRATION FAILED");
    oled.drawStr(0,45,"Move more; retry");
    oled.drawStr(0,60,"Hold NEXT 2 sec");
    oled.sendBuffer(); return;
  }
  if (gpsFixValid && millis() < gpsReadyMessageUntil) {
    oled.setFont(u8g2_font_ncenB14_tr);
    const char* readyText = "GPS READY";
    int readyWidth = oled.getStrWidth(readyText);
    oled.drawStr((128 - readyWidth) / 2, 39, readyText);
    oled.sendBuffer(); return;
  }
  if (!gpsFixValid) {
    oled.setFont(u8g2_font_6x12_tf);
    oled.drawStr(0,30,"WAITING FOR GPS");
    oled.drawStr(0,46,"Check NEO-6M fix");
    oled.sendBuffer(); return;
  }
  oled.drawStr(0,19,gpsClock.c_str());
  const int cx=32, cy=44;
  oled.drawCircle(cx,cy,17);
  int ax=cx+(int)(sin(oledRelativeBearing*PI/180.0)*14);
  int ay=cy-(int)(cos(oledRelativeBearing*PI/180.0)*14);
  oled.drawLine(cx,cy,ax,ay); oled.drawDisc(ax,ay,2);
  char b[24]; oled.drawStr(58,19,oledTargetName.c_str());
  if (oledTargetDistance >= 0) {
    if (oledTargetDistance >= 1000) snprintf(b,sizeof(b),"Dist %.2fkm",oledTargetDistance/1000.0);
    else snprintf(b,sizeof(b),"Dist %.0fm",oledTargetDistance);
  } else snprintf(b,sizeof(b),"Dist --");
  oled.drawStr(58,30,b);
  snprintf(b,sizeof(b),"Head %.0f deg",heading); oled.drawStr(58,41,b);
  oled.drawStr(58,51,oledTurn.c_str());
  if (oledEtaMinutes >= 0) snprintf(b,sizeof(b),"ETA %.0f min",ceil(oledEtaMinutes));
  else snprintf(b,sizeof(b),"ETA --");
  oled.drawStr(58,61,b); oled.sendBuffer();
}

void handleOledUpdate() {
  if (server.hasArg("bearing")) oledTargetBearing=server.arg("bearing").toFloat();
  if (server.hasArg("distance")) oledTargetDistance=server.arg("distance").toFloat();
  if (server.hasArg("relative")) oledRelativeBearing=server.arg("relative").toFloat();
  if (server.hasArg("eta")) oledEtaMinutes=server.arg("eta").toFloat();
  if (server.hasArg("turn")) oledTurn=server.arg("turn");
  if (server.hasArg("name")) oledTargetName=server.arg("name");
  drawOled();
  server.send(200,"text/plain","OK");
}

// API HANDLER
// ==========================================

void handleAPI() {

  String json = "{";

  json += "\"sensor\":";
  json += sensorOK ? "true" : "false";

  json += ",\"valid\":";
  json += headingValid ? "true" : "false";

  json += ",\"heading\":";
  json += String(heading,2);

  json += ",\"x\":";
  json += String(rawX);

  json += ",\"y\":";
  json += String(rawY);

  json += ",\"z\":";
  json += String(rawZ);
  json += ",\"gps\":";
  json += gpsFixValid ? "true" : "false";
  json += ",\"fix\":";
  json += gpsFixValid ? "true" : "false";
  json += ",\"lat\":";
  json += String(gpsLat,6);
  json += ",\"lng\":";
  json += String(gpsLng,6);
  json += ",\"speed\":";
  json += String(gpsSpeedKmph,2);
  json += ",\"gpsSeq\":" + String(gpsLocationUpdateCount);
  json += ",\"time\":\"";
  json += gpsClock;
  json += "\"";

  json += ",\"nextBtn\":" + String(nextButtonCount);
  json += ",\"previousBtn\":" + String(previousButtonCount);
  json += ",\"deleteBtn\":" + String(deleteButtonCount);

  json += "}";

  server.sendHeader("Cache-Control","no-store");
  server.send(200,"application/json",json);

}

// ==========================================
// ROOT PAGE
// ==========================================

void handleRoot() {

  server.send_P(200,"text/html",PAGE);

}

// ==========================================
// SETUP
// ==========================================

void setup() {

  Serial.begin(115200);
  pinMode(NEXT_CAL_BUTTON, INPUT_PULLUP);
  pinMode(PREVIOUS_BUTTON, INPUT_PULLUP);

  Serial.println();
  Serial.println("CHECKPOINT NAVIGATION SYSTEM");
  GPSSerial.begin(9600, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
  Wire.begin(SDA_PIN,SCL_PIN);
  oled.begin();

  // Startup greeting shown on every power-on/reset for exactly one second.
  oled.clearBuffer();
  oled.setFont(u8g2_font_ncenB14_tr);
  const char* greeting = "WELCOME";
  int greetingWidth = oled.getStrWidth(greeting);
  oled.drawStr((128 - greetingWidth) / 2, 38, greeting);
  oled.sendBuffer();
  delay(1000);

  oled.clearBuffer();
  oled.setFont(u8g2_font_6x12_tf);
  oled.drawStr(0,20,"NAVIGATION START");
  oled.drawStr(0,40,"Starting sensors...");
  oled.sendBuffer();
  Serial.println("Initializing HMC5883L...");
  sensorOK = initializeSensor();

  if (!sensorOK) {

    Serial.println("HMC5883L NOT DETECTED!");
    Serial.println("Check sensor wiring.");

    while (true) {
      delay(1000);
    }

  }

  Serial.println("HMC5883L detected.");

  loadCalibration();
  if (calibrationSaved) Serial.println("Saved compass calibration loaded.");
  else Serial.println("No saved calibration. Hold GPIO25 for 2 seconds to calibrate.");

  Serial.println();
  Serial.println("LIVE HEADING STARTED");
  Serial.println("--------------------------------");

  // Print first heading immediately

  if (calculateHeading()) {

    Serial.print("HEADING: ");
    Serial.print(heading,2);
    Serial.println(" degrees");

  }

  // ========================================
  // START WIFI
  // ========================================

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID,AP_PASSWORD);

  Serial.println();
  Serial.println("WIFI STARTED");

  Serial.print("SSID: ");
  Serial.println(AP_SSID);

  Serial.print("IP Address: ");
  Serial.println(WiFi.softAPIP());

  server.on("/",handleRoot);
  server.on("/api",handleAPI);
  server.on("/oled",handleOledUpdate);
  server.begin();

  Serial.println("WEB SERVER READY");

}

// ==========================================
// MAIN LOOP
// ==========================================

void loop() {

  server.handleClient();
  scanButtons();
  updateCalibration();

  while (GPSSerial.available()) gps.encode(GPSSerial.read());
  if (gps.location.isUpdated()) gpsLocationUpdateCount++;
  if (gps.location.isValid() && gps.location.age() < 3000) {
    gpsLat=gps.location.lat();
    gpsLng=gps.location.lng();
    gpsFixValid=true;
    if (!gpsReadyAnnounced) {
      gpsReadyAnnounced = true;
      gpsReadyMessageUntil = millis() + 2000;
      Serial.println("GPS READY - current location acquired");
    }
    if (gps.speed.isValid() && gps.speed.age() < 3000) {
      float newSpeed = gps.speed.kmph();
      gpsSpeedKmph = 0.7f * gpsSpeedKmph + 0.3f * newSpeed;
    } else {
      gpsSpeedKmph = 0;
    }
    if (gps.date.isValid() && gps.time.isValid()) gpsClock=getLocalGpsTime();
  } else {
    gpsFixValid=false;
  }

  static unsigned long lastOledRefresh=0;
  if (millis()-lastOledRefresh >= 150) {
    lastOledRefresh=millis();
    drawOled();
  }

  static unsigned long lastHeadingTime = 0;

  if (millis()-lastHeadingTime >= 200) {

    lastHeadingTime = millis();

    if (calculateHeading()) {

      Serial.print("Heading: ");
      Serial.print(heading,2);

      Serial.print(" deg | X: ");
      Serial.print(rawX);

      Serial.print(" | Y: ");
      Serial.print(rawY);

      Serial.print(" | Z: ");
      Serial.println(rawZ);

    } else {

      Serial.println("HMC5883L READ ERROR");

    }

  }

  delay(5);

}
