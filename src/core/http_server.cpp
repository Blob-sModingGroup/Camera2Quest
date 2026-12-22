#include "core/http_server.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstring>

namespace c2 {

// ------------------------------------------------------------------ FrameHub
void FrameHub::publish(const std::string& cam, std::vector<uint8_t> jpeg) {
  std::lock_guard<std::mutex> l(m_);
  auto& s = slots_[cam];
  auto f = std::make_shared<Frame>();
  f->seq = s.frame ? s.frame->seq + 1 : 1;
  f->jpeg = std::move(jpeg);
  s.frame = std::move(f);
  cv_.notify_all();
}

std::shared_ptr<const FrameHub::Frame> FrameHub::wait(const std::string& cam, uint64_t lastSeq, int timeoutMs) {
  std::unique_lock<std::mutex> l(m_);
  auto pred = [&] {
    if (down_) return true;
    auto it = slots_.find(cam);
    return it != slots_.end() && it->second.frame && it->second.frame->seq > lastSeq;
  };
  if (!cv_.wait_for(l, std::chrono::milliseconds(timeoutMs), pred)) return nullptr;
  if (down_) return nullptr;
  return slots_[cam].frame;
}

void FrameHub::viewerDelta(const std::string& cam, int d) {
  std::lock_guard<std::mutex> l(m_);
  auto& s = slots_[cam];
  s.viewers = std::max(0, s.viewers + d);
}
int FrameHub::viewers(const std::string& cam) {
  std::lock_guard<std::mutex> l(m_);
  auto it = slots_.find(cam);
  return it == slots_.end() ? 0 : it->second.viewers;
}
bool FrameHub::anyViewer() {
  std::lock_guard<std::mutex> l(m_);
  for (auto& kv : slots_)
    if (kv.second.viewers > 0) return true;
  return false;
}
void FrameHub::shutdown() {
  std::lock_guard<std::mutex> l(m_);
  down_ = true;
  cv_.notify_all();
}
void FrameHub::reset() {
  std::lock_guard<std::mutex> l(m_);
  down_ = false;
}

// ------------------------------------------------------------------ helpers
std::string localIpAddress() {
  std::string best;
  ifaddrs* ifa = nullptr;
  if (getifaddrs(&ifa) != 0) return "";
  for (auto* p = ifa; p; p = p->ifa_next) {
    if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET) continue;
    if (!(p->ifa_flags & IFF_UP) || (p->ifa_flags & IFF_LOOPBACK)) continue;
    char buf[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &((sockaddr_in*)p->ifa_addr)->sin_addr, buf, sizeof buf);
    std::string ip = buf;
    std::string name = p->ifa_name ? p->ifa_name : "";
    if (name.rfind("wlan", 0) == 0) { best = ip; break; }  // Wi-Fi is what we want on a Quest
    if (best.empty()) best = ip;
  }
  freeifaddrs(ifa);
  return best;
}

namespace {

struct Request {
  std::string method, path, query, body;
  std::map<std::string, std::string> headers;  // lower-case keys
};

std::string urlDecode(const std::string& s) {
  std::string o;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '%' && i + 2 < s.size() + 0 && std::isxdigit((unsigned char)s[i + 1]) && std::isxdigit((unsigned char)s[i + 2])) {
      o += (char)std::stoi(s.substr(i + 1, 2), nullptr, 16);
      i += 2;
    } else if (s[i] == '+') o += ' ';
    else o += s[i];
  }
  return o;
}

std::string queryParam(const std::string& q, const std::string& key) {
  size_t p = 0;
  while (p <= q.size()) {
    size_t amp = q.find('&', p);
    std::string part = q.substr(p, amp == std::string::npos ? std::string::npos : amp - p);
    size_t eq = part.find('=');
    if (part.substr(0, eq) == key) return eq == std::string::npos ? "" : urlDecode(part.substr(eq + 1));
    if (amp == std::string::npos) break;
    p = amp + 1;
  }
  return "";
}

std::string cookieValue(const std::string& cookies, const std::string& key) {
  size_t p = 0;
  while (p < cookies.size()) {
    while (p < cookies.size() && (cookies[p] == ' ' || cookies[p] == ';')) p++;
    size_t semi = cookies.find(';', p);
    std::string part = cookies.substr(p, semi == std::string::npos ? std::string::npos : semi - p);
    size_t eq = part.find('=');
    if (eq != std::string::npos && part.substr(0, eq) == key) return part.substr(eq + 1);
    if (semi == std::string::npos) break;
    p = semi + 1;
  }
  return "";
}

bool sendAll(int fd, const void* data, size_t len) {
  const char* p = (const char*)data;
  while (len > 0) {
    ssize_t n = ::send(fd, p, len, MSG_NOSIGNAL);
    if (n <= 0) return false;
    p += n;
    len -= (size_t)n;
  }
  return true;
}
bool sendStr(int fd, const std::string& s) { return sendAll(fd, s.data(), s.size()); }

void respond(int fd, int code, const char* status, const char* type, const std::string& body,
             const std::string& extraHeaders = "") {
  std::string h = "HTTP/1.1 " + std::to_string(code) + " " + status + "\r\nContent-Type: " + type +
                  "\r\nContent-Length: " + std::to_string(body.size()) +
                  "\r\nCache-Control: no-store\r\nConnection: close\r\n" + extraHeaders + "\r\n";
  if (sendStr(fd, h)) sendStr(fd, body);
}

bool readRequest(int fd, Request& r) {
  std::string buf;
  char tmp[2048];
  size_t headerEnd = std::string::npos;
  while (headerEnd == std::string::npos) {
    ssize_t n = ::recv(fd, tmp, sizeof tmp, 0);
    if (n <= 0) return false;
    buf.append(tmp, (size_t)n);
    if (buf.size() > 32 * 1024) return false;
    headerEnd = buf.find("\r\n\r\n");
  }
  std::string head = buf.substr(0, headerEnd);
  size_t le = head.find("\r\n");
  std::string line = head.substr(0, le);
  size_t s1 = line.find(' '), s2 = line.find(' ', s1 + 1);
  if (s1 == std::string::npos || s2 == std::string::npos) return false;
  r.method = line.substr(0, s1);
  std::string target = line.substr(s1 + 1, s2 - s1 - 1);
  size_t qm = target.find('?');
  r.path = urlDecode(target.substr(0, qm));
  if (qm != std::string::npos) r.query = target.substr(qm + 1);

  size_t p = le == std::string::npos ? head.size() : le + 2;
  while (p < head.size()) {
    size_t e = head.find("\r\n", p);
    std::string h = head.substr(p, e == std::string::npos ? std::string::npos : e - p);
    size_t c = h.find(':');
    if (c != std::string::npos) {
      std::string k = h.substr(0, c), v = h.substr(c + 1);
      for (auto& ch : k) ch = (char)std::tolower((unsigned char)ch);
      while (!v.empty() && v.front() == ' ') v.erase(v.begin());
      r.headers[k] = v;
    }
    if (e == std::string::npos) break;
    p = e + 2;
  }
  size_t want = 0;
  if (auto it = r.headers.find("content-length"); it != r.headers.end()) want = (size_t)std::strtoul(it->second.c_str(), nullptr, 10);
  if (want > 64 * 1024) return false;
  r.body = buf.substr(headerEnd + 4);
  while (r.body.size() < want) {
    ssize_t n = ::recv(fd, tmp, sizeof tmp, 0);
    if (n <= 0) return false;
    r.body.append(tmp, (size_t)n);
  }
  r.body.resize(want);
  return true;
}

std::string stripExt(std::string n) {
  for (const char* ext : {".mjpg", ".mjpeg", ".jpg"}) {
    size_t l = std::strlen(ext);
    if (n.size() > l && n.compare(n.size() - l, l, ext) == 0) { n.resize(n.size() - l); break; }
  }
  return n;
}

}  // namespace

// ---------------------------------------------------------------- HttpServer
bool HttpServer::start(int port, const std::string& token, FrameHub* hub, ServerCallbacks cb) {
  if (running_) return true;
  signal(SIGPIPE, SIG_IGN);
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return false;
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons((uint16_t)port);
  if (::bind(fd, (sockaddr*)&addr, sizeof addr) != 0 || ::listen(fd, 16) != 0) {
    ::close(fd);
    return false;
  }
  if (port == 0) {  // ephemeral port (used by tests)
    socklen_t l = sizeof addr;
    getsockname(fd, (sockaddr*)&addr, &l);
    port = ntohs(addr.sin_port);
  }
  listenFd_ = fd;
  port_ = port;
  token_ = token;
  hub_ = hub;
  cb_ = std::move(cb);
  hub_->reset();
  running_ = true;
  acceptThread_ = std::thread([this] { acceptLoop(); });
  return true;
}

void HttpServer::stop() {
  if (!running_.exchange(false)) return;
  if (hub_) hub_->shutdown();
  if (listenFd_ >= 0) { ::shutdown(listenFd_, SHUT_RDWR); }
  if (acceptThread_.joinable()) acceptThread_.join();
  if (listenFd_ >= 0) { ::close(listenFd_); listenFd_ = -1; }
  // connection threads notice running_ == false within their poll interval
  for (int i = 0; i < 40 && connections_ > 0; i++) std::this_thread::sleep_for(std::chrono::milliseconds(50));
}

void HttpServer::acceptLoop() {
  while (running_) {
    pollfd pfd{listenFd_, POLLIN, 0};
    int pr = ::poll(&pfd, 1, 250);
    if (pr <= 0) continue;
    int c = ::accept(listenFd_, nullptr, nullptr);
    if (c < 0) continue;
    if (connections_ >= 12) { ::close(c); continue; }
    timeval tv{5, 0};
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    int one = 1;
    setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    connections_++;
    std::thread([this, c] {
      handle(c);
      ::close(c);
      connections_--;
    }).detach();
  }
}

void HttpServer::handle(int fd) {
  Request r;
  if (!readRequest(fd, r)) return;

  // ---- auth: ?t=TOKEN (sets a cookie) or cookie c2t
  std::string given = queryParam(r.query, "t");
  bool viaQuery = !given.empty();
  if (given.empty()) given = cookieValue(r.headers.count("cookie") ? r.headers["cookie"] : "", "c2t");
  if (token_.empty() || given != token_) {
    respond(fd, 401, "Unauthorized", "text/plain; charset=utf-8",
            "Camera2: access token missing or wrong.\nOpen the address shown in the headset (Mod settings > Camera2).\n");
    return;
  }
  std::string cookie = viaQuery ? "Set-Cookie: c2t=" + token_ + "; Path=/; SameSite=Strict; Max-Age=31536000\r\n" : "";

  auto& p = r.path;
  if (r.method == "GET" && (p == "/" || p == "/index.html")) {
    respond(fd, 200, "OK", "text/html; charset=utf-8", kIndexHtml, cookie);
  } else if (r.method == "GET" && p == "/api/state") {
    respond(fd, 200, "OK", "application/json", cb_.getState ? cb_.getState() : "{}", cookie);
  } else if (r.method == "POST" && p.rfind("/api/cam/", 0) == 0) {
    std::string reply = cb_.postCam ? cb_.postCam(p.substr(9), r.body) : "{}";
    respond(fd, 200, "OK", "application/json", reply);
  } else if (r.method == "POST" && p == "/api/cmd") {
    std::string reply = cb_.postCmd ? cb_.postCmd(r.body) : "{}";
    respond(fd, 200, "OK", "application/json", reply);
  } else if (r.method == "GET" && p.rfind("/snapshot/", 0) == 0) {
    std::string cam = stripExt(p.substr(10));
    hub_->viewerDelta(cam, +1);
    auto f = hub_->wait(cam, 0, 3000);  // any frame; the game thread keeps encoding while we wait
    // Prefer a fresh frame if one arrives quickly
    if (f) { if (auto g = hub_->wait(cam, f->seq, 400)) f = g; }
    hub_->viewerDelta(cam, -1);
    if (!f) respond(fd, 503, "Service Unavailable", "text/plain", "No frame available (camera inactive?)\n");
    else respond(fd, 200, "OK", "image/jpeg", std::string((const char*)f->jpeg.data(), f->jpeg.size()), cookie);
  } else if (r.method == "GET" && p.rfind("/stream/", 0) == 0) {
    std::string cam = stripExt(p.substr(8));
    std::string head =
        "HTTP/1.1 200 OK\r\nContent-Type: multipart/x-mixed-replace; boundary=c2frame\r\nCache-Control: no-store\r\n"
        "Connection: close\r\n" + cookie + "\r\n";
    if (!sendStr(fd, head)) return;
    hub_->viewerDelta(cam, +1);
    uint64_t seq = 0;
    int idle = 0;
    while (running_) {
      auto f = hub_->wait(cam, seq, 500);
      if (!f) {
        if (++idle > 120) break;  // 60 s without frames
        continue;
      }
      idle = 0;
      seq = f->seq;
      std::string part = "--c2frame\r\nContent-Type: image/jpeg\r\nContent-Length: " + std::to_string(f->jpeg.size()) + "\r\n\r\n";
      if (!sendStr(fd, part) || !sendAll(fd, f->jpeg.data(), f->jpeg.size()) || !sendStr(fd, "\r\n")) break;
    }
    hub_->viewerDelta(cam, -1);
  } else {
    respond(fd, 404, "Not Found", "text/plain", "Not found\n");
  }
}

}  // namespace c2
