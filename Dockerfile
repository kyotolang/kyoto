FROM ubuntu:jammy
RUN apt-get update && apt-get install -y gcc make
COPY build/bin/kyoto /usr/local/bin/kyoto
COPY std /usr/local/std
COPY build/bin/kyoto-runtime.o /usr/local/bin/kyoto-runtime.o