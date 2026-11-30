#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <netinet/in.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

namespace {
volatile sig_atomic_t g_running = 1;
int g_server_fd = -1;

void signal_handler(int) {
  g_running = 0;
  if (g_server_fd >= 0) {
    shutdown(g_server_fd, SHUT_RDWR);
  }
}

std::string get_env_or_default(const char *name, const std::string &fallback) {
  const char *val = std::getenv(name);
  if (val == nullptr || val[0] == '\0') {
    return fallback;
  }
  return std::string(val);
}

int parse_port(const std::string &port_str, int fallback) {
  try {
    int parsed = std::stoi(port_str);
    if (parsed > 0 && parsed <= 65535) {
      return parsed;
    }
  } catch (...) {
    // Fall back below
  }
  return fallback;
}

std::string json_escape(const std::string &input) {
  std::string out;
  out.reserve(input.size() + 8);
  for (char c : input) {
    switch (c) {
    case '"':
      out += "\\\"";
      break;
    case '\\':
      out += "\\\\";
      break;
    case '\n':
      out += "\\n";
      break;
    case '\r':
      out += "\\r";
      break;
    case '\t':
      out += "\\t";
      break;
    default:
      out += c;
      break;
    }
  }
  return out;
}

std::string build_http_response(const std::string &status,
                                const std::string &content_type,
                                const std::string &body) {
  return "HTTP/1.1 " + status +
         "\r\n"
         "Content-Type: " +
         content_type +
         "\r\n"
         "Content-Length: " +
         std::to_string(body.size()) +
         "\r\n"
         "Connection: close\r\n\r\n" +
         body;
}

std::string route_request(const std::string &raw_request,
                          const std::string &service_name,
                          const std::string &env_name, int port) {
  size_t line_end = raw_request.find("\r\n");
  std::string request_line = (line_end != std::string::npos)
                                 ? raw_request.substr(0, line_end)
                                 : raw_request;

  std::istringstream iss(request_line);
  std::string method, target, version;
  iss >> method >> target >> version;

  // Strip query string if present (e.g., /info?foo=bar -> /info)
  std::string path = target;
  std::string query;
  size_t q_pos = target.find('?');
  if (q_pos != std::string::npos) {
    path = target.substr(0, q_pos);
    query = target.substr(q_pos + 1);
  }

  // Extract body after header delimiter
  std::string body;
  size_t body_pos = raw_request.find("\r\n\r\n");
  if (body_pos != std::string::npos) {
    body = raw_request.substr(body_pos + 4);
  }

  if (path == "/") {
    if (method != "GET") {
      return build_http_response("405 Method Not Allowed",
                                 "application/json; charset=utf-8",
                                 "{\"error\":\"method not allowed\"}");
    }
    return build_http_response("200 OK", "text/plain; charset=utf-8",
                               "Hello from " + service_name + "!\n");
  }

  if (path == "/health") {
    if (method != "GET") {
      return build_http_response("405 Method Not Allowed",
                                 "application/json; charset=utf-8",
                                 "{\"error\":\"method not allowed\"}");
    }
    std::string json = "{\"status\":\"healthy\",\"environment\":\"" +
                       json_escape(env_name) + "\",\"service\":\"" +
                       json_escape(service_name) + "\"}";
    return build_http_response("200 OK", "application/json; charset=utf-8",
                               json);
  }

  if (path == "/info") {
    if (method != "GET") {
      return build_http_response("405 Method Not Allowed",
                                 "application/json; charset=utf-8",
                                 "{\"error\":\"method not allowed\"}");
    }
    char hostname[256]{};
    gethostname(hostname, sizeof(hostname) - 1);
    std::string json =
        "{\"service\":\"" + json_escape(service_name) +
        "\",\"environment\":\"" + json_escape(env_name) +
        "\",\"runtime\":\"c++17\",\"port\":" + std::to_string(port) +
        ",\"hostname\":\"" + json_escape(hostname) + "\",\"query\":\"" +
        json_escape(query) + "\"}";
    return build_http_response("200 OK", "application/json; charset=utf-8",
                               json);
  }

  if (path == "/echo") {
    if (method != "POST") {
      return build_http_response("405 Method Not Allowed",
                                 "application/json; charset=utf-8",
                                 "{\"error\":\"use POST for /echo\"}");
    }
    std::string json = "{\"service\":\"" + json_escape(service_name) +
                       "\",\"received_bytes\":" + std::to_string(body.size()) +
                       ",\"payload\":\"" + json_escape(body) + "\"}";
    return build_http_response("200 OK", "application/json; charset=utf-8",
                               json);
  }

  std::string not_found = "{\"error\":\"route not found\",\"method\":\"" +
                          json_escape(method) + "\",\"path\":\"" +
                          json_escape(path) + "\"}";
  return build_http_response("404 Not Found", "application/json; charset=utf-8",
                             not_found);
}
} // namespace

int main() {
  std::signal(SIGINT, signal_handler);
  std::signal(SIGTERM, signal_handler);

  const std::string env_name = get_env_or_default("ENVIRONMENT", "development");
  const std::string service_name =
      get_env_or_default("SERVICE_NAME", "cpp-secure-app");
  const int port = parse_port(get_env_or_default("PORT", "8080"), 8080);

  g_server_fd = socket(AF_INET, SOCK_STREAM, 0);
  if (g_server_fd < 0) {
    std::cerr << "[ERROR] Failed to create socket." << std::endl;
    return 1;
  }

  int opt = 1;
  setsockopt(g_server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = INADDR_ANY;
  address.sin_port = htons(static_cast<uint16_t>(port));

  if (bind(g_server_fd, reinterpret_cast<sockaddr *>(&address),
           sizeof(address)) < 0) {
    std::cerr << "[ERROR] Failed to bind to port " << port << std::endl;
    close(g_server_fd);
    return 1;
  }

  if (listen(g_server_fd, 16) < 0) {
    std::cerr << "[ERROR] Failed to listen on socket." << std::endl;
    close(g_server_fd);
    return 1;
  }

  std::cout << "[" << service_name << "] listening on 0.0.0.0:" << port << " ("
            << env_name << ")" << std::endl;

  while (g_running) {
    sockaddr_in client_addr{};
    socklen_t client_len = sizeof(client_addr);
    int client_fd = accept(
        g_server_fd, reinterpret_cast<sockaddr *>(&client_addr), &client_len);
    if (client_fd < 0) {
      if (!g_running) {
        break;
      }
      continue;
    }

    char buffer[4096]{};
    ssize_t bytes_read = read(client_fd, buffer, sizeof(buffer) - 1);
    if (bytes_read > 0) {
      std::string request(buffer, static_cast<size_t>(bytes_read));
      std::string response =
          route_request(request, service_name, env_name, port);
      write(client_fd, response.data(), response.size());
    }

    close(client_fd);
  }

  if (g_server_fd >= 0) {
    close(g_server_fd);
    g_server_fd = -1;
  }

  std::cout << "[" << service_name << "] shutdown complete." << std::endl;
  return 0;
}
