# --- Stage 1: Build Static C++ Binary ---
FROM alpine:3.20 AS builder

WORKDIR /app

RUN apk add --no-cache g++

COPY main.cpp .
RUN g++ -std=c++17 -O2 -Wall -Wextra -static -s main.cpp -o /app/cpp-app

# --- Stage 2: Minimal Non-Root Runtime ---
FROM alpine:3.20

WORKDIR /app

# Create non-root user while still root (mirrors go-app structure)
RUN addgroup -g 1000 appgroup && \
    adduser -u 1000 -G appgroup -s /bin/sh -D appuser

COPY --from=builder /app/cpp-app /app/cpp-app

RUN chown -R appuser:appgroup /app

USER appuser

EXPOSE 8080

CMD ["/app/cpp-app"]
