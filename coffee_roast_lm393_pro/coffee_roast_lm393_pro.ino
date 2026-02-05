/*
 * Coffee Roaster First Crack Monitor - PRO VERSION
 * For M5StickC Plus with M5Stack Microphone Unit (LM393)
 * 
 * PRO FEATURES:
 * - FFT frequency analysis to distinguish first crack (~800Hz) vs second crack (~15kHz)
 * - Spectrum display showing frequency bands
 * - More accurate crack phase detection
 * - Separate tracking of first and second crack events
 * 
 * HARDWARE:
 * - M5StickC Plus
 * - M5Stack Microphone Unit (LM393) - plugs into Grove port
 * 
 * WIRING (Grove cable - just plug in!):
 * ┌──────────────────────────────────┐
 * │  Yellow (AO)  →  GPIO33 (Analog) │
 * │  White  (DO)  →  GPIO32 (Digital)│
 * │  Red    (5V)  →  5V              │
 * │  Black  (GND) →  GND             │
 * └──────────────────────────────────┘
 * 
 * ALARM OUTPUT:
 * - GPIO25 → Goes HIGH when first crack ends
 * 
 * BUTTONS:
 * - Button A (front): Start/Reset roast
 * - Button B (side): Toggle display mode
 * 
 * LIBRARY REQUIRED:
 * - Install "arduinoFFT" by kosme from Library Manager
 */

#include <M5StickCPlus.h>
#include <arduinoFFT.h>

// Double buffering sprite to eliminate flicker
TFT_eSprite canvas = TFT_eSprite(&M5.Lcd);

// ==================== PIN CONFIGURATION ====================
#define MIC_ANALOG_PIN      33      // Grove Yellow - Analog audio
#define MIC_DIGITAL_PIN     32      // Grove White - Digital trigger
#define ALARM_OUTPUT_PIN    25      // HAT connector - HIGH when 1st crack ends

// ==================== FFT CONFIGURATION ====================
#define SAMPLES             256     // Must be power of 2
#define SAMPLING_FREQ       8000    // Hz - Nyquist = 4kHz max detectable

// FFT buffers
double vReal[SAMPLES];
double vImag[SAMPLES];
ArduinoFFT<double> FFT = ArduinoFFT<double>(vReal, vImag, SAMPLES, SAMPLING_FREQ);

// Frequency bands for coffee crack detection
// First crack: ~500-1500 Hz (popcorn-like)
// Second crack: ~2000-4000 Hz (higher pitched, Rice Krispies-like)
// Note: Limited by 8kHz sampling (max 4kHz detection)
#define FIRST_CRACK_LOW     400
#define FIRST_CRACK_HIGH    1200
#define SECOND_CRACK_LOW    1800
#define SECOND_CRACK_HIGH   3500

// ==================== DETECTION THRESHOLDS ====================
#define AMPLITUDE_THRESHOLD     500     // Minimum amplitude to consider (raised to filter ambient noise)
#define FIRST_CRACK_THRESHOLD   300     // Energy threshold for first crack band
#define SECOND_CRACK_THRESHOLD  200     // Energy threshold for second crack band
#define SILENCE_TIMEOUT         15000   // 15 sec silence = crack ended (backup)
#define CRACK_START_COUNT       3       // Events needed to confirm crack

// Rate-based end detection
#define RATE_END_THRESHOLD      2       // Min rate to consider crack ongoing
#define RATE_DROP_RATIO         0.3     // End when rate < 30% of peak
#define MIN_POPS_BEFORE_END     15      // Must have this many pops before allowing end

// Overlay display
#define OVERLAY_DURATION        2500    // 2.5 seconds for overlay display

// ==================== TIMING ====================
#define POP_WINDOW_MS       5000    // Count pops per 5 seconds
#define HISTORY_SIZE        30      // 30 windows = 2.5 minutes
#define POP_MIN_INTERVAL    100     // Debounce ms

// ==================== DISPLAY ====================
#define SCREEN_WIDTH        240
#define SCREEN_HEIGHT       135
#define SPECTRUM_BANDS      16      // Number of frequency bands to display

// Spectrum data
double spectrumBands[SPECTRUM_BANDS];
double spectrumPeaks[SPECTRUM_BANDS];

// ==================== GLOBAL VARIABLES ====================
// Pop tracking - separate for first and second crack
int firstCrackCount = 0;
int secondCrackCount = 0;
int firstCrackHistory[HISTORY_SIZE];
int secondCrackHistory[HISTORY_SIZE];
int historyIndex = 0;
unsigned long lastWindowTime = 0;
unsigned long lastPopTime = 0;

// Audio
int audioCenter = 2048;
int currentAmplitude = 0;
double firstCrackEnergy = 0;
double secondCrackEnergy = 0;

// Roast state
enum RoastState {
    STATE_IDLE,
    STATE_WAITING,
    STATE_FIRST_CRACK,
    STATE_ROLLING,
    STATE_CRACK_ENDED,      // ALARM ACTIVE
    STATE_SECOND_CRACK,
    STATE_DONE
};

RoastState currentState = STATE_IDLE;
unsigned long roastStartTime = 0;
unsigned long firstCrackTime = 0;
unsigned long crackEndedTime = 0;
unsigned long secondCrackTime = 0;
unsigned long lastActivityTime = 0;
int peakFirstCrackRate = 0;
int peakSecondCrackRate = 0;
int totalFirstCrackPops = 0;
int totalSecondCrackPops = 0;

// Display
int displayMode = 0;    // 0=spectrum, 1=stats, 2=calibration

// Overlay state
bool showCrackStartOverlay = false;
bool showCrackEndOverlay = false;
unsigned long overlayStartTime = 0;
unsigned long firstCrackDuration = 0;   // Duration of first crack phase
int previousRate = 0;                    // For trend detection

// Alarm
bool alarmActive = false;

// ==================== SETUP ====================
void setup() {
    Serial.begin(115200);
    Serial.println("\n=========================================");
    Serial.println("Coffee Roaster Monitor - PRO VERSION");
    Serial.println("M5Stack LM393 Mic + FFT Frequency Analysis");
    Serial.println("=========================================\n");
    
    M5.begin();
    M5.Lcd.setRotation(1);
    M5.Lcd.fillScreen(BLACK);

    // Create sprite for double buffering (eliminates flicker)
    canvas.createSprite(SCREEN_WIDTH, SCREEN_HEIGHT);
    canvas.setTextWrap(false);
    
    // Setup pins
    pinMode(MIC_ANALOG_PIN, INPUT);
    pinMode(MIC_DIGITAL_PIN, INPUT);
    pinMode(ALARM_OUTPUT_PIN, OUTPUT);
    digitalWrite(ALARM_OUTPUT_PIN, LOW);
    
    // Initialize arrays
    for (int i = 0; i < HISTORY_SIZE; i++) {
        firstCrackHistory[i] = 0;
        secondCrackHistory[i] = 0;
    }
    for (int i = 0; i < SPECTRUM_BANDS; i++) {
        spectrumBands[i] = 0;
        spectrumPeaks[i] = 0;
    }
    
    // Welcome screen
    M5.Lcd.setTextSize(2);
    M5.Lcd.setTextColor(ORANGE);
    M5.Lcd.setCursor(20, 20);
    M5.Lcd.println("Coffee Roast");
    M5.Lcd.setCursor(30, 45);
    M5.Lcd.println("Monitor PRO");
    
    M5.Lcd.setTextSize(1);
    M5.Lcd.setTextColor(CYAN);
    M5.Lcd.setCursor(25, 75);
    M5.Lcd.println("FFT Frequency Analysis");
    M5.Lcd.setCursor(25, 90);
    M5.Lcd.println("1st crack: ~800Hz");
    M5.Lcd.setCursor(25, 105);
    M5.Lcd.println("2nd crack: ~2-4kHz");
    
    M5.Lcd.setTextColor(WHITE);
    M5.Lcd.setCursor(50, 120);
    M5.Lcd.println("Press A to start");
    
    delay(3000);
    
    Serial.println("Ready - press Button A to start.\n");
}

// ==================== AUDIO SAMPLING & FFT ====================
void sampleAndAnalyze() {
    unsigned long samplingPeriod = 1000000 / SAMPLING_FREQ;  // microseconds
    
    // Collect samples
    for (int i = 0; i < SAMPLES; i++) {
        unsigned long startMicros = micros();
        
        vReal[i] = analogRead(MIC_ANALOG_PIN);
        vImag[i] = 0;
        
        // Wait for next sample time
        while (micros() - startMicros < samplingPeriod) {
            // busy wait for accurate timing
        }
    }
    
    // Calculate DC offset and amplitude
    double sum = 0;
    double maxVal = 0, minVal = 4095;
    for (int i = 0; i < SAMPLES; i++) {
        sum += vReal[i];
        if (vReal[i] > maxVal) maxVal = vReal[i];
        if (vReal[i] < minVal) minVal = vReal[i];
    }
    audioCenter = sum / SAMPLES;
    currentAmplitude = maxVal - minVal;
    
    // Remove DC offset
    for (int i = 0; i < SAMPLES; i++) {
        vReal[i] -= audioCenter;
    }
    
    // Perform FFT
    FFT.windowing(FFTWindow::Hamming, FFTDirection::Forward);
    FFT.compute(FFTDirection::Forward);
    FFT.complexToMagnitude();
    
    // Calculate spectrum bands for display
    int binsPerBand = (SAMPLES / 2) / SPECTRUM_BANDS;
    for (int band = 0; band < SPECTRUM_BANDS; band++) {
        double bandSum = 0;
        for (int bin = 0; bin < binsPerBand; bin++) {
            int index = band * binsPerBand + bin;
            if (index < SAMPLES / 2) {
                bandSum += vReal[index];
            }
        }
        spectrumBands[band] = bandSum / binsPerBand;
        
        // Track peaks with decay
        if (spectrumBands[band] > spectrumPeaks[band]) {
            spectrumPeaks[band] = spectrumBands[band];
        } else {
            spectrumPeaks[band] *= 0.95;  // Slow decay
        }
    }
    
    // Calculate energy in first crack and second crack frequency bands
    firstCrackEnergy = getBandEnergy(FIRST_CRACK_LOW, FIRST_CRACK_HIGH);
    secondCrackEnergy = getBandEnergy(SECOND_CRACK_LOW, SECOND_CRACK_HIGH);
}

double getBandEnergy(int lowFreq, int highFreq) {
    // Convert frequency to FFT bin index
    int lowBin = (lowFreq * SAMPLES) / SAMPLING_FREQ;
    int highBin = (highFreq * SAMPLES) / SAMPLING_FREQ;
    
    lowBin = constrain(lowBin, 1, SAMPLES / 2 - 1);
    highBin = constrain(highBin, 1, SAMPLES / 2 - 1);
    
    double energy = 0;
    for (int i = lowBin; i <= highBin; i++) {
        energy += vReal[i];
    }
    
    return energy / (highBin - lowBin + 1);
}

// ==================== POP DETECTION ====================
int detectPop() {
    // Returns: 0 = no pop, 1 = first crack, 2 = second crack
    
    unsigned long now = millis();
    if (now - lastPopTime < POP_MIN_INTERVAL) {
        return 0;  // Debounce
    }
    
    // Check if amplitude is significant
    if (currentAmplitude < AMPLITUDE_THRESHOLD) {
        return 0;
    }
    
    // Classify by frequency content
    bool isFirstCrack = firstCrackEnergy > FIRST_CRACK_THRESHOLD;
    bool isSecondCrack = secondCrackEnergy > SECOND_CRACK_THRESHOLD;
    
    if (isFirstCrack && firstCrackEnergy > secondCrackEnergy * 1.5) {
        lastPopTime = now;
        lastActivityTime = now;
        firstCrackCount++;
        totalFirstCrackPops++;
        return 1;
    } else if (isSecondCrack && secondCrackEnergy > firstCrackEnergy * 0.8) {
        lastPopTime = now;
        lastActivityTime = now;
        secondCrackCount++;
        totalSecondCrackPops++;
        return 2;
    } else if (isFirstCrack) {
        // Default to first crack if ambiguous
        lastPopTime = now;
        lastActivityTime = now;
        firstCrackCount++;
        totalFirstCrackPops++;
        return 1;
    }
    
    return 0;
}

// ==================== ALARM CONTROL ====================
void setAlarm(bool active) {
    if (active != alarmActive) {
        alarmActive = active;
        digitalWrite(ALARM_OUTPUT_PIN, active ? HIGH : LOW);
        
        Serial.printf("*** ALARM %s ***\n", active ? "ACTIVATED" : "OFF");
        
        if (active) {
            for (int i = 0; i < 5; i++) {
                M5.Beep.tone(1500, 150);
                delay(200);
                M5.Beep.tone(2000, 150);
                delay(200);
            }
            M5.Beep.mute();
        }
    }
}

// ==================== STATE MACHINE ====================
void updateState() {
    unsigned long now = millis();
    int fcRate = firstCrackHistory[historyIndex > 0 ? historyIndex - 1 : HISTORY_SIZE - 1];
    int scRate = secondCrackHistory[historyIndex > 0 ? historyIndex - 1 : HISTORY_SIZE - 1];
    unsigned long silenceTime = now - lastActivityTime;

    switch (currentState) {
        case STATE_IDLE:
            break;

        case STATE_WAITING:
            if (fcRate >= CRACK_START_COUNT) {
                currentState = STATE_FIRST_CRACK;
                firstCrackTime = now;
                showCrackStartOverlay = true;
                overlayStartTime = now;
                playAlert(1);
                Serial.println(">>> FIRST CRACK STARTED (freq confirmed) <<<");
            }
            break;

        case STATE_FIRST_CRACK:
            if (fcRate > peakFirstCrackRate) peakFirstCrackRate = fcRate;

            if (fcRate >= 5) {
                currentState = STATE_ROLLING;
                Serial.println(">>> FIRST CRACK ROLLING <<<");
            }

            if (silenceTime > SILENCE_TIMEOUT && totalFirstCrackPops < 10) {
                currentState = STATE_WAITING;
                totalFirstCrackPops = 0;
            }
            break;

        case STATE_ROLLING:
            if (fcRate > peakFirstCrackRate) peakFirstCrackRate = fcRate;

            // Check for second crack starting during first crack
            if (scRate >= CRACK_START_COUNT) {
                currentState = STATE_SECOND_CRACK;
                secondCrackTime = now;
                playAlert(3);
                Serial.println(">>> SECOND CRACK STARTED (freq detected) <<<");
            }
            // Rate-based end detection: check if rate has dropped significantly
            else {
                bool rateDropped = (fcRate < RATE_END_THRESHOLD) ||
                                   (peakFirstCrackRate > 0 && fcRate < peakFirstCrackRate * RATE_DROP_RATIO);
                bool enoughPops = totalFirstCrackPops >= MIN_POPS_BEFORE_END;

                // End if rate dropped and we had enough pops, OR silence timeout (backup)
                if ((rateDropped && enoughPops) || silenceTime > SILENCE_TIMEOUT) {
                    currentState = STATE_CRACK_ENDED;
                    crackEndedTime = now;
                    firstCrackDuration = now - firstCrackTime;
                    showCrackEndOverlay = true;
                    overlayStartTime = now;
                    setAlarm(true);
                    Serial.printf(">>> FIRST CRACK ENDED - rate:%d, peak:%d, total:%d <<<\n",
                                  fcRate, peakFirstCrackRate, totalFirstCrackPops);
                }
            }
            break;

        case STATE_CRACK_ENDED:
            // Check for second crack
            if (scRate >= CRACK_START_COUNT) {
                currentState = STATE_SECOND_CRACK;
                secondCrackTime = now;
                setAlarm(false);
                playAlert(3);
                Serial.println(">>> SECOND CRACK STARTED <<<");
            }
            // Check if first crack resumes
            if (fcRate >= 2 && silenceTime < 5000) {
                currentState = STATE_ROLLING;
                setAlarm(false);
            }
            break;

        case STATE_SECOND_CRACK:
            if (scRate > peakSecondCrackRate) peakSecondCrackRate = scRate;

            if (silenceTime > SILENCE_TIMEOUT) {
                currentState = STATE_DONE;
                playAlert(4);
                Serial.println(">>> ROAST COMPLETE <<<");
            }
            break;
            
        case STATE_DONE:
            break;
    }
}

// ==================== ALERTS ====================
void playAlert(int type) {
    switch (type) {
        case 1:  // First crack started
            M5.Beep.tone(800, 150);
            delay(200);
            M5.Beep.tone(1000, 150);
            delay(200);
            M5.Beep.tone(1200, 200);
            break;
        case 3:  // Second crack (warning!)
            for (int i = 0; i < 4; i++) {
                M5.Beep.tone(2500, 80);
                delay(120);
            }
            break;
        case 4:  // Done
            M5.Beep.tone(1200, 100);
            delay(150);
            M5.Beep.tone(1000, 100);
            delay(150);
            M5.Beep.tone(800, 100);
            delay(150);
            M5.Beep.tone(600, 300);
            break;
    }
    M5.Beep.mute();
}

// ==================== DISPLAY ====================

// Full-screen overlay for first crack start
void drawCrackStartOverlay() {
    canvas.fillSprite(YELLOW);
    canvas.setTextColor(BLACK);
    canvas.setTextSize(3);

    // Center "1ST CRACK!" text
    int textWidth = 11 * 18;  // Approximate width for text size 3
    int x = (SCREEN_WIDTH - textWidth) / 2;
    int y = (SCREEN_HEIGHT - 24) / 2;  // Text size 3 is ~24 pixels high

    canvas.setCursor(x, y);
    canvas.print("1ST CRACK!");

    // Show current crack count below
    canvas.setTextSize(2);
    canvas.setCursor((SCREEN_WIDTH - 100) / 2, y + 35);
    canvas.printf("Count: %d", totalFirstCrackPops);

    canvas.pushSprite(0, 0);
}

// Full-screen overlay for first crack end
void drawCrackEndOverlay() {
    canvas.fillSprite(RED);
    canvas.setTextColor(WHITE);
    canvas.setTextSize(2);

    // "1ST CRACK ENDED!" centered
    int y = 30;
    canvas.setCursor(20, y);
    canvas.print("1ST CRACK ENDED!");

    // Total crack count
    y += 35;
    canvas.setCursor(50, y);
    canvas.printf("Total: %d cracks", totalFirstCrackPops);

    // Duration of first crack
    y += 30;
    if (firstCrackDuration > 0) {
        unsigned long secs = firstCrackDuration / 1000;
        canvas.setCursor(45, y);
        canvas.printf("Duration: %d:%02d", secs / 60, secs % 60);
    }

    canvas.pushSprite(0, 0);
}

// Rate display replacing the dual graph
void drawRateDisplay() {
    int yBase = 95;

    // Get current rate
    int fcRate = firstCrackHistory[historyIndex > 0 ? historyIndex - 1 : HISTORY_SIZE - 1];

    // Determine trend
    char trendChar;
    uint16_t trendColor;
    if (fcRate > previousRate + 1) {
        trendChar = '^';  // Rising (using ^ instead of ▲ for ASCII compatibility)
        trendColor = GREEN;
    } else if (fcRate < previousRate - 1) {
        trendChar = 'v';  // Falling
        trendColor = RED;
    } else {
        trendChar = '-';  // Stable
        trendColor = DARKGREY;
    }

    // Large crack count display
    canvas.setTextSize(2);
    uint16_t countColor = (currentState == STATE_FIRST_CRACK || currentState == STATE_ROLLING) ? YELLOW : WHITE;
    canvas.setTextColor(countColor);
    canvas.setCursor(5, yBase);
    canvas.printf("CRACKS:%d", totalFirstCrackPops);

    // Current rate
    canvas.setTextColor(CYAN);
    canvas.setCursor(140, yBase);
    canvas.printf("R:%d/5s", fcRate);

    // Second line: Peak rate and trend
    canvas.setTextSize(1);
    canvas.setCursor(5, yBase + 20);
    canvas.setTextColor(ORANGE);
    canvas.printf("Peak:%d/5s", peakFirstCrackRate);

    // Trend indicator
    canvas.setCursor(90, yBase + 20);
    canvas.setTextColor(trendColor);
    canvas.printf("%c %s", trendChar,
                  trendChar == '^' ? "rising" :
                  trendChar == 'v' ? "falling" : "stable");

    // Alarm status
    canvas.setCursor(160, yBase + 20);
    canvas.setTextColor(alarmActive ? RED : DARKGREY);
    canvas.printf("G%d:%s", ALARM_OUTPUT_PIN, alarmActive ? "HI" : "LO");
}

void drawDisplay() {
    // Check for overlay display first
    if (showCrackStartOverlay) {
        drawCrackStartOverlay();
        return;
    }
    if (showCrackEndOverlay) {
        drawCrackEndOverlay();
        return;
    }

    canvas.fillSprite(BLACK);

    // Large elapsed time at top-left (text size 2)
    canvas.setTextSize(2);
    canvas.setTextColor(CYAN);
    canvas.setCursor(5, 5);
    if (roastStartTime > 0) {
        unsigned long secs = (millis() - roastStartTime) / 1000;
        canvas.printf("%02d:%02d", secs / 60, secs % 60);
    } else {
        canvas.print("--:--");
    }

    // Alarm banner
    if (alarmActive) {
        canvas.fillRect(70, 0, SCREEN_WIDTH - 70, 22, RED);
        canvas.setTextSize(1);
        canvas.setTextColor(WHITE);
        canvas.setCursor(80, 6);
        canvas.print("!! 1ST CRACK ENDED !!");
    } else {
        drawStateIndicator();
    }

    if (displayMode == 0) {
        drawSpectrum();
        drawRateDisplay();
    } else if (displayMode == 1) {
        drawStats();
    } else {
        drawCalibration();
    }

    // Bottom bar
    canvas.setTextSize(1);
    canvas.setCursor(5, SCREEN_HEIGHT - 10);
    canvas.setTextColor(DARKGREY);
    canvas.print("A:Start/Reset  B:Mode");

    // Push the entire frame at once (eliminates flicker)
    canvas.pushSprite(0, 0);
}

void drawStateIndicator() {
    uint16_t color;
    const char* text;

    switch (currentState) {
        case STATE_IDLE: color = DARKGREY; text = "IDLE"; break;
        case STATE_WAITING: color = BLUE; text = "WAITING"; break;
        case STATE_FIRST_CRACK: color = YELLOW; text = "1ST CRACK"; break;
        case STATE_ROLLING: color = ORANGE; text = "ROLLING!"; break;
        case STATE_CRACK_ENDED: color = RED; text = "ENDED!"; break;
        case STATE_SECOND_CRACK: color = MAGENTA; text = "2ND CRACK"; break;
        case STATE_DONE: color = GREEN; text = "DONE"; break;
        default: color = WHITE; text = "???";
    }

    // Positioned to the right of elapsed time
    canvas.fillRoundRect(70, 3, 78, 17, 3, color);
    canvas.setTextSize(1);
    canvas.setTextColor(BLACK);
    canvas.setCursor(76, 7);
    canvas.print(text);
}

void drawSpectrum() {
    int yBase = 75;        // Moved down to make room for elapsed time
    int specHeight = 35;   // Reduced height
    int barWidth = (SCREEN_WIDTH - 20) / SPECTRUM_BANDS;
    int xStart = 10;

    // Calculate first crack band positions for bracket
    int fcLowBand = (FIRST_CRACK_LOW * SPECTRUM_BANDS * 2) / SAMPLING_FREQ;
    int fcHighBand = (FIRST_CRACK_HIGH * SPECTRUM_BANDS * 2) / SAMPLING_FREQ;
    fcLowBand = constrain(fcLowBand, 0, SPECTRUM_BANDS - 1);
    fcHighBand = constrain(fcHighBand, 0, SPECTRUM_BANDS - 1);

    int bracketX1 = xStart + fcLowBand * barWidth;
    int bracketX2 = xStart + (fcHighBand + 1) * barWidth;

    // Draw bracket/box around first crack frequency range
    canvas.drawRect(bracketX1 - 1, yBase - specHeight - 2, bracketX2 - bracketX1 + 2, specHeight + 4, YELLOW);

    // Find max for scaling
    double maxVal = 1;
    for (int i = 0; i < SPECTRUM_BANDS; i++) {
        if (spectrumPeaks[i] > maxVal) maxVal = spectrumPeaks[i];
    }

    // Draw spectrum bars
    for (int i = 0; i < SPECTRUM_BANDS; i++) {
        int barHeight = map(spectrumBands[i], 0, maxVal, 0, specHeight);
        int peakHeight = map(spectrumPeaks[i], 0, maxVal, 0, specHeight);
        int x = xStart + i * barWidth;

        // Color based on frequency range
        uint16_t color;
        float freq = (float)i / SPECTRUM_BANDS * (SAMPLING_FREQ / 2);

        if (freq >= FIRST_CRACK_LOW && freq <= FIRST_CRACK_HIGH) {
            color = YELLOW;  // First crack band
        } else if (freq >= SECOND_CRACK_LOW && freq <= SECOND_CRACK_HIGH) {
            color = RED;     // Second crack band
        } else {
            color = GREEN;
        }

        // Draw bar
        if (barHeight > 0) {
            canvas.fillRect(x, yBase - barHeight, barWidth - 1, barHeight, color);
        }

        // Draw peak marker
        if (peakHeight > 0) {
            canvas.drawLine(x, yBase - peakHeight, x + barWidth - 2, yBase - peakHeight, WHITE);
        }
    }

    // Label for first crack bracket
    canvas.setTextSize(1);
    canvas.setTextColor(YELLOW);
    canvas.setCursor(bracketX1, yBase + 5);
    canvas.print("[1st Crack]");

    // Hz scale at bottom
    canvas.setTextColor(DARKGREY);
    canvas.setCursor(xStart, yBase + 15);
    canvas.print("0");
    canvas.setCursor(xStart + (SCREEN_WIDTH - 20) / 2 - 10, yBase + 15);
    canvas.print("2kHz");
    canvas.setCursor(SCREEN_WIDTH - 30, yBase + 15);
    canvas.print("4kHz");
}

void drawStats() {
    canvas.setTextSize(1);
    int y = 22;
    int lineH = 14;

    // Elapsed
    canvas.setCursor(10, y);
    canvas.setTextColor(CYAN);
    canvas.print("Elapsed: ");
    canvas.setTextColor(WHITE);
    if (roastStartTime > 0) {
        unsigned long secs = (millis() - roastStartTime) / 1000;
        canvas.printf("%02d:%02d", secs / 60, secs % 60);
    } else {
        canvas.print("--:--");
    }
    y += lineH;

    // First crack
    canvas.setCursor(10, y);
    canvas.setTextColor(YELLOW);
    canvas.print("1st Crack: ");
    canvas.setTextColor(WHITE);
    if (firstCrackTime > 0) {
        unsigned long secs = (firstCrackTime - roastStartTime) / 1000;
        canvas.printf("%02d:%02d (pk:%d, tot:%d)", secs / 60, secs % 60,
                      peakFirstCrackRate, totalFirstCrackPops);
    } else {
        canvas.print("--:--");
    }
    y += lineH;

    // Crack ended
    canvas.setCursor(10, y);
    canvas.setTextColor(ORANGE);
    canvas.print("1st End: ");
    canvas.setTextColor(WHITE);
    if (crackEndedTime > 0) {
        unsigned long secs = (crackEndedTime - roastStartTime) / 1000;
        canvas.printf("%02d:%02d", secs / 60, secs % 60);
    } else {
        canvas.print("--:--");
    }
    y += lineH;

    // Second crack
    canvas.setCursor(10, y);
    canvas.setTextColor(RED);
    canvas.print("2nd Crack: ");
    canvas.setTextColor(WHITE);
    if (secondCrackTime > 0) {
        unsigned long secs = (secondCrackTime - roastStartTime) / 1000;
        canvas.printf("%02d:%02d (pk:%d, tot:%d)", secs / 60, secs % 60,
                      peakSecondCrackRate, totalSecondCrackPops);
    } else {
        canvas.print("--:--");
    }
    y += lineH;

    // Current energy readings
    canvas.setCursor(10, y);
    canvas.setTextColor(GREEN);
    canvas.printf("Amp:%d FC:%.0f SC:%.0f", currentAmplitude, firstCrackEnergy, secondCrackEnergy);
    y += lineH;

    // Alarm status
    canvas.setCursor(10, y);
    canvas.setTextColor(alarmActive ? RED : DARKGREY);
    canvas.printf("Alarm GPIO%d: %s", ALARM_OUTPUT_PIN, alarmActive ? "ACTIVE!" : "off");
}

// Calibration mode - shows live levels for adjusting mic pot
void drawCalibration() {
    static int maxAmp = 0;
    static double maxFC = 0;
    static unsigned long lastReset = 0;

    // Reset max values every 5 seconds
    if (millis() - lastReset > 5000) {
        maxAmp = 0;
        maxFC = 0;
        lastReset = millis();
    }

    // Track peaks
    if (currentAmplitude > maxAmp) maxAmp = currentAmplitude;
    if (firstCrackEnergy > maxFC) maxFC = firstCrackEnergy;

    canvas.setTextSize(2);
    canvas.setTextColor(CYAN);
    canvas.setCursor(10, 25);
    canvas.print("CALIBRATION");

    canvas.setTextSize(1);
    canvas.setTextColor(WHITE);
    canvas.setCursor(10, 50);
    canvas.print("Adjust pot until quiet room shows:");
    canvas.setCursor(10, 62);
    canvas.print("Amp < 300, FC Energy < 200");

    // Current amplitude with bar
    int y = 80;
    canvas.setCursor(10, y);
    canvas.setTextColor(currentAmplitude > AMPLITUDE_THRESHOLD ? RED : GREEN);
    canvas.printf("Amp: %4d (max:%4d)", currentAmplitude, maxAmp);

    // Draw bar for amplitude (scale 0-1000)
    int barWidth = map(constrain(currentAmplitude, 0, 1000), 0, 1000, 0, 100);
    canvas.fillRect(140, y, barWidth, 8, currentAmplitude > AMPLITUDE_THRESHOLD ? RED : GREEN);
    canvas.drawRect(140, y, 100, 8, WHITE);
    // Threshold marker
    int threshX = 140 + map(AMPLITUDE_THRESHOLD, 0, 1000, 0, 100);
    canvas.drawLine(threshX, y - 2, threshX, y + 10, YELLOW);

    // First crack energy with bar
    y += 18;
    canvas.setCursor(10, y);
    canvas.setTextColor(firstCrackEnergy > FIRST_CRACK_THRESHOLD ? RED : GREEN);
    canvas.printf("FC:  %4.0f (max:%4.0f)", firstCrackEnergy, maxFC);

    barWidth = map(constrain((int)firstCrackEnergy, 0, 600), 0, 600, 0, 100);
    canvas.fillRect(140, y, barWidth, 8, firstCrackEnergy > FIRST_CRACK_THRESHOLD ? RED : GREEN);
    canvas.drawRect(140, y, 100, 8, WHITE);
    threshX = 140 + map(FIRST_CRACK_THRESHOLD, 0, 600, 0, 100);
    canvas.drawLine(threshX, y - 2, threshX, y + 10, YELLOW);

    // Instructions
    canvas.setTextColor(DARKGREY);
    canvas.setCursor(10, 118);
    canvas.print("Yellow line = threshold. Stay GREEN.");
}

// ==================== BUTTONS ====================
void handleButtons() {
    M5.update();
    
    if (M5.BtnA.wasPressed()) {
        if (currentState == STATE_IDLE || currentState == STATE_DONE) {
            startRoast();
        } else {
            resetRoast();
        }
    }
    
    if (M5.BtnB.wasPressed()) {
        displayMode = (displayMode + 1) % 3;  // 0=spectrum, 1=stats, 2=calibration
    }
}

void startRoast() {
    roastStartTime = millis();
    firstCrackTime = 0;
    crackEndedTime = 0;
    secondCrackTime = 0;
    lastActivityTime = millis();
    peakFirstCrackRate = 0;
    peakSecondCrackRate = 0;
    firstCrackCount = 0;
    secondCrackCount = 0;
    totalFirstCrackPops = 0;
    totalSecondCrackPops = 0;
    historyIndex = 0;
    previousRate = 0;
    firstCrackDuration = 0;
    showCrackStartOverlay = false;
    showCrackEndOverlay = false;

    for (int i = 0; i < HISTORY_SIZE; i++) {
        firstCrackHistory[i] = 0;
        secondCrackHistory[i] = 0;
    }

    setAlarm(false);
    currentState = STATE_WAITING;

    M5.Beep.tone(1000, 150);
    delay(200);
    M5.Beep.mute();

    Serial.println("\n=== ROAST STARTED (PRO MODE) ===");
    Serial.println("Monitoring with FFT frequency analysis...\n");
}

void resetRoast() {
    setAlarm(false);
    currentState = STATE_IDLE;
    roastStartTime = 0;
    firstCrackTime = 0;
    crackEndedTime = 0;
    secondCrackTime = 0;
    
    M5.Beep.tone(500, 200);
    delay(250);
    M5.Beep.mute();
    
    Serial.println("\n=== ROAST RESET ===\n");
}

// ==================== MAIN LOOP ====================
void loop() {
    static unsigned long lastDisplay = 0;
    static unsigned long lastWindow = 0;

    unsigned long now = millis();

    // Handle overlay timeout
    if (showCrackStartOverlay && (now - overlayStartTime >= OVERLAY_DURATION)) {
        showCrackStartOverlay = false;
    }
    if (showCrackEndOverlay && (now - overlayStartTime >= OVERLAY_DURATION)) {
        showCrackEndOverlay = false;
    }

    // Sample and analyze with FFT
    sampleAndAnalyze();

    // Detect pops by frequency - only when roast is active
    if (currentState != STATE_IDLE && currentState != STATE_DONE) {
        int popType = detectPop();
        if (popType == 1) {
            Serial.printf("POP: 1st crack (E:%.0f)\n", firstCrackEnergy);
        } else if (popType == 2) {
            Serial.printf("POP: 2nd crack (E:%.0f)\n", secondCrackEnergy);
        }
    }

    // Update history window
    if (now - lastWindow >= POP_WINDOW_MS) {
        // Store previous rate for trend detection before updating
        int prevIdx = historyIndex > 0 ? historyIndex - 1 : HISTORY_SIZE - 1;
        previousRate = firstCrackHistory[prevIdx];

        firstCrackHistory[historyIndex] = firstCrackCount;
        secondCrackHistory[historyIndex] = secondCrackCount;

        Serial.printf("Window: 1st=%d, 2nd=%d | State:%d | Alarm:%s | Peak:%d\n",
                      firstCrackCount, secondCrackCount, currentState,
                      alarmActive ? "ON" : "off", peakFirstCrackRate);

        historyIndex = (historyIndex + 1) % HISTORY_SIZE;
        firstCrackCount = 0;
        secondCrackCount = 0;
        lastWindow = now;
    }
    
    // Update state machine
    if (currentState != STATE_IDLE) {
        updateState();
    }
    
    // Handle buttons
    handleButtons();
    
    // Update display (~10 FPS due to FFT overhead)
    if (now - lastDisplay >= 100) {
        drawDisplay();
        lastDisplay = now;
    }
}
