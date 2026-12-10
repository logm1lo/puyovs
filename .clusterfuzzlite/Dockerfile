# ClusterFuzzLite build image. OSS-Fuzz's Ubuntu 24.04 builder (Qt 6.4 and OpenSSL 3 from apt,
# as in the Ubuntu CI job). OSS-Fuzz rebuilds these images daily and prunes old ones, so the
# digest is today's; Dependabot (docker, /.clusterfuzzlite) moves it.
FROM gcr.io/oss-fuzz-base/base-builder:ubuntu-24-04@sha256:2d90b29754ce25b5bc2c2386a15dee582749f38983ecbab8c3f27b352a67e30e
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    cmake ninja-build pkg-config zip patchelf qt6-base-dev libqt6opengl6-dev libssl-dev \
    libvorbis-dev libogg-dev libpulse-dev libasound2-dev libx11-dev libxext-dev libgl-dev
COPY . $SRC/puyovs
WORKDIR $SRC/puyovs
COPY .clusterfuzzlite/build.sh $SRC/
