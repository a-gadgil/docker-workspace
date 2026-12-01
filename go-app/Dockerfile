# ==========================================
# Stage 1: Build the Go binary
# ==========================================
FROM golang:1.23-alpine AS builder

WORKDIR /src

# Download dependencies first for better layer caching
COPY go.mod go.sum ./
RUN go mod download

# Copy source code and compile a static binary
COPY . .
RUN CGO_ENABLED=0 GOOS=linux go build -ldflags="-w -s" -o /app/server .

# ==========================================
# Stage 2: Minimal runtime image
# ==========================================
FROM alpine:3.20

# 1. Install CA certificates as root
RUN apk add --no-cache ca-certificates

# 2. Create non-root group & user (UID/GID 10001) as root
RUN addgroup -g 10001 appgroup && \
    adduser -u 10001 -G appgroup -D appuser

WORKDIR /app

# 3. Copy binary and set ownership while still root
COPY --from=builder --chown=appuser:appgroup /app/server .

# 4. Switch to non-root user ONLY after all root operations finish
USER appuser

EXPOSE 8080

ENTRYPOINT ["./server"]
