FROM debian:12.0-slim AS tools
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    cmake g++ make pkg-config libssl-dev libcpp-httplib-dev nlohmann-json3-dev libturbojpeg0-dev libzip-dev \
    && rm -rf /var/lib/apt/lists/*

FROM tools AS build
WORKDIR /src
COPY CMakeLists.txt .
COPY src/ src/
RUN cmake -S . -B /build -DCMAKE_BUILD_TYPE=Release && cmake --build /build -j2

FROM scratch AS artifacts
COPY --from=build /build/camera-api /build/media-policy /build/economy-policy /build/save-crash-policy /build/matchmaking-policy /build/compile_commands.json /

FROM debian:12.0-slim
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    bash openssl libssl3 libcpp-httplib0.11 libturbojpeg0 libzip4 gunicorn python3-flask python3-jwt python3-cryptography \
    && mkdir -p -m 0777 /run/identity /run/tls
COPY --from=build /build/camera-api /usr/local/bin/
WORKDIR /srv
COPY identity.py run.sh ./
EXPOSE 8443 8091
CMD ["bash","run.sh"]
