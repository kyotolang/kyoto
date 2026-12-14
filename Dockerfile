FROM ubuntu:jammy
RUN apt-get update && apt-get install -y gcc make
COPY build/bin/kyoto /usr/local/bin/kyoto
COPY std /usr/local/std
COPY src/runtime/gc.c /usr/local/src/runtime/gc.c