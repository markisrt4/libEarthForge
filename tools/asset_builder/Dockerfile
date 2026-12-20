# syntax=docker/dockerfile:1.7
# SPDX-FileCopyrightText: 2026 Mark G. Russell
# SPDX-License-Identifier: MIT

ARG BASE
FROM ${BASE} AS trust-bootstrap
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates
FROM ${BASE}
COPY --from=trust-bootstrap /etc/ssl/certs/ca-certificates.crt /etc/ssl/certs/ca-certificates.crt
ARG SNAPSHOT
ARG TILEMAKER_COMMIT
ENV DEBIAN_FRONTEND=noninteractive
RUN --mount=type=secret,id=ca,mode=0444 if [ -f /run/secrets/ca ]; then echo 'Acquire::https::CaInfo "/run/secrets/ca";' > /etc/apt/apt.conf.d/90build-ca; fi && test -n "$SNAPSHOT" && test -n "$TILEMAKER_COMMIT" && sed -i -E "s|^URIs: .*|URIs: https://snapshot.ubuntu.com/ubuntu/${SNAPSHOT}/|" /etc/apt/sources.list.d/ubuntu.sources && apt-get -o APT::Update::Error-Mode=any update \
    && apt-get install -y --no-install-recommends \
        build-essential \
        ca-certificates \
        cmake \
        curl \
        git \
        gdal-bin \
        jq \
        make \
        ninja-build \
        pkg-config \
        python3 \
        python3-pil \
        python3-venv \
        sqlite3 \
        wget \
        osmium-tool \
        rsync \
        libboost-filesystem-dev \
        libboost-iostreams-dev \
        libboost-program-options-dev \
        liblua5.4-dev \
        libprotobuf-dev \
        protobuf-compiler \
        libshp-dev \
        libsqlite3-dev \
        rapidjson-dev \
        zlib1g-dev \
        libzstd-dev \
    && rm -rf /var/lib/apt/lists/* /etc/apt/apt.conf.d/90build-ca


RUN --mount=type=secret,id=ca,target=/etc/ssl/certs/ca-certificates.crt,mode=0444 git clone https://github.com/systemed/tilemaker.git /opt/tilemaker \
     && git -C /opt/tilemaker checkout "${TILEMAKER_COMMIT}" \
     && cmake \
         -S /opt/tilemaker \
         -B /opt/tilemaker/build \
     && cmake --build /opt/tilemaker/build -j2 \
     && cmake --install /opt/tilemaker/build \
     && ldconfig
COPY builder /opt/earthforge/builder
COPY templates /opt/earthforge/templates
COPY earthforge-assets /opt/earthforge/earthforge-assets
RUN chmod -R a+rX /opt/earthforge && chmod 755 /opt/earthforge/earthforge-assets
ENTRYPOINT ["/opt/earthforge/earthforge-assets"]
