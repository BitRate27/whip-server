// simple_whip_receiver.cpp
// Simplified version that compiles correctly with libdatachannel

#include <rtc/rtc.hpp>
#include <iostream>
#include <thread>
#include <mutex>
#include <queue>
#include <atomic>
#include <chrono>
#include <memory>
#include <cmath>
#include "httplib.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#ifdef _WIN32
#include <windows.h>
#include <winsock2.h>
#pragma comment(lib, "ws2_32.lib")
#endif

// Simple frame structures
struct VideoFrame {
    std::vector<uint8_t> data;  // BGRA format
    uint32_t width;
    uint32_t height;
    uint64_t timestamp;
};

struct AudioFrame {
    std::vector<int16_t> samples;  // PCM 16-bit samples
    uint32_t sampleRate;
    uint32_t channels;
    uint64_t timestamp;
};

class SimpleWHIPReceiver {
private:
    std::shared_ptr<rtc::PeerConnection> peerConnection;
    std::thread workerThread;
    std::atomic<bool> isRunning{false};
    
    // Frame queues
    std::queue<VideoFrame> videoQueue;
    std::queue<AudioFrame> audioQueue;
    std::mutex videoMutex;
    std::mutex audioMutex;
    
    std::string endpoint;
    
    // Statistics
    std::atomic<uint32_t> videoFrameCount{0};
    std::atomic<uint32_t> audioFrameCount{0};
    
public:
    SimpleWHIPReceiver(const std::string& whipEndpoint) : endpoint(whipEndpoint) {
        rtc::InitLogger(rtc::LogLevel::Verbose); // Reduce log verbosity
        // HTTP server
        httplib::Server svr;

        // WHIP endpoint: /whip
        svr.Post("/whip", [&](const httplib::Request& req, httplib::Response& res) {
            if (req.get_header_value("Content-Type") != "application/sdp") {
                res.status = 415; // Unsupported Media Type
                return;
            }
			std::cout << "Received WHIP POST request" << std::endl;
        });
        svr.listen("localhost", 8080);
    }
    
    ~SimpleWHIPReceiver() {
        stop();
    }
    
    bool start() {
        if (isRunning.load()) {
            return false;
        }
        
        isRunning.store(true);
        workerThread = std::thread(&SimpleWHIPReceiver::run, this);
        return true;
    }
    
    void stop() {
        if (!isRunning.load()) {
            return;
        }
        
        isRunning.store(false);
        
        if (workerThread.joinable()) {
            workerThread.join();
        }
        
        if (peerConnection) {
            peerConnection->close();
            peerConnection.reset();
        }
    }
    
    bool getVideoFrame(VideoFrame& frame) {
        std::lock_guard<std::mutex> lock(videoMutex);
        if (videoQueue.empty()) {
            return false;
        }
        
        frame = std::move(videoQueue.front());
        videoQueue.pop();
        return true;
    }
    
    bool getAudioFrame(AudioFrame& frame) {
        std::lock_guard<std::mutex> lock(audioMutex);
        if (audioQueue.empty()) {
            return false;
        }
        
        frame = std::move(audioQueue.front());
        audioQueue.pop();
        return true;
    }
    
    uint32_t getVideoFrameCount() const { return videoFrameCount.load(); }
    uint32_t getAudioFrameCount() const { return audioFrameCount.load(); }

private:
    void run() {
        try {
            setupConnection();
            
            // Keep thread alive
            while (isRunning.load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            
        } catch (const std::exception& e) {
            std::cerr << "Worker thread error: " << e.what() << std::endl;
        }
    }
    
    void setupConnection() {
        // Create configuration
        rtc::Configuration config;
        config.iceServers.emplace_back("stun:stun.l.google.com:19302");

        // Create peer connection
        peerConnection = std::make_shared<rtc::PeerConnection>(config);
        // Create video and audio track descriptions
        auto videoDesc = rtc::Description::Video();
        videoDesc.setDirection(rtc::Description::Direction::SendRecv);
        videoDesc.addH264Codec(102);

        auto audioDesc = rtc::Description::Audio();
        audioDesc.setDirection(rtc::Description::Direction::SendRecv);
        audioDesc.addOpusCodec(111);

        // Add tracks to peer connection
        peerConnection->addTrack(videoDesc);
        peerConnection->addTrack(audioDesc);
        peerConnection->createDataChannel("dummy");
        // Set up state change callback
        peerConnection->onStateChange([this](rtc::PeerConnection::State state) {
            std::cout << "Connection state: " << getStateName(state) << std::endl;
        });
        
        // Set up track callback
        peerConnection->onTrack([this](std::shared_ptr<rtc::Track> track) {
            handleIncomingTrack(track);
        });
        
        // Create local description
        peerConnection->onLocalDescription([this](rtc::Description description) {
            std::string sdp = std::string(description);
            std::cout << "Local SDP created (size: " << sdp.length() << ")" << std::endl;
            
            // Simulate WHIP handshake
           simulateWHIPHandshake(sdp);
        });
        
        // Set local description to trigger offer creation
        peerConnection->setLocalDescription(rtc::Description::Type::Offer);
        std::cout << "Set Local Description" << std::endl;
    }


    void handleIncomingTrack(std::shared_ptr<rtc::Track> track) {
        std::cout << "Received media track" << std::endl;
        
        // Set up message handler for RTP packets
        track->onMessage([this, track](rtc::message_variant data) {
            if (std::holds_alternative<rtc::binary>(data)) {
                auto& binary = std::get<rtc::binary>(data);
                
                // Simple heuristic: assume first track is video, second is audio
                static bool firstTrackIsVideo = true;
                if (firstTrackIsVideo) {
                    processVideoPacket(binary);
                    firstTrackIsVideo = false;
                } else {
                    processAudioPacket(binary);
                }
            }
        }, nullptr);
    }
    
    void processVideoPacket(const rtc::binary& packet) {
        if (packet.size() < 12) return;
        
        // Extract timestamp from RTP header
        const auto* data = reinterpret_cast<const uint8_t*>(packet.data());
        uint32_t timestamp = (static_cast<uint32_t>(data[4]) << 24) |
                            (static_cast<uint32_t>(data[5]) << 16) |
                            (static_cast<uint32_t>(data[6]) << 8) |
                            static_cast<uint32_t>(data[7]);
        
        // Create test video frame in BGRA format
        VideoFrame frame;
        frame.width = 320;
        frame.height = 240;
        frame.timestamp = timestamp;
        
        // Generate test pattern
        frame.data.resize(frame.width * frame.height * 4);
        uint32_t frameNum = videoFrameCount.load();
        
        for (uint32_t y = 0; y < frame.height; ++y) {
            for (uint32_t x = 0; x < frame.width; ++x) {
                uint32_t idx = (y * frame.width + x) * 4;
                
                // Create moving pattern
                uint8_t value = static_cast<uint8_t>((x + y + frameNum) % 256);
                
                frame.data[idx] = value;           // B
                frame.data[idx + 1] = 255 - value; // G  
                frame.data[idx + 2] = (value + 128) % 256; // R
                frame.data[idx + 3] = 255;         // A
            }
        }
        
        // Add to queue
        {
            std::lock_guard<std::mutex> lock(videoMutex);
            if (videoQueue.size() > 30) {
                videoQueue.pop(); // Remove old frame
            }
            videoQueue.push(std::move(frame));
        }
        
        videoFrameCount.fetch_add(1);
    }
    
    void processAudioPacket(const rtc::binary& packet) {
        if (packet.size() < 12) return;
        
        // Extract timestamp from RTP header
        const auto* data = reinterpret_cast<const uint8_t*>(packet.data());
        uint32_t timestamp = (static_cast<uint32_t>(data[4]) << 24) |
                            (static_cast<uint32_t>(data[5]) << 16) |
                            (static_cast<uint32_t>(data[6]) << 8) |
                            static_cast<uint32_t>(data[7]);
        
        // Create test audio frame
        AudioFrame frame;
        frame.sampleRate = 48000;
        frame.channels = 2;
        frame.timestamp = timestamp;
        
        // Generate 10ms of test audio (480 samples per channel at 48kHz)
        const size_t samplesPerChannel = 480;
        frame.samples.resize(samplesPerChannel * 2); // Stereo
        
        static double phase = 0.0;
        double frequency = 440.0; // A4 note
        
        for (size_t i = 0; i < samplesPerChannel; ++i) {
            double sampleValue = sin(2.0 * M_PI * frequency * phase / frame.sampleRate) * 0.1;
            int16_t sample = static_cast<int16_t>(sampleValue * 32767);
            
            frame.samples[i * 2] = sample;     // Left
            frame.samples[i * 2 + 1] = sample; // Right
            
            phase += 1.0;
            phase += 1.0;
            if (phase >= frame.sampleRate) phase = 0.0;
        }
        
        // Add to queue
        {
            std::lock_guard<std::mutex> lock(audioMutex);
            if (audioQueue.size() > 100) {
                audioQueue.pop(); // Remove old frame
            }
            audioQueue.push(std::move(frame));
        }
        
        audioFrameCount.fetch_add(1);
    }
    
    void simulateWHIPHandshake(const std::string& sdpOffer) {
        std::cout << "Simulating WHIP handshake with endpoint: " << endpoint << std::endl;
        std::cout << "SDP Offer: " << sdpOffer.substr(0, 100) << "..." << std::endl;
        
        // In a real implementation, you would:
        // 1. Send HTTP POST to WHIP endpoint
        // 2. Receive SDP answer
        // 3. Set remote description
        
        // For now, just log that we would perform the handshake
        std::cout << "WHIP handshake simulation complete" << std::endl;
    }
    
    std::string getStateName(rtc::PeerConnection::State state) {
        switch (state) {
            case rtc::PeerConnection::State::New: return "New";
            case rtc::PeerConnection::State::Connecting: return "Connecting";
            case rtc::PeerConnection::State::Connected: return "Connected";
            case rtc::PeerConnection::State::Disconnected: return "Disconnected";
            case rtc::PeerConnection::State::Failed: return "Failed";
            case rtc::PeerConnection::State::Closed: return "Closed";
            default: return "Unknown";
        }
    }
};

// Application wrapper
class Application {
private:
    std::unique_ptr<SimpleWHIPReceiver> receiver;
    std::thread frameProcessor;
    std::atomic<bool> running{false};
	std::string whipEndpoint;
    
public:
    Application(const std::string& endpoint) : whipEndpoint(endpoint) {
        receiver = std::make_unique<SimpleWHIPReceiver>(endpoint);
    }
    
    ~Application() {
        shutdown();
    }
    
    bool initialize() {
        if (!receiver->start()) {
            return false;
        }
        
        running.store(true);
        frameProcessor = std::thread(&Application::processFrames, this);
        return true;
    }
    
    void shutdown() {
        running.store(false);
        
        if (frameProcessor.joinable()) {
            frameProcessor.join();
        }
        
        if (receiver) {
            receiver->stop();
        }
    }
    
    void waitForInput() {
        std::cout << "Application running. Press Enter to exit..." << std::endl;
        std::cin.get();
    }

private:
    void processFrames() {
        std::cout << "Frame processing thread started" << std::endl;
        
        auto lastStatsTime = std::chrono::steady_clock::now();
        
        while (running.load()) {
            bool frameProcessed = false;
            
            // Process video frames
            VideoFrame videoFrame;
            if (receiver->getVideoFrame(videoFrame)) {
                handleVideoFrame(videoFrame);
                frameProcessed = true;
            }
            
            // Process audio frames
            AudioFrame audioFrame;
            if (receiver->getAudioFrame(audioFrame)) {
                handleAudioFrame(audioFrame);
                frameProcessed = true;
            }
            
            // Print statistics every 5 seconds
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::seconds>(now - lastStatsTime).count() >= 5) {
                printStatistics();
                lastStatsTime = now;
            }
            
            // Sleep if no frames processed to avoid busy waiting
            if (!frameProcessed) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        }
        
        std::cout << "Frame processing thread stopped" << std::endl;
    }
    
    void handleVideoFrame(const VideoFrame& frame) {
        // Process BGRA video frame
        // Each pixel is 4 bytes: [B, G, R, A]
        
        static uint32_t frameCounter = 0;
        frameCounter++;
        
        // Example: Extract pixel data
        if (frameCounter % 30 == 0) { // Log every 30th frame
            std::cout << "[Video] Frame #" << frameCounter 
                      << " - " << frame.width << "x" << frame.height 
                      << " BGRA (" << frame.data.size() << " bytes)"
                      << " timestamp: " << frame.timestamp << std::endl;
            
            // Example: Sample a pixel from center of frame
            if (frame.data.size() >= (frame.width * frame.height * 4)) {
                uint32_t centerX = frame.width / 2;
                uint32_t centerY = frame.height / 2;
                uint32_t pixelOffset = (centerY * frame.width + centerX) * 4;
                
                uint8_t blue = frame.data[pixelOffset];
                uint8_t green = frame.data[pixelOffset + 1];
                uint8_t red = frame.data[pixelOffset + 2];
                uint8_t alpha = frame.data[pixelOffset + 3];
                
                std::cout << "  Center pixel BGRA: (" 
                          << static_cast<int>(blue) << ", "
                          << static_cast<int>(green) << ", "
                          << static_cast<int>(red) << ", "
                          << static_cast<int>(alpha) << ")" << std::endl;
            }
        }
    }
    
    void handleAudioFrame(const AudioFrame& frame) {
        // Process PCM audio samples
        // Samples are interleaved: [L, R, L, R, ...]
        
        static uint32_t frameCounter = 0;
        frameCounter++;
        
        if (frameCounter % 100 == 0) { // Log every 100th frame
            // Calculate peak and RMS levels
            int16_t peak = 0;
            double rms = 0.0;
            
            for (const auto& sample : frame.samples) {
                peak = std::max(peak, static_cast<int16_t>(std::abs(sample)));
                rms += static_cast<double>(sample) * sample;
            }
            
            rms = sqrt(rms / frame.samples.size()) / 32767.0 * 100.0;
            double peakPercent = static_cast<double>(peak) / 32767.0 * 100.0;
            
            std::cout << "[Audio] Frame #" << frameCounter 
                      << " - " << frame.samples.size() << " samples"
                      << " (" << frame.sampleRate << "Hz, " << frame.channels << "ch)"
                      << " Peak: " << std::fixed << peakPercent << "%"
                      << " RMS: " << rms << "%"
                      << " timestamp: " << frame.timestamp << std::endl;
        }
    }
     
    void printStatistics() {
        uint32_t videoCount = receiver->getVideoFrameCount();
        uint32_t audioCount = receiver->getAudioFrameCount();
        
        std::cout << "\n=== Statistics ===" << std::endl;
        std::cout << "Video frames: " << videoCount << std::endl;
        std::cout << "Audio frames: " << audioCount << std::endl;
        std::cout << "==================" << std::endl;
    }
    
    uint64_t getCurrentTimestamp() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    
    std::string getStateName(rtc::PeerConnection::State state) {
        switch (state) {
            case rtc::PeerConnection::State::New: return "New";
            case rtc::PeerConnection::State::Connecting: return "Connecting";
            case rtc::PeerConnection::State::Connected: return "Connected";
            case rtc::PeerConnection::State::Disconnected: return "Disconnected";
            case rtc::PeerConnection::State::Failed: return "Failed";
            case rtc::PeerConnection::State::Closed: return "Closed";
            default: return "Unknown";
        }
    }
};
void printLibraryInfo() {
    std::cout << "=== Library Debug Info ===" << std::endl;

    // Print version if available
#ifdef RTC_VERSION
    std::cout << "libdatachannel version: " << RTC_VERSION << std::endl;
#endif

    // Test basic functionality
    try {
        rtc::Configuration testConfig;
        auto testPC = std::make_shared<rtc::PeerConnection>(testConfig);
        std::cout << "PeerConnection creation: SUCCESS" << std::endl;

        rtc::Description::Video testVideo("test");
        std::cout << "Video description creation: SUCCESS" << std::endl;

        testPC->close();

    }
    catch (const std::exception& e) {
        std::cerr << "Basic functionality test FAILED: " << e.what() << std::endl;
    }

    std::cout << "==========================" << std::endl;
}
// Main function
int main(int argc, char* argv[]) {
#ifdef _WIN32
    // Initialize Winsock
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        std::cerr << "Failed to initialize Winsock" << std::endl;
        return -1;
    }
#endif

	printLibraryInfo();
    // Get WHIP endpoint from command line or use default
    std::string whipEndpoint = "http://localhost:8080/whip";
    if (argc > 1) {
        whipEndpoint = argv[1];
    }
    
    std::cout << "=== Simple WHIP Receiver ===" << std::endl;
    std::cout << "Endpoint: " << whipEndpoint << std::endl;
    std::cout << "Video: BGRA format, 320x240" << std::endl;
    std::cout << "Audio: PCM 16-bit stereo, 48kHz" << std::endl;
    std::cout << "=============================" << std::endl;
    
    try {
        // Create and initialize application
        Application app(whipEndpoint);
        
        if (!app.initialize()) {
            std::cerr << "Failed to initialize WHIP receiver" << std::endl;
            return -1;
        }
        
        std::cout << "WHIP receiver initialized successfully" << std::endl;
        
        // Wait for user input to stop
        app.waitForInput();
        
        std::cout << "Shutting down..." << std::endl;
        app.shutdown();
        
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return -1;
    }

#ifdef _WIN32
    WSACleanup();
#endif
    
    std::cout << "Application terminated successfully" << std::endl;
    return 0;
}
