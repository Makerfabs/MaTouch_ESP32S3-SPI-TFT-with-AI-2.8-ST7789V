#include "AppRuntime.h"
#include "AudioCapture.h"
#include "FirmwareDefaults.h"
#include "RtspService.h"
#include "AudioMemory.h"
#include "AudioReserve.h"
#include "NoiseShadow.h"
#include "driver/i2s_std.h"
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>
#include <math.h>
#define FXAUDIO_HOT IRAM_ATTR __attribute__((noinline))
#include "FixedAudio.h"

static constexpr int I2S_MCLK_PIN = -1;
static constexpr int I2S_BCLK_PIN = 42;
static constexpr int I2S_LRCLK_PIN = 2;
static constexpr int I2S_DOUT_PIN = 41;
static int i2sBclkPin() { return I2S_BCLK_PIN; }
static int i2sWsPin() { return I2S_LRCLK_PIN; }
static int i2sDataPin() { return I2S_DOUT_PIN; }
// -- Buffers
static int32_t* i2s_32bit_buffer = nullptr;
static int16_t* i2s_16bit_buffer = nullptr;
int16_t* i2s_16bit_network_buffer = nullptr;
uint8_t* rtpPacketScratch = nullptr;
static i2s_chan_handle_t i2s_rx_handle = nullptr;
RingbufHandle_t audioRingBuffer = nullptr;
bool audioRingInPsram = false;
static TaskHandle_t audioProducerTaskHandle = nullptr;
volatile bool audioProducerStopRequested = false;
volatile bool audioProducerRunning = false;
volatile uint32_t audioProducerLastReadMs = 0;
size_t audioRingBufferCapacityBytes = 0;

MicrophoneSignal microphoneSignal;

// -- Audio metering / clipping diagnostics
uint16_t lastPeakAbs16 = 0;       // last block peak absolute value (0..32767)
uint32_t audioClipCount = 0;      // total blocks where clipping occurred
bool audioClippedLastBlock = false; // clipping occurred in last processed block
uint16_t peakHoldAbs16 = 0;       // peak hold (recent window)
static unsigned long peakHoldUntilMs = 0; // when to clear hold

// The audio producer owns all DSP state. HTTP handlers only publish settings.
bool highpassEnabled = DEFAULT_HPF_ENABLED;
uint16_t highpassCutoffHz = DEFAULT_HPF_CUTOFF_HZ;
static fxaudio::BiquadQ28 hpf{};
static bool hpfConfigEnabled = false;
static uint32_t hpfConfigSampleRate = 0;
static uint16_t hpfConfigCutoff = 0;

std::atomic<uint32_t> audioProcessingLoadSnapshot{0};
static DRAM_ATTR portMUX_TYPE audioDmaMux = portMUX_INITIALIZER_UNLOCKED;
static DRAM_ATTR uint32_t audioDmaOverrunTotal = 0; // ISR-only writer, protected by audioDmaMux
static DRAM_ATTR bool audioDmaCountingEnabled = false;
static bool audioDmaCallbackAvailable = false;
static RecentDmaOverruns audioDmaWindow;

void updateHighpassCoeffs() {
    // A later HTTP edit must be noticed on the next block, even if it arrives
    // while coefficients are being computed on the other core.
    const bool enabled = highpassEnabled;
    const uint32_t rate = currentSampleRate;
    const uint16_t cutoff = normalizeHighpassCutoff(rate, highpassCutoffHz);
    if (enabled) {
        fxaudio::biquadSetHighpass(&hpf, rate, cutoff);
    } else {
        fxaudio::biquadReset(&hpf);
    }
    hpfConfigEnabled = enabled;
    hpfConfigSampleRate = rate;
    hpfConfigCutoff = cutoff;
}

static inline void* audioWorkAlloc(size_t bytes) {
    return malloc(bytes);
}

bool restartI2S() {
    lastI2SReset = millis();
    simplePrintln("Restarting I2S with new parameters...");
    stopAllRtspClients("I2S restart");
    stopAudioProducer();
    if (i2s_rx_handle) {
        i2s_channel_disable(i2s_rx_handle);
        i2s_del_channel(i2s_rx_handle);
        i2s_rx_handle = nullptr;
    }

    if (i2s_32bit_buffer) { free(i2s_32bit_buffer); i2s_32bit_buffer = nullptr; }
    if (i2s_16bit_buffer) { free(i2s_16bit_buffer); i2s_16bit_buffer = nullptr; }
    if (i2s_16bit_network_buffer) { free(i2s_16bit_network_buffer); i2s_16bit_network_buffer = nullptr; }
    if (rtpPacketScratch) { free(rtpPacketScratch); rtpPacketScratch = nullptr; }

    i2s_32bit_buffer = (int32_t*)audioWorkAlloc(currentBufferSize * sizeof(int32_t));
    i2s_16bit_buffer = (int16_t*)audioWorkAlloc(currentBufferSize * sizeof(int16_t));
    i2s_16bit_network_buffer = (int16_t*)audioWorkAlloc(currentBufferSize * sizeof(int16_t));
    rtpPacketScratch = (uint8_t*)audioWorkAlloc(16 + (size_t)currentBufferSize * sizeof(int16_t));
    if (!i2s_32bit_buffer || !i2s_16bit_buffer || !i2s_16bit_network_buffer || !rtpPacketScratch) {
        simplePrintln("FATAL: Memory allocation failed after parameter change!");
        if (i2s_32bit_buffer) { free(i2s_32bit_buffer); i2s_32bit_buffer = nullptr; }
        if (i2s_16bit_buffer) { free(i2s_16bit_buffer); i2s_16bit_buffer = nullptr; }
        if (i2s_16bit_network_buffer) { free(i2s_16bit_network_buffer); i2s_16bit_network_buffer = nullptr; }
        if (rtpPacketScratch) { free(rtpPacketScratch); rtpPacketScratch = nullptr; }
        return false;
    }

    if (!setup_i2s_driver()) {
        simplePrintln("FATAL: I2S restart failed!");
        return false;
    }
    maxPacketRate = 0;
    minPacketRate = 0xFFFFFFFF;
    simplePrintln("I2S restarted successfully");
    return true;
}

static size_t computeAudioRingBufferCapacity() {
    size_t chunkBytes = (size_t)currentBufferSize * sizeof(int16_t);
    size_t chunkCount = 8;
    if (currentBufferSize > 4096) chunkCount = 3;
    else if (currentBufferSize > 2048) chunkCount = 4;
    size_t capacity = chunkBytes * chunkCount;
    // Keep RTP packets small for UDP compatibility while providing roughly
    // 64 chunks (~683 ms at 48 kHz/512 samples) of internal TCP jitter reserve.
    // Extra reserve is drained on recovery, rather than adding a fixed delay.
    if (currentBufferSize <= 2048 && capacity < 65536) capacity = 65536;
    if (capacity < 4096) capacity = 4096;
    return capacity;
}

void flushAudioRingBuffer() {
    if (!audioRingBuffer) return;
    size_t itemSize = 0;
    void* item = nullptr;
    uint32_t flushed = 0;
    while ((item = xRingbufferReceive(audioRingBuffer, &itemSize, 0)) != nullptr) {
        vRingbufferReturnItem(audioRingBuffer, item);
        flushed++;
    }
    if (flushed > 0) {
        audioRingBufferFlushCount += flushed;
    }
}

// Keep the overflow ISR bounded: no allocation, logging, clock calls or DSP.
static bool IRAM_ATTR onI2sDmaOverrun(i2s_chan_handle_t, i2s_event_data_t*, void*) {
    portENTER_CRITICAL_ISR(&audioDmaMux);
    if (audioDmaCountingEnabled) ++audioDmaOverrunTotal;
    portEXIT_CRITICAL_ISR(&audioDmaMux);
    return false;
}

static void setI2sDmaCounting(bool enabled) {
    portENTER_CRITICAL(&audioDmaMux);
    audioDmaCountingEnabled = enabled && !audioProducerStopRequested;
    portEXIT_CRITICAL(&audioDmaMux);
}

uint32_t getI2sDmaOverrunTotal() {
    portENTER_CRITICAL(&audioDmaMux);
    uint32_t total = audioDmaOverrunTotal;
    portEXIT_CRITICAL(&audioDmaMux);
    return total;
}

static void registerI2sDiagnostics() {
    i2s_event_callbacks_t callbacks = {};
    callbacks.on_recv_q_ovf = onI2sDmaOverrun;
    esp_err_t result = i2s_channel_register_event_callback(i2s_rx_handle, &callbacks, nullptr);
    audioDmaCallbackAvailable = (result == ESP_OK);
    if (!audioDmaCallbackAvailable) {
        simplePrintln("I2S DMA diagnostics unavailable: " + String(esp_err_to_name(result)));
    }
}

static esp_err_t enableI2sReceiverWithDiagnostics() {
    registerI2sDiagnostics();
    esp_err_t result = i2s_channel_enable(i2s_rx_handle);
    if (result != ESP_OK) audioDmaCallbackAvailable = false;
    return result;
}

DmaOverrunStatus getI2sDmaStatus() {
    return {audioDmaCallbackAvailable, getI2sDmaOverrunTotal(), audioDmaWindow.count(),
            audioDmaWindow.hasEvent(), audioDmaWindow.lastEventMs()};
}

void checkMicrophoneSignal() {
    uint32_t now = millis();
    static MicrophoneSignal::State previousSignal = MicrophoneSignal::Unavailable;
    auto signal = microphoneSignal.state(now, audioProducerRunning && !audioProducerStopRequested);
    if (signal != previousSignal) {
        if (signal == MicrophoneSignal::Flatline)
            simplePrintln("Microphone signal unchanged for 20 s; check microphone wiring/power.");
        else if (signal == MicrophoneSignal::Healthy && previousSignal == MicrophoneSignal::Flatline)
            simplePrintln("Microphone signal restored.");
        previousSignal = signal;
    }
}

void updateAudioDiagnostics() {
    uint32_t now = millis();
    uint32_t added = audioDmaWindow.update(now, getI2sDmaOverrunTotal());
    static bool logged = false;
    static uint32_t lastLogMs = 0;
    if (added && (!logged || uint32_t(now - lastLogMs) >= 60000)) {
        logged = true;
        lastLogMs = now;
        simplePrintln("I2S DMA overrun: " + String(audioDmaWindow.count()) +
                      " observed in the last 60 s; capture could not keep up.");
    }
}

void audioProducerTask(void* /*arg*/) {
    audioProducerRunning = true;
    setI2sDmaCounting(true);
    AudioProcessingWindow processingLoad;
    processingLoad.reset(esp_timer_get_time());

    const size_t sampleBytes = sizeof(int32_t);
    while (!audioProducerStopRequested) {
        uint64_t filterUs = 0;
        int samplesRead = 0;
        {
            size_t bytesRead = 0;
            esp_err_t result = i2s_channel_read(i2s_rx_handle, i2s_32bit_buffer,
                                                currentBufferSize * sampleBytes, &bytesRead, 100);
            if (audioProducerStopRequested) break;
            if (result != ESP_OK && result != ESP_ERR_TIMEOUT) { audioI2SErrorCount++; continue; }
            samplesRead = bytesRead / sampleBytes;
            if (samplesRead == 0) { audioI2SErrorCount++; vTaskDelay(pdMS_TO_TICKS(1)); continue; }
            audioProducerLastReadMs = millis();
        }
        if (audioProducerStopRequested) break;
        if (samplesRead <= 0) { vTaskDelay(pdMS_TO_TICKS(1)); continue; }
        uint64_t processingStartedUs = esp_timer_get_time();

        if (hpfConfigEnabled != highpassEnabled || hpfConfigSampleRate != currentSampleRate ||
            hpfConfigCutoff != highpassCutoffHz) updateHighpassCoeffs();

        int32_t rawMinimum = INT32_MAX, rawMaximum = INT32_MIN;
        for (int i = 0; i < samplesRead; ++i) {
            int32_t raw = i2s_32bit_buffer[i];
            if (raw < rawMinimum) rawMinimum = raw;
            if (raw > rawMaximum) rawMaximum = raw;
        }
        bool clipped = false;

        lastPeakAbs16 = fxaudio::processBlock(i2s_32bit_buffer, i2s_16bit_buffer, samplesRead,
            i2sShiftBits, hpfConfigEnabled ? &hpf : nullptr,
            fxaudio::gainToQ(currentGainFactor), &clipped);
        microphoneSignal.observe(rawMinimum, rawMaximum, millis());
        noiseshadow::process(i2s_16bit_buffer, samplesRead,
            {currentSampleRate,micFormat,uint8_t(i2sShiftBits),hpfConfigEnabled,hpfConfigCutoff,fxaudio::gainToQ(currentGainFactor)});

        browserAudioPush(i2s_16bit_buffer, samplesRead);
        audioClippedLastBlock = clipped;
        if (clipped) audioClipCount++;

        if (lastPeakAbs16 > peakHoldAbs16) {
            peakHoldAbs16 = lastPeakAbs16;
            peakHoldUntilMs = millis() + 3000UL;
        } else if (peakHoldAbs16 > 0 && millis() > peakHoldUntilMs) {
            peakHoldAbs16 = 0;
        }

        if (audioRingBuffer && hasActiveRtspStream()) {
            size_t payloadBytes = (size_t)samplesRead * sizeof(int16_t);
            if (xRingbufferSend(audioRingBuffer, i2s_16bit_buffer, payloadBytes, 0) == pdTRUE) {
                audioRingBufferChunkCount++;
            } else {
                // Capture remains the only writer; keep the existing atomic counter.
                audioRingBufferDropCount.store(
                    audioRingBufferDropCount.load(std::memory_order_relaxed) + 1,
                    std::memory_order_relaxed);
            }
        }
        uint64_t processingFinishedUs = esp_timer_get_time();
        if (processingLoad.add(processingFinishedUs, processingFinishedUs - processingStartedUs + filterUs)) {
            audioProcessingLoadSnapshot.store(processingLoad.snapshot(), std::memory_order_relaxed);
        }
    }

    setI2sDmaCounting(false);
    audioProcessingLoadSnapshot.store(0, std::memory_order_relaxed);
    audioProducerRunning = false;
    audioProducerTaskHandle = nullptr;
    vTaskDelete(nullptr);
}

static void deleteAudioRingBuffer() {
    if (!audioRingBuffer) return;
#if AUDIO_RING_IN_PSRAM
    vRingbufferDeleteWithCaps(audioRingBuffer);
#else
    vRingbufferDelete(audioRingBuffer);
#endif
    audioRingBuffer = nullptr;
    audioRingInPsram = false;
}

#if AUDIO_RING_IN_PSRAM
// Leave 64 KB of PSRAM for other large allocations; otherwise use internal RAM.
static bool createPsramAudioRing(size_t requested) {
    const uint32_t internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    // The ring itself goes to PSRAM, so only Wi-Fi headroom and the producer

    // too: a client disconnected for the restart may still hold TCP buffers.
    if (!audioreserve::externalHeadroom(heap_caps_get_free_size(internal),
                                       heap_caps_get_largest_free_block(internal),
                                       audioreserve::kMinimumHeapMargin)) return false;
    if (heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) < requested + 64 * 1024) return false;
    audioRingBuffer = xRingbufferCreateWithCaps(requested, RINGBUF_TYPE_BYTEBUF, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!audioRingBuffer) return false;
    audioRingInPsram = true;
    audioRingBufferCapacityBytes = requested;
    simplePrintln("Audio reserve: " + String((uint32_t)requested) + " bytes in PSRAM; internal free " +
                  String((uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)) +
                  " bytes; PSRAM free " + String((uint32_t)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024)) + " KB");
    return true;
}
#endif

void stopAudioProducer() {
    browserAudioStop();
    audioProducerStopRequested = true;
    setI2sDmaCounting(false);
    unsigned long startMs = millis();
    while (audioProducerTaskHandle != nullptr && (millis() - startMs) < 600UL) {
        delay(5);
    }
    if (audioProducerTaskHandle != nullptr) {
        vTaskDelete(audioProducerTaskHandle);
        audioProducerTaskHandle = nullptr;
        audioProducerRunning = false;
    }
    deleteAudioRingBuffer();
    noiseshadow::releaseForRestart();
    audioRingBufferCapacityBytes = 0;
    audioRingBufferFlushPending = false;
    audioProcessingLoadSnapshot.store(0, std::memory_order_relaxed);
    microphoneSignal.reset();
    audioProducerStopRequested = false;
}

// Stop the I2S peripheral as well as the producer during thermal shutdown.
void pauseAudioCapture() {

    stopAudioProducer();

    if (i2s_rx_handle) {
        i2s_channel_disable(i2s_rx_handle);
        i2s_del_channel(i2s_rx_handle);
        i2s_rx_handle = nullptr;
    }
    audioDmaCallbackAvailable = false;
}

static RingbufHandle_t createInternalAudioRing(size_t bytes) {
#if AUDIO_RING_IN_PSRAM
    return xRingbufferCreateWithCaps(bytes, RINGBUF_TYPE_BYTEBUF, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
#else
    return xRingbufferCreate(bytes, RINGBUF_TYPE_BYTEBUF);
#endif
}

bool startAudioProducer() {
    stopAudioProducer();

    const size_t requested = computeAudioRingBufferCapacity();
#if AUDIO_RING_IN_PSRAM
    // PSRAM first; the unchanged internal-RAM reserve path below is the fallback.
    if (!createPsramAudioRing(requested)) {
        simplePrintln("Audio reserve: PSRAM unavailable, using internal RAM.");
#endif
    const uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    const size_t heapFree = heap_caps_get_free_size(caps);
    const size_t heapLargest = heap_caps_get_largest_free_block(caps);
    const size_t chunkBytes = size_t(currentBufferSize) * sizeof(int16_t);
    audioRingBufferCapacityBytes = audioreserve::fit(requested,
        chunkBytes, heapFree, heapLargest);
    simplePrintln("Audio reserve check: free " + String((uint32_t)heapFree) +
                  " bytes; largest block " + String((uint32_t)heapLargest));
    if (!audioRingBufferCapacityBytes) {
        simplePrintln("Audio reserve: insufficient RAM for Wi-Fi and capture.");
        return false;
    }
    audioRingBuffer = createInternalAudioRing(audioRingBufferCapacityBytes);
    if (!audioRingBuffer) {
        simplePrintln("Audio RB alloc failed");
        audioRingBufferCapacityBytes = 0;
        return false;
    }

    simplePrintln("Audio reserve: " + String((uint32_t)audioRingBufferCapacityBytes) +
                  " bytes; requested " + String((uint32_t)requested));
#if AUDIO_RING_IN_PSRAM
    }
#endif
    updateHighpassCoeffs(); // producer is stopped here
    audioProducerStopRequested = false;
    audioProducerLastReadMs = millis();
    BaseType_t rc = xTaskCreate(
        audioProducerTask,
        "audio_prod",
        audioreserve::kProducerStackBytes,
        nullptr,
        5,
        &audioProducerTaskHandle
    );
    if (rc != pdPASS) {
        simplePrintln("Audio producer failed");
        deleteAudioRingBuffer();
        audioRingBufferCapacityBytes = 0;
        return false;
    }

    simplePrintln("Audio producer started");
    return true;
}

// I2S setup
bool setup_i2s_driver() {
    stopAudioProducer();
    audioDmaCallbackAvailable = false;
    if (i2s_rx_handle) {
        i2s_channel_disable(i2s_rx_handle);
        i2s_del_channel(i2s_rx_handle);
        i2s_rx_handle = nullptr;
    }

    // A persisted thermal shutdown must boot with capture stopped so it can
    // actually cool. Settings changes must not bypass the thermal latch.
    if (overheatLatched) return true;
    if (!micBoardFormatAllowed(micFormat)) return false;
    uint16_t dma_buf_len = (currentBufferSize > 512) ? 512 : currentBufferSize;

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = 8;
    chan_cfg.dma_frame_num = dma_buf_len;

    esp_err_t err = i2s_new_channel(&chan_cfg, nullptr, &i2s_rx_handle);
    if (err != ESP_OK) {
        simplePrintln("I2S channel create failed: " + String(esp_err_to_name(err)));
        return false;
    }

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(currentSampleRate),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = (gpio_num_t)matouchboard::mclkPin(s3BoardVariant, I2S_MCLK_PIN),
            .bclk = (gpio_num_t)i2sBclkPin(),
            .ws = (gpio_num_t)i2sWsPin(),
            .dout = I2S_GPIO_UNUSED,
            .din = (gpio_num_t)i2sDataPin(),
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    // INMP441 uses BCLK/WS/data only; MCLK is disabled.
    std_cfg.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    std_cfg.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;
    err = i2s_channel_init_std_mode(i2s_rx_handle, &std_cfg);
    if (err != ESP_OK) {
        simplePrintln("I2S pin/mode setup failed: " + String(esp_err_to_name(err)));
        i2s_del_channel(i2s_rx_handle);
        i2s_rx_handle = nullptr;
        return false;
    }

    err = enableI2sReceiverWithDiagnostics();
    if (err != ESP_OK) {
        audioDmaCallbackAvailable = false;
        simplePrintln("I2S channel enable failed: " + String(esp_err_to_name(err)));
        i2s_del_channel(i2s_rx_handle);
        i2s_rx_handle = nullptr;
        return false;
    }

    simplePrintln("I2S ready: " + String(currentSampleRate) + "Hz, gain " +
                  String(currentGainFactor, 1) + ", buffer " + String(currentBufferSize) +
                  ", shiftBits " + String(i2sShiftBits) +
                  ", micFormat " + String(micFormatName(micFormat)) +
                  ", pins MCLK/BCLK/WS/SD " +
                  String(matouchboard::mclkPin(s3BoardVariant, I2S_MCLK_PIN)) + "/" + String(i2sBclkPin()) + "/" +
                  String(i2sWsPin()) + "/" + String(i2sDataPin()));
    if (!startAudioProducer()) {
        audioDmaCallbackAvailable = false;
        i2s_channel_disable(i2s_rx_handle);
        i2s_del_channel(i2s_rx_handle);
        i2s_rx_handle = nullptr;
        return false;
    }
    return true;
}

bool allocateAudioBuffers() {
    i2s_32bit_buffer = (int32_t*)audioWorkAlloc(currentBufferSize * sizeof(int32_t));
    i2s_16bit_buffer = (int16_t*)audioWorkAlloc(currentBufferSize * sizeof(int16_t));
    i2s_16bit_network_buffer = (int16_t*)audioWorkAlloc(currentBufferSize * sizeof(int16_t));
    rtpPacketScratch = (uint8_t*)audioWorkAlloc(16 + (size_t)currentBufferSize * sizeof(int16_t));
    return i2s_32bit_buffer && i2s_16bit_buffer && i2s_16bit_network_buffer && rtpPacketScratch;
}
void resetAudioDmaWindow() { audioDmaWindow.reset(millis(), getI2sDmaOverrunTotal()); }
