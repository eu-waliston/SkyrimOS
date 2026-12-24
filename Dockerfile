# ---------- build stage ----------
FROM alpine:3.25 AS build

RUN apk add --no-cache build-base

WORKDIR /src
COPY Makefile ./
COPY src/ ./src/
RUN make

# ---------- runtime stage ----------
FROM alpine:3.25

LABEL org.opencontainers.image.title="SkyrimOS" \
      org.opencontainers.image.description="Educational Linux userspace with a custom PID 1 and shell" \
      org.opencontainers.image.version="0.2.0"

COPY --from=build /src/skyrim-init /sbin/skyrim-init
COPY --from=build /src/skyrim-shell /bin/skyrim-shell

RUN chmod 0755 /sbin/skyrim-init /bin/skyrim-shell

ENTRYPOINT ["/sbin/skyrim-init"]
