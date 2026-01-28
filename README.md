# Coffee Roast Monitor - M5StickC Plus

**First Crack Detection System for Home Coffee Roasting**

Monitors coffee bean popping sounds during roasting using M5StickC Plus with external microphone unit.

---

## Features

- ✅ **Real-time audio waveform display**
- ✅ **Pop frequency graph over time**
- ✅ **First crack detection with alerts**
- ✅ **GPIO alarm output when first crack ends**
- ✅ **Automatic "crack ended" notification**
- ✅ **Roast timing display**
- ✅ **Peak pop rate tracking**

---

## Coffee Roasting Sound Science

| Phase | Temperature | Sound | Frequency | Characteristics |
|-------|-------------|-------|-----------|-----------------|
| **First Crack** | 385-405°F (196-208°C) | Popcorn popping | ~800 Hz | Louder, slower rate |
| **Second Crack** | 440-455°F (224°C) | Rice Krispies | ~15 kHz | Quieter, 5x faster |

The monitor detects amplitude spikes from the popping sounds and tracks their frequency over time.

---

## Hardware Required

- **M5StickC Plus**
- **M5Stack Microphone Unit (SPM1423)** - Connects to Grove port
- Optional: External buzzer/relay connected to GPIO26

---

## Wiring

### External Microphone (Grove Port)
Simply plug the M5 Microphone Unit into the Grove connector - no wiring needed!

```
M5 Mic Unit ──────► Grove Port
  (plug and play)
```

### Alarm Output (GPIO26)
Connect your external alarm (buzzer, relay, LED) to the HAT connector:

```
HAT Connector Pinout:
┌─────┬─────┬────┬─────┬─────┬─────┬─────┐
│ G26 │ G36 │ G0 │ BAT │ 5V  │ GND │ 3V3 │
└──┬──┴─────┴────┴─────┴─────┴──┬──┴─────┘
   │                            │
   └── Alarm Output             └── Ground
       (HIGH when 1st crack ends)
```

**GPIO26 Behavior:**
- **LOW** = Idle, waiting, or during first crack
- **HIGH** = First crack has ended (pause before 2nd crack)
- Returns to **LOW** if second crack starts or reset

---

## Included Files

| File | Description |
|------|-------------|
| `coffee_roast_monitor_ext_mic.ino` | **Recommended** - External mic + GPIO26 alarm output |
| `coffee_roast_monitor.ino` | Basic version with internal mic only |
| `coffee_roast_monitor_pro.ino` | FFT frequency analysis version (internal mic) |

---

## Arduino IDE Setup

### 1. Install Board Support

1. Open Arduino IDE
2. Go to **File → Preferences**
3. Add to "Additional Boards Manager URLs":
   ```
   https://m5stack.oss-cn-shenzhen.aliyuncs.com/resource/arduino/package_m5stack_index.json
   ```
4. Go to **Tools → Board → Boards Manager**
5. Search "M5Stack" and install **M5Stack by M5Stack**

### 2. Install Libraries

Go to **Sketch → Include Library → Manage Libraries** and install:
- `M5StickCPlus` by M5Stack

### 3. Select Board

- **Tools → Board → M5Stack → M5Stick-C-Plus**
- **Tools → Port → (your COM port)**

### 4. Upload Code

1. Open `coffee_roast_monitor_ext_mic.ino`
2. Click Upload (→ button)

---

## Usage

### Controls

| Button | Action |
|--------|--------|
| **Button A** (front large) | Start/Reset roast session |
| **Button B** (side) | Toggle display mode |

### Display Modes

**Mode 0: Waveform + Graph**
```
┌─────────────────────────────────────┐
│ COFFEE ROAST MONITOR   [ROLLING!]  │
│                                     │
│ ╔═══════════════════════════════╗  │
│ ║ ~~~∿∿∿∿~~~∿∿~~~∿∿∿∿∿~~~      ║  │  ← Waveform
│ ╚═══════════════════════════════╝  │
│                                     │
│ Pops/5s: 12                         │
│ ▁▂▃▅▇█▇▅▄▃▂▁▁▂▃▄▅▇█▇▅▃▂▁▁▂▃▄▅     │  ← Pop frequency graph
│                                     │
│ A:Start/Reset  B:Mode               │
└─────────────────────────────────────┘
```

**Mode 1: Stats**
```
┌─────────────────────────────────────┐
│ COFFEE ROAST MONITOR   [ROLLING!]  │
│                                     │
│ Time:  08:45                        │
│ 1st@:  06:30                        │
│ Peak:  15/5s                        │
│ Amp:   4523                         │
│                                     │
│ A:Start/Reset  B:Mode               │
└─────────────────────────────────────┘
```

### States

| State | Color | GPIO26 | Meaning |
|-------|-------|--------|---------|
| IDLE | Gray | LOW | Waiting for user to start |
| WAITING | Blue | LOW | Monitoring for first crack |
| 1ST CRACK | Yellow | LOW | First pops detected |
| ROLLING! | Orange | LOW | Full first crack in progress |
| ENDED! | Red | **HIGH** | **Crack finished - ALARM ACTIVE!** |
| 2ND CRACK | Magenta | LOW | Second crack started |
| DONE | Green | LOW | Roast complete |

### Alarm Output (GPIO26)

The alarm output is designed to signal the critical pause between first and second crack:

- **When to stop for LIGHT roast:** Just as first crack starts
- **When to stop for MEDIUM roast:** When first crack ends (GPIO26 goes HIGH)
- **When to stop for DARK roast:** Just as second crack starts

Connect GPIO26 to:
- An external buzzer (with transistor driver)
- A relay to control roaster power
- An LED indicator
- Any 3.3V logic input

### Alerts

- **Ascending tones**: First crack started
- **Alternating high tones**: First crack ended (alarm active)
- **Rapid beeps**: Second crack warning!

---

## Tuning for Your Setup

Edit these values in the code if needed:

```cpp
// Detection thresholds
#define POP_THRESHOLD       2000    // Increase if too sensitive, decrease if missing pops
#define POP_MIN_INTERVAL    50      // Minimum ms between pops (debounce)
#define SILENCE_TIMEOUT     15000   // ms of silence to declare crack ended
```

### Finding the Right Threshold

1. Start with default values
2. Run the monitor while roasting
3. Watch Serial Monitor (115200 baud) for pop detection messages
4. If detecting background noise as pops → increase `POP_THRESHOLD`
5. If missing actual pops → decrease `POP_THRESHOLD`

---

## Tips for Best Results

1. **Position the microphone close to the roaster** (6-12 inches)
2. **Reduce background noise** (turn off fans, music, etc.)
3. **First crack typically starts 6-10 minutes into roast**
4. **Rolling first crack** = many pops in quick succession
5. **Watch for the end** - pops will slow then stop

---

## Roast Level Reference

| Stop Point | Roast Level | Taste Profile |
|------------|-------------|---------------|
| Before first crack | Under-roasted | Grassy, sour |
| Start of first crack | Light (Cinnamon) | Bright, acidic |
| During first crack | Light-Medium (City) | Complex, fruity |
| End of first crack | Medium (Full City) | Balanced, sweet |
| Before second crack | Medium-Dark | Caramel, chocolate |
| Start of second crack | Dark (Vienna) | Bold, bittersweet |
| During second crack | Very Dark (French) | Smoky, intense |

---

## Troubleshooting

### No audio / flat waveform
- Check I2S pin definitions match your hardware
- Ensure microphone isn't covered

### Too many false positives
- Increase `POP_THRESHOLD`
- Move away from noise sources
- Check for mechanical vibrations

### Missing actual pops
- Decrease `POP_THRESHOLD`
- Move microphone closer to roaster
- Increase `MIC_GAIN` if using external mic

### Display issues
- Ensure `M5StickCPlus` library is installed
- Try different USB cable
- Restart Arduino IDE

---

## Serial Monitor Output

Connect at 115200 baud to see debug output:

```
Coffee Roaster Monitor Started
POP! Amplitude: 3421
POP! Amplitude: 4102
Window: 5 pops, State: 2
POP! Amplitude: 3856
POP! Amplitude: 4521
POP! Amplitude: 3102
Window: 12 pops, State: 3
...
```

---

## Future Improvements

- [ ] Add temperature sensor (MAX6675 + thermocouple)
- [ ] Log roast profiles to SD card
- [ ] WiFi connectivity for remote monitoring
- [ ] Frequency analysis to distinguish first/second crack
- [ ] Automatic roast profiling

---

## License

MIT License - Free to use and modify

---

## Credits

- Audio detection based on amplitude spike analysis
- Coffee roasting acoustics research by Dr. Preston Wilson, UT Austin
- M5Stack libraries and examples
