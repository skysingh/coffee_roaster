/*
 * Coffee Roaster First Crack Monitor
 * For M5StickC Plus with M5Stack Microphone Unit (LM393)
 * 
 * HARDWARE:
 * - M5StickC Plus
 * - M5Stack Microphone Unit (LM393) - plugs into Grove port
 * 
 * WIRING (Grove cable - just plug in!):
 * ┌────────────────────────────────────┐
 * │  LM393 Mic    →   M5StickC Plus    │
 * ├────────────────────────────────────┤
 * │  AO (Analog)  →   GPIO36 (ADC)     │
 * │  DO (Digital) →   GPIO26           │
 * │  5V           →   5V               │
 * │  GND          →   GND              │
 * └────────────────────────────────────┘
 * 
 * The LM393 unit has a potentiometer to adjust the digital trigger threshold.
 * For best results, adjust it so the onboard LED flickers when beans pop.
 * 
 * ALARM OUTPUT:
 * - GPIO25 (directly accessible on HAT connector)
 * - Goes HIGH when first crack ends (silence after cracking)
 * - Perfect for triggering external buzzer or relay
 * 
 * BUTTONS:
 * - Button A (front): Start/Reset roast
 * - Button B (side): Toggle display mode
 */

#include <M5StickCPlus.h>

// ==================== PIN CONFIGURATION ====================
// LM393 Microphone Unit (via Grove port on M5StickC Plus)
// Grove connector: G33(Yellow), G32(White), 5V(Red), GND(Black)
#define MIC_ANALOG_PIN      33      // Grove Yellow - Analog audio signal (AO)
#define MIC_DIGITAL_PIN     32      // Grove White - Digital threshold output (DO)

// Alarm Output Pin (directly controllable)
#define ALARM_OUTPUT_PIN    25      // HAT connector - HIGH when 1st crack ends

// ==================== DETECTION THRESHOLDS ====================
// For analog signal processing
#define AUDIO_CENTER        2048    // ADC midpoint (12-bit = 0-4095)
#define POP_THRESHOLD       300     // Amplitude above center to detect pop
#define POP_MIN_INTERVAL    80      // Minimum ms between pops (debounce)

// For digital signal (LM393 comparator output)
#define USE_DIGITAL_DETECT  true    // true = use DO pin, false = use analog

// Silence detection
#define SILENCE_TIMEOUT     12000   // 12 sec of silence = crack ended
#define CRACK_START_COUNT   3       // Pops needed to confirm crack started
#define ROLLING_THRESHOLD   5       // Pops per window for "rolling" crack

// ==================== TIMING ====================
#define SAMPLE_INTERVAL     2       // Sample audio every 2ms
#define POP_WINDOW_MS       5000    // Count pops per 5 seconds  
#define HISTORY_SIZE        30      // 30 windows = 2.5 minutes history

// ==================== DISPLAY ====================
#define SCREEN_WIDTH        240
#define SCREEN_HEIGHT       135
#define WAVEFORM_HEIGHT     50
#define GRAPH_HEIGHT        45

// Waveform buffer
#define WAVEFORM_SAMPLES    240
int16_t waveformBuffer[WAVEFORM_SAMPLES];
int waveformIndex = 0;

// ==================== GLOBAL VARIABLES ====================
// Pop detection
unsigned long lastPopTime = 0;
int popCount = 0;
int popHistory[HISTORY_SIZE];
int historyIndex = 0;
unsigned long lastWindowTime = 0;

// Audio monitoring
int audioValue = 0;
int audioMin = 4095;
int audioMax = 0;
int audioAvg = AUDIO_CENTER;

// Roast state
enum RoastState {
    STATE_IDLE,
    STATE_WAITING,          // Waiting for first crack
    STATE_FIRST_CRACK,      // First crack starting
    STATE_ROLLING,          // Rolling first crack
    STATE_CRACK_ENDED,      // First crack ended - ALARM ON!
    STATE_SECOND_CRACK,     // Second crack started  
    STATE_DONE              // Roast complete
};

RoastState currentState = STATE_IDLE;
unsigned long roastStartTime = 0;
unsigned long firstCrackTime = 0;
unsigned long crackEndedTime = 0;
unsigned long lastActivityTime = 0;
int peakPopRate = 0;
int totalPops = 0;

// Display
int displayMode = 0;

// Alarm
bool alarmActive = false;

// ==================== SETUP ====================
void setup() {
    Serial.begin(115200);
    Serial.println("\n=====================================");
    Serial.println("Coffee Roaster First Crack Monitor");
    Serial.println("M5Stack Microphone Unit (LM393)");
    Serial.println("=====================================\n");
    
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
        popHistory[i] = 0;
    }
    for (int i = 0; i < WAVEFORM_SAMPLES; i++) {
        waveformBuffer[i] = AUDIO_CENTER;
    }
    
    // Welcome screen
    M5.Lcd.setTextSize(2);
    M5.Lcd.setTextColor(ORANGE);
    M5.Lcd.setCursor(20, 25);
    M5.Lcd.println("Coffee Roast");
    M5.Lcd.setCursor(45, 50);
    M5.Lcd.println("Monitor");
    
    M5.Lcd.setTextSize(1);
    M5.Lcd.setTextColor(CYAN);
    M5.Lcd.setCursor(35, 80);
    M5.Lcd.println("LM393 Mic on Grove");
    
    M5.Lcd.setTextColor(YELLOW);
    M5.Lcd.setCursor(30, 95);
    M5.Lcd.printf("Alarm Output: GPIO%d", ALARM_OUTPUT_PIN);
    
    M5.Lcd.setTextColor(WHITE);
    M5.Lcd.setCursor(45, 115);
    M5.Lcd.println("Press A to start");
    
    delay(3000);
    
    Serial.printf("Analog input: GPIO%d\n", MIC_ANALOG_PIN);
    Serial.printf("Digital input: GPIO%d\n", MIC_DIGITAL_PIN);
    Serial.printf("Alarm output: GPIO%d\n", ALARM_OUTPUT_PIN);
    Serial.println("\nAdjust potentiometer on LM393 for sensitivity.");
    Serial.println("Ready - press Button A to start.\n");
}

// ==================== AUDIO READING ====================
void readAudio() {
    // Read analog value (0-4095 on ESP32)
    audioValue = analogRead(MIC_ANALOG_PIN);
    
    // Store in waveform buffer
    waveformBuffer[waveformIndex] = audioValue;
    waveformIndex = (waveformIndex + 1) % WAVEFORM_SAMPLES;
    
    // Track min/max for auto-scaling
    if (audioValue < audioMin) audioMin = audioValue;
    if (audioValue > audioMax) audioMax = audioValue;
    
    // Running average (for baseline)
    audioAvg = (audioAvg * 15 + audioValue) / 16;
}

bool detectPop() {
    unsigned long now = millis();
    
    // Debounce
    if (now - lastPopTime < POP_MIN_INTERVAL) {
        return false;
    }
    
    bool popDetected = false;
    
    if (USE_DIGITAL_DETECT) {
        // Use digital output from LM393 (active LOW when sound detected)
        // Note: DO goes LOW when sound exceeds threshold set by potentiometer
        static bool lastDigitalState = HIGH;
        bool digitalState = digitalRead(MIC_DIGITAL_PIN);
        
        // Detect falling edge (sound detected)
        if (digitalState == LOW && lastDigitalState == HIGH) {
            popDetected = true;
        }
        lastDigitalState = digitalState;
    } else {
        // Use analog threshold detection
        int amplitude = abs(audioValue - audioAvg);
        if (amplitude > POP_THRESHOLD) {
            popDetected = true;
        }
    }
    
    if (popDetected) {
        lastPopTime = now;
        lastActivityTime = now;
        popCount++;
        totalPops++;
        return true;
    }
    
    return false;
}

// ==================== ALARM CONTROL ====================
void setAlarm(bool active) {
    if (active != alarmActive) {
        alarmActive = active;
        digitalWrite(ALARM_OUTPUT_PIN, active ? HIGH : LOW);
        
        Serial.printf("*** ALARM %s ***\n", active ? "ACTIVATED" : "OFF");
        
        if (active) {
            // Play alarm sound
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
    int currentRate = popHistory[historyIndex > 0 ? historyIndex - 1 : HISTORY_SIZE - 1];
    unsigned long silenceTime = now - lastActivityTime;
    
    switch (currentState) {
        case STATE_IDLE:
            break;
            
        case STATE_WAITING:
            if (currentRate >= CRACK_START_COUNT) {
                currentState = STATE_FIRST_CRACK;
                firstCrackTime = now;
                playAlert(1);
                Serial.println(">>> FIRST CRACK STARTED <<<");
            }
            break;
            
        case STATE_FIRST_CRACK:
            if (currentRate > peakPopRate) peakPopRate = currentRate;
            
            if (currentRate >= ROLLING_THRESHOLD) {
                currentState = STATE_ROLLING;
                Serial.println(">>> FIRST CRACK ROLLING <<<");
            }
            
            // Check for false positive
            if (silenceTime > SILENCE_TIMEOUT && totalPops < 10) {
                currentState = STATE_WAITING;
                totalPops = 0;
                Serial.println(">>> False positive, back to waiting <<<");
            }
            break;
            
        case STATE_ROLLING:
            if (currentRate > peakPopRate) peakPopRate = currentRate;
            
            // Check if crack ended
            if (silenceTime > SILENCE_TIMEOUT) {
                currentState = STATE_CRACK_ENDED;
                crackEndedTime = now;
                setAlarm(true);  // ALARM ON!
                Serial.println(">>> FIRST CRACK ENDED - ALARM ACTIVE <<<");
            }
            break;
            
        case STATE_CRACK_ENDED:
            // Alarm active - waiting between cracks
            
            // Check for second crack
            if (currentRate >= CRACK_START_COUNT) {
                currentState = STATE_SECOND_CRACK;
                setAlarm(false);
                playAlert(3);
                Serial.println(">>> SECOND CRACK STARTED <<<");
            }
            
            // Check if first crack resumes
            if (currentRate >= 2 && silenceTime < 5000) {
                currentState = STATE_ROLLING;
                setAlarm(false);
                Serial.println(">>> First crack resumed <<<");
            }
            break;
            
        case STATE_SECOND_CRACK:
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
    M5.Lcd.print("COFFEE ROAST [LM393]");
    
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
        drawWaveform();
        drawPopGraph();
    } else {
        drawStats();
    }
    
    // GPIO status bar
    M5.Lcd.setCursor(5, SCREEN_HEIGHT - 20);
    M5.Lcd.setTextColor(DARKGREY);
    M5.Lcd.printf("GPIO%d: ", ALARM_OUTPUT_PIN);
    M5.Lcd.setTextColor(alarmActive ? RED : GREEN);
    M5.Lcd.print(alarmActive ? "HIGH" : "LOW");
    
    M5.Lcd.setCursor(100, SCREEN_HEIGHT - 20);
    M5.Lcd.setTextColor(DARKGREY);
    M5.Lcd.printf("DO:%d", digitalRead(MIC_DIGITAL_PIN));
    
    // Button hints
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

void drawWaveform() {
    int yBase = 48;
    int xStart = 5;
    
    // Border
    M5.Lcd.drawRect(xStart - 1, yBase - WAVEFORM_HEIGHT/2 - 1, 
                    WAVEFORM_SAMPLES + 2, WAVEFORM_HEIGHT + 2, DARKGREY);
    
    // Find range for scaling
    int waveMin = 4095, waveMax = 0;
    for (int i = 0; i < WAVEFORM_SAMPLES; i++) {
        if (waveformBuffer[i] < waveMin) waveMin = waveformBuffer[i];
        if (waveformBuffer[i] > waveMax) waveMax = waveformBuffer[i];
    }
    int range = max(waveMax - waveMin, 100);
    int center = (waveMax + waveMin) / 2;
    
    // Draw waveform
    int16_t prevY = yBase;
    for (int x = 0; x < WAVEFORM_SAMPLES; x++) {
        int idx = (waveformIndex + x) % WAVEFORM_SAMPLES;
        int16_t y = yBase - map(waveformBuffer[idx], center - range/2, center + range/2, 
                                -WAVEFORM_HEIGHT/2, WAVEFORM_HEIGHT/2);
        y = constrain(y, yBase - WAVEFORM_HEIGHT/2, yBase + WAVEFORM_HEIGHT/2);
        
        // Color based on amplitude
        uint16_t color = GREEN;
        int amp = abs(waveformBuffer[idx] - audioAvg);
        if (amp > POP_THRESHOLD) {
            color = RED;
        } else if (amp > POP_THRESHOLD / 2) {
            color = YELLOW;
        }
        
        if (x > 0) {
            M5.Lcd.drawLine(xStart + x - 1, prevY, xStart + x, y, color);
        }
        prevY = y;
    }
    
    // Show current value
    M5.Lcd.setCursor(5, yBase + WAVEFORM_HEIGHT/2 + 3);
    M5.Lcd.setTextColor(CYAN);
    M5.Lcd.printf("ADC:%4d Avg:%4d", audioValue, audioAvg);
}

void drawPopGraph() {
    int yBase = 115;
    int xStart = 5;
    int barWidth = (SCREEN_WIDTH - 10) / HISTORY_SIZE;
    
    // Find max for scaling
    int maxPops = 1;
    for (int i = 0; i < HISTORY_SIZE; i++) {
        if (popHistory[i] > maxPops) maxPops = popHistory[i];
    }
    
    // Labels
    M5.Lcd.setTextColor(CYAN);
    M5.Lcd.setCursor(xStart, yBase - GRAPH_HEIGHT - 8);
    M5.Lcd.print("Pops/5s:");
    M5.Lcd.setTextColor(WHITE);
    M5.Lcd.printf("%d", popHistory[historyIndex > 0 ? historyIndex - 1 : HISTORY_SIZE - 1]);
    
    M5.Lcd.setCursor(100, yBase - GRAPH_HEIGHT - 8);
    M5.Lcd.setTextColor(ORANGE);
    M5.Lcd.printf("Pk:%d Tot:%d", peakPopRate, totalPops);
    
    // Draw bars
    for (int i = 0; i < HISTORY_SIZE; i++) {
        int idx = (historyIndex + i) % HISTORY_SIZE;
        int barHeight = map(popHistory[idx], 0, maxPops, 0, GRAPH_HEIGHT - 5);
        
        uint16_t color;
        if (popHistory[idx] >= ROLLING_THRESHOLD) color = ORANGE;
        else if (popHistory[idx] > 0) color = YELLOW;
        else color = DARKGREY;
        
        int x = xStart + i * barWidth;
        if (barHeight > 0) {
            M5.Lcd.fillRect(x, yBase - barHeight, barWidth - 1, barHeight, color);
        }
    }
}

void drawStats() {
    M5.Lcd.setTextSize(1);
    int y = 22;
    int lineH = 15;
    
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
    
    // First crack start
    M5.Lcd.setCursor(10, y);
    M5.Lcd.setTextColor(YELLOW);
    M5.Lcd.print("1st Start: ");
    M5.Lcd.setTextColor(WHITE);
    if (firstCrackTime > 0) {
        unsigned long secs = (firstCrackTime - roastStartTime) / 1000;
        M5.Lcd.printf("%02d:%02d", secs / 60, secs % 60);
    } else {
        M5.Lcd.print("--:--");
    }
    y += lineH;
    
    // First crack end
    M5.Lcd.setCursor(10, y);
    M5.Lcd.setTextColor(RED);
    M5.Lcd.print("1st End: ");
    M5.Lcd.setTextColor(WHITE);
    if (crackEndedTime > 0) {
        unsigned long secs = (crackEndedTime - roastStartTime) / 1000;
        M5.Lcd.printf("%02d:%02d", secs / 60, secs % 60);
    } else {
        M5.Lcd.print("--:--");
    }
    y += lineH;
    
    // Duration
    M5.Lcd.setCursor(10, y);
    M5.Lcd.setTextColor(GREEN);
    M5.Lcd.print("Duration: ");
    M5.Lcd.setTextColor(WHITE);
    if (firstCrackTime > 0 && crackEndedTime > 0) {
        unsigned long secs = (crackEndedTime - firstCrackTime) / 1000;
        M5.Lcd.printf("%02d:%02d", secs / 60, secs % 60);
    } else if (firstCrackTime > 0) {
        unsigned long secs = (millis() - firstCrackTime) / 1000;
        M5.Lcd.printf("%02d:%02d*", secs / 60, secs % 60);
    } else {
        M5.Lcd.print("--:--");
    }
    y += lineH;
    
    // Peak and total
    M5.Lcd.setCursor(10, y);
    M5.Lcd.setTextColor(ORANGE);
    M5.Lcd.printf("Peak:%d/5s  Total:%d pops", peakPopRate, totalPops);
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
    lastActivityTime = millis();
    peakPopRate = 0;
    popCount = 0;
    totalPops = 0;
    historyIndex = 0;
    audioMin = 4095;
    audioMax = 0;
    
    for (int i = 0; i < HISTORY_SIZE; i++) {
        popHistory[i] = 0;
    }
    
    setAlarm(false);
    currentState = STATE_WAITING;
    
    M5.Beep.tone(1000, 150);
    delay(200);
    M5.Beep.mute();
    
    Serial.println("\n=== ROAST STARTED ===");
    Serial.println("Monitoring for first crack...\n");
}

void resetRoast() {
    setAlarm(false);
    currentState = STATE_IDLE;
    roastStartTime = 0;
    firstCrackTime = 0;
    crackEndedTime = 0;
    peakPopRate = 0;
    totalPops = 0;
    
    for (int i = 0; i < HISTORY_SIZE; i++) {
        popHistory[i] = 0;
    }
    
    M5.Beep.tone(500, 200);
    delay(250);
    M5.Beep.mute();
    
    Serial.println("\n=== ROAST RESET ===\n");
}

// ==================== MAIN LOOP ====================
void loop() {
    static unsigned long lastSample = 0;
    static unsigned long lastDisplay = 0;
    static unsigned long lastWindow = 0;
    
    unsigned long now = millis();
    
    // Sample audio at regular interval
    if (now - lastSample >= SAMPLE_INTERVAL) {
        readAudio();
        
        if (detectPop()) {
            Serial.printf("POP! ADC:%d Total:%d\n", audioValue, totalPops);
        }
        
        lastSample = now;
    }
    
    // Update pop history window
    if (now - lastWindow >= POP_WINDOW_MS) {
        popHistory[historyIndex] = popCount;
        
        Serial.printf("Window: %d pops | State:%d | Alarm:%s\n", 
                      popCount, currentState, alarmActive ? "ON" : "off");
        
        historyIndex = (historyIndex + 1) % HISTORY_SIZE;
        popCount = 0;
        lastWindow = now;
        
        // Reset auto-scaling periodically
        audioMin = 4095;
        audioMax = 0;
    }
    
    // Update state machine
    if (currentState != STATE_IDLE) {
        updateState();
    }
    
    // Handle buttons
    handleButtons();
    
    // Update display (~20 FPS)
    if (now - lastDisplay >= 50) {
        drawDisplay();
        lastDisplay = now;
    }
}
