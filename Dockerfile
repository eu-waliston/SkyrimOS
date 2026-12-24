# ---------- build stage ----------
FROM alpine:3.19 AS build

RUN apk add --no-cache build-base

WORKDIR /src
COPY Makefile ./
COPY src/ ./src/

RUN make

# ---------- runtime stage ----------
FROM alpine:3.19

# busybox (já no alpine) fornece utilitários externos para o shell
RUN cp /bin/busybox /bin/ls  2>/dev/null || true

COPY --from=build /src/skyrim-init  /sbin/skyrim-init
COPY --from=build /src/skyrim-shell /bin/skyrim-shell

RUN chmod +x /sbin/skyrim-init /bin/skyrim-shell

# PID 1 do container = nosso init
ENTRYPOINT ["/sbin/skyrim-init"]