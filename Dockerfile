FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        build-essential \
        g++-14 \
        cmake \
        ninja-build \
        make \
        util-linux \
    && rm -rf /var/lib/apt/lists/*

ENV CXX=g++-14
ENV CC=gcc-14

WORKDIR /workspace

# # Ports used by clients
# EXPOSE 4000/udp 4001/tcp 4002/tcp 4003/tcp

CMD ["bash"]
