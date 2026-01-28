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
#define AMPLITUDE_THRESHOLD     200     // Minimum amplitude to consider
#define FIRST_CRACK_THRESHOLD   150     // Energy threshold for first crack band
#define SECOND_CRACK_THRESHOLD  100     // Energy threshold for second crack band
#define SILENCE_TIMEOUT         12000   // 12 sec silence = crack ended
#define CRACK_START_COUNT       3       // Events needed to confirm crack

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
int displayMode = 0;    // 0=spectrum, 1=stats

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
            // Check if first crack ended
            else if (silenceTime > SILENCE_TIMEOUT) {
                currentState = STATE_CRACK_ENDED;
                crackEndedTime = now;
                setAlarm(true);
                Serial.println(">>> FIRST CRACK ENDED - ALARM ACTIVE <<<");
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
void drawDisplay() {
    M5.Lcd.fillScreen(BLACK);
    
    // Header
    M5.Lcd.setTextSize(1);
    M5.Lcd.setTextColor(WHITE);
    M5.Lcd.setCursor(5, 3);
    M5.Lcd.print("COFFEE ROAST PRO [FFT]");
    
    // Alarm banner
    if (alarmActive) {
        M5.Lcd.fillRect(0, 0, SCREEN_WIDTH, 18, RED);
        M5.Lcd.setTextColor(WHITE);
        M5.Lcd.setCursor(40, 4);
        M5.Lcd.print("!! FIRST CRACK ENDED !!");
    } else {
        drawStateIndicator();
    }
    
    if (displayMode == 0) {
        drawSpectrum();
        drawDualGraph();
    } else {
        drawStats();
    }
    
    // Bottom bar
    M5.Lcd.setCursor(5, SCREEN_HEIGHT - 10);
    M5.Lcd.setTextColor(DARKGREY);
    M5.Lcd.print("A:Start/Reset  B:Mode");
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
    
    M5.Lcd.fillRoundRect(160, 1, 78, 15, 3, color);
    M5.Lcd.setTextColor(BLACK);
    M5.Lcd.setCursor(166, 4);
    M5.Lcd.print(text);
}

void drawSpectrum() {
    int yBase = 65;
    int specHeight = 40;
    int barWidth = (SCREEN_WIDTH - 20) / SPECTRUM_BANDS;
    int xStart = 10;
    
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
            M5.Lcd.fillRect(x, yBase - barHeight, barWidth - 1, barHeight, color);
        }
        
        // Draw peak marker
        if (peakHeight > 0) {
            M5.Lcd.drawLine(x, yBase - peakHeight, x + barWidth - 2, yBase - peakHeight, WHITE);
        }
    }
    
    // Labels
    M5.Lcd.setTextColor(YELLOW);
    M5.Lcd.setCursor(5, yBase + 3);
    M5.Lcd.print("1st");
    
    M5.Lcd.setTextColor(RED);
    M5.Lcd.setCursor(SCREEN_WIDTH - 25, yBase + 3);
    M5.Lcd.print("2nd");
    
    // Energy values
    M5.Lcd.setCursor(80, yBase + 3);
    M5.Lcd.setTextColor(CYAN);
    M5.Lcd.printf("E1:%.0f E2:%.0f", firstCrackEnergy, secondCrackEnergy);
}

void drawDualGraph() {
    int yBase = 115;
    int graphHeight = 30;
    int barWidth = 4;
    int xStart = 5;
    
    // Find max
    int maxVal = 1;
    for (int i = 0; i < HISTORY_SIZE; i++) {
        if (firstCrackHistory[i] > maxVal) maxVal = firstCrackHistory[i];
        if (secondCrackHistory[i] > maxVal) maxVal = secondCrackHistory[i];
    }
    
    // Current rates
    int fcNow = firstCrackHistory[historyIndex > 0 ? historyIndex - 1 : HISTORY_SIZE - 1];
    int scNow = secondCrackHistory[historyIndex > 0 ? historyIndex - 1 : HISTORY_SIZE - 1];
    
    M5.Lcd.setCursor(5, yBase - graphHeight - 8);
    M5.Lcd.setTextColor(YELLOW);
    M5.Lcd.printf("1st:%d", fcNow);
    
    M5.Lcd.setCursor(55, yBase - graphHeight - 8);
    M5.Lcd.setTextColor(RED);
    M5.Lcd.printf("2nd:%d", scNow);
    
    M5.Lcd.setCursor(105, yBase - graphHeight - 8);
    M5.Lcd.setTextColor(alarmActive ? RED : DARKGREY);
    M5.Lcd.printf("G%d:%s", ALARM_OUTPUT_PIN, alarmActive ? "HI" : "LO");
    
    // Draw stacked bars
    for (int i = 0; i < HISTORY_SIZE; i++) {
        int idx = (historyIndex + i) % HISTORY_SIZE;
        int fc = map(firstCrackHistory[idx], 0, maxVal, 0, graphHeight);
        int sc = map(secondCrackHistory[idx], 0, maxVal, 0, graphHeight);
        int x = xStart + i * (barWidth + 1);
        
        if (fc > 0) {
            M5.Lcd.fillRect(x, yBase - fc, barWidth, fc, YELLOW);
        }
        if (sc > 0) {
            M5.Lcd.fillRect(x, yBase - fc - sc, barWidth, sc, RED);
        }
    }
}

void drawStats() {
    M5.Lcd.setTextSize(1);
    int y = 22;
    int lineH = 14;
    
    // Elapsed
    M5.Lcd.setCursor(10, y);
    M5.Lcd.setTextColor(CYAN);
    M5.Lcd.print("Elapsed: ");
    M5.Lcd.setTextColor(WHITE);
    if (roastStartTime > 0) {
        unsigned long secs = (millis() - roastStartTime) / 1000;
        M5.Lcd.printf("%02d:%02d", secs / 60, secs % 60);
    } else {
        M5.Lcd.print("--:--");
    }
    y += lineH;
    
    // First crack
    M5.Lcd.setCursor(10, y);
    M5.Lcd.setTextColor(YELLOW);
    M5.Lcd.print("1st Crack: ");
    M5.Lcd.setTextColor(WHITE);
    if (firstCrackTime > 0) {
        unsigned long secs = (firstCrackTime - roastStartTime) / 1000;
        M5.Lcd.printf("%02d:%02d (pk:%d, tot:%d)", secs / 60, secs % 60, 
                      peakFirstCrackRate, totalFirstCrackPops);
    } else {
        M5.Lcd.print("--:--");
    }
    y += lineH;
    
    // Crack ended
    M5.Lcd.setCursor(10, y);
    M5.Lcd.setTextColor(ORANGE);
    M5.Lcd.print("1st End: ");
    M5.Lcd.setTextColor(WHITE);
    if (crackEndedTime > 0) {
        unsigned long secs = (crackEndedTime - roastStartTime) / 1000;
        M5.Lcd.printf("%02d:%02d", secs / 60, secs % 60);
    } else {
        M5.Lcd.print("--:--");
    }
    y += lineH;
    
    // Second crack
    M5.Lcd.setCursor(10, y);
    M5.Lcd.setTextColor(RED);
    M5.Lcd.print("2nd Crack: ");
    M5.Lcd.setTextColor(WHITE);
    if (secondCrackTime > 0) {
        unsigned long secs = (secondCrackTime - roastStartTime) / 1000;
        M5.Lcd.printf("%02d:%02d (pk:%d, tot:%d)", secs / 60, secs % 60,
                      peakSecondCrackRate, totalSecondCrackPops);
    } else {
        M5.Lcd.print("--:--");
    }
    y += lineH;
    
    // Current energy readings
    M5.Lcd.setCursor(10, y);
    M5.Lcd.setTextColor(GREEN);
    M5.Lcd.printf("Amp:%d FC:%.0f SC:%.0f", currentAmplitude, firstCrackEnergy, secondCrackEnergy);
    y += lineH;
    
    // Alarm status
    M5.Lcd.setCursor(10, y);
    M5.Lcd.setTextColor(alarmActive ? RED : DARKGREY);
    M5.Lcd.printf("Alarm GPIO%d: %s", ALARM_OUTPUT_PIN, alarmActive ? "ACTIVE!" : "off");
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
        displayMode = (displayMode + 1) % 2;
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
    
    // Sample and analyze with FFT
    sampleAndAnalyze();
    
    // Detect pops by frequency
    int popType = detectPop();
    if (popType == 1) {
        Serial.printf("POP: 1st crack (E:%.0f)\n", firstCrackEnergy);
    } else if (popType == 2) {
        Serial.printf("POP: 2nd crack (E:%.0f)\n", secondCrackEnergy);
    }
    
    // Update history window
    if (now - lastWindow >= POP_WINDOW_MS) {
        firstCrackHistory[historyIndex] = firstCrackCount;
        secondCrackHistory[historyIndex] = secondCrackCount;
        
        Serial.printf("Window: 1st=%d, 2nd=%d | State:%d | Alarm:%s\n",
                      firstCrackCount, secondCrackCount, currentState,
                      alarmActive ? "ON" : "off");
        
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
