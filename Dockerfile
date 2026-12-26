# Wizzwar dedicated server. Build: docker build -t wizzwar-server .
FROM debian:trixie-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates cmake curl g++ git ninja-build pkg-config tar unzip zip
WORKDIR /src
# Same vcpkg version as "builtin-baseline" in vcpkg.json
RUN git clone https://github.com/microsoft/vcpkg .vcpkg \
    && git -C .vcpkg checkout 0cd8f102740ded67d1f23db399054666f3b95c90 \
    && .vcpkg/bootstrap-vcpkg.sh -disableMetrics
COPY . .
RUN cmake --preset server && cmake --build --preset server

FROM debian:trixie-slim
RUN apt-get update && apt-get install -y --no-install-recommends libstdc++6 && rm -rf /var/lib/apt/lists/* \
    && useradd --system wizzwar
COPY --from=build /src/build/server/bin/wizzwar_server /src/build/server/bin/wizzwar_stats /app/
COPY --from=build /src/build/server/bin/data /app/data
WORKDIR /app
# One small file per match, see "matchLog" in data/server.json
RUN mkdir matches && chown wizzwar matches
VOLUME /app/matches
USER wizzwar
EXPOSE 27500/udp
ENTRYPOINT ["/app/wizzwar_server"]
