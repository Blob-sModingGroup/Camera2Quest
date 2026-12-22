#pragma once
// Small dependency-free HTTP server (POSIX sockets) that serves
//   /                      control page (live view + remote settings)
//   /stream/<camera>       MJPEG stream (multipart/x-mixed-replace)
//   /snapshot/<camera>     single JPEG
//   /api/state             JSON state of all cameras
//   POST /api/cam/<name>   partial settings update (JSON)
//   POST /api/cmd          add / delete / reload cameras
// All requests need the access token (?t=... once, then a cookie).
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace c2 {

// Hands encoded JPEG frames from the game thread to the HTTP threads
class FrameHub {
 public:
  struct Frame {
    std::vector<uint8_t> jpeg;
    uint64_t seq = 0;
  };

  void publish(const std::string& cam, std::vector<uint8_t> jpeg);
  // Blocks until a frame newer than lastSeq exists (or timeout / shutdown -> nullptr)
  std::shared_ptr<const Frame> wait(const std::string& cam, uint64_t lastSeq, int timeoutMs);
  void viewerDelta(const std::string& cam, int delta);
  int viewers(const std::string& cam);
  bool anyViewer();
  void shutdown();
  void reset();

 private:
  struct Slot {
    std::shared_ptr<const Frame> frame;
    int viewers = 0;
  };
  std::mutex m_;
  std::condition_variable cv_;
  std::map<std::string, Slot> slots_;
  bool down_ = false;
};

struct ServerCallbacks {
  std::function<std::string()> getState;                                          // JSON, thread-safe
  std::function<std::string(const std::string&, const std::string&)> postCam;     // (camera, body) -> JSON
  std::function<std::string(const std::string&)> postCmd;                         // body -> JSON
};

class HttpServer {
 public:
  ~HttpServer() { stop(); }
  bool start(int port, const std::string& token, FrameHub* hub, ServerCallbacks cb);
  void stop();
  bool running() const { return running_; }
  int port() const { return port_; }

 private:
  void acceptLoop();
  void handle(int fd);
  int listenFd_ = -1;
  int port_ = 0;
  std::string token_;
  FrameHub* hub_ = nullptr;
  ServerCallbacks cb_;
  std::thread acceptThread_;
  std::atomic<bool> running_{false};
  std::atomic<int> connections_{0};
};

// Local IPv4 address that other devices can reach ("" if none)
std::string localIpAddress();

extern const char* kIndexHtml;

}  // namespace c2
