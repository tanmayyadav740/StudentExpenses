FROM debian:bookworm-slim

RUN apt-get update && apt-get install -y --no-install-recommends \
    g++ cmake make ca-certificates \
    libcpp-httplib-dev nlohmann-json3-dev \
    libsqlite3-dev libssl-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY backend/ ./backend/
COPY frontend/ ./frontend/
RUN mkdir -p /app/database /var/data && \
    g++ -std=c++17 -O2 backend/main.cpp -o /app/studentspend \
      -I/usr/include -lcpp-httplib -lsqlite3 -lssl -lcrypto -pthread

ENV DB_PATH=/var/data/studentspend.db
EXPOSE 8080
CMD ["/app/studentspend"]
