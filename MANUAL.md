# Coffee Roaster First Crack Monitor - Operating Manual

## Overview

This device monitors coffee roasting and detects first crack using FFT frequency analysis. It alerts you when first crack ends so you can stop the roast at the optimal time.

## Hardware

### Components
- **M5StickC Plus** - Main controller with display
- **M5Stack LM393 Microphone Unit** - Sound detection via Grove port

### Wiring
The LM393 mic plugs directly into the Grove port on the M5StickC Plus:
| Wire Color | Connection |
|------------|------------|
| Yellow | GPIO33 (Analog audio) |
| White | GPIO32 (Digital trigger) |
| Red | 5V |
| Black | GND |

### Alarm Output
- **GPIO25** goes HIGH when first crack ends
- Can be connected to external alarm, relay, or automation system

## Buttons

| Button | Location | Function |
|--------|----------|----------|
| **A** | Front | Start roast / Reset (when running) |
| **B** | Side | Cycle display modes |

## Display Modes

Press **Button B** to cycle through modes:

### Mode 0: Spectrum View (Default)
- Large elapsed time (top left)
- State indicator (top right)
- FFT spectrum with frequency bars
- Yellow bracket marks first crack frequency range (400-1200 Hz)
- Crack count and rate display
- Trend indicator (^ rising, v falling, - stable)

### Mode 1: Stats View
- Elapsed time
- First crack start time, peak rate, total pops
- First crack end time
- Second crack info
- Current amplitude and energy readings
- Alarm status

### Mode 2: Calibration View
- Live amplitude and energy readings
- Visual bars showing current levels vs thresholds
- Max values (resets every 5 seconds)
- Used for adjusting the microphone sensitivity pot

## Calibration

### Initial Setup
1. Press **Button B** twice to enter calibration mode
2. Place the microphone in a quiet room (no roaster running)
3. Locate the potentiometer (small screw) on the LM393 module
4. Adjust until readings stay in the green zone:
   - **Amp** < 300
   - **FC Energy** < 200

### Pot Adjustment
- **Clockwise** = More sensitive (higher values)
- **Counter-clockwise** = Less sensitive (lower values)

### Target Settings
- Quiet room: Both bars should stay GREEN (below yellow threshold line)
- During first crack: Bars should spike into RED (above threshold)

## Operation

### Starting a Roast
1. Position microphone near roaster (but away from direct heat)
2. Press **Button A** to start monitoring
3. State changes to "WAITING"
4. Timer begins counting

### During Roasting
The device automatically progresses through states:

| State | Color | Meaning |
|-------|-------|---------|
| IDLE | Grey | Not monitoring |
| WAITING | Blue | Listening for first crack |
| 1ST CRACK | Yellow | First crack detected (3+ pops in 5s) |
| ROLLING | Orange | First crack in full progress (5+ pops in 5s) |
| ENDED | Red | First crack finished - **ALARM ACTIVE** |
| 2ND CRACK | Magenta | Second crack detected |
| DONE | Green | Roast complete |

### First Crack Detection
- Monitors frequency band 400-1200 Hz (first crack signature)
- Requires 3 pops in a 5-second window to confirm
- Tracks peak rate and total pop count

### First Crack End Detection
Triggers when ANY of these conditions are met:
1. Pop rate drops below 2 per 5 seconds
2. Pop rate drops below 30% of peak rate
3. 15 seconds of silence (backup)

Requires minimum 15 pops before allowing end detection.

### Overlay Alerts
- **Yellow full-screen**: "1ST CRACK!" - appears for 2.5 seconds when first crack starts
- **Red full-screen**: "1ST CRACK ENDED!" - shows total count and duration

### Alarm
When first crack ends:
- GPIO25 goes HIGH
- Audible beep pattern plays
- Display shows red "ENDED" state
- Alarm banner appears in spectrum view

### Resetting
- Press **Button A** during a roast to reset and return to IDLE
- Press **Button A** in IDLE or DONE to start a new roast

## Detection Thresholds

| Parameter | Value | Description |
|-----------|-------|-------------|
| AMPLITUDE_THRESHOLD | 500 | Minimum signal amplitude |
| FIRST_CRACK_THRESHOLD | 300 | Energy in 400-1200 Hz band |
| SECOND_CRACK_THRESHOLD | 200 | Energy in 1800-3500 Hz band |
| CRACK_START_COUNT | 3 | Pops per window to confirm crack |
| SILENCE_TIMEOUT | 15 sec | Backup end detection |
| MIN_POPS_BEFORE_END | 15 | Minimum pops before allowing end |

## Troubleshooting

### False triggers in quiet room
- Enter calibration mode and reduce mic sensitivity (turn pot counter-clockwise)
- Ensure amplitude stays below 300 when quiet

### Not detecting cracks
- Enter calibration mode and increase mic sensitivity (turn pot clockwise)
- Move microphone closer to roaster
- Check that first crack frequency band (yellow bars) shows activity during cracks

### Display flickering
- Should not occur with current version (uses double buffering)
- If seen, report issue

### Alarm triggers too early
- First crack may be ending naturally
- Check that MIN_POPS_BEFORE_END (15) is being reached
- Monitor the rate display - end triggers when rate drops significantly

### Alarm triggers too late
- SILENCE_TIMEOUT is set to 15 seconds as backup
- Primary detection uses rate drop - ensure peak rate is being tracked

## Serial Monitor

Connect via USB at 115200 baud to see debug output:
- Pop detections with energy values
- Window summaries (pops per 5 seconds)
- State transitions
- Alarm status

## Frequency Ranges

| Crack Type | Frequency | Sound Character |
|------------|-----------|-----------------|
| First Crack | 400-1200 Hz | Popcorn-like pop |
| Second Crack | 1800-3500 Hz | Rice Krispies snap |

Note: 8kHz sampling limits detection to 4kHz max (Nyquist).

## Technical Specs

- FFT: 256 samples at 8kHz
- Display: 240x135 pixels
- Update rate: ~10 FPS
- Pop debounce: 100ms minimum between detections
- History: 30 windows (2.5 minutes)
