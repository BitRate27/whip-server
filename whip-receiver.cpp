#include <rtc/rtc.h>
#include <iostream>
#include <string>
#include <map>
#include <thread>
#include <chrono>
#include <fstream>
#include <sstream>
#include <cstring>
#include <memory>

// Simple HTTP server implementation for WHIP endpoint
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#endif

class WhipReceiver {
private:
    std::map<std::string, int> sessions; // sessionId -> peerConnection
    int serverSocket;
    bool running;
    std::thread serverThread;

public:
    WhipReceiver() : serverSocket(-1), running(false) {
        // Initialize libdatachannel logging
        rtcInitLogger(RTC_LOG_DEBUG, logCallback);
        
        // Preload resources
        rtcPreload();
        
        std::cout << "WHIP Receiver initialized" << std::endl;
    }
    
    ~WhipReceiver() {
        stop();
        rtcCleanup();
    }

    // Static callback functions
    static void logCallback(rtcLogLevel level, const char *message) {
        const char* levelStr = "UNKNOWN";
        switch(level) {
            case RTC_LOG_FATAL: levelStr = "FATAL"; break;
            case RTC_LOG_ERROR: levelStr = "ERROR"; break;
            case RTC_LOG_WARNING: levelStr = "WARNING"; break;
            case RTC_LOG_INFO: levelStr = "INFO"; break;
            case RTC_LOG_DEBUG: levelStr = "DEBUG"; break;
            case RTC_LOG_VERBOSE: levelStr = "VERBOSE"; break;
        }
        std::cout << "[" << levelStr << "] " << message << std::endl;
    }

    static void onLocalDescription(int pc, const char *sdp, const char *type, void *user_ptr) {
        WhipReceiver* receiver = static_cast<WhipReceiver*>(user_ptr);
        std::cout << "Local description generated (" << type << "):" << std::endl;
        std::cout << sdp << std::endl;
        
        // In WHIP, we return this as HTTP response
        // This will be handled in the HTTP response
    }

    static void onLocalCandidate(int pc, const char *cand, const char *mid, void *user_ptr) {
        WhipReceiver* receiver = static_cast<WhipReceiver*>(user_ptr);
        std::cout << "Local candidate: " << cand << " (mid: " << (mid ? mid : "null") << ")" << std::endl;
        
        // In WHIP, candidates are typically handled via PATCH requests
        // For simplicity, we'll embed them in the SDP answer
    }

    static void onStateChange(int pc, rtcState state, void *user_ptr) {
        WhipReceiver* receiver = static_cast<WhipReceiver*>(user_ptr);
        const char* stateStr = "UNKNOWN";
        switch(state) {
            case RTC_CONNECTING: stateStr = "CONNECTING"; break;
            case RTC_CONNECTED: stateStr = "CONNECTED"; break;
            case RTC_DISCONNECTED: stateStr = "DISCONNECTED"; break;
            case RTC_FAILED: stateStr = "FAILED"; break;
            case RTC_CLOSED: stateStr = "CLOSED"; break;
        }
        std::cout << "PeerConnection state changed: " << stateStr << std::endl;
    }

    static void onGatheringStateChange(int pc, rtcGatheringState state, void *user_ptr) {
        WhipReceiver* receiver = static_cast<WhipReceiver*>(user_ptr);
        const char* stateStr = (state == RTC_GATHERING_COMPLETE) ? "COMPLETE" : "IN_PROGRESS";
        std::cout << "ICE gathering state: " << stateStr << std::endl;
    }

    static void onTrack(int pc, int tr, void *user_ptr) {
        WhipReceiver* receiver = static_cast<WhipReceiver*>(user_ptr);
        std::cout << "New track received!" << std::endl;
        
        // Get track information
        char buffer[1024];
        if (rtcGetTrackMid(tr, buffer, sizeof(buffer)) >= 0) {
            std::cout << "Track MID: " << buffer << std::endl;
        }
        
        if (rtcGetTrackDescription(tr, buffer, sizeof(buffer)) >= 0) {
            std::cout << "Track description: " << buffer << std::endl;
        }
        
        rtcDirection direction;
        if (rtcGetTrackDirection(tr, &direction) >= 0) {
            std::cout << "Track direction: " << direction << std::endl;
        }
        
        // Set up track callbacks
        rtcSetUserPointer(tr, user_ptr);
        rtcSetOpenCallback(tr, onTrackOpen);
        rtcSetMessageCallback(tr, onTrackMessage);
        rtcSetClosedCallback(tr, onTrackClosed);
    }

    static void onTrackOpen(int tr, void *user_ptr) {
        std::cout << "Track opened, ready to receive media!" << std::endl;
    }

    static void onTrackMessage(int tr, const char *message, int size, void *user_ptr) {
        // This receives RTP packets by default
        std::cout << "Received media packet of size: " << size << " bytes" << std::endl;
        
        // Here you would typically:
        // 1. Parse RTP packet
        // 2. Extract media payload
        // 3. Decode and process (save to file, display, etc.)
        
        // For demonstration, let's save raw packets to a file
        static std::ofstream mediaFile("received_media.rtp", std::ios::binary | std::ios::app);
        if (mediaFile.is_open()) {
            mediaFile.write(message, size);
            mediaFile.flush();
        }
    }

    static void onTrackClosed(int tr, void *user_ptr) {
        std::cout << "Track closed" << std::endl;
    }

    // Create a new PeerConnection for WHIP session
    int createPeerConnection(const std::string& sessionId) {
        rtcConfiguration config = {};
        
        // Add STUN servers for NAT traversal
        const char* stunServers[] = {
            "stun:stun.l.google.com:19302",
            "stun:stun1.l.google.com:19302"
        };
        config.iceServers = stunServers;
        config.iceServersCount = 2;
        
        // Enable media transport for receiving tracks
        config.forceMediaTransport = true;
        
        int pc = rtcCreatePeerConnection(&config);
        if (pc < 0) {
            std::cerr << "Failed to create PeerConnection: " << pc << std::endl;
            return pc;
        }
        
        // Set user pointer and callbacks
        rtcSetUserPointer(pc, this);
        rtcSetLocalDescriptionCallback(pc, onLocalDescription);
        rtcSetLocalCandidateCallback(pc, onLocalCandidate);
        rtcSetStateChangeCallback(pc, onStateChange);
        rtcSetGatheringStateChangeCallback(pc, onGatheringStateChange);
        rtcSetTrackCallback(pc, onTrack);
        
        sessions[sessionId] = pc;
        
        std::cout << "Created PeerConnection for session: " << sessionId << std::endl;
        return pc;
    }

    // Process WHIP offer and generate answer
    std::string processWhipOffer(const std::string& sessionId, const std::string& sdpOffer) {
        int pc = createPeerConnection(sessionId);
        if (pc < 0) {
            return "";
        }
        
        std::cout << "Processing SDP offer:" << std::endl;
        std::cout << sdpOffer << std::endl;
        
        // Set remote description (the offer)
        int result = rtcSetRemoteDescription(pc, sdpOffer.c_str(), "offer");
        if (result != RTC_ERR_SUCCESS) {
            std::cerr << "Failed to set remote description: " << result << std::endl;
            return "";
        }
        
        // Wait a bit for ICE gathering (in production, you'd handle this asynchronously)
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        
        // Get the generated answer
        char answerBuffer[8192];
        int answerSize = rtcGetLocalDescription(pc, answerBuffer, sizeof(answerBuffer));
        if (answerSize < 0) {
            std::cerr << "Failed to get local description: " << answerSize << std::endl;
            return "";
        }
        
        std::string sdpAnswer(answerBuffer);
        std::cout << "Generated SDP answer:" << std::endl;
        std::cout << sdpAnswer << std::endl;
        
        return sdpAnswer;
    }

    // Simple HTTP server implementation
    void startHttpServer(int port = 8080) {
#ifdef _WIN32
        WSADATA wsaData;
        if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
            std::cerr << "WSAStartup failed" << std::endl;
            return;
        }
#endif

        serverSocket = socket(AF_INET, SOCK_STREAM, 0);
        if (serverSocket < 0) {
            std::cerr << "Failed to create socket" << std::endl;
            return;
        }

        int opt = 1;
        setsockopt(serverSocket, SOL_SOCKET, SO_REUSEADDR, (char*)&opt, sizeof(opt));

        struct sockaddr_in address;
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = INADDR_ANY;
        address.sin_port = htons(port);

        if (bind(serverSocket, (struct sockaddr*)&address, sizeof(address)) < 0) {
            std::cerr << "Bind failed" << std::endl;
            return;
        }

        if (listen(serverSocket, 3) < 0) {
            std::cerr << "Listen failed" << std::endl;
            return;
        }

        running = true;
        std::cout << "WHIP server listening on port " << port << std::endl;
        
        serverThread = std::thread(&WhipReceiver::serverLoop, this);
    }

    void serverLoop() {
        while (running) {
            struct sockaddr_in clientAddr;
            socklen_t clientLen = sizeof(clientAddr);
            
            int clientSocket = accept(serverSocket, (struct sockaddr*)&clientAddr, &clientLen);
            if (clientSocket < 0) {
                if (running) {
                    std::cerr << "Accept failed" << std::endl;
                }
                continue;
            }
            
            // Handle client in separate thread
            std::thread clientThread(&WhipReceiver::handleClient, this, clientSocket);
            clientThread.detach();
        }
    }

    void handleClient(int clientSocket) {
        char buffer[8192];
        int bytesRead = recv(clientSocket, buffer, sizeof(buffer) - 1, 0);
        if (bytesRead <= 0) {
#ifdef _WIN32
            closesocket(clientSocket);
#else
            close(clientSocket);
#endif
            return;
        }
        
        buffer[bytesRead] = '\0';
        std::string request(buffer);
        
        std::cout << "Received HTTP request:" << std::endl;
        std::cout << request.substr(0, 200) << "..." << std::endl;
        
        // Parse HTTP method and path
        std::string method, path;
        std::istringstream iss(request);
        iss >> method >> path;
        
        if (method == "POST" && path == "/whip") {
            handleWhipPost(clientSocket, request);
        } else if (method == "OPTIONS" && path == "/whip") {
            handleOptions(clientSocket);
        } else {
            sendHttpResponse(clientSocket, 404, "text/plain", "Not Found");
        }
        
#ifdef _WIN32
        closesocket(clientSocket);
#else
        close(clientSocket);
#endif
    }

    void handleWhipPost(int clientSocket, const std::string& request) {
        // Extract Content-Type
        if (request.find("Content-Type: application/sdp") == std::string::npos) {
            sendHttpResponse(clientSocket, 400, "text/plain", "Content-Type must be application/sdp");
            return;
        }
        
        // Extract SDP from request body
        size_t bodyStart = request.find("\r\n\r\n");
        if (bodyStart == std::string::npos) {
            sendHttpResponse(clientSocket, 400, "text/plain", "Invalid HTTP request");
            return;
        }
        bodyStart += 4;
        
        std::string sdpOffer = request.substr(bodyStart);
        
        // Generate session ID
        std::string sessionId = generateSessionId();
        
        // Process the offer
        std::string sdpAnswer = processWhipOffer(sessionId, sdpOffer);
        if (sdpAnswer.empty()) {
            sendHttpResponse(clientSocket, 500, "text/plain", "Failed to process offer");
            return;
        }
        
        // Send response with Location header
        std::string locationHeader = "Location: /whip/sessions/" + sessionId + "\r\n";
        sendHttpResponse(clientSocket, 201, "application/sdp", sdpAnswer, locationHeader);
    }

    void handleOptions(int clientSocket) {
        std::string headers = 
            "Access-Control-Allow-Origin: *\r\n"
            "Access-Control-Allow-Methods: POST, PATCH, DELETE\r\n"
            "Access-Control-Allow-Headers: Content-Type\r\n";
        sendHttpResponse(clientSocket, 204, "", "", headers);
    }

    void sendHttpResponse(int clientSocket, int statusCode, const std::string& contentType, 
                         const std::string& body, const std::string& additionalHeaders = "") {
        std::string status;
        switch (statusCode) {
            case 200: status = "200 OK"; break;
            case 201: status = "201 Created"; break;
            case 204: status = "204 No Content"; break;
            case 400: status = "400 Bad Request"; break;
            case 404: status = "404 Not Found"; break;
            case 500: status = "500 Internal Server Error"; break;
            default: status = "500 Internal Server Error"; break;
        }
        
        std::string response = "HTTP/1.1 " + status + "\r\n";
        if (!contentType.empty()) {
            response += "Content-Type: " + contentType + "\r\n";
        }
        response += "Content-Length: " + std::to_string(body.length()) + "\r\n";
        response += "Access-Control-Allow-Origin: *\r\n";
        response += additionalHeaders;
        response += "\r\n";
        response += body;
        
        send(clientSocket, response.c_str(), response.length(), 0);
    }

    std::string generateSessionId() {
        static int counter = 0;
        return "session_" + std::to_string(++counter) + "_" + std::to_string(time(nullptr));
    }

    void stop() {
        running = false;
        
        if (serverSocket >= 0) {
#ifdef _WIN32
            closesocket(serverSocket);
            WSACleanup();
#else
            close(serverSocket);
#endif
            serverSocket = -1;
        }
        
        if (serverThread.joinable()) {
            serverThread.join();
        }
        
        // Clean up all sessions
        for (auto& [sessionId, pc] : sessions) {
            rtcDeletePeerConnection(pc);
        }
        sessions.clear();
        
        std::cout << "WHIP Receiver stopped" << std::endl;
    }
};

int main() {
    std::cout << "Starting WHIP Stream Receiver..." << std::endl;
    
    WhipReceiver receiver;
    
    // Start HTTP server on port 8080
    receiver.startHttpServer(8080);
    
    std::cout << "WHIP endpoint available at: http://localhost:8080/whip" << std::endl;
    std::cout << "Press Enter to stop..." << std::endl;
    
    std::cin.get();
    
    receiver.stop();
    
    return 0;
}